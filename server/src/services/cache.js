const { createClient } = require('redis');
const config = require('../config');

/**
 * Redis / Memurai Cache-Aside Service.
 *
 * Pattern:
 *   1. Check Redis key first -> HIT returns in ~1ms without spawning C++.
 *   2. On MISS, caller runs the C++ engine and writes the JSON payload with TTL.
 *   3. On re-crawl/re-index, invalidate `searchx:*` keys so stale rankings are
 *      never served.
 *
 * Honest Telemetry:
 *   Tracks real in-process hits/misses and exposes `connected` state. If Redis
 *   is temporarily offline, queries degrade gracefully with `cache: "UNAVAILABLE"`.
 */
class CacheService {
  constructor() {
    this.client = null;
    this.connected = false;
    this.hits = 0;
    this.misses = 0;
    this.lastError = null;
  }

  async connect() {
    if (this.client) return;
    this.client = createClient({
      url: config.redisUrl,
      socket: {
        connectTimeout: 2500,
        reconnectStrategy: (retries) => (retries > 5 ? false : Math.min(retries * 200, 1000)),
      },
    });

    this.client.on('ready', () => {
      this.connected = true;
      this.lastError = null;
    });
    this.client.on('end', () => {
      this.connected = false;
    });
    this.client.on('error', (err) => {
      this.connected = false;
      this.lastError = err.message;
    });

    try {
      await this.client.connect();
      this.connected = true;
    } catch (err) {
      this.connected = false;
      this.lastError = err.message;
    }
  }

  async getJson(key) {
    if (!this.connected || !this.client) {
      return { status: 'UNAVAILABLE', value: null };
    }
    try {
      const raw = await this.client.get(key);
      if (raw === null) {
        this.misses += 1;
        return { status: 'MISS', value: null };
      }
      this.hits += 1;
      return { status: 'HIT', value: JSON.parse(raw) };
    } catch (err) {
      this.lastError = err.message;
      return { status: 'UNAVAILABLE', value: null };
    }
  }

  async setJson(key, value, ttlSec = config.cacheTtlSec) {
    if (!this.connected || !this.client) return false;
    try {
      await this.client.set(key, JSON.stringify(value), { EX: ttlSec });
      return true;
    } catch (err) {
      this.lastError = err.message;
      return false;
    }
  }

  async flushSearchKeys() {
    if (!this.connected || !this.client) return 0;
    let deleted = 0;
    try {
      for await (const key of this.client.scanIterator({ MATCH: 'searchx:*', COUNT: 100 })) {
        await this.client.del(key);
        deleted += 1;
      }
    } catch (err) {
      this.lastError = err.message;
    }
    return deleted;
  }

  async status() {
    let keyCount = 0;
    if (this.connected && this.client) {
      try {
        for await (const _key of this.client.scanIterator({ MATCH: 'searchx:*', COUNT: 100 })) {
          keyCount += 1;
        }
      } catch {
        // leave 0
      }
    }
    const total = this.hits + this.misses;
    return {
      connected: this.connected,
      url: config.redisUrl,
      hits: this.hits,
      misses: this.misses,
      hit_rate_pct: total > 0 ? Number(((this.hits / total) * 100).toFixed(1)) : 0,
      cached_keys: keyCount,
      last_error: this.lastError,
    };
  }

  async close() {
    if (this.client) {
      try {
        await this.client.quit();
      } catch {
        try { this.client.disconnect(); } catch {}
      }
      this.connected = false;
    }
  }
}

module.exports = new CacheService();
