// Copyright 2027 Z Emu Project
// Licensed under GPLv2 or any later version
// Refer to the LICENSE.txt file included.

/** Version of the protocol spoken by the rooms of Z Emu: network_version in src/network/room.h. */
export const NETWORK_VERSION = 4;

// Without 0, O, 1, I and L, which are easy to mistake for one another.
export const CODE_ALPHABET = "ABCDEFGHJKMNPQRSTUVWXYZ23456789";
export const CODE_LENGTH = 6;

export const LIMITS = {
  /** Rooms that can be open at the same time. */
  rooms: 5000,
  /** Per address and per hour. People on a mobile network share addresses. */
  creationsPerHour: 60,
  joinsPerHour: 240,
  /** Wrong passwords that one address can send to a room per ten minutes. */
  wrongPasswords: 20,
  /** Players that are being connected to one room at the same time. */
  guests: 32,
  maxPlayers: 254,
  messageBytes: 16 * 1024,
  /** Per connection: getting connected takes about twenty. */
  messages: 200,
};

/** How long a room stays when its host is away, in case the host comes back. */
export const HOST_AWAY_MS = 3 * 60 * 1000;
/** How often an open room confirms that it exists, and looks for lost connections. */
export const HEARTBEAT_MS = 5 * 60 * 1000;
/** Z Emu sends "ping" every 25 seconds. */
export const SILENCE_MS = 90 * 1000;
/** How long a guest can take to get connected to the host. */
export const GUEST_MS = 60 * 1000;
/**
 * How long the relay can be used after joining a room. Cloudflare allows 48 hours at most, and does
 * not count any data after that.
 */
export const RELAY_SECONDS = 12 * 60 * 60;

// The relay of Cloudflare, see relay.js.
/** Free per month: 1,000 GB. The limit is RELAY_LIMIT_GB, but never more than this. */
export const RELAY_MAX_GB = 900;
/** Any month is within these days, whatever the day on which Cloudflare starts to count. */
export const RELAY_DAYS = 31;
/** How often the use is checked. Cloudflare knows it after about 30 seconds. */
export const RELAY_CHECK_MS = 2 * 60 * 1000;
/** How long people who join share their access. A request can only take about 40 of them back. */
export const RELAY_RENEW_MS = 20 * 60 * 1000;
/** After this time without an answer of Cloudflare about the use, the relay is closed. */
export const RELAY_UNKNOWN_MS = 10 * 60 * 1000;
