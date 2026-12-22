<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="./web/public/brand/searchx-logo-horizontal-dark.svg" />
    <source media="(prefers-color-scheme: light)" srcset="./web/public/brand/searchx-logo-horizontal-light.svg" />
    <img alt="SearchX" src="./web/public/brand/searchx-logo-horizontal-light.svg" height="52" />
  </picture>
</p>

<p align="center">
  <strong>Independent search technology, built from the ground up.</strong><br />
  C++20 Retrieval Engine &middot; Okapi BM25 &middot; PageRank &middot; PostgreSQL &middot; Redis &middot; Express &middot; Next.js
</p>

---

## Overview

**SearchX** is a local-first web search engine written from first principles — **no third-party search APIs** (no Elasticsearch, Algolia, or hosted wrappers) and **no fabricated data**. Every result comes from pages crawled, parsed, indexed, and ranked by the local engine itself.

## Architecture

```text
Offline   seed URL -> searchx_crawler.exe   -> data/raw/*.html + PostgreSQL (documents, links)
                   -> searchx_pagerank.exe  -> documents.pagerank_score
                   -> searchx_indexer.exe   -> data/index/main.srhx (SRHX v2 binary)

Online    Browser  -> Next.js UI (:3000)    -> Express API (:4000)
                                            -> Redis/Memurai (:6379)  [HIT: <1 ms]
                                            -> [MISS] searchx_engine.exe (mmap + BM25 + PageRank)
```

### Core Components (`engine/`, C++20)
- **Crawler (`crawler.hpp`, `crawler_main.cpp`)** — Multithreaded BFS crawler over Windows native WinHTTP TLS with `robots.txt` parsing (`Allow`/`Disallow`, wildcards, `$` anchors, `Crawl-delay`), per-host throttling, URL canonicalization, and optional `--allow-external`.
- **Network Security (`net_security.hpp`, `text_utils.hpp`)** — DNS-resolved SSRF protection blocking loopback, RFC 1918 private, CGNAT, link-local, cloud metadata (`169.254.169.254`), and multicast IPv4/IPv6 ranges on **both initial URLs and every HTTP redirect hop**, plus shared RFC-8259 JSON escaping across all CLIs.
- **HTML Parser (`html_parser.hpp`)** — Linear state-machine scanner (strips `<script>`, `<style>`, `<noscript>`, `<svg>`, comments; decodes HTML entities; extracts titles, meta descriptions, visible text, and resolved links).
- **Tokenizer (`tokenizer.hpp`)** — Lowercasing, English stop-word removal, and a 5-step Porter stemmer (keeps unstemmed words for natural autocomplete).
- **Inverted Index & BM25 (`inverted_index.hpp`)** — Maps `term -> [{doc_id, tf, positions}]`, ranks via Okapi BM25 (`k1 = 1.5`, `b = 0.75`) fused with normalized PageRank, serialized in custom **`SRHX` v2** binary format and loaded via Windows memory-mapped I/O (`CreateFileMapping` / `MapViewOfFile`).
- **PageRank (`pagerank.hpp`, `pagerank_main.cpp`)** — Iterative power iteration (`d = 0.85`, `eps = 1e-8`) with dangling-node mass redistribution and duplicate/self-loop filtering.
- **Autocomplete & Typo Tolerance (`trie.hpp`)** — Smart-pointer prefix Trie with iterative teardown, Min-Heap top-K selection, and branch-and-bound Levenshtein DP pruning.

### Backend (`server/`, Node.js / Express)
- Safe `child_process.execFile` bridge to the C++ binaries (no shell invocation).
- **Security Hardening:**
  - Constant-time `ADMIN_API_KEY` authentication (`X-Admin-Key` / `Authorization: Bearer`) via `crypto.timingSafeEqual` protecting all `/api/admin/*` endpoints (fails closed if unset).
  - Rate limiting via `express-rate-limit` on `/api/search` (90/min), `/api/autocomplete` & `/api/suggest` (180/min), and admin mutations (15/min).
  - Node-side DNS + IP SSRF pre-validation before invoking the C++ crawler.
- Memurai/Redis cache-aside with TTL, hit/miss tracking, and automatic invalidation on crawl/reindex.
- PostgreSQL 19 storage for `documents`, `crawl_queue`, `links`, and `search_analytics`.

### Frontend (`web/`, Next.js 15 / Tailwind CSS)
- Warm editorial UI (`#F7F5F0` paper, `#242424` charcoal, `#A64B35` terracotta; `Lora` + `Inter` + `IBM Plex Mono`).
- Pages: `/` (minimal search homepage), `/search` (hairline-separated results, keyword highlighting, live BM25/PageRank tuning, Did-you-mean, pagination), `/admin` (API-key unlock form, live telemetry, SVG charts, crawl/reindex controls), `/about`, `/features`, `/docs`.

## Verified Metrics

- **Unit tests (`ctest`):** `5/5` suites passing (`Phase1CoreTests`, `Phase2ParserTests`, `Phase3BM25Tests`, `Phase4PageRankTests`, `SecurityTests`), zero compiler warnings under `-Wall -Wextra -Wpedantic -Wconversion`.
- **Node security checks:** `10/10` SSRF/URL/IP validation checks passing.
- **500-document `mmap` benchmark:** `10.55 ms` load + `0.097 ms` query = **`10.65 ms` total**.
- **Live end-to-end API latency:** Cold cache `MISS` ≈ `32–40 ms` (mostly Windows process spawn; C++ query itself is `0.06–0.10 ms`) vs. Redis `HIT` **`0.64–0.81 ms`**.

## Getting Started (Windows)

### Prerequisites
- `g++` (WinLibs MinGW-W64) + `CMake 3.20+`
- `Node.js` + `npm`
- `PostgreSQL` (`:5432`)
- `Memurai Developer` or `Redis` (`:6379`)

### Setup
1. Copy `.env.example` to `.env`, fill in your local `PGPASSWORD`, and generate a random `ADMIN_API_KEY`:
   ```powershell
   node -e "console.log(require('crypto').randomBytes(24).toString('hex'))"
   ```
2. Create the `searchx` database and apply the schema:
   ```powershell
   psql -U postgres -c "CREATE DATABASE searchx;"
   psql -U postgres -d searchx -f server/src/db/schema.sql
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
5. Launch both servers:
   ```powershell
   .\start_searchx.ps1
   ```
   - Search UI: `http://localhost:3000`
   - Dashboard: `http://localhost:3000/admin` *(unlock with your `ADMIN_API_KEY` from `.env`)*
   - API Health: `http://localhost:4000/api/health`

## API Endpoints

| Method | Endpoint | Auth | Description |
| :--- | :--- | :---: | :--- |
| `GET` | `/api/health` | Public | Status for PostgreSQL, Redis/Memurai, and C++ index |
| `GET` | `/api/search?q=&page=1&limit=10&prWeight=0.35&k1=1.5&b=0.75` | Public | Cache-aside BM25 + PageRank search with Levenshtein fallback |
| `GET` | `/api/autocomplete?prefix=&k=6` | Public | Trie prefix completions over unstemmed vocabulary |
| `GET` | `/api/suggest?q=&maxDist=2&k=5` | Public | Trie-pruned Levenshtein typo suggestions |
| `GET` | `/api/admin/stats` | `X-Admin-Key` | Real queue counts, PageRank table, latency percentiles, and cache telemetry |
| `POST` | `/api/admin/crawl` | `X-Admin-Key` | SSRF-checked BFS crawl (`allowExternal`, `maxPages<=200`, `maxDepth<=4`), PageRank, reindex, and cache flush |
| `POST` | `/api/admin/reindex` | `X-Admin-Key` | Recomputes PageRank, rebuilds `main.srhx`, and flushes Redis |

## Security Notes

- Keep `.env` untracked — never commit `PGPASSWORD` or `ADMIN_API_KEY`.
- Admin keys are validated in constant time (`crypto.timingSafeEqual`) and stored only in `sessionStorage` in the browser tab.
- Both the Node API and C++ `HttpClient` reject private/loopback/metadata IP ranges and re-check every redirect hop.

## License

MIT
