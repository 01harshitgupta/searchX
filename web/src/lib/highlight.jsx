/**
 * Safe React keyword highlighter (zero dangerouslySetInnerHTML).
 * Splits text by matching query terms (length >= 2) and wraps hits in <mark>.
 */
export function highlightMatches(text, query) {
  if (!text || !query) return text;
  const rawTerms = query
    .trim()
    .split(/\s+/)
    .map((t) => t.replace(/[^a-zA-Z0-9]/g, ''))
    .filter((t) => t.length >= 2);

  if (rawTerms.length === 0) return text;

  // Match exact word or common prefix root (e.g. "changing" matches "change"/"changed")
  const patterns = new Set();
  for (const t of rawTerms) {
    patterns.add(escapeRegex(t));
    if (t.length >= 5) patterns.add(escapeRegex(t.slice(0, 5)));
  }

  const regex = new RegExp(`(${Array.from(patterns).sort((a, b) => b.length - a.length).join('|')})`, 'gi');
  const parts = String(text).split(regex);

  return parts.map((part, idx) =>
    idx % 2 === 1 ? (
      <mark key={idx} className="sx-highlight">
        {part}
      </mark>
    ) : (
      part
    )
  );
}

function escapeRegex(s) {
  return s.replace(/[.*+?^${}()|[\]\\]/g, '\\$&');
}

export function extractDomainAndPath(rawUrl) {
  try {
    const u = new URL(rawUrl);
    return {
      domain: u.hostname,
      path: u.pathname === '/' ? '' : u.pathname + (u.search || ''),
    };
  } catch {
    return { domain: rawUrl, path: '' };
  }
}
