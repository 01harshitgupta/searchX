-- SearchX Database Schema (PostgreSQL 19)
-- Matches Section 3 of the SearchX Master Prompt.

CREATE TABLE IF NOT EXISTS documents (
    id              BIGSERIAL PRIMARY KEY,
    url             TEXT NOT NULL UNIQUE,
    title           TEXT NOT NULL DEFAULT '',
    snippet         TEXT NOT NULL DEFAULT '',
    raw_path        TEXT,
    content_length  INTEGER NOT NULL DEFAULT 0,
    last_crawled    TIMESTAMPTZ NOT NULL DEFAULT NOW(),
    pagerank_score  DOUBLE PRECISION NOT NULL DEFAULT 0.0
);

CREATE INDEX IF NOT EXISTS idx_documents_pagerank ON documents (pagerank_score DESC);

CREATE TABLE IF NOT EXISTS crawl_queue (
    url             TEXT PRIMARY KEY,
    status          TEXT NOT NULL DEFAULT 'pending'
                        CHECK (status IN ('pending', 'visiting', 'completed', 'failed', 'skipped')),
    depth           INTEGER NOT NULL DEFAULT 0 CHECK (depth >= 0),
    retry_count     INTEGER NOT NULL DEFAULT 0,
    max_retries     INTEGER NOT NULL DEFAULT 3,
    next_retry_at   TIMESTAMPTZ,
    error_class     TEXT,
    discovered_at   TIMESTAMPTZ NOT NULL DEFAULT NOW(),
    updated_at      TIMESTAMPTZ NOT NULL DEFAULT NOW(),
    error_message   TEXT
);

-- Fast dequeue for concurrent crawler workers (ORDER BY depth, discovered_at)
CREATE INDEX IF NOT EXISTS idx_crawl_queue_status_depth
    ON crawl_queue (status, depth, discovered_at);

-- Directed link graph edge table for Phase 4 PageRank
CREATE TABLE IF NOT EXISTS links (
    source_url      TEXT NOT NULL,
    target_url      TEXT NOT NULL,
    PRIMARY KEY (source_url, target_url)
);

CREATE INDEX IF NOT EXISTS idx_links_target ON links (target_url);

CREATE TABLE IF NOT EXISTS search_analytics (
    id              BIGSERIAL PRIMARY KEY,
    query           TEXT NOT NULL,
    latency         DOUBLE PRECISION NOT NULL,   -- milliseconds
    timestamp       TIMESTAMPTZ NOT NULL DEFAULT NOW(),
    result_count    INTEGER NOT NULL DEFAULT 0
);

CREATE INDEX IF NOT EXISTS idx_search_analytics_ts ON search_analytics (timestamp DESC);
