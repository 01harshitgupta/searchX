'use client';

import { useEffect, useState } from 'react';
import Link from 'next/link';
import { Clock, X } from 'lucide-react';
import {
  clearRecentSearches,
  formatRelativeTime,
  loadRecentSearches,
  removeRecentSearch,
} from '@/lib/preferences';

export default function RecentSearches() {
  const [items, setItems] = useState([]);
  const [hydrated, setHydrated] = useState(false);

  useEffect(() => {
    setItems(loadRecentSearches());
    setHydrated(true);
  }, []);

  if (!hydrated) return null;

  const handleDelete = (item) => {
    setItems(removeRecentSearch(item.timestamp, item.query));
  };

  const handleClearAll = () => {
    setItems(clearRecentSearches());
  };

  return (
    <section aria-label="Recent searches" className="w-full">
      <div className="mb-3 flex items-center justify-between">
        <h2 className="font-mono text-[10.5px] uppercase tracking-[0.14em] text-muted">
          Recent Searches
        </h2>
        {items.length > 0 && (
          <button
            type="button"
            onClick={handleClearAll}
            className="text-[11px] text-muted transition-colors hover:text-accent"
          >
            Clear all
          </button>
        )}
      </div>

      {items.length === 0 ? (
        <div className="rounded-[3px] border border-dashed border-rule px-4 py-5 text-center text-xs text-muted">
          Your recent searches stay private in this browser&apos;s local storage.
        </div>
      ) : (
        <ul className="divide-y divide-rule rounded-[3px] border border-rule bg-surface">
          {items.slice(0, 6).map((item) => {
            const href =
              item.category && item.category !== 'all'
                ? `/search?q=${encodeURIComponent(item.query)}&category=${encodeURIComponent(item.category)}`
                : `/search?q=${encodeURIComponent(item.query)}`;
            return (
              <li
                key={`${item.timestamp}-${item.query}`}
                className="group flex items-center justify-between gap-3 px-4 py-2.5 transition-colors hover:bg-paper/60"
              >
                <Link
                  href={href}
                  className="flex min-w-0 flex-1 items-center gap-3 text-sm text-ink hover:text-accent"
                >
                  <Clock className="h-3.5 w-3.5 shrink-0 text-muted" strokeWidth={1.75} />
                  <span className="truncate">{item.query}</span>
                  {item.category && item.category !== 'all' && (
                    <span className="font-mono text-[10px] uppercase text-muted">
                      {item.category}
                    </span>
                  )}
                </Link>
                <div className="flex shrink-0 items-center gap-2">
                  <time
                    dateTime={new Date(item.timestamp).toISOString()}
                    title={new Date(item.timestamp).toLocaleString()}
                    className="font-mono text-[10.5px] text-muted"
                  >
                    {formatRelativeTime(item.timestamp)}
                  </time>
                  <button
                    type="button"
                    onClick={() => handleDelete(item)}
                    aria-label={`Remove ${item.query}`}
                    className="rounded-[2px] p-1 text-muted opacity-60 transition-opacity hover:text-accent group-hover:opacity-100"
                  >
                    <X className="h-3.5 w-3.5" />
                  </button>
                </div>
              </li>
            );
          })}
        </ul>
      )}
    </section>
  );
}
