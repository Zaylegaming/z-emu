// Copyright 2027 Z Emu Project
// Licensed under GPLv2 or any later version
// Refer to the LICENSE.txt file included.

import { DurableObject } from "cloudflare:workers";
import { createHash, randomBytes } from "node:crypto";
import { HEARTBEAT_MS, LIMITS } from "./config.js";

const HOUR_MS = 60 * 60 * 1000;

/** The list of the open rooms. The rooms themselves keep it up to date. */
export class Lobby extends DurableObject {
  constructor(ctx, env) {
    super(ctx, env);
    this.sql = ctx.storage.sql;
    this.sql.exec(
      "CREATE TABLE IF NOT EXISTS rooms (code TEXT PRIMARY KEY, updated INTEGER, room TEXT)",
    );
    this.salt = ctx.storage.kv.get("salt");
    if (!this.salt) {
      this.salt = randomBytes(32).toString("hex");
      ctx.storage.kv.put("salt", this.salt);
    }
    // Only in memory: who did what in the last hour is not worth storing.
    this.recent = new Map();
  }

  /**
   * Counts what an address does, and refuses when that is too much.
   * Returns a name for the address, which is always the same but does not reveal it. Hosts use it
   * to ban people.
   */
  check(action, address) {
    const now = Date.now();
    const name = createHash("sha256").update(this.salt).update(address).digest("hex").slice(0, 16);
    const key = `${action} ${name}`;
    const times = (this.recent.get(key) ?? []).filter((time) => now - time < HOUR_MS);
    if (times.length >= LIMITS[`${action}PerHour`]) {
      return null;
    }
    if (this.recent.size > 20000) {
      this.recent.clear();
    }
    this.recent.set(key, [...times, now]);
    return name;
  }

  /** Whether the code can be given to a new room. */
  isFree(code) {
    this.sql.exec("DELETE FROM rooms WHERE updated < ?", Date.now() - 3 * HEARTBEAT_MS);
    const { count } = this.sql.exec("SELECT COUNT(*) AS count FROM rooms").one();
    const taken = this.sql.exec("SELECT 1 FROM rooms WHERE code = ?", code).toArray().length > 0;
    return count < LIMITS.rooms && !taken;
  }

  update(room) {
    this.sql.exec(
      "INSERT OR REPLACE INTO rooms (code, updated, room) VALUES (?, ?, ?)",
      room.code,
      Date.now(),
      JSON.stringify(room),
    );
  }

  remove(code) {
    this.sql.exec("DELETE FROM rooms WHERE code = ?", code);
  }

  /** The rooms that anybody can see, the busiest first. */
  list() {
    return this.sql
      .exec("SELECT room FROM rooms WHERE updated >= ?", Date.now() - 3 * HEARTBEAT_MS)
      .toArray()
      .map(({ room }) => JSON.parse(room))
      .filter((room) => room.listed)
      .sort((a, b) => b.players.length - a.players.length);
  }
}
