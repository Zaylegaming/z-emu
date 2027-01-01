// Copyright 2027 Z Emu Project
// Licensed under GPLv2 or any later version
// Refer to the LICENSE.txt file included.

import { randomInt } from "node:crypto";
import { CODE_ALPHABET, CODE_LENGTH, NETWORK_VERSION } from "./config.js";
import { hasRelay } from "./ice.js";
import { showInvitation, showStatus } from "./pages.js";

export { Lobby } from "./lobby.js";
export { Relay } from "./relay.js";
export { Room } from "./room.js";

const error = (status, message) => Response.json({ error: message }, { status });

/** People who have IPv6 have many addresses, which all start the same way. */
function getAddress(request) {
  const address = request.headers.get("CF-Connecting-IP") ?? "unknown";
  return address.includes(":") ? address.split(":").slice(0, 4).join(":") : address;
}

/** Passes the connection on to the object of the room. */
function connect(request, env, code, role, address) {
  const url = new URL(`/rooms/${code}/${role}`, request.url);
  const headers = new Headers(request.headers);
  headers.set("X-Address", address);
  return env.ROOMS.getByName(code).fetch(new Request(url, { headers }));
}

async function createRoom(request, env, lobby) {
  const address = await lobby.check("creations", getAddress(request));
  if (!address) {
    return error(429, "Too many rooms, try again later");
  }
  for (let attempt = 0; attempt < 5; attempt++) {
    const letters = { length: CODE_LENGTH };
    const code = Array.from(letters, () => CODE_ALPHABET[randomInt(CODE_ALPHABET.length)]).join("");
    if (await lobby.isFree(code)) {
      const response = await connect(request, env, code, "create", address);
      if (response.status !== 409) {
        return response;
      }
    }
  }
  return error(503, "Too many rooms are open, try again later");
}

/** In the format read by src/web_service/announce_room_json.cpp. */
async function listRooms(url, lobby) {
  const scheme = url.protocol === "https:" ? "wss" : "ws";
  const rooms = await lobby.list();
  return Response.json({
    rooms: rooms.map((room) => ({
      externalGuid: "",
      address: `${scheme}://${url.host}/rooms/${room.code}`,
      port: 0,
      name: room.name,
      description: room.description,
      owner: room.owner,
      preferredGameName: room.preferredGameName,
      preferredGameId: room.preferredGameId,
      maxPlayers: room.maxPlayers,
      netVersion: NETWORK_VERSION,
      hasPassword: room.hasPassword,
      players: room.players,
    })),
  });
}

export default {
  /**
   * GET /                  Page for people who open the address in a browser
   * GET /i/CODE            Invitation, to send to a friend
   * GET /lobby             List of the public rooms
   * GET /status            Whether rooms can hide the addresses of the players
   * GET /rooms/create      WebSocket that creates a room
   * GET /rooms/CODE/host   WebSocket of its host
   * GET /rooms/CODE/join   WebSocket of a guest
   */
  async fetch(request, env) {
    const url = new URL(request.url);
    if (request.method !== "GET") {
      return error(405, "Method not allowed");
    }
    const lobby = env.LOBBY.getByName("lobby");
    if (url.pathname === "/") {
      const relay = await env.RELAY.getByName("relay").getStatus();
      return showStatus(await lobby.list(), relay);
    }
    if (url.pathname === "/lobby") {
      return listRooms(url, lobby);
    }
    if (url.pathname === "/status") {
      return Response.json({ relay: await hasRelay(env) });
    }
    const invitation = /^\/i\/([A-Za-z0-9]{6})$/.exec(url.pathname);
    if (invitation) {
      return showInvitation(invitation[1].toUpperCase());
    }

    const room = /^\/rooms\/(?:(create)|([A-Z0-9]{6})\/(host|join))$/.exec(url.pathname);
    if (!room) {
      return error(404, "Not found");
    }
    if (request.headers.get("Upgrade")?.toLowerCase() !== "websocket") {
      return error(426, "This address is for Z Emu");
    }
    const [, create, code, role] = room;
    if (create) {
      return createRoom(request, env, lobby);
    }
    const address = await lobby.check("joins", getAddress(request));
    return address
      ? connect(request, env, code, role, address)
      : error(429, "Too many connections, try again later");
  },
};
