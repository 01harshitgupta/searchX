import Link from 'next/link';
import SiteHeader from '@/components/SiteHeader';

export const metadata = {
  title: 'About — SearchX',
};

const PALETTE = [
  { hex: '#F7F5F0', name: 'Warm Paper', role: 'Primary background' },
  { hex: '#FFFFFF', name: 'Pure Surface', role: 'Input & table cards' },
  { hex: '#242424', name: 'Charcoal Ink', role: 'Primary text & buttons' },
  { hex: '#77736C', name: 'Stone Grey', role: 'Secondary copy & labels' },
  { hex: '#DEDAD1', name: 'Hairline Rule', role: 'Borders & dividers' },
  { hex: '#A64B35', name: 'Terracotta', role: 'Restrained accent' },
];

export default function AboutPage() {
  return (
    <div className="min-h-screen bg-paper">
      <SiteHeader />

      <main className="mx-auto max-w-3xl px-5 py-14 sm:px-8">
        <p className="font-mono text-[11px] uppercase tracking-[0.16em] text-muted">About</p>
        <h1 className="mt-3 font-serif text-4xl font-normal tracking-[-0.02em] text-ink">
          A search engine built from first principles.
        </h1>
        <p className="mt-5 text-[15.5px] leading-relaxed text-muted">
          SearchX is an independent, local-first search engine designed to make information
          retrieval transparent and understandable. No hosted search APIs, no black-box ranking,
          and no invented metrics — every result originates from pages your own crawler fetched,
          parsed, indexed, and scored on disk.
        </p>

        <section className="mt-12 border-t border-rule pt-8">
          <h2 className="font-serif text-xl font-normal text-ink">Design &amp; Brand Identity</h2>
          <p className="mt-2 text-sm leading-relaxed text-muted">
            The mark pairs an archival folio frame with intersecting index strokes and a single
            terracotta registration dot. Typography combines <span className="text-ink">Lora</span>{' '}
            for editorial titles, <span className="text-ink">Inter</span> for interface clarity, and{' '}
            <span className="text-ink">IBM Plex Mono</span> for system telemetry.
          </p>

          <div className="mt-6 grid grid-cols-1 gap-4 sm:grid-cols-2">
            <div className="flex items-center justify-center rounded-[3px] border border-rule bg-surface p-6">
              <img
                src="/brand/searchx-logo-horizontal-light.svg"
                alt="SearchX light horizontal wordmark"
                className="h-10"
              />
            </div>
            <div className="flex items-center justify-center rounded-[3px] border border-rule bg-ink p-6">
              <img
                src="/brand/searchx-logo-horizontal-dark.svg"
                alt="SearchX charcoal horizontal wordmark"
                className="h-10"
              />
            </div>
          </div>

          <div className="mt-6 grid grid-cols-2 gap-3 sm:grid-cols-3">
            {PALETTE.map((c) => (
              <div key={c.hex} className="rounded-[3px] border border-rule bg-surface p-3">
                <div
                  className="h-8 w-full rounded-[2px] border border-rule"
                  style={{ backgroundColor: c.hex }}
                />
                <div className="mt-2 font-mono text-[11px] font-medium text-ink">{c.hex}</div>
                <div className="text-xs text-muted">
                  {c.name} · {c.role}
                </div>
              </div>
            ))}
          </div>
        </section>

        <div className="mt-12 flex items-center justify-between border-t border-rule pt-6 text-sm">
          <Link href="/" className="text-muted hover:text-ink">
            &larr; Back to search
          </Link>
          <Link href="/features" className="text-accent hover:underline">
            How it works &rarr;
          </Link>
        </div>
      </main>
    </div>
  );
}
