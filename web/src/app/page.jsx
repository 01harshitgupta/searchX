'use client';

import { useEffect, useState } from 'react';
import SiteHeader from '@/components/SiteHeader';
import BrandLogo from '@/components/BrandLogo';
import SearchBar from '@/components/SearchBar';
import CategoryTabs from '@/components/CategoryTabs';
import ShortcutsGrid from '@/components/ShortcutsGrid';
import RecentSearches from '@/components/RecentSearches';
import { API_BASE } from '@/lib/api';
import { DEFAULT_SETTINGS, loadSettings } from '@/lib/preferences';

export default function HomePage() {
  const [health, setHealth] = useState(null);
  const [settings, setSettings] = useState(DEFAULT_SETTINGS);

  useEffect(() => {
    setSettings(loadSettings());
    const onSettingsChanged = (e) => {
      if (e.detail) setSettings(e.detail);
    };
    window.addEventListener('searchx-settings-changed', onSettingsChanged);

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
      window.removeEventListener('searchx-settings-changed', onSettingsChanged);
    };
  }, []);

  return (
    <div className="flex min-h-screen flex-col bg-paper">
      <SiteHeader />

      <main className="mx-auto flex w-full max-w-4xl flex-1 flex-col justify-center px-5 py-12 sm:px-8 sm:py-16">
        {/* Main Browser-Style Search Hero */}
        <section className="flex flex-col items-center text-center">
          <BrandLogo size="lg" href={null} />

          <h1 className="mt-6 font-serif text-3xl font-normal tracking-[-0.02em] text-ink sm:text-[42px]">
            What are you looking for?
          </h1>
          <p className="mt-2 text-sm text-muted sm:text-[15px]">
            Discover information across the web.
          </p>

          <div className="mt-7 w-full max-w-[640px]">
            <SearchBar autoFocus placeholder="Search indexed pages, topics, or authors" />
          </div>

          {/* Internal Category Navigation Tabs */}
          <div className="mt-4 w-full max-w-[640px] border-b border-rule">
            <CategoryTabs activeCategory="all" centered />
          </div>
        </section>

        {/* Customizable Shortcuts */}
        {settings.showShortcuts && (
          <div className="mt-12">
            <ShortcutsGrid />
          </div>
        )}

        {/* Local Recent Searches */}
        {settings.showRecent && (
          <div className="mt-10">
            <RecentSearches />
          </div>
        )}
      </main>

      {/* Quiet System Status Footer */}
      <footer className="border-t border-rule px-5 py-3.5 sm:px-8">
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
          <span>SearchX · local-first search</span>
        </div>
      </footer>
    </div>
  );
}
