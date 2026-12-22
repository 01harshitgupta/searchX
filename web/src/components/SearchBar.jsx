'use client';

import { useState, useEffect, useRef } from 'react';
import { useRouter } from 'next/navigation';
import { Clock, Loader2, Search, X } from 'lucide-react';
import { API_BASE } from '@/lib/api';
import {
  loadRecentSearches,
  loadSettings,
  recordRecentSearch,
} from '@/lib/preferences';

/**
 * Reusable browser-style search bar with:
 *   - Ctrl+K / Cmd+K focus shortcut
 *   - Debounced AbortController Trie autocomplete (from C++ engine)
 *   - Local recent query suggestions (never sent to remote storage)
 *   - Respects user's `showSuggestions` setting
 */
export default function SearchBar({
  initialValue = '',
  category = 'all',
  compact = false,
  autoFocus = false,
  onSubmitQuery,
  placeholder = 'Search the web or indexed pages…',
}) {
  const router = useRouter();
  const [value, setValue] = useState(initialValue);
  const [acSuggestions, setAcSuggestions] = useState([]);
  const [recentMatches, setRecentMatches] = useState([]);
  const [showSuggestionsPref, setShowSuggestionsPref] = useState(true);
  const [loadingAc, setLoadingAc] = useState(false);
  const [open, setOpen] = useState(false);
  const [activeIndex, setActiveIndex] = useState(-1);
  const containerRef = useRef(null);
  const inputRef = useRef(null);
  const abortRef = useRef(null);

  useEffect(() => {
    setValue(initialValue);
  }, [initialValue]);

  useEffect(() => {
    setShowSuggestionsPref(loadSettings().showSuggestions !== false);
    const onSettingsChanged = (e) => {
      if (e.detail) setShowSuggestionsPref(e.detail.showSuggestions !== false);
    };
    window.addEventListener('searchx-settings-changed', onSettingsChanged);
    return () => window.removeEventListener('searchx-settings-changed', onSettingsChanged);
  }, []);

  useEffect(() => {
    if (autoFocus) {
      inputRef.current?.focus({ preventScroll: true });
    }
  }, [autoFocus]);

  // Global Ctrl+K / Cmd+K shortcut to focus search bar
  useEffect(() => {
    const onKey = (e) => {
      if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === 'k') {
        e.preventDefault();
        inputRef.current?.focus();
        inputRef.current?.select();
        setOpen(true);
      }
    };
    window.addEventListener('keydown', onKey);
    return () => window.removeEventListener('keydown', onKey);
  }, []);

  useEffect(() => {
    const handleOutside = (e) => {
      if (containerRef.current && !containerRef.current.contains(e.target)) {
        setOpen(false);
      }
    };
    document.addEventListener('mousedown', handleOutside);
    return () => document.removeEventListener('mousedown', handleOutside);
  }, []);

  // Update matching recent queries locally
  useEffect(() => {
    if (!open || !showSuggestionsPref) {
      setRecentMatches([]);
      return;
    }
    const q = value.trim().toLowerCase();
    const recents = loadRecentSearches();
    const filtered = q
      ? recents.filter((r) => r.query.toLowerCase().includes(q) && r.query.toLowerCase() !== q)
      : recents;
    setRecentMatches(filtered.slice(0, 3));
  }, [value, open, showSuggestionsPref]);

  // Fetch C++ Trie autocomplete suggestions
  useEffect(() => {
    const trimmed = value.trim();
    const tokens = trimmed.split(/\s+/);
    const lastWord = tokens[tokens.length - 1] || '';

    if (lastWord.length < 2 || !open || !showSuggestionsPref) {
      setAcSuggestions([]);
      setLoadingAc(false);
      return;
    }

    const timer = setTimeout(async () => {
      if (abortRef.current) abortRef.current.abort();
      const controller = new AbortController();
      abortRef.current = controller;
      setLoadingAc(true);

      try {
        const res = await fetch(
          `${API_BASE}/api/autocomplete?prefix=${encodeURIComponent(lastWord)}&k=5`,
          { signal: controller.signal }
        );
        if (!res.ok) return;
        const data = await res.json();
        setAcSuggestions(Array.isArray(data.suggestions) ? data.suggestions : []);
        setActiveIndex(-1);
      } catch (err) {
        if (err.name !== 'AbortError') setAcSuggestions([]);
      } finally {
        if (abortRef.current === controller) setLoadingAc(false);
      }
    }, 120);

    return () => {
      clearTimeout(timer);
      if (abortRef.current) abortRef.current.abort();
    };
  }, [value, open, showSuggestionsPref]);

  // Flatten dropdown items for keyboard navigation
  const combinedItems = [
    ...recentMatches.map((r) => ({ kind: 'recent', label: r.query })),
    ...acSuggestions.map((s) => ({ kind: 'trie', label: s.term, freq: s.frequency })),
  ];

  const submit = (rawQuery) => {
    const q = (rawQuery ?? value).trim();
    if (!q) return;
    recordRecentSearch(q, category);
    setOpen(false);
    if (onSubmitQuery) {
      onSubmitQuery(q);
    } else {
      const qs = new URLSearchParams({ q });
      if (category && category !== 'all') qs.set('category', category);
      router.push(`/search?${qs.toString()}`);
    }
  };

  const applyItem = (item) => {
    if (item.kind === 'recent') {
      setValue(item.label);
      submit(item.label);
      return;
    }
    const parts = value.trim().split(/\s+/);
    parts[parts.length - 1] = item.label;
    const nextQuery = parts.join(' ');
    setValue(nextQuery);
    submit(nextQuery);
  };

  const handleKeyDown = (e) => {
    if (!open || combinedItems.length === 0) {
      if (e.key === 'Enter') {
        e.preventDefault();
        submit();
      }
      return;
    }

    if (e.key === 'ArrowDown') {
      e.preventDefault();
      setActiveIndex((prev) => (prev + 1) % combinedItems.length);
    } else if (e.key === 'ArrowUp') {
      e.preventDefault();
      setActiveIndex((prev) => (prev <= 0 ? combinedItems.length - 1 : prev - 1));
    } else if (e.key === 'Escape') {
      setOpen(false);
    } else if (e.key === 'Enter') {
      e.preventDefault();
      if (activeIndex >= 0 && combinedItems[activeIndex]) {
        applyItem(combinedItems[activeIndex]);
      } else {
        submit();
      }
    }
  };

  return (
    <div ref={containerRef} className="relative w-full">
      <form
        onSubmit={(e) => {
          e.preventDefault();
          submit();
        }}
        className={`flex items-stretch rounded-[3px] border border-rule bg-surface transition-colors focus-within:border-ink ${
          compact ? 'h-10' : 'h-[50px] sm:h-[54px]'
        }`}
      >
        <div className="flex flex-1 items-center gap-3 pl-3.5 pr-2">
          {loadingAc ? (
            <Loader2 className="h-4 w-4 shrink-0 animate-spin text-accent" />
          ) : (
            <Search className="h-4 w-4 shrink-0 text-muted" strokeWidth={1.75} />
          )}
          <input
            ref={inputRef}
            type="text"
            value={value}
            onFocus={() => setOpen(true)}
            onChange={(e) => {
              setValue(e.target.value);
              setOpen(true);
            }}
            onKeyDown={handleKeyDown}
            placeholder={placeholder}
            aria-label="Search query"
            className={`w-full bg-transparent text-ink outline-none placeholder:text-muted/80 ${
              compact ? 'text-sm' : 'text-[15px]'
            }`}
          />
          {!value && !compact && (
            <kbd className="hidden sm:inline-flex shrink-0 items-center rounded-[2px] border border-rule bg-paper px-1.5 py-0.5 font-mono text-[10px] text-muted">
              Ctrl K
            </kbd>
          )}
          {value && (
            <button
              type="button"
              onClick={() => {
                setValue('');
                setAcSuggestions([]);
                inputRef.current?.focus();
              }}
              aria-label="Clear search"
              className="p-1 text-muted transition-colors hover:text-ink"
            >
              <X className="h-3.5 w-3.5" />
            </button>
          )}
        </div>

        <button
          type="submit"
          className={`shrink-0 bg-ink font-sans font-medium text-paper transition-opacity hover:opacity-90 ${
            compact ? 'px-4 text-xs' : 'px-5 sm:px-6 text-[13px]'
          }`}
        >
          Search
        </button>
      </form>

      {open && showSuggestionsPref && combinedItems.length > 0 && (
        <ul
          role="listbox"
          className="absolute left-0 right-0 top-full z-40 mt-1 divide-y divide-rule/70 rounded-[3px] border border-rule bg-surface"
        >
          {combinedItems.map((item, idx) => {
            const active = idx === activeIndex;
            return (
              <li key={`${item.kind}-${item.label}`}>
                <button
                  type="button"
                  onMouseDown={(e) => {
                    e.preventDefault();
                    applyItem(item);
                  }}
                  onMouseEnter={() => setActiveIndex(idx)}
                  className={`flex w-full items-center justify-between px-4 py-2.5 text-left text-sm transition-colors ${
                    active ? 'bg-paper text-ink' : 'text-ink hover:bg-paper/70'
                  }`}
                >
                  <span className="flex min-w-0 items-center gap-3">
                    {item.kind === 'recent' ? (
                      <Clock className={`h-3.5 w-3.5 shrink-0 ${active ? 'text-accent' : 'text-muted'}`} />
                    ) : (
                      <Search className={`h-3.5 w-3.5 shrink-0 ${active ? 'text-accent' : 'text-muted'}`} />
                    )}
                    <span className={`truncate ${active ? 'font-medium' : ''}`}>{item.label}</span>
                  </span>
                  <span className="shrink-0 font-mono text-[10.5px] text-muted">
                    {item.kind === 'recent' ? 'recent' : `${item.freq} refs`}
                  </span>
                </button>
              </li>
            );
          })}
        </ul>
      )}
    </div>
  );
}
