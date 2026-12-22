const express = require('express');
const { performance } = require('perf_hooks');
const config = require('../config');
const engine = require('../services/engineBridge');
const cache = require('../services/cache');
const db = require('../db/pool');
const {
  requireAdminAuth,
  validatePublicSeedUrl,
  searchLimiter,
  autocompleteLimiter,
  adminMutationLimiter,
} = require('../middleware/security');

const router = express.Router();

function normalizeQuery(raw) {
  return String(raw || '').trim().replace(/\s+/g, ' ').slice(0, 200);
}

function clampNumber(val, fallback, min, max) {
  const n = Number(val);
  if (!Number.isFinite(n)) return fallback;
  return Math.max(min, Math.min(max, n));
}

/**
 * GET /api/health
 * Live readiness report across C++ engine index, PostgreSQL, and Redis/Memurai.
 */
router.get('/health', async (_req, res) => {
  const [pgHealth, redisStatus, engStats] = await Promise.all([
    db.checkHealth(),
    cache.status(),
    engine.indexStats().catch((err) => ({ error: err.message })),
  ]);

  res.json({
    ok: pgHealth.connected && !engStats.error,
    postgres: pgHealth,
    redis: redisStatus,
    engine: engStats.error ? { ok: false, error: engStats.error } : { ok: true, ...engStats.data, bridge_ms: engStats.bridge_ms },
  });
});

/**
 * GET /api/search?q=<query>&page=1&limit=10&prWeight=0.35&k1=1.5&b=0.75
 * Online query pipeline: normalize -> Redis cache-aside -> C++ BM25+PageRank
 * -> optional Levenshtein typo suggestion -> paginate -> log analytics.
 */
router.get('/search', searchLimiter, async (req, res) => {
  const start = performance.now();
  const query = normalizeQuery(req.query.q);
  if (!query) {
    return res.status(400).json({ error: 'Query parameter "q" is required.' });
  }

  const page = Math.floor(clampNumber(req.query.page, 1, 1, 100));
  const limit = Math.floor(clampNumber(req.query.limit, 10, 1, 50));
  const prWeight = clampNumber(req.query.prWeight, 0.35, 0, 5);
  const k1 = clampNumber(req.query.k1, 1.5, 0.1, 4.0);
  const b = clampNumber(req.query.b, 0.75, 0.0, 1.0);

  const cacheKey = `searchx:q:${query.toLowerCase()}:k1=${k1}:b=${b}:pr=${prWeight}`;

  try {
    const cached = await cache.getJson(cacheKey);
    let payload;

    if (cached.status === 'HIT' && cached.value) {
      payload = cached.value;
    } else {
      const { data, bridge_ms } = await engine.search({ query, k: 100, k1, b, prWeight });
      let didYouMean = [];

      // If the query returned zero matches, run Levenshtein typo correction on each word.
      if (data.result_count === 0 && data.index_loaded) {
        const words = query.split(' ').filter((w) => w.length >= 2).slice(0, 3);
        const suggestions = [];
        for (const w of words) {
          const s = await engine.suggest({ query: w, maxDist: 2, k: 3 }).catch(() => null);
          if (s && s.data && s.data.matches && s.data.matches.length > 0) {
            suggestions.push({ original: w, matches: s.data.matches });
          }
        }
        didYouMean = suggestions;
      }

      payload = {
        query,
        ranker: data.ranker,
        k1: data.k1,
        b: data.b,
        pr_weight: data.pr_weight,
        index_loaded: data.index_loaded,
        doc_count: data.doc_count,
        engine_load_ms: data.load_ms,
        engine_query_ms: data.latency_ms,
        bridge_ms,
        all_results: data.results || [],
        did_you_mean: didYouMean,
      };

      await cache.setJson(cacheKey, payload, config.cacheTtlSec);
    }

    const totalResults = payload.all_results.length;
    const totalPages = Math.max(1, Math.ceil(totalResults / limit));
    const safePage = Math.min(page, totalPages);
    const offset = (safePage - 1) * limit;
    const pageResults = payload.all_results.slice(offset, offset + limit);

    const totalMs = Number((performance.now() - start).toFixed(3));
    void db.logSearchAnalytics(query, totalMs, totalResults);

    return res.json({
      query,
      page: safePage,
      limit,
      total_results: totalResults,
      total_pages: totalPages,
      results: pageResults,
      did_you_mean: payload.did_you_mean,
      index_loaded: payload.index_loaded,
      doc_count: payload.doc_count,
      ranker: payload.ranker,
      k1: payload.k1,
      b: payload.b,
      pr_weight: payload.pr_weight,
      cache: cached.status,
      engine_load_ms: payload.engine_load_ms,
      engine_query_ms: payload.engine_query_ms,
      bridge_ms: payload.bridge_ms,
      total_ms: totalMs,
    });
  } catch (err) {
    return res.status(500).json({ error: err.message });
  }
});

/**
 * GET /api/autocomplete?prefix=<pfx>&k=6
 * Trie prefix completions backed by unstemmed index vocabulary.
 */
router.get('/autocomplete', autocompleteLimiter, async (req, res) => {
  const start = performance.now();
  const prefix = normalizeQuery(req.query.prefix).split(' ').pop() || '';
  if (!prefix) {
    return res.json({ prefix: '', suggestions: [], cache: 'SKIP', total_ms: 0 });
  }

  const k = Math.floor(clampNumber(req.query.k, 6, 1, 15));
  const cacheKey = `searchx:ac:${prefix.toLowerCase()}:k=${k}`;

  try {
    const cached = await cache.getJson(cacheKey);
    if (cached.status === 'HIT' && cached.value) {
      return res.json({
        ...cached.value,
        cache: 'HIT',
        total_ms: Number((performance.now() - start).toFixed(3)),
      });
    }

    const { data, bridge_ms } = await engine.autocomplete({ prefix, k });
    const body = {
      prefix,
      suggestions: data.suggestions || [],
      term_count: data.term_count || 0,
      bridge_ms,
      engine_latency_ms: data.latency_ms,
    };
    await cache.setJson(cacheKey, body, config.autocompleteTtlSec);

    return res.json({
      ...body,
      cache: cached.status,
      total_ms: Number((performance.now() - start).toFixed(3)),
    });
  } catch (err) {
    return res.status(500).json({ error: err.message });
  }
});

/**
 * GET /api/suggest?q=<word>&maxDist=2&k=5
 * Trie-pruned Levenshtein typo correction.
 */
router.get('/suggest', autocompleteLimiter, async (req, res) => {
  const word = normalizeQuery(req.query.q).split(' ')[0] || '';
  if (!word) {
    return res.json({ query: '', matches: [] });
  }
  const maxDist = Math.floor(clampNumber(req.query.maxDist, 2, 1, 3));
  const k = Math.floor(clampNumber(req.query.k, 5, 1, 10));

  try {
    const { data, bridge_ms } = await engine.suggest({ query: word, maxDist, k });
    return res.json({
      query: word,
      max_distance: maxDist,
      matches: data.matches || [],
      bridge_ms,
      engine_latency_ms: data.latency_ms,
    });
  } catch (err) {
    return res.status(500).json({ error: err.message });
  }
});

/**
 * GET /api/admin/stats
 * Real telemetry from PostgreSQL, C++ index, and Redis cache.
 */
router.get('/admin/stats', requireAdminAuth, async (_req, res) => {
  try {
    const [dbStats, redisStatus, engStats] = await Promise.all([
      db.getAdminStats(),
      cache.status(),
      engine.indexStats().catch((err) => ({ error: err.message })),
    ]);

    return res.json({
      db: dbStats,
      redis: redisStatus,
      index: engStats.error ? { ok: false, error: engStats.error } : { ok: true, ...engStats.data },
    });
  } catch (err) {
    return res.status(500).json({ error: err.message });
  }
});

/**
 * POST /api/admin/reindex
 * Runs PageRank -> Indexer -> invalidates stale Redis cache keys.
 */
router.post('/admin/reindex', adminMutationLimiter, requireAdminAuth, async (_req, res) => {
  try {
    const pagerank = await engine.runPageRank();
    const indexer = await engine.runIndexer();
    const invalidated = await cache.flushSearchKeys();
    return res.json({
      ok: true,
      pagerank: pagerank.data,
      indexer: indexer.data,
      cache_invalidated_keys: invalidated,
    });
  } catch (err) {
    return res.status(500).json({ error: err.message });
  }
});

/**
 * POST /api/admin/crawl
 * Triggers a bounded, polite BFS crawl -> PageRank -> re-index -> cache flush.
 */
router.post('/admin/crawl', adminMutationLimiter, requireAdminAuth, async (req, res) => {
  const urlCheck = await validatePublicSeedUrl(req.body?.seedUrl);
  if (!urlCheck.ok) {
    return res.status(400).json({ error: urlCheck.error });
  }
  const seedUrl = urlCheck.url;

  const maxPages = Math.floor(clampNumber(req.body?.maxPages, 5, 1, 200));
  const maxDepth = Math.floor(clampNumber(req.body?.maxDepth, 1, 0, 4));
  const threads = Math.floor(clampNumber(req.body?.threads, 2, 1, 6));
  const delayMs = Math.floor(clampNumber(req.body?.delayMs, 500, 100, 5000));
  const allowExternal = Boolean(req.body?.allowExternal);

  try {
    const crawl = await engine.runCrawl({
      seedUrl,
      maxPages,
      maxDepth,
      threads,
      delayMs,
      allowExternal,
    });
    const pagerank = await engine.runPageRank();
    const indexer = await engine.runIndexer();
    const invalidated = await cache.flushSearchKeys();

    return res.json({
      ok: true,
      crawl: crawl.data,
      pagerank: pagerank.data,
      indexer: indexer.data,
      cache_invalidated_keys: invalidated,
    });
  } catch (err) {
    return res.status(500).json({ error: err.message });
  }
});

module.exports = router;
