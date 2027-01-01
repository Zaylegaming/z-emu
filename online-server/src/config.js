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
/** How long the relay can be used after joining a room. Cloudflare allows 48 hours at most. */
export const RELAY_SECONDS = 24 * 60 * 60;
