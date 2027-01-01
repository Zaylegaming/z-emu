// Copyright 2027 Z Emu Project
// Licensed under GPLv2 or any later version
// Refer to the LICENSE.txt file included.

import { createHmac } from "node:crypto";
import { RELAY_SECONDS } from "./config.js";
import { isCloudflareRelaySet } from "./relay.js";

/** "turn:host:port" or "stun:host:port", over UDP. */
function parse(url) {
  const match = /^(stun|turn):([^:?]+|\[[^\]]+\])(?::(\d+))?(?:\?transport=(\w+))?$/.exec(url);
  if (!match || (match[4] ?? "udp") !== "udp") {
    return null;
  }
  return { kind: match[1], host: match[2], port: Number(match[3] ?? 3478) };
}

const hasOwnRelay = (env) => !!(env.TURN_URL && env.TURN_SECRET);
const cloudflareRelay = (env) => env.RELAY.getByName("relay");

export async function hasRelay(env) {
  return hasOwnRelay(env) || (isCloudflareRelaySet(env) && (await cloudflareRelay(env).isOpen()));
}

/**
 * The servers that help two players to reach each other. A STUN server tells a player the address
 * that others see. A TURN server passes the data on when no direct connection works. There are two
 * ways to have a TURN server:
 * - the one of Cloudflare, see relay.js,
 * - your own (coturn with use-auth-secret), with TURN_URL and TURN_SECRET.
 */
export async function getIceServers(env) {
  const { host, port } = parse(env.STUN_URL);
  const servers = { stun: { host, port }, turn: [] };

  if (hasOwnRelay(env)) {
    const server = parse(env.TURN_URL);
    const username = String(Math.floor(Date.now() / 1000) + RELAY_SECONDS);
    const password = createHmac("sha1", env.TURN_SECRET).update(username).digest("base64");
    servers.turn.push({ host: server.host, port: server.port, username, password });
  } else if (isCloudflareRelaySet(env)) {
    const server = await cloudflareRelay(env).getServer();
    if (server) {
      servers.turn.push(server);
    }
  }
  return servers;
}
