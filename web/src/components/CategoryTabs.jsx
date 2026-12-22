'use client';

import Link from 'next/link';
import { CATEGORIES } from '@/lib/preferences';

/**
 * Reusable horizontally scrollable category navigation tabs.
 * Links to real internal `/search?category=<id>` routes (extensible without fake results).
 */
export default function CategoryTabs({ activeCategory = 'all', query = '', centered = false }) {
  const buildHref = (catId) => {
    const params = new URLSearchParams();
    if (query) params.set('q', query);
    if (catId !== 'all') params.set('category', catId);
    const qs = params.toString();
    return qs ? `/search?${qs}` : '/search';
  };

  return (
    <nav
      aria-label="Search categories"
      className={`no-scrollbar flex items-center gap-1 overflow-x-auto ${
        centered ? 'justify-start sm:justify-center' : 'justify-start'
      }`}
    >
      {CATEGORIES.map((cat) => {
        const isActive = cat.id === activeCategory;
        return (
          <Link
            key={cat.id}
            href={buildHref(cat.id)}
            className={`relative shrink-0 px-3 py-2 text-[13px] transition-colors ${
              isActive
                ? 'font-medium text-ink'
                : 'text-muted hover:text-ink'
            }`}
          >
            <span>{cat.label}</span>
            {!cat.supported && (
              <span className="ml-1.5 font-mono text-[9px] uppercase tracking-wider text-muted/70">
                soon
              </span>
            )}
            {isActive && (
              <span
                aria-hidden="true"
                className="absolute bottom-0 left-3 right-3 h-[2px] bg-accent"
              />
            )}
          </Link>
        );
      })}
    </nav>
  );
}
