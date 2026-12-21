'use client';

import { useEffect, useState } from 'react';
import Link from 'next/link';
import SiteHeader from '@/components/SiteHeader';
import SearchBar from '@/components/SearchBar';
import { API_BASE } from '@/lib/api';

const QUICK_EXAMPLES = ['deep thoughts', 'albert einstein', 'changing world', 'einsten'];

const HOW_IT_WORKS = [
  {
    step: '01',
    title: 'Crawl & parse respectfully',
    body: 'A multithreaded C++20 crawler follows links breadth-first, honors robots.txt, throttles per domain, and extracts clean text with a state-machine HTML parser.',
  },
  {
    step: '02',
    title: 'Index & weigh authority',
    body: 'Terms are filtered, Porter-stemmed, and packed into a memory-mapped binary inverted index alongside iterative PageRank scores from the link graph.',
  },
  {
    step: '03',
    title: 'Retrieve in milliseconds',
    body: 'Queries score with Okapi BM25 and normalized PageRank, recover from typos using Trie-pruned Levenshtein distance, and cache hot lookups in Redis.',
  },
];

export default function HomePage() {
  const [health, setHealth] = useState(null);

  useEffect(() => {
    let active = true;
    fetch(`${API_BASE}/api/health`)
      .then((r) => (r.ok ? r.json() : null))
      .then((data) => {
        if (active) setHealth(data);
      })
      .catch(() => {
        if (active) setHealth(null);
      });
    return () => {
      active = false;
    };
  }, []);

  return (
    <div className="flex min-h-screen flex-col bg-paper">
      <SiteHeader />

      {/* Centered Editorial Search Hero */}
      <main className="mx-auto flex w-full max-w-5xl flex-1 flex-col px-5 sm:px-8">
        <section className="flex flex-col items-center py-20 text-center sm:py-28">
          <p className="font-mono text-[11px] font-medium uppercase tracking-[0.18em] text-muted">
            Independent Search Technology
          </p>

          <h1 className="mt-4 max-w-2xl font-serif text-4xl font-normal leading-[1.14] tracking-[-0.02em] text-ink sm:text-[50px]">
            Find what you&apos;re looking for.
          </h1>

          <p className="mt-4 max-w-lg text-[15px] leading-relaxed text-muted">
            A thoughtfully engineered search experience, built from the ground up.
          </p>

          <div className="mt-9 w-full max-w-[600px]">
            <SearchBar autoFocus placeholder="Search indexed pages, authors, or topics" />
          </div>

          <div className="mt-5 flex flex-wrap items-center justify-center gap-x-4 gap-y-2 text-xs text-muted">
            <span className="font-mono text-[10px] uppercase tracking-wider text-muted/80">
              Try:
            </span>
            {QUICK_EXAMPLES.map((q) => (
              <Link
                key={q}
                href={`/search?q=${encodeURIComponent(q)}`}
                className="border-b border-rule pb-0.5 text-ink/80 transition-colors hover:border-accent hover:text-accent"
              >
                {q === 'einsten' ? `${q} (typo)` : q}
              </Link>
            ))}
          </div>
        </section>

        {/* Quiet How-It-Works Section */}
        <section className="border-t border-rule py-14 sm:py-16">
          <div className="mb-8 flex flex-wrap items-baseline justify-between gap-2">
            <h2 className="font-serif text-xl font-normal tracking-[-0.01em] text-ink">
              How SearchX works
            </h2>
            <Link
              href="/features"
              className="font-mono text-[11px] text-muted transition-colors hover:text-accent"
            >
              Read technical overview &rarr;
            </Link>
          </div>

          <div className="grid grid-cols-1 gap-8 md:grid-cols-3 md:gap-10">
            {HOW_IT_WORKS.map((item) => (
              <div key={item.step} className="space-y-2">
                <span className="font-mono text-[11px] font-medium text-accent">
                  {item.step}
                </span>
                <h3 className="text-[15px] font-medium text-ink">{item.title}</h3>
                <p className="text-[13.5px] leading-relaxed text-muted">{item.body}</p>
              </div>
            ))}
          </div>
        </section>
      </main>

      {/* Honest Minimal System Footer */}
      <footer className="border-t border-rule px-5 py-4 sm:px-8">
        <div className="mx-auto flex max-w-6xl flex-wrap items-center justify-between gap-3 font-mono text-[11px] text-muted">
          <div className="flex flex-wrap items-center gap-x-5 gap-y-1">
            <span>
              index:{' '}
              <span className="text-ink">
                {health?.engine
                  ? `${health.engine.doc_count ?? 0} docs · ${health.engine.term_count ?? 0} stems`
                  : 'checking'}
              </span>
            </span>
            <span>
              postgres:{' '}
              <span className="text-ink">
                {health?.postgres?.connected ? 'connected' : 'offline'}
              </span>
            </span>
            <span>
              cache:{' '}
              <span className="text-ink">
                {health?.redis?.connected ? 'connected' : 'offline'}
              </span>
            </span>
          </div>
          <span>SearchX · local-first, zero third-party APIs</span>
        </div>
      </footer>
    </div>
  );
}
