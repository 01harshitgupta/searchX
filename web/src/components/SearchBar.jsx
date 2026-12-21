'use client';

import { useState, useEffect, useRef } from 'react';
import { useRouter } from 'next/navigation';
import { Loader2, Search, X } from 'lucide-react';
import { API_BASE } from '@/lib/api';

/**
 * Editorial search input backed by the C++ Trie autocomplete API.
 * Preserves existing /api/autocomplete contract with 120ms debounce + AbortController.
 */
export default function SearchBar({
  initialValue = '',
  compact = false,
  autoFocus = false,
  onSubmitQuery,
  placeholder = 'Search indexed pages, topics, or authors',
}) {
  const router = useRouter();
  const [value, setValue] = useState(initialValue);
  const [suggestions, setSuggestions] = useState([]);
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
    if (autoFocus) {
      inputRef.current?.focus({ preventScroll: true });
    }
  }, [autoFocus]);

  useEffect(() => {
    const handleOutside = (e) => {
      if (containerRef.current && !containerRef.current.contains(e.target)) {
        setOpen(false);
      }
    };
    document.addEventListener('mousedown', handleOutside);
    return () => document.removeEventListener('mousedown', handleOutside);
  }, []);

  useEffect(() => {
    const trimmed = value.trim();
    const tokens = trimmed.split(/\s+/);
    const lastWord = tokens[tokens.length - 1] || '';

    if (lastWord.length < 2 || !open) {
      setSuggestions([]);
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
          `${API_BASE}/api/autocomplete?prefix=${encodeURIComponent(lastWord)}&k=6`,
          { signal: controller.signal }
        );
        if (!res.ok) return;
        const data = await res.json();
        setSuggestions(Array.isArray(data.suggestions) ? data.suggestions : []);
        setActiveIndex(-1);
      } catch (err) {
        if (err.name !== 'AbortError') setSuggestions([]);
      } finally {
        if (abortRef.current === controller) setLoadingAc(false);
      }
    }, 120);

    return () => {
      clearTimeout(timer);
      if (abortRef.current) abortRef.current.abort();
    };
  }, [value, open]);

  const applySuggestion = (term) => {
    const parts = value.trim().split(/\s+/);
    parts[parts.length - 1] = term;
    const nextQuery = parts.join(' ');
    setValue(nextQuery);
    setOpen(false);
    submit(nextQuery);
  };

  const submit = (rawQuery) => {
    const q = (rawQuery ?? value).trim();
    if (!q) return;
    setOpen(false);
    if (onSubmitQuery) {
      onSubmitQuery(q);
    } else {
      router.push(`/search?q=${encodeURIComponent(q)}`);
    }
  };

  const handleKeyDown = (e) => {
    if (!open || suggestions.length === 0) {
      if (e.key === 'Enter') {
        e.preventDefault();
        submit();
      }
      return;
    }

    if (e.key === 'ArrowDown') {
      e.preventDefault();
      setActiveIndex((prev) => (prev + 1) % suggestions.length);
    } else if (e.key === 'ArrowUp') {
      e.preventDefault();
      setActiveIndex((prev) => (prev <= 0 ? suggestions.length - 1 : prev - 1));
    } else if (e.key === 'Escape') {
      setOpen(false);
    } else if (e.key === 'Enter') {
      e.preventDefault();
      if (activeIndex >= 0 && suggestions[activeIndex]) {
        applySuggestion(suggestions[activeIndex].term);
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
          compact ? 'h-10' : 'h-12 sm:h-[52px]'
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
          {value && (
            <button
              type="button"
              onClick={() => {
                setValue('');
                setSuggestions([]);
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
          className={`shrink-0 bg-ink font-sans font-medium text-white transition-colors hover:bg-[#3A3A3A] ${
            compact ? 'px-4 text-xs' : 'px-6 text-[13px] tracking-[0.01em]'
          }`}
        >
          Search
        </button>
      </form>

      {open && suggestions.length > 0 && (
        <ul
          role="listbox"
          className="absolute left-0 right-0 top-full z-40 mt-1 divide-y divide-rule/70 rounded-[3px] border border-rule bg-surface"
        >
          {suggestions.map((s, idx) => {
            const active = idx === activeIndex;
            return (
              <li key={s.term}>
                <button
                  type="button"
                  onMouseDown={(e) => {
                    e.preventDefault();
                    applySuggestion(s.term);
                  }}
                  onMouseEnter={() => setActiveIndex(idx)}
                  className={`flex w-full items-center justify-between px-4 py-2.5 text-left text-sm transition-colors ${
                    active ? 'bg-paper text-ink' : 'text-ink hover:bg-paper/70'
                  }`}
                >
                  <span className="flex items-center gap-3">
                    <Search className={`h-3.5 w-3.5 ${active ? 'text-accent' : 'text-muted'}`} />
                    <span className={active ? 'font-medium' : ''}>{s.term}</span>
                  </span>
                  <span className="font-mono text-[11px] text-muted">
                    {s.frequency} refs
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
