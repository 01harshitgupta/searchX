'use client';

import { useEffect } from 'react';
import Link from 'next/link';
import { Monitor, Moon, Sun, X } from 'lucide-react';
import { saveSettings } from '@/lib/preferences';

const THEME_OPTIONS = [
  { id: 'light', label: 'Light', icon: Sun },
  { id: 'dark', label: 'Dark', icon: Moon },
  { id: 'system', label: 'System', icon: Monitor },
];

export default function SettingsDrawer({ open, onClose, settings, onChange }) {
  useEffect(() => {
    if (!open) return;
    const onKey = (e) => {
      if (e.key === 'Escape') onClose();
    };
    window.addEventListener('keydown', onKey);
    return () => window.removeEventListener('keydown', onKey);
  }, [open, onClose]);

  if (!open) return null;

  const update = (patch) => {
    const next = { ...settings, ...patch };
    onChange(next);
    saveSettings(next);
  };

  return (
    <div className="fixed inset-0 z-50 flex justify-end">
      <div
        onClick={onClose}
        aria-hidden="true"
        className="absolute inset-0 bg-black/30"
      />
      <aside
        role="dialog"
        aria-modal="true"
        aria-label="SearchX Settings"
        className="relative z-10 flex h-full w-full max-w-xs flex-col border-l border-rule bg-surface p-6"
      >
        <div className="flex items-center justify-between border-b border-rule pb-4">
          <div>
            <h2 className="font-serif text-lg font-medium text-ink">Settings</h2>
            <p className="text-[11px] text-muted">Saved locally in this browser.</p>
          </div>
          <button
            type="button"
            onClick={onClose}
            aria-label="Close settings"
            className="rounded-[3px] p-1 text-muted hover:bg-paper hover:text-ink"
          >
            <X className="h-4 w-4" />
          </button>
        </div>

        <div className="flex-1 space-y-6 py-6">
          {/* Theme */}
          <div>
            <p className="mb-2.5 font-mono text-[10.5px] uppercase tracking-[0.14em] text-muted">
              Appearance
            </p>
            <div className="grid grid-cols-3 gap-1.5">
              {THEME_OPTIONS.map(({ id, label, icon: Icon }) => {
                const active = settings.theme === id;
                return (
                  <button
                    key={id}
                    type="button"
                    onClick={() => update({ theme: id })}
                    className={`flex flex-col items-center gap-1.5 rounded-[3px] border py-2.5 text-xs font-medium transition-colors ${
                      active
                        ? 'border-ink bg-ink text-paper'
                        : 'border-rule bg-paper/40 text-muted hover:border-[var(--rule-strong)] hover:text-ink'
                    }`}
                  >
                    <Icon className="h-3.5 w-3.5" />
                    <span>{label}</span>
                  </button>
                );
              })}
            </div>
          </div>

          {/* Toggles */}
          <div className="space-y-4 border-t border-rule pt-5">
            <p className="font-mono text-[10.5px] uppercase tracking-[0.14em] text-muted">
              Homepage Layout
            </p>

            {[
              { key: 'showShortcuts', label: 'Show shortcuts', desc: 'Display customizable website tiles.' },
              { key: 'showRecent', label: 'Show recent searches', desc: 'List local search history below shortcuts.' },
              { key: 'showSuggestions', label: 'Search suggestions', desc: 'Autocomplete & recent query dropdown.' },
            ].map((opt) => (
              <label
                key={opt.key}
                className="flex cursor-pointer items-start justify-between gap-3"
              >
                <div>
                  <div className="text-sm font-medium text-ink">{opt.label}</div>
                  <div className="text-[11.5px] text-muted">{opt.desc}</div>
                </div>
                <input
                  type="checkbox"
                  checked={Boolean(settings[opt.key])}
                  onChange={(e) => update({ [opt.key]: e.target.checked })}
                  className="mt-1 h-4 w-4 accent-accent"
                />
              </label>
            ))}
          </div>
        </div>

        <div className="border-t border-rule pt-4 text-xs">
          <Link
            href="/admin"
            onClick={onClose}
            className="flex items-center justify-between rounded-[3px] border border-rule bg-paper/60 px-3 py-2 font-medium text-ink transition-colors hover:border-ink"
          >
            <span>Open Admin Dashboard</span>
            <span className="font-mono text-[11px] text-muted">&rarr;</span>
          </Link>
        </div>
      </aside>
    </div>
  );
}
