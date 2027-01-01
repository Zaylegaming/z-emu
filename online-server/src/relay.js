// Copyright 2027 Z Emu Project
// Licensed under GPLv2 or any later version
// Refer to the LICENSE.txt file included.

import { DurableObject } from "cloudflare:workers";
import {
  RELAY_CHECK_MS,
  RELAY_DAYS,
  RELAY_MAX_GB,
  RELAY_RENEW_MS,
  RELAY_SECONDS,
  RELAY_UNKNOWN_MS,
} from "./config.js";

const DAY_MS = 24 * 60 * 60 * 1000;
const SECRETS = ["TURN_KEY_ID", "TURN_KEY_API_TOKEN", "ACCOUNT_ID", "ANALYTICS_TOKEN"];

export const isCloudflareRelaySet = (env) => SECRETS.every((name) => !!env[name]);

/**
 * The relay (TURN) of Cloudflare. It is free up to an amount of data per month, and then has a
 * price, without a way to set a limit at Cloudflare. So this object is the limit:
 *
 * - it gives access to the relay only while it knows how much was used, and that is less than
 *   RELAY_LIMIT_GB during the last 31 days,
 * - it looks again every few minutes as long as somebody has access, and takes the access back from
 *   everybody once the limit is reached, or when Cloudflare does not tell the use any more.
 *
 * Players without access can still connect directly, as most networks allow that.
 */
export class Relay extends DurableObject {
  constructor(ctx, env) {
    super(ctx, env);
    this.sql = ctx.storage.sql;
    this.sql.exec("CREATE TABLE IF NOT EXISTS usage (hour TEXT PRIMARY KEY, bytes INTEGER)");
    this.sql.exec(
      "CREATE TABLE IF NOT EXISTS access (username TEXT PRIMARY KEY, since INTEGER, server TEXT)",
    );
    // For the automatic tests.
    const test = JSON.parse(env.RELAY_TEST ?? "{}");
    this.keys = `${test.server ?? "https://rtc.live.cloudflare.com"}/v1/turn/keys/${env.TURN_KEY_ID}`;
    this.analytics = `${test.server ?? "https://api.cloudflare.com"}/client/v4/graphql`;
    this.checkMs = test.checkMs ?? RELAY_CHECK_MS;
    this.renewMs = test.renewMs ?? RELAY_RENEW_MS;
    this.unknownMs = test.unknownMs ?? RELAY_UNKNOWN_MS;
  }

  get limit() {
    return Math.min(Number(this.env.RELAY_LIMIT_GB) || 0, RELAY_MAX_GB) * 1e9;
  }

  /** Bytes that Cloudflare counted during the last 31 days, which covers any month. */
  get used() {
    const first = new Date(Date.now() - RELAY_DAYS * DAY_MS).toISOString();
    return this.sql
      .exec("SELECT COALESCE(SUM(bytes), 0) AS bytes FROM usage WHERE hour >= ?", first)
      .one().bytes;
  }

  get checked() {
    return this.ctx.storage.kv.get("checked") ?? 0;
  }

  /** For the page of the service. */
  getStatus() {
    return isCloudflareRelaySet(this.env) ? { used: this.used, limit: this.limit } : null;
  }

  /** Whether the relay can be used now. */
  async isOpen() {
    if (!isCloudflareRelaySet(this.env)) {
      return false;
    }
    if (Date.now() - this.checked > this.checkMs) {
      try {
        // People who join at the same time wait for the same answer.
        this.checking ??= this.check().finally(() => (this.checking = undefined));
        await this.checking;
      } catch (error) {
        console.error("The use of the relay is unknown:", error.message);
        return false;
      }
    }
    return this.used < this.limit;
  }

  /** Access to the relay: { host, port, username, password }, or null. */
  async getServer() {
    if (!(await this.isOpen())) {
      return null;
    }
    // People who join within a few minutes share it. So there are only a few to take back.
    const [last] = this.sql
      .exec("SELECT since, server FROM access ORDER BY since DESC LIMIT 1")
      .toArray();
    if (last && Date.now() - last.since < this.renewMs) {
      return JSON.parse(last.server);
    }
    try {
      this.opening ??= this.open().finally(() => (this.opening = undefined));
      return await this.opening;
    } catch (error) {
      console.error("No relay from Cloudflare:", error.message);
      return null;
    }
  }

  async open() {
    // Before the access exists, so that it is looked after whatever happens next.
    if ((await this.ctx.storage.getAlarm()) === null) {
      await this.ctx.storage.setAlarm(Date.now() + this.checkMs);
    }
    const response = await this.ask("/credentials/generate-ice-servers", { ttl: RELAY_SECONDS });
    const { iceServers } = await response.json();
    for (const { urls, username, credential } of [iceServers].flat()) {
      // One address is enough: the others are the same server behind other ports.
      const url = [urls].flat().find((address) => /^turn:[^:?]+:\d+(\?transport=udp)?$/.test(address));
      if (url && username) {
        const [, host, port] = /^turn:([^:?]+):(\d+)/.exec(url);
        const server = { host, port: Number(port), username, password: credential };
        this.sql.exec(
          "INSERT OR REPLACE INTO access (username, since, server) VALUES (?, ?, ?)",
          username,
          Date.now(),
          JSON.stringify(server),
        );
        return server;
      }
    }
    throw new Error("No server in the answer");
  }

  async ask(path, body) {
    const response = await fetch(this.keys + path, {
      method: "POST",
      headers: {
        Authorization: `Bearer ${this.env.TURN_KEY_API_TOKEN}`,
        ...(body && { "Content-Type": "application/json" }),
      },
      body: body && JSON.stringify(body),
      signal: AbortSignal.timeout(5000),
    });
    if (!response.ok) {
      throw new Error(`HTTP ${response.status}`);
    }
    return response;
  }

  /** Asks Cloudflare how much data the relay sent since the last time, for the whole account. */
  async check() {
    const now = Date.now();
    const since = Math.max(this.checked - DAY_MS, now - RELAY_DAYS * DAY_MS);
    const day = (time) => new Date(time).toISOString().slice(0, 10);
    const query = `{
      viewer {
        accounts(filter: { accountTag: ${JSON.stringify(this.env.ACCOUNT_ID)} }) {
          callsTurnUsageAdaptiveGroups(
            limit: 10000
            filter: { date_geq: "${day(since)}", date_leq: "${day(now)}" }
          ) {
            dimensions { datetimeHour }
            sum { egressBytes }
          }
        }
      }
    }`;
    const response = await fetch(this.analytics, {
      method: "POST",
      headers: {
        Authorization: `Bearer ${this.env.ANALYTICS_TOKEN}`,
        "Content-Type": "application/json",
      },
      body: JSON.stringify({ query }),
      signal: AbortSignal.timeout(5000),
    });
    const { data, errors } = await response.json();
    const groups = data?.viewer?.accounts?.[0]?.callsTurnUsageAdaptiveGroups;
    if (!response.ok || errors?.length > 0 || !Array.isArray(groups)) {
      throw new Error(errors?.[0]?.message ?? `HTTP ${response.status}`);
    }
    for (const { dimensions, sum } of groups) {
      if (!Number.isFinite(sum?.egressBytes) || Number.isNaN(Date.parse(dimensions?.datetimeHour))) {
        throw new Error("Unexpected answer");
      }
      // The counts are estimates, which can change a bit: the highest one is kept.
      this.sql.exec(
        `INSERT INTO usage (hour, bytes) VALUES (?1, ?2)
         ON CONFLICT (hour) DO UPDATE SET bytes = MAX(bytes, ?2)`,
        new Date(dimensions.datetimeHour).toISOString(),
        Math.ceil(sum.egressBytes),
      );
    }
    this.sql.exec("DELETE FROM usage WHERE hour < ?", new Date(now - 2 * RELAY_DAYS * DAY_MS).toISOString());
    this.ctx.storage.kv.put("checked", now);
  }

  /** Runs every few minutes as long as somebody has access. */
  async alarm() {
    this.sql.exec("DELETE FROM access WHERE since < ?", Date.now() - RELAY_SECONDS * 1000);
    let mustClose;
    try {
      await this.check();
      mustClose = this.used >= this.limit;
    } catch (error) {
      console.error("The use of the relay is unknown:", error.message);
      mustClose = Date.now() - this.checked > this.unknownMs;
    }
    if (mustClose) {
      await this.takeBack();
    }
    if (this.sql.exec("SELECT COUNT(*) AS count FROM access").one().count > 0) {
      await this.ctx.storage.setAlarm(Date.now() + this.checkMs);
    }
  }

  async takeBack() {
    const all = this.sql.exec("SELECT username FROM access").toArray();
    await Promise.all(
      all.map(async ({ username }) => {
        try {
          await this.ask(`/credentials/${encodeURIComponent(username)}/revoke`);
          this.sql.exec("DELETE FROM access WHERE username = ?", username);
        } catch (error) {
          // The next alarm tries again.
          console.error("Could not take back the access to the relay:", error.message);
        }
      }),
    );
  }
}
