/**
 * Browser-local preferences, shortcuts, recent searches, and category config.
 *
 * Designed as a clean storage boundary so a future Chrome New Tab extension
 * can swap `window.localStorage` for `chrome.storage.local` in one file.
 */

export const SETTINGS_KEY = 'searchx-settings';
export const SHORTCUTS_KEY = 'searchx-shortcuts';
export const RECENT_KEY = 'searchx-recent';
export const MAX_RECENT_SEARCHES = 12;

export const CATEGORIES = [
  { id: 'all', label: 'All', supported: true, description: 'Full-text web results from the C++20 BM25F + PageRank index.' },
  { id: 'images', label: 'Images', supported: false, description: 'Image crawling, alt-text indexing, and thumbnail caching are planned for a future crawler module.' },
  { id: 'news', label: 'News', supported: false, description: 'Freshness-weighted article ranking and RSS/feed ingestion are not yet implemented.' },
  { id: 'videos', label: 'Videos', supported: false, description: 'Video metadata extraction and duration/channel indexing are planned for a future phase.' },
  { id: 'documents', label: 'Documents', supported: false, description: 'PDF and standalone document parsing are planned; only crawled HTML pages are indexed today.' },
  { id: 'code', label: 'Code', supported: false, description: 'Repository AST/token-aware code search is planned for a future specialized index.' },
];

export function getCategory(id) {
  const key = String(id || 'all').toLowerCase();
  return CATEGORIES.find((c) => c.id === key) || CATEGORIES[0];
}

export const DEFAULT_SETTINGS = {
  theme: 'light', // 'light' | 'dark' | 'system' (warm ivory editorial is default)
  showShortcuts: true,
  showRecent: true,
  showSuggestions: true,
};

export const DEFAULT_SHORTCUTS = [
  { id: 'default-github', name: 'GitHub', url: 'https://github.com/01harshitgupta/searchX' },
  { id: 'default-wikipedia', name: 'Wikipedia', url: 'https://en.wikipedia.org' },
  { id: 'default-mdn', name: 'MDN Docs', url: 'https://developer.mozilla.org' },
  { id: 'default-hn', name: 'Hacker News', url: 'https://news.ycombinator.com' },
  { id: 'default-quotes', name: 'Quotes', url: 'https://quotes.toscrape.com' },
];

function safeRead(key, fallback) {
  if (typeof window === 'undefined') return fallback;
  try {
    const raw = window.localStorage.getItem(key);
    return raw ? JSON.parse(raw) : fallback;
  } catch {
    return fallback;
  }
}

function safeWrite(key, value) {
  if (typeof window === 'undefined') return;
  try {
    window.localStorage.setItem(key, JSON.stringify(value));
  } catch {
    // Ignore storage quota or privacy-mode errors.
  }
}

export function loadSettings() {
  const saved = safeRead(SETTINGS_KEY, {});
  return { ...DEFAULT_SETTINGS, ...(saved && typeof saved === 'object' ? saved : {}) };
}

export function saveSettings(next) {
  safeWrite(SETTINGS_KEY, next);
  applyTheme(next.theme);
  if (typeof window !== 'undefined') {
    window.dispatchEvent(new CustomEvent('searchx-settings-changed', { detail: next }));
  }
}

export function applyTheme(theme = 'light') {
  if (typeof document === 'undefined') return;
  const prefersDark =
    typeof window !== 'undefined' &&
    window.matchMedia('(prefers-color-scheme: dark)').matches;
  const isDark = theme === 'dark' || (theme === 'system' && prefersDark);
  document.documentElement.classList.toggle('dark', isDark);
}

export function loadShortcuts() {
  const list = safeRead(SHORTCUTS_KEY, null);
  return Array.isArray(list) ? list : DEFAULT_SHORTCUTS;
}

export function saveShortcuts(list) {
  safeWrite(SHORTCUTS_KEY, list);
}

export function loadRecentSearches() {
  const list = safeRead(RECENT_KEY, []);
  return Array.isArray(list) ? list : [];
}

export function recordRecentSearch(query, category = 'all') {
  const q = String(query || '').trim();
  if (!q) return [];
  const current = loadRecentSearches().filter(
    (item) => !(item.query.toLowerCase() === q.toLowerCase() && item.category === category)
  );
  const next = [{ query: q, category, timestamp: Date.now() }, ...current].slice(
    0,
    MAX_RECENT_SEARCHES
  );
  safeWrite(RECENT_KEY, next);
  return next;
}

export function removeRecentSearch(timestamp, query) {
  const next = loadRecentSearches().filter(
    (item) => !(item.timestamp === timestamp && item.query === query)
  );
  safeWrite(RECENT_KEY, next);
  return next;
}

export function clearRecentSearches() {
  safeWrite(RECENT_KEY, []);
  return [];
}

export function normalizeShortcutUrl(raw) {
  const trimmed = String(raw || '').trim();
  if (!trimmed) return null;
  const withScheme = /^https?:\/\//i.test(trimmed) ? trimmed : `https://${trimmed}`;
  try {
    const u = new URL(withScheme);
    if (u.protocol !== 'http:' && u.protocol !== 'https:') return null;
    return u.toString();
  } catch {
    return null;
  }
}

export function getFaviconUrl(rawUrl) {
  try {
    const u = new URL(rawUrl);
    return `${u.origin}/favicon.ico`;
  } catch {
    return '';
  }
}

export function formatRelativeTime(ts) {
  const diffSec = Math.max(0, Math.floor((Date.now() - Number(ts || 0)) / 1000));
  if (diffSec < 60) return 'just now';
  const diffMin = Math.floor(diffSec / 60);
  if (diffMin < 60) return `${diffMin}m ago`;
  const diffHr = Math.floor(diffMin / 60);
  if (diffHr < 24) return `${diffHr}h ago`;
  const diffDay = Math.floor(diffHr / 24);
  if (diffDay < 7) return `${diffDay}d ago`;
  return new Date(ts).toLocaleDateString(undefined, { month: 'short', day: 'numeric' });
}
