const fs = require('fs');
const path = require('path');
const dotenv = require('dotenv');

const PROJECT_ROOT = path.resolve(__dirname, '..', '..');
dotenv.config({ path: path.join(PROJECT_ROOT, '.env') });

/**
 * Builds an enriched PATH for child C++ processes so MinGW runtime DLLs
 * (libstdc++-6.dll, libgcc_s_seh-1.dll) and PostgreSQL libpq.dll resolve
 * reliably even if launched from a shell with an older PATH.
 */
function buildChildPath() {
  const extras = ['C:\\Program Files\\PostgreSQL\\19\\bin'];
  const wingetPkgs = path.join(process.env.LOCALAPPDATA || '', 'Microsoft', 'WinGet', 'Packages');
  try {
    if (fs.existsSync(wingetPkgs)) {
      for (const entry of fs.readdirSync(wingetPkgs)) {
        if (entry.toLowerCase().startsWith('brechtsanders.winlibs')) {
          const bin = path.join(wingetPkgs, entry, 'mingw64', 'bin');
          if (fs.existsSync(bin)) extras.push(bin);
        }
      }
    }
  } catch {
    // Non-fatal: fall back to inherited PATH.
  }
  return [...extras, process.env.PATH || ''].filter(Boolean).join(path.delimiter);
}

const ENGINE_BUILD_DIR = path.join(PROJECT_ROOT, 'engine', 'build');

const config = {
  projectRoot: PROJECT_ROOT,
  port: Number(process.env.API_PORT || 4000),
  corsOrigin: process.env.CORS_ORIGIN || 'http://localhost:3000',
  envPath: path.join(PROJECT_ROOT, '.env'),

  // Security
  adminApiKey: process.env.ADMIN_API_KEY || '',

  // PostgreSQL
  pg: {
    host: process.env.PGHOST || 'localhost',
    port: Number(process.env.PGPORT || 5432),
    database: process.env.PGDATABASE || 'searchx',
    user: process.env.PGUSER || 'postgres',
    password: process.env.PGPASSWORD || '',
  },

  // Redis / Memurai
  redisUrl: process.env.REDIS_URL || 'redis://localhost:6379',
  cacheTtlSec: Number(process.env.CACHE_TTL_SEC || 300),
  autocompleteTtlSec: Number(process.env.AUTOCOMPLETE_TTL_SEC || 120),

  // C++ Engine Binaries & Index
  engine: {
    searchBin: path.join(ENGINE_BUILD_DIR, 'searchx_engine.exe'),
    daemonPort: Number(process.env.ENGINE_DAEMON_PORT || 4101),
    daemonEnabled: process.env.ENGINE_DAEMON_ENABLED !== 'false',
    crawlerBin: path.join(ENGINE_BUILD_DIR, 'searchx_crawler.exe'),
    indexerBin: path.join(ENGINE_BUILD_DIR, 'searchx_indexer.exe'),
    pagerankBin: path.join(ENGINE_BUILD_DIR, 'searchx_pagerank.exe'),
    indexPath: process.env.SEARCHX_INDEX_PATH || path.join(PROJECT_ROOT, 'data', 'index', 'main.srhx'),
    rawDir: process.env.SEARCHX_RAW_DIR || path.join(PROJECT_ROOT, 'data', 'raw'),
    childEnv: {
      ...process.env,
      PATH: buildChildPath(),
    },
  },
};

module.exports = config;
