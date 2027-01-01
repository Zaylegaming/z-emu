// Copyright 2027 Z Emu Project
// Licensed under GPLv2 or any later version
// Refer to the LICENSE.txt file included.

import { DurableObject } from "cloudflare:workers";
import { createHash, randomBytes, timingSafeEqual } from "node:crypto";
import {
  GUEST_MS,
  HEARTBEAT_MS,
  HOST_AWAY_MS,
  LIMITS,
  NETWORK_VERSION,
  SILENCE_MS,
} from "./config.js";
import { cleanGameId, cleanText } from "./clean.js";
import { getIceServers, hasRelay } from "./ice.js";

const hash = (...parts) => createHash("sha256").update(parts.join("\0")).digest("hex");

function sameSecret(a, b) {
  return timingSafeEqual(Buffer.from(hash(a)), Buffer.from(hash(b)));
}

/**
 * The meeting point of one room. The room itself runs in the Z Emu of its host: see
 * src/network/room.cpp. This object only helps guests to find the host, in three steps:
 *
 * 1. The host opens a connection, and keeps it while the room is open.
 * 2. A guest opens a connection with the code of the room. Both get the servers that help to cross
 *    routers, and send each other the addresses at which they can be reached ("signal").
 * 3. They connect to each other, and the guest closes its connection to this object.
 *
 * Cloudflare can unload the object while nobody sends anything, and load it again later with the
 * connections still open. So what must last is in the storage or attached to the connections.
 */
export class Room extends DurableObject {
  constructor(ctx, env) {
    super(ctx, env);
    this.ctx.setWebSocketAutoResponse(new WebSocketRequestResponsePair("ping", "pong"));
    this.info = this.ctx.storage.kv.get("info");
    this.wrongPasswords = new Map();
  }

  async fetch(request) {
    const [, , code, role] = new URL(request.url).pathname.split("/");
    const token = request.headers.get("Authorization")?.replace(/^Bearer /, "") ?? "";

    if (role === "create") {
      if (this.info || this.ctx.getWebSockets("creator").length > 0) {
        return new Response("Taken", { status: 409 });
      }
    } else if (!this.info) {
      return new Response("No such room", { status: 404 });
    } else if (role === "host" && !sameSecret(token, this.info.token)) {
      return new Response("Not the host", { status: 403 });
    } else if (role === "join" && this.ctx.getWebSockets("guest").length >= LIMITS.guests) {
      return new Response("Busy", { status: 429 });
    }

    const { 0: client, 1: server } = new WebSocketPair();
    const tag = { create: "creator", host: "host", join: "guest" }[role];
    this.ctx.acceptWebSocket(server, [tag]);
    server.serializeAttachment({
      tag,
      code,
      id: randomBytes(6).toString("hex"),
      address: request.headers.get("X-Address"),
      since: Date.now(),
      messages: 0,
      admitted: false,
    });
    if (role === "host") {
      await this.welcomeHost(server);
    } else {
      await this.wakeUpIn(GUEST_MS);
    }
    return new Response(null, { status: 101, webSocket: client });
  }

  async webSocketMessage(socket, data) {
    const peer = socket.deserializeAttachment();
    if (typeof data !== "string" || data.length > LIMITS.messageBytes) {
      return this.close(socket, 1009, "Too much data");
    }
    if (peer.tag !== "host") {
      peer.messages++;
      socket.serializeAttachment(peer);
      if (peer.messages > LIMITS.messages) {
        return this.close(socket, 1008, "Too many messages");
      }
    }
    let message;
    try {
      message = JSON.parse(data);
    } catch {
      return this.close(socket, 1007, "Invalid message");
    }

    if (peer.tag === "creator" && message?.type === "create") {
      await this.create(socket, peer, message);
    } else if (peer.tag === "guest" && message?.type === "join" && !peer.admitted) {
      await this.admit(socket, peer, message);
    } else if (peer.tag === "guest" && message?.type === "signal" && peer.admitted) {
      this.send(this.host(), { type: "signal", guest: peer.id, data: String(message.data) });
    } else if (peer.tag === "host" && message?.type === "signal") {
      const guest = this.ctx
        .getWebSockets("guest")
        .find((other) => other.deserializeAttachment().id === message.guest);
      this.send(guest, { type: "signal", data: String(message.data) });
    } else if (peer.tag === "host" && message?.type === "players") {
      await this.setPlayers(message.players);
    } else if (peer.tag === "host" && message?.type === "close") {
      await this.remove();
    }
  }

  async webSocketClose(socket) {
    await this.closed(socket);
  }

  async webSocketError(socket) {
    await this.closed(socket);
  }

  async closed(socket) {
    const peer = socket.deserializeAttachment();
    try {
      socket.close(1000, "");
    } catch {
      // It was closed already.
    }
    if (peer.tag === "host" && this.info && !this.host(socket)) {
      await this.wakeUpIn(HOST_AWAY_MS);
    }
  }

  /** The connection of the host, if it is there. */
  host(except) {
    return this.ctx
      .getWebSockets("host")
      .filter((socket) => socket !== except && socket.readyState === WebSocket.OPEN)
      .at(-1);
  }

  async create(socket, peer, message) {
    const name = cleanText(message.name, 40);
    const owner = cleanText(message.owner, 20);
    if (this.info || name.length < 3 || owner.length < 1) {
      return this.refuse(socket, "invalid");
    }
    if (message.version !== NETWORK_VERSION) {
      return this.refuse(socket, "version");
    }
    if (message.hideAddresses && !(await hasRelay(this.env))) {
      return this.refuse(socket, "no-relay");
    }
    const password = typeof message.password === "string" ? message.password : "";
    const salt = randomBytes(16).toString("hex");
    this.info = {
      code: peer.code,
      name,
      owner,
      description: cleanText(message.description, 300),
      maxPlayers: Math.min(
        Math.max(Math.trunc(Number(message.maxPlayers)) || 0, 2),
        LIMITS.maxPlayers,
      ),
      preferredGameName: cleanText(message.preferredGameName, 128) || "%none%",
      preferredGameId: cleanGameId(message.preferredGameId),
      listed: message.listed === true,
      hideAddresses: message.hideAddresses === true,
      passwordHash: password ? hash(salt, password) : null,
      salt,
      token: randomBytes(24).toString("hex"),
      players: [],
    };
    this.ctx.storage.kv.put("info", this.info);
    await this.announce();
    await this.wakeUpIn(HOST_AWAY_MS);
    this.send(socket, { type: "created", code: this.info.code, token: this.info.token });
    socket.close(1000, "");
  }

  async welcomeHost(socket) {
    for (const old of this.ctx.getWebSockets("host")) {
      if (old !== socket) {
        this.close(old, 1000, "Replaced");
      }
    }
    await this.wakeUpIn(HEARTBEAT_MS);
    this.send(socket, { type: "ready" });
  }

  /** Lets a guest and the host talk to each other, if the guest may join. */
  async admit(socket, peer, message) {
    if (message.version !== NETWORK_VERSION) {
      return this.refuse(socket, "version");
    }
    if (!this.host()) {
      return this.refuse(socket, "host-away");
    }
    if (this.info.passwordHash) {
      const tries = this.wrongPasswords.get(peer.address) ?? { count: 0, since: Date.now() };
      if (Date.now() - tries.since > 10 * 60 * 1000) {
        tries.count = 0;
        tries.since = Date.now();
      }
      const password = typeof message.password === "string" ? message.password : "";
      if (
        tries.count >= LIMITS.wrongPasswords ||
        !sameSecret(hash(this.info.salt, password), this.info.passwordHash)
      ) {
        tries.count++;
        this.wrongPasswords.set(peer.address, tries);
        return this.refuse(socket, "password");
      }
    }
    if (this.info.players.length >= this.info.maxPlayers) {
      return this.refuse(socket, "full");
    }

    const ice = {
      ...(await getIceServers(this.env)),
      hideAddresses: this.info.hideAddresses,
    };
    const host = this.host();
    // Without a relay, nobody can reach a host that hides its address.
    if (!host || (ice.hideAddresses && ice.turn.length === 0)) {
      return this.refuse(socket, "host-away");
    }
    peer.admitted = true;
    socket.serializeAttachment(peer);
    this.send(host, { type: "guest", guest: peer.id, address: peer.address, ice });
    this.send(socket, { type: "welcome", ice });
  }

  async setPlayers(players) {
    if (!Array.isArray(players)) {
      return;
    }
    this.info.players = players.slice(0, this.info.maxPlayers).map((player) => ({
      nickname: cleanText(player?.nickname, 20),
      gameName: cleanText(player?.gameName, 128),
      gameId: cleanGameId(player?.gameId),
    }));
    this.ctx.storage.kv.put("info", this.info);
    await this.announce();
  }

  refuse(socket, reason) {
    this.send(socket, { type: "refused", reason });
    this.close(socket, 1000, reason);
  }

  send(socket, message) {
    try {
      socket?.send(JSON.stringify(message));
    } catch {
      // The connection is gone: webSocketClose or the next alarm takes care of it.
    }
  }

  close(socket, code, reason) {
    try {
      socket.close(code, reason);
    } catch {
      // It was closed already.
    }
  }

  async announce() {
    const { salt, token, passwordHash, ...room } = this.info;
    const lobby = this.env.LOBBY.getByName("lobby");
    await lobby.update({ ...room, hasPassword: passwordHash !== null });
  }

  async remove() {
    if (this.info) {
      await this.env.LOBBY.getByName("lobby").remove(this.info.code);
    }
    for (const socket of this.ctx.getWebSockets()) {
      this.close(socket, 1001, "The room is closed");
    }
    this.info = undefined;
    await this.ctx.storage.deleteAlarm();
    await this.ctx.storage.deleteAll();
  }

  /** Makes sure that alarm() runs by then. */
  async wakeUpIn(delay) {
    const current = await this.ctx.storage.getAlarm();
    if (current === null || current > Date.now() + delay) {
      await this.ctx.storage.setAlarm(Date.now() + delay);
    }
  }

  async alarm() {
    const now = Date.now();
    for (const socket of this.ctx.getWebSockets()) {
      const { tag, since } = socket.deserializeAttachment();
      const seen = this.ctx.getWebSocketAutoResponseTimestamp(socket)?.getTime() ?? since;
      if (now - (tag === "host" ? seen : since) > (tag === "host" ? SILENCE_MS : GUEST_MS)) {
        this.close(socket, 1001, "No answer");
      }
    }
    if (this.host()) {
      await this.announce();
      await this.wakeUpIn(HEARTBEAT_MS);
    } else if (this.ctx.getWebSockets("creator").some((s) => s.readyState === WebSocket.OPEN)) {
      await this.wakeUpIn(GUEST_MS);
    } else {
      await this.remove();
    }
  }
}
