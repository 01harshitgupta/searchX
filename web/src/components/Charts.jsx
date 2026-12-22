'use client';

/**
 * Minimalist archival charts using pure SVG (zero external libraries).
 * Palette strictly limited to charcoal (#242424), terracotta (#A64B35),
 * warm muted grey (#77736C), and hairline rule (#DEDAD1).
 */

export function CacheHitBar({ percent = 0, hits = 0, misses = 0, connected = false }) {
  const clamped = Math.max(0, Math.min(100, Number(percent) || 0));

  return (
    <div className="space-y-3">
      <div className="flex items-baseline justify-between">
        <span className="font-mono text-2xl font-medium text-ink">
          {connected ? `${clamped.toFixed(1)}%` : '—'}
        </span>
        <span className="font-mono text-[11px] uppercase tracking-wider text-muted">
          {connected ? 'Redis connected' : 'Cache offline'}
        </span>
      </div>

      <div className="h-2.5 w-full overflow-hidden rounded-[2px] border border-rule bg-paper">
        <div
          style={{ width: `${connected ? clamped : 0}%` }}
          className="h-full bg-accent transition-[width] duration-300"
        />
      </div>

      <div className="flex items-center justify-between font-mono text-[11px] text-muted">
        <span>{hits} hits</span>
        <span>{misses} misses</span>
      </div>
    </div>
  );
}

export function LatencyBarChart({ recentQueries = [] }) {
  const series = [...recentQueries].slice(0, 14).reverse();
  if (series.length === 0) {
    return (
      <div className="flex h-36 items-center justify-center border border-dashed border-rule text-xs text-muted">
        No search requests logged yet.
      </div>
    );
  }

  const maxLatency = Math.max(1, ...series.map((q) => Number(q.latency) || 0));

  return (
    <div className="space-y-2">
      <div className="flex h-36 items-end gap-1.5 sm:gap-2 pt-5">
        {series.map((q, idx) => {
          const val = Number(q.latency) || 0;
          const heightPct = Math.max(6, (val / maxLatency) * 100);
          const cachedFast = val < 5;
          return (
            <div
              key={`${q.query}-${idx}`}
              className="group relative flex h-full flex-1 flex-col items-center justify-end"
            >
              <div className="pointer-events-none absolute -top-6 hidden whitespace-nowrap rounded-[2px] bg-ink px-1.5 py-0.5 font-mono text-[10px] text-paper group-hover:block">
                {q.query} · {val.toFixed(1)} ms
              </div>
              <div
                style={{ height: `${heightPct}%` }}
                className={`w-full max-w-[26px] rounded-t-[2px] transition-colors ${
                  cachedFast
                    ? 'bg-accent hover:bg-accent-hover'
                    : 'bg-ink/80 hover:bg-ink'
                }`}
              />
            </div>
          );
        })}
      </div>
      <div className="flex items-center justify-between border-t border-rule pt-2 font-mono text-[10px] text-muted">
        <span>Oldest ({series.length} requests)</span>
        <span className="flex items-center gap-3">
          <span className="inline-flex items-center gap-1.5">
            <span className="h-2 w-2 bg-accent" /> cached (&lt;5 ms)
          </span>
          <span className="inline-flex items-center gap-1.5">
            <span className="h-2 w-2 bg-ink/80" /> engine compute
          </span>
        </span>
        <span>peak {maxLatency.toFixed(1)} ms</span>
      </div>
    </div>
  );
}
