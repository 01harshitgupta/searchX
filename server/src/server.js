const express = require('express');
const cors = require('cors');
const config = require('./config');
const cache = require('./services/cache');
const db = require('./db/pool');
const apiRoutes = require('./routes/api');

const app = express();

app.use(cors({
  origin: config.corsOrigin,
  allowedHeaders: ['Content-Type', 'Authorization', 'X-Admin-Key'],
}));
app.use(express.json({ limit: '64kb' }));

app.get('/', (_req, res) => {
  res.json({
    service: 'SearchX API',
    status: 'running',
    endpoints: [
      'GET  /api/health',
      'GET  /api/search?q=<query>&page=1&limit=10',
      'GET  /api/autocomplete?prefix=<pfx>',
      'GET  /api/suggest?q=<word>',
      'GET  /api/admin/stats',
      'POST /api/admin/crawl',
      'POST /api/admin/reindex',
    ],
  });
});

app.use('/api', apiRoutes);

async function start() {
  await cache.connect();
  const pgHealth = await db.checkHealth();
  const redisStatus = await cache.status();

  const server = app.listen(config.port, () => {
    console.log(`[SearchX API] Listening on http://localhost:${config.port}`);
    console.log(`[SearchX API] PostgreSQL: ${pgHealth.connected ? 'OK' : `FAILED (${pgHealth.error})`}`);
    console.log(`[SearchX API] Redis/Memurai: ${redisStatus.connected ? 'OK' : `UNAVAILABLE (${redisStatus.last_error})`}`);
    console.log(`[SearchX API] Index path: ${config.engine.indexPath}`);
  });

  const shutdown = async () => {
    console.log('\n[SearchX API] Shutting down...');
    server.close();
    await cache.close();
    await db.close();
    process.exit(0);
  };
  process.on('SIGINT', shutdown);
  process.on('SIGTERM', shutdown);
}

start().catch((err) => {
  console.error('[SearchX API] Fatal startup error:', err);
  process.exit(1);
});
