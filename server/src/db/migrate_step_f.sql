-- Step F Idempotent Migration: Crawler Reliability (retries, backoff, skipped status, error_class)
ALTER TABLE crawl_queue
    ADD COLUMN IF NOT EXISTS retry_count   INTEGER NOT NULL DEFAULT 0,
    ADD COLUMN IF NOT EXISTS max_retries   INTEGER NOT NULL DEFAULT 3,
    ADD COLUMN IF NOT EXISTS next_retry_at TIMESTAMPTZ,
    ADD COLUMN IF NOT EXISTS error_class   TEXT;

-- Allow 'skipped' status so robots.txt blocks / non-HTML / SSRF aren't conflated with failures.
ALTER TABLE crawl_queue DROP CONSTRAINT IF EXISTS crawl_queue_status_check;
ALTER TABLE crawl_queue
    ADD CONSTRAINT crawl_queue_status_check
    CHECK (status IN ('pending', 'visiting', 'completed', 'failed', 'skipped'));

CREATE INDEX IF NOT EXISTS idx_crawl_queue_retry
    ON crawl_queue (status, next_retry_at, depth, discovered_at);
