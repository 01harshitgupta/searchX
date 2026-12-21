import SiteHeader from '@/components/SiteHeader';

export const metadata = {
  title: 'Documentation — SearchX',
};

const ENDPOINTS = [
  { method: 'GET', path: '/api/health', desc: 'Readiness check for PostgreSQL, Redis/Memurai, and the C++ index.' },
  { method: 'GET', path: '/api/search?q=&page=1&limit=10&prWeight=0.35&k1=1.5&b=0.75', desc: 'Cache-aside BM25 + PageRank query with Levenshtein typo fallback.' },
  { method: 'GET', path: '/api/autocomplete?prefix=&k=6', desc: 'Trie prefix completions over unstemmed display vocabulary.' },
  { method: 'GET', path: '/api/suggest?q=&maxDist=2&k=5', desc: 'Trie-pruned Levenshtein typo suggestions.' },
  { method: 'GET', path: '/api/admin/stats', desc: 'Live queue counts, PageRank table, latency percentiles, and Redis stats.' },
  { method: 'POST', path: '/api/admin/crawl', desc: 'Runs crawl, PageRank, reindex, and flushes stale cache entries.' },
  { method: 'POST', path: '/api/admin/reindex', desc: 'Recomputes PageRank, rebuilds main.srhx, and flushes Redis.' },
];

export default function DocsPage() {
  return (
    <div className="min-h-screen bg-paper">
      <SiteHeader />

      <main className="mx-auto max-w-3xl space-y-10 px-5 py-14 sm:px-8">
        <div>
          <p className="font-mono text-[11px] uppercase tracking-[0.16em] text-muted">
            Documentation
          </p>
          <h1 className="mt-3 font-serif text-4xl font-normal tracking-[-0.02em] text-ink">
            Pipeline &amp; API Reference
          </h1>
          <p className="mt-4 text-[15px] leading-relaxed text-muted">
            All backend routes and C++ binaries are preserved as-is beneath the editorial interface.
          </p>
        </div>

        <section>
          <h2 className="font-serif text-lg text-ink">Data Flow</h2>
          <pre className="mt-3 overflow-x-auto rounded-[3px] border border-rule bg-surface p-4 font-mono text-xs leading-relaxed text-ink/80">
{`Offline   seed URL -> searchx_crawler.exe -> data/raw/*.html + PostgreSQL
                   -> searchx_pagerank.exe -> documents.pagerank_score
                   -> searchx_indexer.exe  -> data/index/main.srhx (SRHX v2)

Online    Browser  -> Next.js (:3000) -> Express API (:4000)
                   -> Redis/Memurai (:6379) [HIT: <1 ms]
                   -> [MISS] searchx_engine.exe (mmap + BM25 + PageRank)`}
          </pre>
        </section>

        <section>
          <h2 className="mb-3 font-serif text-lg text-ink">HTTP Endpoints</h2>
          <div className="divide-y divide-rule rounded-[3px] border border-rule bg-surface">
            {ENDPOINTS.map((ep) => (
              <div key={ep.path} className="p-4">
                <div className="flex flex-wrap items-center gap-2 font-mono text-xs">
                  <span
                    className={`rounded-[2px] border px-1.5 py-0.5 text-[10px] font-medium ${
                      ep.method === 'POST'
                        ? 'border-accent/40 text-accent'
                        : 'border-rule text-muted'
                    }`}
                  >
                    {ep.method}
                  </span>
                  <code className="text-ink">{ep.path}</code>
                </div>
                <p className="mt-1.5 text-xs text-muted">{ep.desc}</p>
              </div>
            ))}
          </div>
        </section>

        <section className="border-t border-rule pt-6">
          <h2 className="font-serif text-lg text-ink">Hybrid Ranking Score</h2>
          <p className="mt-2 font-mono text-xs text-ink">
            score(D, Q) = BM25(D, Q; k1=1.5, b=0.75) + pr_weight × (PR(D) / max(PR))
          </p>
          <p className="mt-2 text-sm leading-relaxed text-muted">
            Normalizing PageRank against the maximum score in the corpus keeps{' '}
            <code className="font-mono text-xs">pr_weight</code> consistent regardless of crawl
            size. All three parameters can be tuned live from the search results page.
          </p>
        </section>
      </main>
    </div>
  );
}
