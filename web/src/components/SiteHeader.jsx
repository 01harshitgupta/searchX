'use client';

import { useEffect, useState } from 'react';
import Link from 'next/link';
import { usePathname } from 'next/navigation';
import { Menu, Settings2, X } from 'lucide-react';
import BrandLogo from '@/components/BrandLogo';
import SettingsDrawer from '@/components/SettingsDrawer';
import { applyTheme, DEFAULT_SETTINGS, loadSettings } from '@/lib/preferences';

const NAV_ITEMS = [
  { href: '/about', label: 'About' },
  { href: '/features', label: 'Features' },
  { href: '/docs', label: 'Documentation' },
];

export default function SiteHeader() {
  const pathname = usePathname();
  const [menuOpen, setMenuOpen] = useState(false);
  const [settingsOpen, setSettingsOpen] = useState(false);
  const [settings, setSettings] = useState(DEFAULT_SETTINGS);

  useEffect(() => {
    const initial = loadSettings();
    setSettings(initial);
    applyTheme(initial.theme);

    const onSettingsChanged = (e) => {
      if (e.detail) setSettings(e.detail);
    };
    const mq = window.matchMedia('(prefers-color-scheme: dark)');
    const onSystemTheme = () => {
      const curr = loadSettings();
      if (curr.theme === 'system') applyTheme('system');
    };

    window.addEventListener('searchx-settings-changed', onSettingsChanged);
    mq.addEventListener?.('change', onSystemTheme);
    return () => {
      window.removeEventListener('searchx-settings-changed', onSettingsChanged);
      mq.removeEventListener?.('change', onSystemTheme);
    };
  }, []);

  return (
    <>
      <header className="sticky top-0 z-30 border-b border-rule bg-paper">
        <div className="mx-auto flex h-14 max-w-6xl items-center justify-between px-4 sm:px-8">
          <BrandLogo size="sm" />

          <nav aria-label="Primary" className="hidden md:flex items-center gap-6">
            {NAV_ITEMS.map((item) => {
              const active = pathname === item.href;
              return (
                <Link
                  key={item.href}
                  href={item.href}
                  className={`text-[13px] transition-colors ${
                    active
                      ? 'font-medium text-ink underline decoration-accent decoration-[1.5px] underline-offset-8'
                      : 'text-muted hover:text-ink'
                  }`}
                >
                  {item.label}
                </Link>
              );
            })}
            <a
              href="https://github.com/01harshitgupta/searchX"
              target="_blank"
              rel="noopener noreferrer"
              className="text-[13px] text-muted transition-colors hover:text-ink"
            >
              GitHub
            </a>
            <button
              type="button"
              onClick={() => setSettingsOpen(true)}
              aria-label="Open settings"
              title="Settings"
              className="inline-flex h-8 w-8 items-center justify-center rounded-[3px] border border-rule bg-surface text-muted transition-colors hover:border-ink hover:text-ink"
            >
              <Settings2 className="h-4 w-4" />
            </button>
          </nav>

          <div className="flex items-center gap-2 md:hidden">
            <button
              type="button"
              onClick={() => setSettingsOpen(true)}
              aria-label="Open settings"
              className="inline-flex h-8 w-8 items-center justify-center rounded-[3px] border border-rule bg-surface text-ink"
            >
              <Settings2 className="h-4 w-4" />
            </button>
            <button
              type="button"
              onClick={() => setMenuOpen((v) => !v)}
              aria-label="Toggle navigation"
              className="inline-flex h-8 w-8 items-center justify-center rounded-[3px] border border-rule bg-surface text-ink"
            >
              {menuOpen ? <X className="h-4 w-4" /> : <Menu className="h-4 w-4" />}
            </button>
          </div>
        </div>

        {menuOpen && (
          <nav
            aria-label="Mobile navigation"
            className="border-t border-rule bg-surface px-5 py-3 md:hidden"
          >
            <div className="flex flex-col divide-y divide-rule/70">
              {NAV_ITEMS.map((item) => (
                <Link
                  key={item.href}
                  href={item.href}
                  onClick={() => setMenuOpen(false)}
                  className={`py-2.5 text-sm ${
                    pathname === item.href ? 'font-medium text-accent' : 'text-ink'
                  }`}
                >
                  {item.label}
                </Link>
              ))}
              <Link
                href="/admin"
                onClick={() => setMenuOpen(false)}
                className="py-2.5 text-sm text-ink"
              >
                Dashboard
              </Link>
              <a
                href="https://github.com/01harshitgupta/searchX"
                target="_blank"
                rel="noopener noreferrer"
                className="py-2.5 text-sm text-muted"
              >
                GitHub
              </a>
            </div>
          </nav>
        )}
      </header>

      <SettingsDrawer
        open={settingsOpen}
        onClose={() => setSettingsOpen(false)}
        settings={settings}
        onChange={setSettings}
      />
    </>
  );
}
