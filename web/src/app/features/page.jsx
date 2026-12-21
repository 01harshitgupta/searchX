import Link from 'next/link';
import SiteHeader from '@/components/SiteHeader';

export const metadata = {
  title: 'How it works — SearchX',
};

const STAGES = [
  {
    num: '01',
    title: 'Multithreaded BFS Crawler',
    desc: 'Starts from your seed URLs, fetches pages over Windows native WinHTTP TLS, respects robots.txt (Allow/Disallow precedence, wildcards, Crawl-delay), and throttles per domain.',
  },
  {
    num: '02',
    title: 'State-Machine HTML Parser',
    desc: 'A linear C++20 scanner replaces brittle regex. It strips script, style, noscript, svg, and comment blocks, decodes HTML entities, extracts titles and descriptions, and resolves outgoing links.',
  },
  {
    num: '03',
    title: 'Tokenization & Porter Stemming',
    desc: 'Stop words are dropped and remaining tokens pass through a 5-step Porter stemmer. Original unstemmed words are saved alongside so autocomplete suggests natural language.',
  },
  {
    num: '04',
    title: 'Memory-Mapped Inverted Index',
    desc: 'Postings live in a compact SRHX v2 binary file loaded via CreateFileMapping / MapViewOfFile so repeated lookups hit the OS page cache directly.',
  },
  {
    num: '05',
    title: 'Okapi BM25 & PageRank',
    desc: 'Relevance uses BM25 with saturation parameter k1 and length normalization b. Authority comes from iterative power-iteration PageRank (d = 0.85) with dangling-node redistribution.',
  },
  {
    num: '06',
    title: 'Trie Autocomplete, Typos & Caching',
    desc: 'A smart-pointer Trie provides prefix suggestions and branch-and-bound Levenshtein spell correction. Redis/Memurai caches frequent queries for sub-millisecond reads.',
  },
];

export default function FeaturesPage() {
  return (
    <div className="min-h-screen bg-paper">
      <SiteHeader />

      <main className="mx-auto max-w-3xl px-5 py-14 sm:px-8">
        <p className="font-mono text-[11px] uppercase tracking-[0.16em] text-muted">
          Architecture
        </p>
        <h1 className="mt-3 font-serif text-4xl font-normal tracking-[-0.02em] text-ink">
          How SearchX works
        </h1>
        <p className="mt-4 text-[15px] leading-relaxed text-muted">
          A search engine does two distinct jobs: reading and organizing the web ahead of time
          (offline), then answering queries from that structure in milliseconds (online).
        </p>

        <ol className="mt-10 divide-y divide-rule border-y border-rule">
          {STAGES.map((s) => (
            <li key={s.num} className="grid grid-cols-1 gap-2 py-6 sm:grid-cols-[56px_1fr] sm:gap-4">
              <span className="font-mono text-xs font-medium text-accent">{s.num}</span>
              <div>
                <h2 className="font-serif text-lg font-medium text-ink">{s.title}</h2>
                <p className="mt-1.5 text-sm leading-relaxed text-muted">{s.desc}</p>
              </div>
            </li>
          ))}
        </ol>

        <div className="mt-10 flex flex-wrap gap-3">
          <Link
            href="/docs"
            className="rounded-[3px] bg-ink px-4 py-2 text-xs font-medium text-white transition-colors hover:bg-[#3A3A3A]"
          >
            API documentation
          </Link>
          <Link
            href="/admin"
            className="rounded-[3px] border border-rule bg-surface px-4 py-2 text-xs font-medium text-ink transition-colors hover:border-ink"
          >
            Open dashboard
          </Link>
        </div>
      </main>
    </div>
  );
}
