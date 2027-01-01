// Copyright 2027 Z Emu Project
// Licensed under GPLv2 or any later version
// Refer to the LICENSE.txt file included.

// The relay of Cloudflare must never have a price. Cloudflare is played by a small server here.

import assert from "node:assert/strict";
import { createServer } from "node:http";
import { after, beforeEach, test } from "node:test";
import { setTimeout as sleep } from "node:timers/promises";
import { unstable_dev } from "wrangler";

const GB = 1e9;
const CHECK_MS = 300;
const UNKNOWN_MS = 1200;

/** What the small server says and heard. */
const cloudflare = {};
const api = createServer(async (request, response) => {
  let body = "";
  for await (const part of request) {
    body += part;
  }
  const answer = (status, data) => {
    response.writeHead(status, { "Content-Type": "application/json" });
    response.end(data && JSON.stringify(data));
  };
  const path = request.url.replace("/v1/turn/keys/key", "");
  if (path === "/client/v4/graphql" && request.headers.authorization === "Bearer analytics") {
    cloudflare.queries.push(JSON.parse(body).query);
    answer(cloudflare.usageStatus, cloudflare.usage());
  } else if (request.headers.authorization !== "Bearer secret") {
    answer(401);
  } else if (path === "/credentials/generate-ice-servers") {
    const username = `player${++cloudflare.given}`;
    cloudflare.ttl = JSON.parse(body).ttl;
    answer(201, {
      iceServers: [
        { urls: ["stun:stun.cloudflare.com:3478", "stun:stun.cloudflare.com:443"] },
        {
          urls: [
            "turn:turn.cloudflare.com:3478?transport=tcp",
            "turn:turn.cloudflare.com:3478?transport=udp",
            "turns:turn.cloudflare.com:5349?transport=tcp",
          ],
          username,
          credential: "password",
        },
      ],
    });
  } else {
    cloudflare.revoked.push(/^\/credentials\/(\w+)\/revoke$/.exec(path)[1]);
    answer(cloudflare.revokeStatus);
  }
});
await new Promise((resolve) => api.listen(0, "127.0.0.1", resolve));

const hoursAgo = (hours) => new Date(Date.now() - hours * 3600 * 1000).toISOString().slice(0, 13);
const usage = (groups) => () => ({
  data: {
    viewer: {
      accounts: [
        {
          callsTurnUsageAdaptiveGroups: groups.map(([hours, bytes]) => ({
            dimensions: { datetimeHour: `${hoursAgo(hours)}:00:00Z` },
            sum: { egressBytes: bytes },
          })),
        },
      ],
    },
  },
  errors: null,
});

let server;
beforeEach(async () => {
  Object.assign(cloudflare, {
    queries: [],
    given: 0,
    revoked: [],
    usageStatus: 200,
    revokeStatus: 204,
    usage: usage([]),
  });
  await server?.stop();
  server = await start();
});
after(async () => {
  await server.stop();
  api.close();
});

const start = (vars = {}) =>
  unstable_dev("src/index.js", {
    config: "wrangler.jsonc",
    vars: {
      TURN_KEY_ID: "key",
      TURN_KEY_API_TOKEN: "secret",
      ACCOUNT_ID: "account",
      ANALYTICS_TOKEN: "analytics",
      RELAY_TEST: JSON.stringify({
        server: `http://127.0.0.1:${api.address().port}`,
        checkMs: CHECK_MS,
        unknownMs: UNKNOWN_MS,
      }),
      ...vars,
    },
    experimental: { disableExperimentalWarning: true },
    logLevel: "none",
    persist: false,
  });

/** Sends one message, and gives the first answer. */
function ask(path, message, headers) {
  const socket = new WebSocket(`ws://${server.address}:${server.port}${path}`, { headers });
  return new Promise((resolve, reject) => {
    socket.onopen = () => message && socket.send(JSON.stringify({ version: 4, ...message }));
    socket.onmessage = ({ data }) => resolve(JSON.parse(data));
    socket.onerror = reject;
  });
}

async function createRoom(options) {
  const room = { type: "create", name: "Test room", owner: "Host", maxPlayers: 9, ...options };
  const answer = await ask("/rooms/create", room);
  if (answer.type === "created") {
    await ask(`/rooms/${answer.code}/host`, null, { Authorization: `Bearer ${answer.token}` });
  }
  return answer;
}

const getStatus = async () =>
  (await fetch(`http://${server.address}:${server.port}/status`)).json();

const join = ({ code }) => ask(`/rooms/${code}/join`, { type: "join" });

test("players get the relay, and share the access to it", async () => {
  cloudflare.usage = usage([[1, 500 * GB]]);
  const room = await createRoom();
  const { ice } = await join(room);
  assert.deepEqual(ice.turn, [
    { host: "turn.cloudflare.com", port: 3478, username: "player1", password: "password" },
  ]);
  assert.equal((await join(room)).ice.turn[0].username, "player1");
  assert.equal(cloudflare.given, 1);
  assert.ok(cloudflare.ttl <= 12 * 60 * 60);
  const html = await (await fetch(`http://${server.address}:${server.port}/`)).text();
  assert.ok(html.includes("500 Go sur 800 Go"), html);
});

test("nobody gets the relay after the limit, and players still join", async () => {
  cloudflare.usage = usage([
    [30 * 24, 300 * GB],
    [24, 300 * GB],
    [0, 200 * GB],
  ]);
  const answer = await join(await createRoom());
  assert.equal(answer.type, "welcome");
  assert.deepEqual(answer.ice.turn, []);
  assert.equal(cloudflare.given, 0);
  // The relay is the only way to hide an address.
  assert.deepEqual(await getStatus(), { relay: false });
  assert.equal((await createRoom({ hideAddresses: true })).reason, "no-relay");
});

test("what is older than 31 days does not count", async () => {
  cloudflare.usage = usage([
    [32 * 24, 700 * GB],
    [24, 300 * GB],
  ]);
  assert.equal((await join(await createRoom())).ice.turn.length, 1);
});

test("the access is taken back when the limit is reached while people play", async () => {
  assert.deepEqual(await getStatus(), { relay: true });
  const hidden = await createRoom({ hideAddresses: true });
  assert.equal((await join(hidden)).ice.turn.length, 1);
  await sleep(3 * CHECK_MS);
  assert.deepEqual(cloudflare.revoked, []);

  cloudflare.usage = usage([[0, 801 * GB]]);
  cloudflare.revokeStatus = 500;
  await sleep(3 * CHECK_MS);
  assert.ok(cloudflare.revoked.length > 1, "it tries again");
  cloudflare.revokeStatus = 204;
  await sleep(3 * CHECK_MS);
  const { length } = cloudflare.revoked;
  await sleep(3 * CHECK_MS);
  assert.equal(cloudflare.revoked.length, length, "once is enough");
  assert.ok(cloudflare.revoked.every((username) => username === "player1"));
  assert.equal((await join(hidden)).reason, "host-away");

  // The count of Cloudflare can go down a bit, as it is an estimate. The highest one is right.
  cloudflare.usage = usage([[0, 799 * GB]]);
  await sleep(2 * CHECK_MS);
  assert.deepEqual((await join(await createRoom())).ice.turn, []);
});

test("without the count of Cloudflare, there is no relay", async () => {
  const room = await createRoom();
  cloudflare.usage = () => ({ data: null, errors: [{ message: "not authorized" }] });
  assert.deepEqual((await join(room)).ice.turn, []);
  cloudflare.usage = () => ({ data: { viewer: { accounts: [] } }, errors: null });
  assert.deepEqual((await join(room)).ice.turn, []);
  cloudflare.usageStatus = 500;
  assert.deepEqual((await join(room)).ice.turn, []);
  assert.equal(cloudflare.given, 0);

  cloudflare.usageStatus = 200;
  cloudflare.usage = usage([]);
  assert.equal((await join(room)).ice.turn.length, 1);
  cloudflare.usageStatus = 500;
  await sleep(UNKNOWN_MS / 2);
  assert.deepEqual(cloudflare.revoked, [], "a short failure is not a problem");
  await sleep(UNKNOWN_MS);
  assert.deepEqual(cloudflare.revoked, ["player1"]);
});

test("the limit cannot be set above what is free", async () => {
  cloudflare.usage = usage([[1, 901 * GB]]);
  await server.stop();
  server = await start({ RELAY_LIMIT_GB: "5000" });
  assert.deepEqual((await join(await createRoom())).ice.turn, []);
  await server.stop();
  server = await start({ RELAY_LIMIT_GB: "a lot" });
  cloudflare.usage = usage([]);
  assert.deepEqual((await join(await createRoom())).ice.turn, []);
});

test("without its four secrets, there is no relay", async () => {
  await server.stop();
  server = await start({ ANALYTICS_TOKEN: "" });
  assert.deepEqual((await join(await createRoom())).ice.turn, []);
  assert.equal(cloudflare.given, 0);
});
