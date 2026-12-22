const crypto = require('crypto');
const dns = require('dns').promises;
const net = require('net');
const { rateLimit } = require('express-rate-limit');
const config = require('../config');

/**
 * Constant-time admin API key check protecting mutating & telemetry routes.
 * Accepts either `X-Admin-Key: <key>` or `Authorization: Bearer <key>`.
 */
function requireAdminAuth(req, res, next) {
  const configured = config.adminApiKey;
  if (!configured || configured === 'CHANGE_ME_ADMIN_KEY') {
    return res.status(503).json({
      error: 'Admin API is locked: set ADMIN_API_KEY in .env before calling admin endpoints.',
    });
  }

  const headerKey = req.get('x-admin-key');
  const authHeader = req.get('authorization') || '';
  const bearer = authHeader.toLowerCase().startsWith('bearer ')
    ? authHeader.slice(7).trim()
    : '';
  const supplied = (headerKey || bearer || '').trim();

  if (!supplied) {
    return res.status(401).json({ error: 'Missing admin API key (X-Admin-Key header).' });
  }

  const a = Buffer.from(supplied, 'utf8');
  const b = Buffer.from(configured, 'utf8');
  if (a.length !== b.length || !crypto.timingSafeEqual(a, b)) {
    return res.status(403).json({ error: 'Invalid admin API key.' });
  }

  return next();
}

function isBlockedIpv4(ip) {
  const parts = ip.split('.').map(Number);
  if (parts.length !== 4 || parts.some((n) => !Number.isInteger(n) || n < 0 || n > 255)) {
    return true;
  }
  const [a, b] = parts;
  if (a === 0 || a === 10 || a === 127) return true;
  if (a === 100 && b >= 64 && b <= 127) return true;
  if (a === 169 && b === 254) return true;
  if (a === 172 && b >= 16 && b <= 31) return true;
  if (a === 192 && b === 168) return true;
  if (a >= 224) return true;
  return false;
}

function isBlockedIp(addr) {
  const version = net.isIP(addr);
  if (version === 4) return isBlockedIpv4(addr);
  if (version === 6) {
    const lower = addr.toLowerCase();
    if (lower === '::' || lower === '::1') return true;
    if (lower.startsWith('::ffff:')) {
      return isBlockedIpv4(lower.slice(7));
    }
    if (lower.startsWith('fc') || lower.startsWith('fd')) return true;
    if (lower.startsWith('fe8') || lower.startsWith('fe9') || lower.startsWith('fea') || lower.startsWith('feb')) return true;
    if (lower.startsWith('ff')) return true;
    return false;
  }
  return true;
}

/**
 * Validates that `rawUrl` is a syntactically valid http(s) URL whose resolved
 * IP address(es) are strictly public (SSRF defense-in-depth before invoking C++).
 */
async function validatePublicSeedUrl(rawUrl) {
  let u;
  try {
    u = new URL(String(rawUrl || '').trim());
  } catch {
    return { ok: false, error: 'Malformed URL.' };
  }
  if (u.protocol !== 'http:' && u.protocol !== 'https:') {
    return { ok: false, error: 'Only http:// and https:// URLs are allowed.' };
  }
  const host = u.hostname.toLowerCase().replace(/^\[|\]$/g, '');
  if (
    !host ||
    host === 'localhost' ||
    host === 'metadata.google.internal' ||
    host.endsWith('.localhost') ||
    host.endsWith('.local') ||
    host.endsWith('.internal')
  ) {
    return { ok: false, error: `Blocked internal hostname: ${host}` };
  }

  try {
    const records = await dns.lookup(host, { all: true });
    if (!records.length) return { ok: false, error: `Host did not resolve: ${host}` };
    for (const r of records) {
      if (isBlockedIp(r.address)) {
        return { ok: false, error: `Blocked private/reserved IP (${r.address}) for ${host}` };
      }
    }
    return { ok: true, url: u.toString() };
  } catch {
    return { ok: false, error: `DNS lookup failed for host: ${host}` };
  }
}

const searchLimiter = rateLimit({
  windowMs: 60 * 1000,
  limit: 90,
  standardHeaders: 'draft-7',
  legacyHeaders: false,
  message: { error: 'Too many search requests. Please wait a moment.' },
});

const autocompleteLimiter = rateLimit({
  windowMs: 60 * 1000,
  limit: 180,
  standardHeaders: 'draft-7',
  legacyHeaders: false,
  message: { error: 'Too many autocomplete requests.' },
});

const adminMutationLimiter = rateLimit({
  windowMs: 60 * 1000,
  limit: 15,
  standardHeaders: 'draft-7',
  legacyHeaders: false,
  message: { error: 'Too many admin operations. Slow down.' },
});

module.exports = {
  requireAdminAuth,
  validatePublicSeedUrl,
  isBlockedIp,
  searchLimiter,
  autocompleteLimiter,
  adminMutationLimiter,
};
