'use client';

import { useCallback, useEffect, useState } from 'react';
import Link from 'next/link';
import { RefreshCw } from 'lucide-react';
import SiteHeader from '@/components/SiteHeader';
import { CacheHitBar, LatencyBarChart } from '@/components/Charts';
import { API_BASE, formatMs } from '@/lib/api';

function StatCell({ label, value, detail }) {
  return (
    <div className="bg-surface p-4 sm:p-5">
      <div className="font-mono text-[10.5px] uppercase tracking-[0.12em] text-muted">
        {label}
      </div>
      <div className="mt-2 font-mono text-2xl font-medium tracking-tight text-ink">
        {value}
      </div>
      {detail && <div className="mt-1 font-mono text-[11px] text-muted">{detail}</div>}
    </div>
  );
}

export default function AdminDashboard() {
  const [stats, setStats] = useState(null);
  const [loading, setLoading] = useState(true);
  const [error, setError] = useState('');

  const [seedUrl, setSeedUrl] = useState('https://quotes.toscrape.com/');
  const [maxPages, setMaxPages] = useState(5);
  const [maxDepth, setMaxDepth] = useState(1);
  const [delayMs, setDelayMs] = useState(500);
  const [allowExternal, setAllowExternal] = useState(false);

  const [busy, setBusy] = useState('');
  const [actionResult, setActionResult] = useState(null);
  const [adminKey, setAdminKey] = useState('');
  const [authNeeded, setAuthNeeded] = useState(false);
  const [keyInput, setKeyInput] = useState('');

  useEffect(() => {
    try {
      const saved = sessionStorage.getItem('searchx-admin-key') || '';
      if (saved) setAdminKey(saved);
    } catch {
      // ignore
    }
  }, []);

  const authHeaders = useCallback(
    (extra = {}) => ({
      ...extra,
      ...(adminKey ? { 'X-Admin-Key': adminKey } : {}),
    }),
    [adminKey]
  );

  const loadStats = useCallback(
    async (keyOverride) => {
      const activeKey = keyOverride !== undefined ? keyOverride : adminKey;
      setLoading(true);
      setError('');
      try {
        const res = await fetch(`${API_BASE}/api/admin/stats`, {
          headers: activeKey ? { 'X-Admin-Key': activeKey } : {},
        });
        const json = await res.json();
        if (res.status === 401 || res.status === 403 || res.status === 503) {
          setAuthNeeded(true);
          setStats(null);
          setError(json.error || 'Admin API key required.');
          return;
        }
        if (!res.ok) throw new Error(json.error || 'Failed to load stats');
        setAuthNeeded(false);
        setStats(json);
      } catch (err) {
        setError(err.message);
      } finally {
        setLoading(false);
      }
    },
    [adminKey]
  );

  useEffect(() => {
    loadStats();
  }, [loadStats]);

  const handleUnlock = (e) => {
    e.preventDefault();
    const trimmed = keyInput.trim();
    if (!trimmed) return;
    setAdminKey(trimmed);
    try {
      sessionStorage.setItem('searchx-admin-key', trimmed);
    } catch {
      // ignore
    }
    loadStats(trimmed);
  };

  const handleCrawl = async (e) => {
    e.preventDefault();
    setBusy('crawl');
    setActionResult(null);
    setError('');
    try {
      const res = await fetch(`${API_BASE}/api/admin/crawl`, {
        method: 'POST',
        headers: authHeaders({ 'Content-Type': 'application/json' }),
        body: JSON.stringify({ seedUrl, maxPages, maxDepth, delayMs, allowExternal }),
      });
      const json = await res.json();
      if (res.status === 401 || res.status === 403) {
        setAuthNeeded(true);
      }
      if (!res.ok) throw new Error(json.error || 'Crawl failed');
      setActionResult({ type: 'crawl', data: json });
      await loadStats();
    } catch (err) {
      setError(err.message);
    } finally {
      setBusy('');
    }
  };

  const handleReindex = async () => {
    setBusy('reindex');
    setActionResult(null);
    setError('');
    try {
      const res = await fetch(`${API_BASE}/api/admin/reindex`, {
        method: 'POST',
        headers: authHeaders(),
      });
      const json = await res.json();
      if (res.status === 401 || res.status === 403) {
        setAuthNeeded(true);
      }
      if (!res.ok) throw new Error(json.error || 'Reindex failed');
      setActionResult({ type: 'reindex', data: json });
      await loadStats();
    } catch (err) {
      setError(err.message);
    } finally {
      setBusy('');
    }
  };

  const queue = stats?.db?.queue || { pending: 0, visiting: 0, completed: 0, failed: 0 };
  const totalCrawledUrls = queue.pending + queue.visiting + queue.completed + queue.failed;
  const indexLoaded = Boolean(stats?.index?.index_loaded);

  return (
    <div className="min-h-screen bg-paper">
      <SiteHeader />

      <main className="mx-auto max-w-6xl space-y-8 px-5 py-8 sm:px-8">
        {/* Heading */}
        <div className="flex flex-wrap items-end justify-between gap-4 border-b border-rule pb-5">
          <div>
            <p className="font-mono text-[10.5px] uppercase tracking-[0.16em] text-muted">
              System Telemetry
            </p>
            <h1 className="mt-1 font-serif text-3xl font-normal tracking-[-0.02em] text-ink">
              Search Engine Dashboard
            </h1>
          </div>

          <div className="flex items-center gap-3">
            <span className="inline-flex items-center gap-2 font-mono text-[11px] text-muted">
              <span
                className={`h-2 w-2 rounded-full ${indexLoaded ? 'bg-accent' : 'bg-rule'}`}
              />
              {indexLoaded ? 'index ready' : 'index empty'}
            </span>
            <button
              type="button"
              onClick={loadStats}
              disabled={loading}
              className="inline-flex items-center gap-1.5 rounded-[3px] border border-rule bg-surface px-3 py-1.5 text-xs font-medium text-ink transition-colors hover:border-ink"
            >
              <RefreshCw className={`h-3.5 w-3.5 ${loading ? 'animate-spin' : ''}`} />
              Refresh
            </button>
          </div>
        </div>

        {error && (
          <div className="rounded-[3px] border border-accent/40 bg-surface px-4 py-3 text-sm text-accent">
            {error}
          </div>
        )}

        {authNeeded && (
          <form
            onSubmit={handleUnlock}
            className="max-w-md rounded-[3px] border border-rule bg-surface p-5"
          >
            <h2 className="font-serif text-lg text-ink">Admin Authentication</h2>
            <p className="mt-1 text-xs leading-relaxed text-muted">
              Enter your <code className="font-mono text-[11px]">ADMIN_API_KEY</code> from{' '}
              <code className="font-mono text-[11px]">.env</code>. It is kept only in this browser
              tab&apos;s session storage.
            </p>
            <div className="mt-4 flex gap-2">
              <input
                type="password"
                value={keyInput}
                onChange={(e) => setKeyInput(e.target.value)}
                placeholder="Paste ADMIN_API_KEY"
                className="flex-1 rounded-[3px] border border-rule bg-paper/40 px-3 py-2 font-mono text-xs text-ink outline-none focus:border-ink focus:bg-surface"
              />
              <button
                type="submit"
                className="rounded-[3px] bg-ink px-4 py-2 text-xs font-medium text-paper transition-opacity hover:opacity-90"
              >
                Unlock
              </button>
            </div>
          </form>
        )}

        {/* Flat Hairline KPI Ledger */}
        <section className="grid grid-cols-2 divide-x divide-y divide-rule rounded-[3px] border border-rule bg-surface sm:grid-cols-3 lg:grid-cols-5 lg:divide-y-0">
          <StatCell
            label="Indexed Docs"
            value={stats?.index?.doc_count ?? '—'}
            detail={`${stats?.index?.term_count ?? 0} stems · ${stats?.index?.vocab_count ?? 0} words`}
          />
          <StatCell
            label="Crawled URLs"
            value={stats ? totalCrawledUrls : '—'}
            detail={`${stats?.db?.links ?? 0} link edges`}
          />
          <StatCell
            label="Successful"
            value={stats ? queue.completed : '—'}
            detail={`${queue.pending} pending · ${queue.visiting} active`}
          />
          <StatCell
            label="Failed"
            value={stats ? queue.failed : '—'}
            detail="robots / http / parse"
          />
          <StatCell
            label="Avg Latency"
            value={stats?.db?.latency ? formatMs(stats.db.latency.avg_ms) : '—'}
            detail={
              stats?.db?.latency
                ? `p50 ${formatMs(stats.db.latency.p50_ms)} · p95 ${formatMs(stats.db.latency.p95_ms)}`
                : 'no searches yet'
            }
          />
        </section>

        {/* Minimal Charts Row */}
        <section className="grid grid-cols-1 gap-6 lg:grid-cols-3">
          <div className="rounded-[3px] border border-rule bg-surface p-5 lg:col-span-2">
            <div className="mb-3 flex items-baseline justify-between">
              <div>
                <h2 className="text-sm font-medium text-ink">Search Request Latency</h2>
                <p className="mt-0.5 text-xs text-muted">
                  Recent logged queries from PostgreSQL <code className="font-mono text-[11px]">search_analytics</code>
                </p>
              </div>
              <span className="font-mono text-[11px] text-muted">
                {stats?.db?.total_searches ?? 0} total
              </span>
            </div>
            <LatencyBarChart recentQueries={stats?.db?.recent_queries || []} />
          </div>

          <div className="flex flex-col justify-between rounded-[3px] border border-rule bg-surface p-5">
            <div>
              <h2 className="text-sm font-medium text-ink">Cache Hit Ratio</h2>
              <p className="mt-0.5 text-xs text-muted">Live Memurai/Redis counters</p>
            </div>
            <div className="my-5">
              <CacheHitBar
                percent={stats?.redis?.hit_rate_pct ?? 0}
                hits={stats?.redis?.hits ?? 0}
                misses={stats?.redis?.misses ?? 0}
                connected={Boolean(stats?.redis?.connected)}
              />
            </div>
            <div className="border-t border-rule pt-3 font-mono text-[11px] text-muted">
              keys: {stats?.redis?.cached_keys ?? 0} · avg doc len:{' '}
              {stats?.index?.avg_doc_length != null
                ? `${Number(stats.index.avg_doc_length).toFixed(1)} tok`
                : 'n/a'}
            </div>
          </div>
        </section>

        {/* Queue Status + Crawl Pipeline Form */}
        <section className="grid grid-cols-1 gap-6 lg:grid-cols-2">
          <div className="rounded-[3px] border border-rule bg-surface p-5">
            <h2 className="text-sm font-medium text-ink">Crawl Queue &amp; Indexing</h2>
            <p className="mt-0.5 text-xs text-muted">
              Distribution of discovered URLs across <code className="font-mono text-[11px]">crawl_queue</code>
            </p>

            <div className="mt-5 flex h-2.5 w-full overflow-hidden rounded-[2px] border border-rule bg-paper">
              {totalCrawledUrls > 0 && (
                <>
                  <div
                    style={{ width: `${(queue.completed / totalCrawledUrls) * 100}%` }}
                    className="bg-ink"
                    title={`Completed: ${queue.completed}`}
                  />
                  <div
                    style={{ width: `${(queue.visiting / totalCrawledUrls) * 100}%` }}
                    className="bg-ink/50"
                    title={`Visiting: ${queue.visiting}`}
                  />
                  <div
                    style={{ width: `${(queue.pending / totalCrawledUrls) * 100}%` }}
                    className="bg-rule"
                    title={`Pending: ${queue.pending}`}
                  />
                  <div
                    style={{ width: `${(queue.failed / totalCrawledUrls) * 100}%` }}
                    className="bg-accent"
                    title={`Failed: ${queue.failed}`}
                  />
                </>
              )}
            </div>

            <dl className="mt-4 grid grid-cols-4 divide-x divide-rule border border-rule text-center">
              {[
                { label: 'Completed', value: queue.completed },
                { label: 'Pending', value: queue.pending },
                { label: 'Visiting', value: queue.visiting },
                { label: 'Failed', value: queue.failed },
              ].map((item) => (
                <div key={item.label} className="bg-paper/60 px-2 py-2.5">
                  <dt className="font-mono text-[10px] uppercase tracking-wider text-muted">
                    {item.label}
                  </dt>
                  <dd className="mt-1 font-mono text-base font-medium text-ink">{item.value}</dd>
                </div>
              ))}
            </dl>

            <div className="mt-5 flex flex-wrap items-center justify-between gap-3 border-t border-rule pt-4">
              <p className="text-xs text-muted">
                Recompute PageRank, rebuild <code className="font-mono text-[11px]">main.srhx</code>, flush cache.
              </p>
              <button
                type="button"
                disabled={busy !== ''}
                onClick={handleReindex}
                className="rounded-[3px] border border-ink bg-surface px-3.5 py-2 text-xs font-medium text-ink transition-colors hover:bg-ink hover:text-paper disabled:opacity-50"
              >
                {busy === 'reindex' ? 'Reindexing…' : 'PageRank + Reindex'}
              </button>
            </div>
          </div>

          <form
            onSubmit={handleCrawl}
            className="rounded-[3px] border border-rule bg-surface p-5"
          >
            <h2 className="text-sm font-medium text-ink">Run BFS Crawl</h2>
            <p className="mt-0.5 text-xs text-muted">
              Honors <code className="font-mono text-[11px]">robots.txt</code>, enforces per-host delay, rebuilds index automatically.
            </p>

            <div className="mt-4 space-y-3">
              <div>
                <label className="mb-1 block font-mono text-[11px] uppercase tracking-wider text-muted">
                  Seed URL
                </label>
                <input
                  type="url"
                  required
                  value={seedUrl}
                  onChange={(e) => setSeedUrl(e.target.value)}
                  className="w-full rounded-[3px] border border-rule bg-paper/40 px-3 py-2 text-sm text-ink outline-none focus:border-ink focus:bg-surface"
                />
              </div>
              <div className="grid grid-cols-3 gap-3">
                <div>
                  <label className="mb-1 block font-mono text-[11px] uppercase tracking-wider text-muted">
                    Max Pages
                  </label>
                  <input
                    type="number"
                    min="1"
                    max="200"
                    value={maxPages}
                    onChange={(e) => setMaxPages(Number(e.target.value))}
                    className="w-full rounded-[3px] border border-rule bg-paper/40 px-3 py-2 font-mono text-sm text-ink outline-none focus:border-ink focus:bg-surface"
                  />
                </div>
                <div>
                  <label className="mb-1 block font-mono text-[11px] uppercase tracking-wider text-muted">
                    Max Depth
                  </label>
                  <input
                    type="number"
                    min="0"
                    max="4"
                    value={maxDepth}
                    onChange={(e) => setMaxDepth(Number(e.target.value))}
                    className="w-full rounded-[3px] border border-rule bg-paper/40 px-3 py-2 font-mono text-sm text-ink outline-none focus:border-ink focus:bg-surface"
                  />
                </div>
                <div>
                  <label className="mb-1 block font-mono text-[11px] uppercase tracking-wider text-muted">
                    Delay (ms)
                  </label>
                  <input
                    type="number"
                    min="100"
                    max="5000"
                    step="100"
                    value={delayMs}
                    onChange={(e) => setDelayMs(Number(e.target.value))}
                    className="w-full rounded-[3px] border border-rule bg-paper/40 px-3 py-2 font-mono text-sm text-ink outline-none focus:border-ink focus:bg-surface"
                  />
                </div>
              </div>

              <label className="flex cursor-pointer items-start gap-2.5 rounded-[3px] border border-rule bg-paper/60 px-3 py-2 text-xs text-muted">
                <input
                  type="checkbox"
                  checked={allowExternal}
                  onChange={(e) => setAllowExternal(e.target.checked)}
                  className="mt-0.5 h-3.5 w-3.5 accent-accent"
                />
                <span>
                  <span className="font-medium text-ink">Allow external websites</span> — hops across
                  domains while remaining capped by Max Pages and robots.txt.
                </span>
              </label>

              <button
                type="submit"
                disabled={busy !== ''}
                className="w-full rounded-[3px] bg-ink py-2.5 text-xs font-medium text-paper transition-opacity hover:opacity-90 disabled:opacity-50"
              >
                {busy === 'crawl' ? 'Crawling & reindexing…' : 'Start crawl pipeline'}
              </button>
            </div>
          </form>
        </section>

        {actionResult && (
          <div className="border-l-2 border-accent bg-surface px-4 py-3 text-xs text-ink">
            <span className="font-medium">
              {actionResult.type === 'crawl' ? 'Crawl complete.' : 'PageRank + reindex complete.'}
            </span>{' '}
            {actionResult.data.crawl && (
              <>
                Saved {actionResult.data.crawl.pages_saved} pages, discovered{' '}
                {actionResult.data.crawl.links_discovered} links ·{' '}
              </>
            )}
            Indexed {actionResult.data.indexer.indexed_documents} docs (
            {actionResult.data.indexer.term_count} stems) · Flushed{' '}
            {actionResult.data.cache_invalidated_keys} cache keys.
          </div>
        )}

        {/* Top Documents Table */}
        <section className="rounded-[3px] border border-rule bg-surface p-5">
          <h2 className="mb-3 text-sm font-medium text-ink">Top Documents by PageRank</h2>
          <div className="overflow-x-auto">
            <table className="w-full text-left text-xs">
              <thead>
                <tr className="border-b border-rule font-mono text-[10.5px] uppercase tracking-wider text-muted">
                  <th className="py-2 pr-4 font-medium">URL</th>
                  <th className="py-2 pr-4 font-medium">Title</th>
                  <th className="py-2 pr-4 font-medium">PageRank</th>
                  <th className="py-2 font-medium">Bytes</th>
                </tr>
              </thead>
              <tbody className="divide-y divide-rule/70">
                {(stats?.db?.top_documents || []).length === 0 ? (
                  <tr>
                    <td colSpan={4} className="py-6 text-center text-muted">
                      No documents crawled yet.
                    </td>
                  </tr>
                ) : (
                  stats.db.top_documents.map((doc) => (
                    <tr key={doc.id} className="hover:bg-paper/60">
                      <td className="max-w-sm truncate py-2.5 pr-4 font-mono text-[11px] text-ink">
                        <a
                          href={doc.url}
                          target="_blank"
                          rel="noopener noreferrer"
                          className="hover:text-accent hover:underline"
                        >
                          {doc.url}
                        </a>
                      </td>
                      <td className="py-2.5 pr-4 text-muted">{doc.title}</td>
                      <td className="py-2.5 pr-4 font-mono font-medium text-accent">
                        {Number(doc.pagerank_score).toFixed(6)}
                      </td>
                      <td className="py-2.5 font-mono text-muted">{doc.content_length}</td>
                    </tr>
                  ))
                )}
              </tbody>
            </table>
          </div>
        </section>

        {/* Recent & Top Searches */}
        <section className="grid grid-cols-1 gap-6 lg:grid-cols-2">
          <div className="rounded-[3px] border border-rule bg-surface p-5">
            <h2 className="mb-3 text-sm font-medium text-ink">Recent Searches</h2>
            <ul className="divide-y divide-rule/70 text-xs">
              {(stats?.db?.recent_queries || []).length === 0 ? (
                <li className="py-4 text-center text-muted">No searches logged yet.</li>
              ) : (
                stats.db.recent_queries.map((q, i) => (
                  <li key={`${q.query}-${i}`} className="flex items-center justify-between py-2">
                    <Link
                      href={`/search?q=${encodeURIComponent(q.query)}`}
                      className="text-ink hover:text-accent"
                    >
                      {q.query}
                    </Link>
                    <span className="font-mono text-[11px] text-muted">
                      {q.result_count} hits · {formatMs(q.latency)}
                    </span>
                  </li>
                ))
              )}
            </ul>
          </div>

          <div className="rounded-[3px] border border-rule bg-surface p-5">
            <h2 className="mb-3 text-sm font-medium text-ink">Top Queries</h2>
            <ul className="divide-y divide-rule/70 text-xs">
              {(stats?.db?.top_queries || []).length === 0 ? (
                <li className="py-4 text-center text-muted">No searches logged yet.</li>
              ) : (
                stats.db.top_queries.map((q) => (
                  <li key={q.query} className="flex items-center justify-between py-2">
                    <Link
                      href={`/search?q=${encodeURIComponent(q.query)}`}
                      className="text-ink hover:text-accent"
                    >
                      {q.query}
                    </Link>
                    <span className="font-mono text-[11px] text-muted">
                      {q.count}× · avg {formatMs(q.avg_latency)}
                    </span>
                  </li>
                ))
              )}
            </ul>
          </div>
        </section>
      </main>
    </div>
  );
}
