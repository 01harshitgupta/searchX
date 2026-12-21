const { Pool } = require('pg');
const config = require('../config');

const pool = new Pool({
  host: config.pg.host,
  port: config.pg.port,
  database: config.pg.database,
  user: config.pg.user,
  password: config.pg.password,
  max: 10,
  idleTimeoutMillis: 30000,
  connectionTimeoutMillis: 5000,
});

async function checkHealth() {
  try {
    const res = await pool.query('SELECT version() AS ver, NOW() AS now');
    return { connected: true, version: res.rows[0].ver.split(' on ')[0] };
  } catch (err) {
    return { connected: false, error: err.message };
  }
}

async function logSearchAnalytics(query, latencyMs, resultCount) {
  try {
    await pool.query(
      'INSERT INTO search_analytics (query, latency, result_count) VALUES ($1, $2, $3)',
      [query, latencyMs, resultCount]
    );
  } catch {
    // Non-fatal: analytics logging should never break a user's search response.
  }
}

async function getAdminStats() {
  const [countsRes, queueRes, topPRRes, recentQueriesRes, topQueriesRes, latencyRes] =
    await Promise.all([
      pool.query(`
        SELECT
          (SELECT COUNT(*)::int FROM documents) AS documents,
          (SELECT COUNT(*)::int FROM links) AS links,
          (SELECT COUNT(*)::int FROM search_analytics) AS total_searches
      `),
      pool.query(`
        SELECT status, COUNT(*)::int AS count
        FROM crawl_queue
        GROUP BY status
        ORDER BY status
      `),
      pool.query(`
        SELECT id, url, title, pagerank_score, content_length, last_crawled
        FROM documents
        ORDER BY pagerank_score DESC, id ASC
        LIMIT 10
      `),
      pool.query(`
        SELECT query, latency, result_count, timestamp
        FROM search_analytics
        ORDER BY timestamp DESC
        LIMIT 15
      `),
      pool.query(`
        SELECT query, COUNT(*)::int AS count, AVG(latency)::float AS avg_latency
        FROM search_analytics
        GROUP BY query
        ORDER BY count DESC, query ASC
        LIMIT 10
      `),
      pool.query(`
        SELECT
          COALESCE(PERCENTILE_CONT(0.5) WITHIN GROUP (ORDER BY latency), 0)::float AS p50_ms,
          COALESCE(PERCENTILE_CONT(0.95) WITHIN GROUP (ORDER BY latency), 0)::float AS p95_ms,
          COALESCE(AVG(latency), 0)::float AS avg_ms
        FROM search_analytics
      `),
    ]);

  const queue = { pending: 0, visiting: 0, completed: 0, failed: 0 };
  for (const row of queueRes.rows) {
    queue[row.status] = row.count;
  }

  return {
    documents: countsRes.rows[0].documents,
    links: countsRes.rows[0].links,
    total_searches: countsRes.rows[0].total_searches,
    queue,
    top_documents: topPRRes.rows,
    recent_queries: recentQueriesRes.rows,
    top_queries: topQueriesRes.rows,
    latency: latencyRes.rows[0],
  };
}

async function close() {
  await pool.end();
}

module.exports = {
  pool,
  checkHealth,
  logSearchAnalytics,
  getAdminStats,
  close,
};
