// Copyright 2027 Z Emu Project
// Licensed under GPLv2 or any later version
// Refer to the LICENSE.txt file included.

import assert from "node:assert/strict";
import { get } from "node:http";
import { after, before, test } from "node:test";
import { unstable_dev } from "wrangler";

const VERSION = 4;
let server;
let base;

before(async () => {
  server = await unstable_dev("src/index.js", {
    config: "wrangler.jsonc",
    vars: { TURN_URL: "turn:relay.example:3478", TURN_SECRET: "secret" },
    experimental: { disableExperimentalWarning: true },
    logLevel: "error",
    persist: false,
  });
  base = `${server.address}:${server.port}`;
});
after(() => server.stop());

/** A WebSocket whose messages can be awaited one by one. */
function open(path, headers) {
  const socket = new WebSocket(`ws://${base}${path}`, { headers });
  const received = [];
  const waiting = [];
  const push = (value) => (waiting.length > 0 ? waiting.shift()(value) : received.push(value));
  socket.onmessage = ({ data }) => push(data === "pong" ? data : JSON.parse(data));
  socket.onclose = ({ code }) => push({ closed: code });
  socket.onerror = () => {};
  return {
    socket,
    ready: new Promise((resolve) => (socket.onopen = resolve)),
    send: (message) => socket.send(JSON.stringify(message)),
    next: () =>
      received.length > 0
        ? Promise.resolve(received.shift())
        : Promise.race([
            new Promise((resolve) => waiting.push(resolve)),
            new Promise((_, reject) => setTimeout(reject, 5000, new Error("No message")).unref()),
          ]),
  };
}

async function createRoom(options = {}) {
  const creator = open("/rooms/create");
  await creator.ready;
  creator.send({
    type: "create",
    version: VERSION,
    name: "Test room",
    owner: "Host",
    maxPlayers: 4,
    ...options,
  });
  const answer = await creator.next();
  if (answer.type !== "created") {
    return { answer };
  }
  const host = open(`/rooms/${answer.code}/host`, { Authorization: `Bearer ${answer.token}` });
  assert.deepEqual(await host.next(), { type: "ready" });
  return { ...answer, host };
}

async function join(code, options = {}) {
  const guest = open(`/rooms/${code}/join`);
  await guest.ready;
  guest.send({ type: "join", version: VERSION, ...options });
  return { guest, answer: await guest.next() };
}

/** The status with which the server refuses to open a WebSocket, or 101. */
const getStatus = (path, headers = {}) =>
  new Promise((resolve, reject) => {
    const upgrade = {
      Connection: "Upgrade",
      Upgrade: "websocket",
      "Sec-WebSocket-Version": "13",
      "Sec-WebSocket-Key": "AAAAAAAAAAAAAAAAAAAAAA==",
    };
    get(`http://${base}${path}`, { headers: { ...upgrade, ...headers } })
      .on("response", ({ statusCode }) => resolve(statusCode))
      .on("upgrade", (_, socket) => resolve(101, socket.destroy()))
      .on("error", reject);
  });

const listRooms = async () => (await (await fetch(`http://${base}/lobby`)).json()).rooms;

test("a guest and the host exchange their addresses", async () => {
  const { code, host } = await createRoom();
  assert.match(code, /^[A-HJ-KM-NP-Z2-9]{6}$/);
  const { guest, answer } = await join(code);
  assert.equal(answer.type, "welcome");
  assert.deepEqual(answer.ice.stun, { host: "stun.cloudflare.com", port: 3478 });
  assert.equal(answer.ice.turn[0].host, "relay.example");
  assert.equal(answer.ice.hideAddresses, false);

  const arrival = await host.next();
  assert.equal(arrival.type, "guest");
  assert.match(arrival.address, /^[0-9a-f]{16}$/);
  guest.send({ type: "signal", data: "from the guest" });
  assert.deepEqual(await host.next(), {
    type: "signal",
    guest: arrival.guest,
    data: "from the guest",
  });
  host.send({ type: "signal", guest: arrival.guest, data: "from the host" });
  assert.deepEqual(await guest.next(), { type: "signal", data: "from the host" });
});

test("several guests are kept apart", async () => {
  const { code, host } = await createRoom();
  const guests = [];
  for (let i = 0; i < 3; i++) {
    const { guest } = await join(code);
    guests.push({ guest, id: (await host.next()).guest });
  }
  for (const { id } of guests) {
    host.send({ type: "signal", guest: id, data: id });
  }
  for (const { guest, id } of guests) {
    assert.equal((await guest.next()).data, id);
  }
});

test("only public rooms are listed, with their players", async () => {
  const shown = await createRoom({ name: "Shown | <b>", listed: true, preferredGameId: 12345 });
  const hidden = await createRoom({ name: "Hidden" });
  shown.host.send({
    type: "players",
    players: [{ nickname: "Zayle", gameName: "Game", gameId: 1125899906842624 }],
  });
  await new Promise((resolve) => setTimeout(resolve, 300));
  const rooms = await listRooms();
  const room = rooms.find(({ address }) => address.endsWith(shown.code));
  assert.equal(room.name, "Shown   <b>");
  assert.equal(room.preferredGameId, 12345);
  assert.deepEqual(room.players, [
    { nickname: "Zayle", gameName: "Game", gameId: 1125899906842624 },
  ]);
  assert.ok(!rooms.some(({ address }) => address.endsWith(hidden.code)));
  assert.ok(!JSON.stringify(rooms).includes(shown.token), "the token stays secret");

  const html = await (await fetch(`http://${base}/`)).text();
  assert.ok(!html.includes("<b>"));
});

test("a password is asked before the host hears about the guest", async () => {
  const { code, host } = await createRoom({ password: "right" });
  assert.deepEqual((await join(code, { password: "wrong" })).answer, {
    type: "refused",
    reason: "password",
  });
  assert.deepEqual((await join(code)).answer, { type: "refused", reason: "password" });
  assert.equal((await join(code, { password: "right" })).answer.type, "welcome");
  assert.equal((await host.next()).type, "guest");
});

test("a guest that is not admitted reaches nobody", async () => {
  const { code, host } = await createRoom({ password: "right" });
  const guest = open(`/rooms/${code}/join`);
  await guest.ready;
  guest.send({ type: "signal", data: "hello" });
  guest.send({ type: "players", players: [] });
  await join(code, { password: "right" });
  assert.equal((await host.next()).type, "guest");
});

test("other versions, full rooms and unknown codes are refused", async () => {
  const { code, host } = await createRoom({ maxPlayers: 2 });
  assert.equal((await join(code, { version: 3 })).answer.reason, "version");
  host.send({ type: "players", players: [{ nickname: "One" }, { nickname: "Two" }] });
  await new Promise((resolve) => setTimeout(resolve, 200));
  assert.equal((await join(code)).answer.reason, "full");
  assert.equal((await createRoom({ version: 3 })).answer.reason, "version");
  assert.equal((await createRoom({ name: "" })).answer.reason, "invalid");

  assert.equal(await getStatus("/rooms/AAAAAA/join"), 404);
});

test("nobody can take the place of the host", async () => {
  const { code } = await createRoom();
  assert.equal(await getStatus(`/rooms/${code}/host`, { Authorization: "Bearer wrong" }), 403);
  assert.equal(await getStatus(`/rooms/${code}/host`), 403);
});

test("the host can come back, and closes the room when it leaves", async () => {
  const { code, token, host } = await createRoom({ listed: true });
  const again = open(`/rooms/${code}/host`, { Authorization: `Bearer ${token}` });
  assert.deepEqual(await again.next(), { type: "ready" });
  await new Promise((resolve) => setTimeout(resolve, 200));
  assert.ok(host.socket.readyState >= WebSocket.CLOSING, "the old connection is closed");
  await join(code);
  assert.equal((await again.next()).type, "guest");

  again.send({ type: "close" });
  await again.next();
  assert.ok(!(await listRooms()).some(({ address }) => address.endsWith(code)));
});

test("answers to pings and rejects nonsense", async () => {
  const { host } = await createRoom();
  host.socket.send("ping");
  assert.equal(await host.next(), "pong");
  const { code } = await createRoom();
  const guest = open(`/rooms/${code}/join`);
  await guest.ready;
  guest.socket.send("{");
  assert.equal((await guest.next()).closed, 1007);
});

test("the invitation shows the code", async () => {
  const html = await (await fetch(`http://${base}/i/abc234`)).text();
  assert.ok(html.includes("zemu://join/ABC234"));
});
