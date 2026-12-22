<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="./web/public/brand/searchx-logo-horizontal-dark.svg" />
    <source media="(prefers-color-scheme: light)" srcset="./web/public/brand/searchx-logo-horizontal-light.svg" />
    <img alt="SearchX" src="./web/public/brand/searchx-logo-horizontal-light.svg" height="52" />
  </picture>
</p>

<p align="center">
  <strong>Independent search technology, built from the ground up.</strong><br />
  C++20 Retrieval Engine &middot; BM25F &middot; PageRank &middot; PostgreSQL &middot; Redis &middot; Express &middot; Next.js
</p>

---

## Overview

**SearchX** is a local-first web search engine written from first principles — **no third-party search APIs** (no Elasticsearch, Algolia, or hosted wrappers) and **no fabricated data**. Every result comes from pages crawled, parsed, indexed, and ranked by the local engine itself.

## Architecture

```text
Offline   seed URL -> searchx_crawler.exe   -> data/raw/*.html + PostgreSQL (documents, links)
                   -> searchx_pagerank.exe  -> documents.pagerank_score
                   -> searchx_indexer.exe   -> data/index/main.srhx (SRHX v4 delta + VarByte)

Online    Browser  -> Next.js UI (:3000)    -> Express API (:4000)
                                            -> Redis/Memurai (:6379)          [HIT: ~0.17 ms]
                                            -> [MISS] C++ Daemon (127.0.0.1:4101) [~0.68 ms]
                                            -> [Fallback] searchx_engine.exe execFile [~51.5 ms]
```

### Core Components (`engine/`, C++20)
- **Crawler (`crawler.hpp`, `crawler_main.cpp`, `url.hpp`, `robots.hpp`)** — Multithreaded BFS crawler over Windows native WinHTTP TLS with:
  - `robots.txt` parsing (`Allow`/`Disallow`, wildcards, `$` anchors, `Crawl-delay`) and **in-flight origin coalescing**.
  - Per-host politeness throttling, optional `--allow-external`, and canonical URL dedup (strips `utm_*`, `fbclid`, `gclid`, `ref`, sorts query parameters).
  - Stale `'visiting'` crash recovery, completed-URL cross-run deduplication, error classification (`transient`, `permanent`, `robots`, `non_html`, `ssrf`), and **exponential backoff retries** (`max_retries = 3`).
- **Network Security (`net_security.hpp`, `text_utils.hpp`)** — DNS-resolved SSRF protection blocking loopback, RFC 1918 private, CGNAT, link-local, cloud metadata (`169.254.169.254`), and multicast IPv4/IPv6 ranges on **initial URLs and every redirect hop**, plus shared RFC-8259 JSON escaping across all CLIs.
- **HTML Parser (`html_parser.hpp`)** — Linear state-machine scanner extracting `<title>`, headings (`<h1>`–`<h6>`), `<meta name="description">`, visible text, and resolved links while stripping `<script>`, `<style>`, `<noscript>`, `<svg>`, and comments.
- **Query Parser & Tokenizer (`query_parser.hpp`, `tokenizer.hpp`)** — Supports quoted `"exact phrase"` matching, English stop-word removal, and a 5-step Porter stemmer (retains unstemmed vocabulary for natural autocomplete).
- **Inverted Index, BM25F & Segments (`inverted_index.hpp`, `compression.hpp`, `segment_manager.hpp`)**:
  - **Okapi BM25F** field weighting (`title`, `headings`, `body`) fused with scale-invariant normalized PageRank.
  - Positional **exact phrase intersection** (`positions` two-pointer scan) and **query-centered snippet windowing**.
  - Custom **`SRHX v4`** binary format using **delta + Variable-Byte (VarByte)** encoding with atomic temp-file + rename writes and backward-compatible reading of `v1`/`v2`/`v3`.
  - Immutable segment manager + safe compaction (`SegmentManager`).
  - Windows memory-mapped loading (`CreateFileMapping` / `MapViewOfFile`).
- **PageRank (`pagerank.hpp`, `pagerank_main.cpp`)** — Iterative power iteration (`d = 0.85`, `eps = 1e-8`) with dangling-node mass redistribution and duplicate/self-loop filtering.
- **Autocomplete & Typo Tolerance (`trie.hpp`)** — Smart-pointer prefix Trie with iterative teardown, title (`5×`) / heading (`2×`) / query-log (`10×`) salience boosting, Min-Heap top-K selection, and branch-and-bound Levenshtein DP pruning.
- **Persistent Query Daemon (`src/main.cpp --serve <port>`)** — Loopback-only (`127.0.0.1`) JSON-lines daemon keeping the `mmap` index and `Trie` hot in RAM with zero-downtime `reload`.
- **Evaluation Suite (`src/eval_main.cpp`)** — Reproducible 18-doc / 10-query benchmark reporting `Precision@10`, `Recall@10`, `NDCG@10`, and `MRR`.

### Backend (`server/`, Node.js / Express)
- Dual-mode C++ bridge (`engineBridge.js`): persistent loopback daemon (`127.0.0.1:4101`) with automatic safe `child_process.execFile` fallback and hot `reload` after reindexing.
- Constant-time `ADMIN_API_KEY` authentication (`crypto.timingSafeEqual`) on `/api/admin/*`, `express-rate-limit` on public/admin routes, and Node-side DNS + IP SSRF pre-validation.
- Memurai/Redis cache-aside with TTL, hit/miss counters, and automatic invalidation on crawl/reindex.
- PostgreSQL 19 storage for `documents`, `crawl_queue` (with `retry_count`, `max_retries`, `next_retry_at`, `error_class`, `'skipped'` status), `links`, and `search_analytics`.

### Frontend (`web/`, Next.js 15 / Tailwind CSS)
- Warm editorial UI (`#F7F5F0` paper, `#242424` charcoal, `#A64B35` terracotta; `Lora` + `Inter` + `IBM Plex Mono`).
- Routes: `/` (minimal search hero), `/search` (hairline-separated results, keyword highlighting, BM25/PageRank tuning, Did-you-mean, pagination), `/admin` (API-key unlock form, live KPIs, SVG latency/cache charts, crawl/reindex controls), `/about`, `/features`, `/docs`.

## Verified Benchmarks & Test Results

- **CTest:** **`8/8` suites passed (`100%`, `0.63 sec`, `0` compiler warnings under `-Wall -Wextra -Wpedantic -Wconversion`):**
  `Phase1CoreTests`, `Phase2ParserTests`, `Phase3BM25Tests`, `Phase4PageRankTests`, `SecurityTests`, `SearchQualityTests`, `EvalBenchmark`, `IndexV4Tests`.
- **Next.js build:** `10/10` static routes compiled cleanly.
- **Node security checks:** `10/10` SSRF/URL/IP validation checks passing.

### Retrieval Quality (`searchx_eval`, 18 docs, 10 queries, `K=10`)
| Configuration | P@10 | R@10 | NDCG@10 | MRR |
| :--- | :---: | :---: | :---: | :---: |
| Baseline (log-TF IDF) | `0.1800` | `0.8417` | `0.8726` | `0.9500` |
| BM25 (single-field) | `0.2000` | `0.9167` | `0.9435` | `0.9500` |
| **BM25F (title/heading/body)** | **`0.2000`** | **`0.9167`** | **`0.9766`** | **`1.0000`** |
| **BM25F + PageRank (0.35)** | **`0.2000`** | **`0.9167`** | **`0.9766`** | **`1.0000`** |

### Query Latency (50 iterations on 20-doc index)
| Path | Avg | p50 | p95 |
| :--- | :---: | :---: | :---: |
| Cold `execFile` (process spawn) | `51.51 ms` | `50.59 ms` | `60.03 ms` |
| **Persistent C++ Daemon (warm RAM)** | **`0.68 ms`** | **`0.51 ms`** | **`1.25 ms`** |
| **Redis `HIT` (Memurai)** | **`0.17 ms`** | **`0.13 ms`** | **`0.46 ms`** |

→ **`75.7×` speedup** on cache misses via the persistent C++ daemon.

### Index Compression (`main.srhx`, 20 real crawled docs)
| Format | Size | `load_ms` |
| :--- | :---: | :---: |
| `SRHX v3` (uncompressed) | `567,352 bytes` | `4.82 ms` |
| **`SRHX v4` (delta + VarByte)** | **`260,769 bytes` (`-54%`)** | **`3.95 ms`** |

## Getting Started (Windows)

### Prerequisites
- `g++` (WinLibs MinGW-W64) + `CMake 3.20+`
- `Node.js` + `npm`
- `PostgreSQL` (`:5432`)
- `Memurai Developer` or `Redis` (`:6379`)

### Setup
1. Copy `.env.example` to `.env`, fill in `PGPASSWORD`, and generate a random `ADMIN_API_KEY`:
   ```powershell
   node -e "console.log(require('crypto').randomBytes(24).toString('hex'))"
   ```
2. Create the `searchx` database and apply the schema (for existing installs, also run `migrate_step_f.sql`):
   ```powershell
   psql -U postgres -c "CREATE DATABASE searchx;"
   psql -U postgres -d searchx -f server/src/db/schema.sql
   # Existing DB upgrade:
   psql -U postgres -d searchx -f server/src/db/migrate_step_f.sql
   ```
3. Build and test the C++ engine:
   ```powershell
   cmake -S engine -B engine/build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release -DCMAKE_EXE_LINKER_FLAGS="-specs=$(Resolve-Path engine/cmake/winlibs_fix.specs | ForEach-Object { $_.Path -replace '\\','/' })"
   cmake --build engine/build --parallel
   ctest --test-dir engine/build --output-on-failure
   ```
4. Install JS dependencies and build the frontend:
   ```powershell
   cd server && npm install
   cd ../web && npm install && npm run build
   ```
5. Launch daemon + API + web UI:
   ```powershell
   .\start_searchx.ps1
   ```
   - Search UI: `http://localhost:3000`
   - Dashboard: `http://localhost:3000/admin` *(unlock with your `ADMIN_API_KEY` from `.env`)*
   - API Health: `http://localhost:4000/api/health`

## API Endpoints

| Method | Endpoint | Auth | Description |
| :--- | :--- | :---: | :--- |
| `GET` | `/api/health` | Public | Status for PostgreSQL, Redis/Memurai, and C++ index/daemon |
| `GET` | `/api/search?q=&page=1&limit=10&prWeight=0.35&k1=1.5&b=0.75` | Public | Cache-aside BM25F + exact phrase + PageRank search with Levenshtein fallback |
| `GET` | `/api/autocomplete?prefix=&k=6` | Public | Salience-boosted Trie prefix completions |
| `GET` | `/api/suggest?q=&maxDist=2&k=5` | Public | Trie-pruned Levenshtein typo suggestions |
| `GET` | `/api/admin/stats` | `X-Admin-Key` | Real queue counts, PageRank table, latency percentiles, and cache telemetry |
| `POST` | `/api/admin/crawl` | `X-Admin-Key` | SSRF-checked BFS crawl, PageRank, reindex, daemon reload, and cache flush |
| `POST` | `/api/admin/reindex` | `X-Admin-Key` | Recomputes PageRank, rebuilds `main.srhx`, reloads daemon, and flushes Redis |

## Security Notes

- Never commit `.env`, `PGPASSWORD`, or `ADMIN_API_KEY`.
- Admin keys are validated in constant time (`crypto.timingSafeEqual`) and kept only in `sessionStorage`.
- Both Node and C++ reject private/loopback/metadata IP ranges and re-validate every redirect hop.

## License

MIT
