const { execFile } = require('child_process');
const { performance } = require('perf_hooks');
const fs = require('fs');
const config = require('../config');

/**
 * Safe bridge between Node.js and the compiled C++ SearchX binaries.
 *
 * Security:
 *   Uses child_process.execFile() with an explicit argument array — NO shell
 *   is spawned, eliminating shell command-injection risk on arbitrary queries.
 *
 * Performance Note:
 *   Each call measures wall-clock `bridge_ms` (process spawn + mmap load +
 *   BM25 execution + stdout JSON parse). Keeping this metric explicit lets us
 *   compare cold C++ bridge calls (~15-35ms on Windows) against Redis cache
 *   hits (~1ms) and motivates a persistent IPC daemon if QPS grows.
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
          const parsed = JSON.parse(trimmed);
          resolve({ data: parsed, bridge_ms: bridgeMs });
        } catch (parseErr) {
          reject(new Error(`Invalid JSON from engine: ${parseErr.message} | raw=${trimmed.slice(0, 200)}`));
        }
      }
    );
  });
}

async function search({ query, k = 100, k1 = 1.5, b = 0.75, prWeight = 0.35 }) {
  return execJson(config.engine.searchBin, [
    '--index', config.engine.indexPath,
    '--query', query,
    '--k', String(k),
    '--k1', String(k1),
    '--b', String(b),
    '--pr-weight', String(prWeight),
  ]);
}

async function autocomplete({ prefix, k = 6 }) {
  return execJson(config.engine.searchBin, [
    '--index', config.engine.indexPath,
    '--autocomplete', prefix,
    '--k', String(k),
  ]);
}

async function suggest({ query, maxDist = 2, k = 5 }) {
  return execJson(config.engine.searchBin, [
    '--index', config.engine.indexPath,
    '--suggest', query,
    '--max-dist', String(maxDist),
    '--k', String(k),
  ]);
}

async function indexStats() {
  return execJson(config.engine.searchBin, [
    '--index', config.engine.indexPath,
    '--stats',
  ]);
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
  return execJson(
    config.engine.indexerBin,
    ['--env', config.envPath, '--out', config.engine.indexPath],
    60000
  );
}

module.exports = {
  search,
  autocomplete,
  suggest,
  indexStats,
  runCrawl,
  runPageRank,
  runIndexer,
};
