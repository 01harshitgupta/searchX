'use client';

import { Suspense, useEffect, useState, useCallback } from 'react';
import { useRouter, useSearchParams } from 'next/navigation';
import Link from 'next/link';
import { ChevronLeft, ChevronRight, SlidersHorizontal } from 'lucide-react';
import BrandLogo from '@/components/BrandLogo';
import SearchBar from '@/components/SearchBar';
import CategoryTabs from '@/components/CategoryTabs';
import { API_BASE, formatMs } from '@/lib/api';
import { extractDomainAndPath, highlightMatches } from '@/lib/highlight';
import { getCategory, recordRecentSearch } from '@/lib/preferences';

function SearchResultsContent() {
  const router = useRouter();
  const params = useSearchParams();
  const query = (params.get('q') || '').trim();
  const category = getCategory(params.get('category'));
  const page = Math.max(1, Number(params.get('page') || 1));

  const [data, setData] = useState(null);
  const [loading, setLoading] = useState(false);
  const [error, setError] = useState('');
  const [showTuning, setShowTuning] = useState(false);

  const [prWeight, setPrWeight] = useState(0.35);
  const [k1, setK1] = useState(1.5);
  const [b, setB] = useState(0.75);

  const fetchResults = useCallback(async () => {
    if (!query || !category.supported) {
      setData(null);
      setLoading(false);
      return;
    }
    setLoading(true);
    setError('');
    try {
      const qs = new URLSearchParams({
        q: query,
        page: String(page),
        limit: '10',
        prWeight: String(prWeight),
        k1: String(k1),
        b: String(b),
      });
      const res = await fetch(`${API_BASE}/api/search?${qs.toString()}`);
      const json = await res.json();
      if (!res.ok) throw new Error(json.error || 'Search failed');
      setData(json);
    } catch (err) {
      setError(err.message);
      setData(null);
    } finally {
      setLoading(false);
    }
  }, [query, page, prWeight, k1, b, category.supported]);

  useEffect(() => {
    if (query) recordRecentSearch(query, category.id);
    fetchResults();
  }, [fetchResults, query, category.id]);

  const goToQuery = (nextQ, nextPage = 1, nextCat = category.id) => {
    const qs = new URLSearchParams();
    if (nextQ) qs.set('q', nextQ);
    if (nextCat && nextCat !== 'all') qs.set('category', nextCat);
    if (nextPage > 1) qs.set('page', String(nextPage));
    router.push(`/search?${qs.toString()}`);
  };

  return (
    <div className="min-h-screen bg-paper">
      {/* Top Search Header + Category Tabs */}
      <header className="sticky top-0 z-30 border-b border-rule bg-paper">
        <div className="mx-auto max-w-5xl px-4 pt-3 sm:px-8">
          <div className="flex flex-wrap items-center gap-3 sm:gap-4">
            <BrandLogo size="sm" />
            <div className="min-w-[200px] flex-1">
              <SearchBar
                compact
                category={category.id}
                initialValue={query}
                onSubmitQuery={(q) => goToQuery(q, 1, category.id)}
              />
            </div>
            <div className="flex items-center gap-4 text-[13px]">
              {category.supported && (
                <button
                  type="button"
                  onClick={() => setShowTuning((v) => !v)}
                  className={`inline-flex items-center gap-1.5 transition-colors ${
                    showTuning ? 'font-medium text-accent' : 'text-muted hover:text-ink'
                  }`}
                >
                  <SlidersHorizontal className="h-3.5 w-3.5" />
                  <span className="hidden sm:inline">Ranking</span>
                </button>
              )}
              <Link href="/admin" className="text-muted transition-colors hover:text-ink">
                Dashboard
              </Link>
            </div>
          </div>

          <div className="mt-2">
            <CategoryTabs activeCategory={category.id} query={query} />
          </div>
        </div>

        {/* Collapsible BM25F & PageRank Parameters */}
        {showTuning && category.supported && (
          <div className="border-t border-rule bg-surface px-4 py-3 sm:px-8">
            <div className="mx-auto flex max-w-5xl flex-wrap items-center gap-x-6 gap-y-2 text-xs text-muted">
              <label className="flex items-center gap-2">
                <span className="font-medium text-ink">BM25F k1</span>
                <input
                  type="range"
                  min="0.2"
                  max="3.0"
                  step="0.1"
                  value={k1}
                  onChange={(e) => setK1(Number(e.target.value))}
                  className="w-24 accent-accent"
                />
                <span className="w-7 font-mono">{k1.toFixed(1)}</span>
              </label>
              <label className="flex items-center gap-2">
                <span className="font-medium text-ink">Length b</span>
                <input
                  type="range"
                  min="0.0"
                  max="1.0"
                  step="0.05"
                  value={b}
                  onChange={(e) => setB(Number(e.target.value))}
                  className="w-24 accent-accent"
                />
                <span className="w-8 font-mono">{b.toFixed(2)}</span>
              </label>
              <label className="flex items-center gap-2">
                <span className="font-medium text-ink">PageRank weight</span>
                <input
                  type="range"
                  min="0.0"
                  max="2.0"
                  step="0.05"
                  value={prWeight}
                  onChange={(e) => setPrWeight(Number(e.target.value))}
                  className="w-24 accent-accent"
                />
                <span className="w-8 font-mono">{prWeight.toFixed(2)}</span>
              </label>
              <button
                type="button"
                onClick={() => {
                  setK1(1.5);
                  setB(0.75);
                  setPrWeight(0.35);
                }}
                className="font-mono text-[11px] text-accent hover:underline"
              >
                reset
              </button>
            </div>
          </div>
        )}
      </header>

      <main className="mx-auto max-w-3xl px-4 py-8 sm:px-8">
        {/* Honest Coming-Soon State for Unsupported Categories (no fake data!) */}
        {!category.supported ? (
          <div className="rounded-[3px] border border-rule bg-surface p-8">
            <p className="font-mono text-[10.5px] uppercase tracking-[0.16em] text-accent">
              Category Planned · Not Yet Indexed
            </p>
            <h1 className="mt-2 font-serif text-2xl font-normal text-ink">
              {category.label} search is coming soon.
            </h1>
            <p className="mt-3 max-w-xl text-sm leading-relaxed text-muted">
              {category.description} SearchX never fabricates results or proxies queries to paid
              third-party search APIs.
            </p>
            <div className="mt-6 flex flex-wrap gap-3">
              <button
                type="button"
                onClick={() => goToQuery(query, 1, 'all')}
                className="rounded-[3px] bg-ink px-4 py-2 text-xs font-medium text-paper transition-opacity hover:opacity-90"
              >
                {query ? `Search "${query}" in All` : 'Go to All results'}
              </button>
              <Link
                href="/"
                className="rounded-[3px] border border-rule px-4 py-2 text-xs font-medium text-ink transition-colors hover:border-ink"
              >
                Back to homepage
              </Link>
            </div>
          </div>
        ) : (
          <>
            {!query && (
              <p className="py-16 text-center text-sm text-muted">
                Enter a query above to search your indexed pages.
              </p>
            )}

            {error && (
              <div className="rounded-[3px] border border-accent/40 bg-surface px-4 py-3 text-sm text-accent">
                {error} — confirm the SearchX API is running at{' '}
                <code className="font-mono text-xs">{API_BASE}</code>.
              </div>
            )}

            {loading && !data && (
              <div className="space-y-6 py-2">
                {[1, 2, 3].map((n) => (
                  <div key={n} className="space-y-2 border-b border-rule pb-6">
                    <div className="h-3 w-40 bg-rule/60" />
                    <div className="h-5 w-64 bg-rule" />
                    <div className="h-4 w-full max-w-lg bg-rule/60" />
                  </div>
                ))}
              </div>
            )}

            {data && (
              <div>
                <div className="mb-6 flex flex-wrap items-baseline justify-between gap-2 border-b border-rule pb-3 font-mono text-[11px] text-muted">
                  <span>
                    {data.total_results} {data.total_results === 1 ? 'result' : 'results'} ·{' '}
                    <span className="text-ink">{formatMs(data.total_ms)}</span> · cache{' '}
                    <span className={data.cache === 'HIT' ? 'font-medium text-accent' : 'text-ink'}>
                      {data.cache.toLowerCase()}
                    </span>
                  </span>
                  <span>
                    {data.ranker || 'bm25f'} · mmap {formatMs(data.engine_load_ms)} / query{' '}
                    {formatMs(data.engine_query_ms)} / ipc {formatMs(data.bridge_ms)}
                  </span>
                </div>

                {data.did_you_mean && data.did_you_mean.length > 0 && (
                  <div className="mb-6 flex flex-wrap items-center gap-2 border-l-2 border-accent bg-surface px-4 py-3 text-sm">
                    <span className="text-muted">Did you mean</span>
                    {data.did_you_mean.flatMap((group) =>
                      group.matches.slice(0, 3).map((m) => (
                        <button
                          key={`${group.original}-${m.term}`}
                          type="button"
                          onClick={() => goToQuery(m.term, 1, 'all')}
                          className="border-b border-accent font-serif italic font-medium text-accent transition-colors hover:text-accent-hover"
                        >
                          {m.term}
                          <span className="ml-1 not-italic font-mono text-[10px] text-muted">
                            (d={m.distance})
                          </span>
                        </button>
                      ))
                    )}
                    <span className="text-muted">?</span>
                  </div>
                )}

                {data.results.length === 0 && (
                  <div className="border-b border-rule py-12">
                    <p className="font-serif text-xl text-ink">
                      {data.index_loaded
                        ? `No pages matched “${data.query}”.`
                        : 'Your index is currently empty.'}
                    </p>
                    <p className="mt-2 max-w-lg text-sm leading-relaxed text-muted">
                      {data.index_loaded
                        ? 'SearchX only surfaces pages your crawler has actually visited. Try broader terms, quoted "exact phrases", or crawl more pages from the dashboard.'
                        : 'Open the dashboard to crawl a seed URL and build the binary inverted index.'}
                    </p>
                    <Link
                      href="/admin"
                      className="mt-5 inline-block rounded-[3px] bg-ink px-4 py-2 text-xs font-medium text-paper transition-opacity hover:opacity-90"
                    >
                      Open dashboard
                    </Link>
                  </div>
                )}

                <div className="divide-y divide-rule">
                  {data.results.map((r) => {
                    const { domain, path } = extractDomainAndPath(r.url);
                    return (
                      <article key={r.doc_id} className="py-6 first:pt-2">
                        <div className="mb-1 flex flex-wrap items-baseline justify-between gap-2 font-mono text-[11px] text-muted">
                          <span className="max-w-md truncate">
                            <span className="text-ink/80">{domain}</span>
                            {path && <span>{path}</span>}
                          </span>
                          <span className="shrink-0 text-[10px]">
                            bm25f {Number(r.bm25_score).toFixed(2)} · pr{' '}
                            {Number(r.pagerank_score).toFixed(4)}
                          </span>
                        </div>

                        <a
                          href={r.url}
                          target="_blank"
                          rel="noopener noreferrer"
                          className="font-serif text-[20px] font-medium leading-snug text-ink decoration-rule underline-offset-4 transition-colors hover:text-accent hover:underline hover:decoration-accent/60"
                        >
                          {highlightMatches(r.title || r.url, data.query)}
                        </a>

                        <p className="mt-2 max-w-2xl text-[14.5px] leading-relaxed text-muted">
                          {highlightMatches(r.snippet, data.query)}
                        </p>
                      </article>
                    );
                  })}
                </div>

                {data.total_pages > 1 && (
                  <nav
                    aria-label="Pagination"
                    className="mt-8 flex items-center justify-between border-t border-rule pt-5 text-xs"
                  >
                    <button
                      type="button"
                      disabled={data.page <= 1}
                      onClick={() => goToQuery(query, data.page - 1, 'all')}
                      className="inline-flex items-center gap-1 rounded-[3px] border border-rule bg-surface px-3 py-1.5 text-ink transition-colors hover:border-ink disabled:opacity-40"
                    >
                      <ChevronLeft className="h-3.5 w-3.5" />
                      Previous
                    </button>
                    <div className="flex items-center gap-1 font-mono">
                      {Array.from({ length: data.total_pages }, (_, idx) => idx + 1).map((p) => (
                        <button
                          key={p}
                          type="button"
                          onClick={() => goToQuery(query, p, 'all')}
                          className={`h-8 w-8 rounded-[3px] transition-colors ${
                            p === data.page
                              ? 'bg-ink text-paper'
                              : 'text-muted hover:bg-surface hover:text-ink'
                          }`}
                        >
                          {p}
                        </button>
                      ))}
                    </div>
                    <button
                      type="button"
                      disabled={data.page >= data.total_pages}
                      onClick={() => goToQuery(query, data.page + 1, 'all')}
                      className="inline-flex items-center gap-1 rounded-[3px] border border-rule bg-surface px-3 py-1.5 text-ink transition-colors hover:border-ink disabled:opacity-40"
                    >
                      Next
                      <ChevronRight className="h-3.5 w-3.5" />
                    </button>
                  </nav>
                )}
              </div>
            )}
          </>
        )}
      </main>
    </div>
  );
}

export default function SearchPage() {
  return (
    <Suspense fallback={<div className="min-h-screen bg-paper p-8 text-sm text-muted">Loading…</div>}>
      <SearchResultsContent />
    </Suspense>
  );
}
