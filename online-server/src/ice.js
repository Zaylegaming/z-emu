// Copyright 2027 Z Emu Project
// Licensed under GPLv2 or any later version
// Refer to the LICENSE.txt file included.

import { createHmac } from "node:crypto";
import { RELAY_SECONDS } from "./config.js";

/** "turn:host:port" or "stun:host:port", over UDP. */
function parse(url) {
  const match = /^(stun|turn):([^:?]+|\[[^\]]+\])(?::(\d+))?(?:\?transport=(\w+))?$/.exec(url);
  if (!match || (match[4] ?? "udp") !== "udp") {
    return null;
  }
  return { kind: match[1], host: match[2], port: Number(match[3] ?? 3478) };
}

export function hasRelay(env) {
  return !!(env.TURN_KEY_ID && env.TURN_KEY_API_TOKEN) || !!(env.TURN_URL && env.TURN_SECRET);
}

/**
 * The servers that help two players to reach each other. A STUN server tells a player the address
 * that others see. A TURN server passes the data on when no direct connection works. There are two
 * ways to have a TURN server:
 * - the one of Cloudflare, with TURN_KEY_ID and TURN_KEY_API_TOKEN,
 * - your own (coturn with use-auth-secret), with TURN_URL and TURN_SECRET.
 */
export async function getIceServers(env) {
  const { host, port } = parse(env.STUN_URL);
  const servers = { stun: { host, port }, turn: [] };

  if (env.TURN_KEY_ID && env.TURN_KEY_API_TOKEN) {
    try {
      const response = await fetch(
        `https://rtc.live.cloudflare.com/v1/turn/keys/${env.TURN_KEY_ID}/credentials/generate-ice-servers`,
        {
          method: "POST",
          headers: {
            Authorization: `Bearer ${env.TURN_KEY_API_TOKEN}`,
            "Content-Type": "application/json",
          },
          body: JSON.stringify({ ttl: RELAY_SECONDS }),
          signal: AbortSignal.timeout(5000),
        },
      );
      if (!response.ok) {
        throw new Error(`HTTP ${response.status}`);
      }
      const { iceServers } = await response.json();
      for (const { urls, username, credential } of [iceServers].flat()) {
        // One address is enough: the others are the same server behind other ports.
        const server = [urls].flat().map(parse).find((url) => url?.kind === "turn");
        if (server && username) {
          servers.turn.push({ host: server.host, port: server.port, username, password: credential });
        }
      }
    } catch (error) {
      // Most players can still connect without a relay.
      console.error("No relay from Cloudflare:", error.message);
    }
  } else if (env.TURN_URL && env.TURN_SECRET) {
    const server = parse(env.TURN_URL);
    const username = String(Math.floor(Date.now() / 1000) + RELAY_SECONDS);
    const password = createHmac("sha1", env.TURN_SECRET).update(username).digest("base64");
    servers.turn.push({ host: server.host, port: server.port, username, password });
  }
  return servers;
}
