# SearchX — System Readiness Report

**Audit Date:** 2026-12-22  
**OS:** Windows (Localhost)  
**Project Root:** `C:\coding\web\first`  
**Status:** ✅ **Phase 1 ready** (`g++`, `cmake`, `git`, `node`, `npm` installed). `psql` (Phase 2) and `memurai` (Phase 5) still pending.

---

## 1. Environment Audit

| Tool | Required By | Status | Path / Version |
| :--- | :--- | :--- | :--- |
| `node` | Phase 5–6 (Express API, Next.js) | ✅ Installed | `C:\Program Files\nodejs\node.exe` (`v26.14.0`) |
| `npm` | Phase 5–6 (JS dependencies) | ✅ Installed | `C:\Program Files\nodejs\npm.ps1` (`11.21.3`) |
| `winget` | Package installation | ✅ Installed | `C:\Users\Harshit Gupta\AppData\Local\Microsoft\WindowsApps\winget.exe` (`v1.30.320`) |
| `python` | Optional tooling / benchmarks | ✅ Installed | `Python 3.12.10` |
| `g++` | Phase 1–4 (Core C++ Engine) | ✅ Installed | WinLibs MinGW-W64 `16.2.0` (`x86_64-ucrt-posix-seh`) |
| `cmake` | Phase 1–4 (C++ build system) | ✅ Installed | `C:\Program Files\CMake\bin\cmake.exe` (`4.4.4`) |
| `git` | Version control / deps | ✅ Installed | `C:\Program Files\Git\cmd\git.exe` (`2.56.1.windows.2`) |
| `psql` | Phase 2–5 (PostgreSQL CLI/DB) | ✅ Installed | `C:\Program Files\PostgreSQL\19\bin\psql.exe` (`PostgreSQL 19.0`, service `postgresql-x64-19` **Running**) — not yet in `PATH` |
| `redis-server` | Phase 5 (Query caching) | ✅ Installed | `C:\Program Files\Memurai\memurai.exe` (`Memurai Developer 4.1.2`, service `Memurai` **Running** on port `6379`) |
| `wsl` | Optional Linux Redis / toolchain | ⚠️ Stub only | `wsl.exe` exists, **no distro installed** |
| `choco` | Alternative package manager | ❌ Missing | Use `winget` (already installed) |

> **All Phase 1 tools are verified and ready.** PostgreSQL (`psql`) is only needed starting in Phase 2, and Memurai/Redis is only needed in Phase 5.

---

## 2. Install Commands (PowerShell)

`winget` is already installed and all package IDs below were verified against your local `winget` catalog. Run these in an **elevated PowerShell** window, then **restart your terminal** so updated `PATH` entries take effect.

### Required for Phase 1 (C++ Core)
```powershell
# Option A (Recommended quick start): WinLibs GCC 16.2.0 (POSIX threads + UCRT + mingw32-make)
winget install --id BrechtSanders.WinLibs.POSIX.UCRT --exact

# Build system & Git
winget install --id Kitware.CMake --exact
winget install --id Git.Git --exact
```

> **Alternative for Phase 2+ C++ libraries (`gumbo-parser`, `libcurl`, `openssl`):** If you prefer a package manager for native C/C++ libraries later, install MSYS2 instead of (or alongside) WinLibs:
> ```powershell
> winget install --id MSYS2.MSYS2 --exact
> # Then inside the MSYS2 UCRT64 shell:
> # pacman -S --needed mingw-w64-ucrt-x86_64-toolchain mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-gumbo-parser mingw-w64-ucrt-x86_64-curl
> ```

### Required for Phase 2 & Phase 5 (Storage & Cache)
```powershell
# PostgreSQL 17 (includes psql client & Windows service)
winget install --id PostgreSQL.PostgreSQL.17 --exact

# Redis-compatible server on Windows:
# Recommended: Memurai Developer 4.1.2 (modern Redis-protocol server natively on Windows)
winget install --id Memurai.MemuraiDeveloper --exact

# Legacy fallback (NOT recommended for production parity — Microsoft archive v3.0.504 from 2016):
# winget install --id Redis.Redis --exact
```

> **Alternative Redis option:** Run modern Redis 7+ inside WSL2 after running `wsl --install`, if you prefer native Linux Redis over Memurai.

### Verification After Installing
```powershell
g++ --version
cmake --version
git --version
psql --version
memurai --version   # or: redis-server --version
```

---

## 3. Scaffolded Project Structure

```text
C:\coding\web\first\
├── .gitignore
├── SYSTEM_READY.md
├── engine/                 # Phase 1–4: C++ core engine
│   ├── include/            # Header files (.hpp): Trie, InvertedIndex, Tokenizer, BM25, PageRank
│   ├── src/                # Implementations (.cpp) and CLI entry point
│   ├── tests/              # Standalone unit tests (isolated from production binary)
│   ├── third_party/        # Vendored header-only deps (e.g., nlohmann/json)
│   └── build/              # CMake / compiler outputs (gitignored)
├── server/                 # Phase 5: Node.js + Express API & IPC bridge
│   └── src/
│       ├── routes/         # /search, /autocomplete, /admin endpoints
│       ├── services/       # C++ engine bridge, Redis cache, query processor
│       └── db/             # PostgreSQL schema & connection pool
├── web/                    # Phase 6: Next.js + Tailwind frontend
└── data/                   # Runtime persistence (gitignored contents)
    ├── raw/                # Raw crawled HTML documents
    ├── index/              # Memory-mappable binary/JSON inverted index
    └── logs/               # Crawler & query-latency profiling logs
```

---

## 4. First C++ Module Plan (Phase 1)

Once `g++` is installed, Phase 1 will be built strictly in this order — all using **C++20**, smart pointers (`std::unique_ptr`), RAII, and documented math/complexity blocks:

1. **`engine/include/trie.hpp` (First module to write):**
   - Prefix `Trie` using `std::unique_ptr<TrieNode>` children (zero raw owning pointers, zero leaks).
   - Tracks `is_end`, `frequency` (for ranking autocomplete suggestions), and supports:
     - `insert(word, freq_delta)` — $O(L)$ where $L$ is word length.
     - `autocomplete(prefix, top_k)` — DFS + **min-heap** (`std::priority_queue`) returning top-K completions by frequency.
     - `fuzzy_suggest(query, max_edit_dist, top_k)` — **Levenshtein distance** with DP row-pruning inside the Trie traversal (beats scanning the whole dictionary).
2. **`engine/include/inverted_index.hpp`:**
   - Stores `std::unordered_map<std::string, PostingList>` where each posting holds `{doc_id, term_frequency, positions}`.
   - Tracks per-document token counts (`doc_lengths`), `total_docs`, and `avg_doc_length` so Phase 3 BM25 drops straight in without refactoring.
   - Reserves clean binary serialization/deserialization interfaces for Phase 3 (`<100ms` load target).
3. **`engine/src/main.cpp` (CLI + No-Dummy-Data discipline):**
   - **Rule reconciliation:** Phase 1 mentions testing queries on a sample index, while Rule 4 forbids fake data. To satisfy both:
     - The **production CLI** (`searchx_engine`) starts with an **empty index** (or loads a real file via `--index <path>`) and returns `[]` with `result_count: 0` when unpopulated — **never** hardcoded/fake search results.
     - Verification lives in **`engine/tests/test_phase1.cpp`**, which constructs deterministic in-memory test corpora strictly for unit-testing `Trie`, Levenshtein correction, `InvertedIndex` postings, and top-K min-heap ordering.

---

## 5. Gate Check

- **Phase 1 Status:** ✅ **Complete & Verified** (`test_phase1`: `40 passed, 0 failed`).
- **Phase 2 Status:** ✅ **Complete & Verified** (`test_phase2`: `34 passed, 0 failed`, live crawl saved **5 pages**, **42 pending URLs**, **91 link edges** in PostgreSQL 19 + `data/raw/`).
- **Phase 3 Status:** ✅ **Complete & Verified** (`test_phase3`: `23 passed, 0 failed`, `main.srhx` `SRHX` v2, 500-doc mmap benchmark: `10.65 ms` total vs `<100ms` target).
- **Phase 4 Status:** ✅ **Complete & Verified** (`test_phase4`: `18 passed, 0 failed`, `ctest`: `100% tests passed out of 4`). PageRank over **51 real nodes / 91 edges** converged in **6 iterations** (`score_sum = 1.000000`).
- **Phase 5 Status:** ✅ **Complete & Verified** (Express API + C++ `child_process.execFile` bridge + PostgreSQL 19 `search_analytics` + Memurai/Redis 4.1.2 cache-aside):
  - `/api/health`: PostgreSQL `OK`, Redis/Memurai `OK`, C++ Engine `OK`.
  - Cold query (`"deep thoughts"`, Redis **`MISS`**): **`32.06 ms`** (`bridge_ms: 30.09`, `engine_load_ms: 0.87`, `engine_query_ms: 0.06`).
  - Cached query (`"deep thoughts"`, Redis **`HIT`**): **`0.635 ms`** (**50.5x speedup**!).
  - Typo query (`"einsten"`): returns `did_you_mean` → **`"einstein"`** (`distance: 1`).
  - Run server: `cd C:\coding\web\first\server && npm start` (listens on `http://localhost:4000`).
- **Phase 6 Status:** ✅ **Complete & Verified** (Next.js 15 App Router + Tailwind CSS, production build passed in `3.2s`, live browser verification passed across `/`, autocomplete, `/search`, typo suggestions, and `/admin` with zero errors):
  - **Search UI:** `http://localhost:3000` (Google-style minimalist hero, live service status, debounced Trie autocomplete with `AbortController`, quick-try chips)
  - **Results Page:** `http://localhost:3000/search` (pagination, Redis `HIT`/`MISS` badge, `mmap` / `BM25` / `IPC` latency breakdown, live BM25 `k1` / `b` / PageRank weight sliders, clickable Levenshtein "Did you mean?" banner)
  - **Admin Dashboard:** `http://localhost:3000/admin` (real PostgreSQL queue stats, PageRank leaderboard, Redis hit rate, p50/p95 query latency, recent/top queries, live crawl + reindex triggers)
- **One-Command Launch:** Run `C:\coding\web\first\start_searchx.ps1` in PowerShell (starts Express API on `:4000` and Next.js on `:3000`).
- **All 6 Phases Complete (₹0 local stack, zero fake data).**
