'use client';

import { useState } from 'react';
import Link from 'next/link';
import { usePathname } from 'next/navigation';
import { Menu, X } from 'lucide-react';
import BrandLogo from '@/components/BrandLogo';

const NAV_ITEMS = [
  { href: '/about', label: 'About' },
  { href: '/features', label: 'How it works' },
  { href: '/docs', label: 'Documentation' },
  { href: '/admin', label: 'Dashboard' },
];

export default function SiteHeader() {
  const pathname = usePathname();
  const [menuOpen, setMenuOpen] = useState(false);

  return (
    <header className="sticky top-0 z-30 border-b border-rule bg-paper">
      <div className="mx-auto flex h-16 max-w-6xl items-center justify-between px-5 sm:px-8">
        <BrandLogo size="sm" />

        <nav aria-label="Primary" className="hidden md:flex items-center gap-7">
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
            href="https://github.com"
            target="_blank"
            rel="noopener noreferrer"
            className="text-[13px] text-muted transition-colors hover:text-ink"
          >
            GitHub
          </a>
        </nav>

        <button
          type="button"
          onClick={() => setMenuOpen((v) => !v)}
          aria-label="Toggle navigation"
          className="inline-flex h-8 w-8 items-center justify-center rounded-[3px] border border-rule bg-surface text-ink md:hidden"
        >
          {menuOpen ? <X className="h-4 w-4" /> : <Menu className="h-4 w-4" />}
        </button>
      </div>

      {menuOpen && (
        <nav
          aria-label="Mobile navigation"
          className="border-t border-rule bg-surface px-5 py-3 md:hidden"
        >
          <div className="flex flex-col divide-y divide-rule/70">
            {NAV_ITEMS.map((item) => {
              const active = pathname === item.href;
              return (
                <Link
                  key={item.href}
                  href={item.href}
                  onClick={() => setMenuOpen(false)}
                  className={`py-2.5 text-sm ${
                    active ? 'font-medium text-accent' : 'text-ink'
                  }`}
                >
                  {item.label}
                </Link>
              );
            })}
            <a
              href="https://github.com"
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
  );
}
