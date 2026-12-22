const { execFile } = require('child_process');
const net = require('net');
const { performance } = require('perf_hooks');
const fs = require('fs');
const config = require('../config');

/**
 * Dual-mode bridge between Node.js and the compiled C++ SearchX binaries:
 *   1. Fast path: persistent JSON-lines daemon on 127.0.0.1:<daemonPort>
 *      keeping the mmap index and Trie hot in RAM (zero process spawn cost).
 *   2. Safe fallback: child_process.execFile() with explicit argument array
 *      (zero shell injection risk) if the daemon is offline.
 */
function execJson(binaryPath, args, timeoutMs = 15000) {
  return new Promise((resolve, reject) => {
    if (!fs.existsSync(binaryPath)) {
      return reject(new Error(`C++ binary not found: ${binaryPath}`));
    }
    const start = performance.now();
    execFile(
      binaryPath,
      args,
      {
        env: config.engine.childEnv,
        timeout: timeoutMs,
        maxBuffer: 8 * 1024 * 1024,
        windowsHide: true,
      },
      (err, stdout, stderr) => {
        const bridgeMs = Number((performance.now() - start).toFixed(3));
        if (err) {
          const detail = (stderr || stdout || err.message || '').trim();
          return reject(new Error(`Engine error (${binaryPath}): ${detail}`));
        }
        const trimmed = stdout.trim();
        if (!trimmed) {
          return reject(new Error(`Engine returned empty output: ${binaryPath}`));
        }
        try {
          resolve({ data: JSON.parse(trimmed), bridge_ms: bridgeMs, transport: 'execFile' });
        } catch (parseErr) {
          reject(new Error(`Invalid JSON from engine: ${parseErr.message}`));
        }
      }
    );
  });
}

function daemonRequest(payload, timeoutMs = 2500) {
  if (!config.engine.daemonEnabled) {
    return Promise.reject(new Error('Daemon disabled'));
  }
  return new Promise((resolve, reject) => {
    const start = performance.now();
    const socket = net.createConnection({ host: '127.0.0.1', port: config.engine.daemonPort });
    let buf = '';
    let settled = false;

    const done = (err, value) => {
      if (settled) return;
      settled = true;
      socket.destroy();
      if (err) reject(err);
      else resolve(value);
    };

    socket.setTimeout(timeoutMs, () => done(new Error('Daemon timeout')));
    socket.on('error', (err) => done(err));
    socket.on('connect', () => {
      socket.write(`${JSON.stringify(payload)}\n`);
    });
    socket.on('data', (chunk) => {
      buf += chunk.toString('utf8');
      const nl = buf.indexOf('\n');
      if (nl !== -1) {
        const line = buf.slice(0, nl).trim();
        const bridgeMs = Number((performance.now() - start).toFixed(3));
        try {
          done(null, { data: JSON.parse(line), bridge_ms: bridgeMs, transport: 'daemon' });
        } catch (parseErr) {
          done(new Error(`Invalid daemon JSON: ${parseErr.message}`));
        }
      }
    });
  });
}

async function queryWithDaemonFallback(daemonPayload, cliArgs) {
  try {
    return await daemonRequest(daemonPayload);
  } catch {
    return execJson(config.engine.searchBin, cliArgs);
  }
}

async function search({ query, k = 100, k1 = 1.5, b = 0.75, prWeight = 0.35 }) {
  return queryWithDaemonFallback(
    { mode: 'query', query, k, k1, b, pr_weight: prWeight },
    [
      '--index', config.engine.indexPath,
      '--query', query,
      '--k', String(k),
      '--k1', String(k1),
      '--b', String(b),
      '--pr-weight', String(prWeight),
    ]
  );
}

async function autocomplete({ prefix, k = 6 }) {
  return queryWithDaemonFallback(
    { mode: 'autocomplete', prefix, k },
    ['--index', config.engine.indexPath, '--autocomplete', prefix, '--k', String(k)]
  );
}

async function suggest({ query, maxDist = 2, k = 5 }) {
  return queryWithDaemonFallback(
    { mode: 'suggest', query, max_dist: maxDist, k },
    ['--index', config.engine.indexPath, '--suggest', query, '--max-dist', String(maxDist), '--k', String(k)]
  );
}

async function indexStats() {
  return queryWithDaemonFallback(
    { mode: 'stats' },
    ['--index', config.engine.indexPath, '--stats']
  );
}

async function reloadDaemon() {
  try {
    return await daemonRequest({ mode: 'reload' }, 5000);
  } catch {
    return null;
  }
}

async function runCrawl({
  seedUrl,
  maxPages = 10,
  maxDepth = 1,
  threads = 2,
  delayMs = 500,
  allowExternal = false,
}) {
  const args = [
    '--env', config.envPath,
    '--seed', seedUrl,
    '--max-pages', String(maxPages),
    '--max-depth', String(maxDepth),
    '--threads', String(threads),
    '--delay-ms', String(delayMs),
  ];
  if (allowExternal) args.push('--allow-external');
  return execJson(config.engine.crawlerBin, args, 300000);
}

async function runPageRank({ damping = 0.85, top = 10 } = {}) {
  return execJson(
    config.engine.pagerankBin,
    ['--env', config.envPath, '--damping', String(damping), '--top', String(top)],
    30000
  );
}

async function runIndexer() {
  const res = await execJson(
    config.engine.indexerBin,
    ['--env', config.envPath, '--out', config.engine.indexPath],
    60000
  );
  await reloadDaemon();
  return res;
}

module.exports = {
  search,
  autocomplete,
  suggest,
  indexStats,
  reloadDaemon,
  runCrawl,
  runPageRank,
  runIndexer,
};
