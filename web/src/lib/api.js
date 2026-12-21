export const API_BASE = process.env.NEXT_PUBLIC_API_URL || 'http://localhost:4000';

export function formatMs(val) {
  const n = Number(val);
  if (!Number.isFinite(n)) return '—';
  if (n < 1) return `${n.toFixed(2)} ms`;
  if (n < 100) return `${n.toFixed(1)} ms`;
  return `${Math.round(n)} ms`;
}

export function formatUrlDisplay(rawUrl) {
  try {
    const u = new URL(rawUrl);
    const path = u.pathname === '/' ? '' : u.pathname;
    return `${u.hostname}${path}`;
  } catch {
    return rawUrl;
  }
}
