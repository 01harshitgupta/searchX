#pragma once

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <iomanip>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace searchx {

/**
 * Parsed representation of an HTTP/HTTPS URL (RFC 3986 subset).
 */
struct ParsedUrl {
    std::string scheme;   // lowercased: "http" or "https"
    std::string host;     // lowercased host (no port)
    std::uint16_t port = 0;
    std::string path;     // normalized path starting with '/'
    std::string query;    // optional query string (without leading '?')

    [[nodiscard]] bool is_default_port() const noexcept {
        return (scheme == "http" && port == 80) || (scheme == "https" && port == 443);
    }

    /** Returns "scheme://host[:non-default-port]" for robots.txt & politeness keys. */
    [[nodiscard]] std::string origin() const {
        std::string out = scheme + "://" + host;
        if (!is_default_port()) {
            out += ":" + std::to_string(port);
        }
        return out;
    }

    /** Returns host[:non-default-port] for per-domain rate limiting. */
    [[nodiscard]] std::string host_key() const {
        if (is_default_port()) return host;
        return host + ":" + std::to_string(port);
    }

    /** Returns path[?query] suitable for HTTP request target & robots.txt matching. */
    [[nodiscard]] std::string target() const {
        if (query.empty()) return path;
        return path + "?" + query;
    }

    /** Returns canonical string form (fragments stripped, scheme/host lowercased). */
    [[nodiscard]] std::string to_string() const {
        return origin() + target();
    }
};

/**
 * URL canonicalization, relative resolution, and deterministic content hashing.
 *
 * Why canonicalize?
 *   Without normalization, a crawler treats:
 *     - "HTTPS://Example.COM/page#top"
 *     - "https://example.com:443/a/../page"
 *   as two distinct URLs, wasting bandwidth and polluting PageRank with
 *   duplicate graph nodes.
 */
namespace url {

inline std::string to_lower_ascii(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) {
        out.push_back(static_cast<char>(std::tolower(c)));
    }
    return out;
}

inline std::string trim_ascii(std::string_view s) {
    std::size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) ++start;
    std::size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) --end;
    return std::string(s.substr(start, end - start));
}

/**
 * Resolves "." and ".." path segments per RFC 3986 Section 5.2.4.
 */
inline std::string remove_dot_segments(std::string_view path) {
    const bool leading_slash = !path.empty() && path.front() == '/';
    const bool trailing_slash = path.size() > 1 && path.back() == '/';

    std::vector<std::string_view> stack;
    std::size_t i = 0;
    while (i < path.size()) {
        while (i < path.size() && path[i] == '/') ++i;
        if (i >= path.size()) break;
        std::size_t j = path.find('/', i);
        if (j == std::string_view::npos) j = path.size();
        std::string_view seg = path.substr(i, j - i);
        i = j;

        if (seg == ".") {
            continue;
        } else if (seg == "..") {
            if (!stack.empty()) stack.pop_back();
        } else {
            stack.push_back(seg);
        }
    }

    std::string out = leading_slash ? "/" : "";
    for (std::size_t k = 0; k < stack.size(); ++k) {
        if (k > 0) out.push_back('/');
        out.append(stack[k]);
    }
    if (trailing_slash && (out.empty() || out.back() != '/')) {
        out.push_back('/');
    }
    if (out.empty()) out = "/";
    return out;
}

/**
 * Parses an absolute http:// or https:// URL.
 * Returns std::nullopt for non-HTTP schemes (mailto:, javascript:, tel:, data:, etc.)
 * or malformed URLs.
 */
inline std::optional<ParsedUrl> parse(std::string_view raw) {
    std::string trimmed = trim_ascii(raw);
    if (trimmed.empty()) return std::nullopt;

    // Strip URL fragment (#section) — never sent to server or part of identity.
    if (auto hash_pos = trimmed.find('#'); hash_pos != std::string::npos) {
        trimmed.resize(hash_pos);
    }

    const auto scheme_end = trimmed.find("://");
    if (scheme_end == std::string::npos) return std::nullopt;

    ParsedUrl out;
    out.scheme = to_lower_ascii(std::string_view(trimmed).substr(0, scheme_end));
    if (out.scheme != "http" && out.scheme != "https") return std::nullopt;

    const std::size_t auth_start = scheme_end + 3;
    std::size_t auth_end = trimmed.find_first_of("/?", auth_start);
    if (auth_end == std::string::npos) auth_end = trimmed.size();

    std::string_view authority = std::string_view(trimmed).substr(auth_start, auth_end - auth_start);
    if (authority.empty()) return std::nullopt;

    // Strip optional userinfo@ if present.
    if (auto at_pos = authority.rfind('@'); at_pos != std::string_view::npos) {
        authority = authority.substr(at_pos + 1);
    }

    std::string_view host_part = authority;
    std::uint16_t default_port = (out.scheme == "https") ? 443 : 80;
    out.port = default_port;

    if (!authority.empty() && authority.front() == '[') {
        // IPv6 literal host: [::1]:8080
        const auto close = authority.find(']');
        if (close == std::string_view::npos) return std::nullopt;
        host_part = authority.substr(0, close + 1);
        if (close + 1 < authority.size()) {
            if (authority[close + 1] != ':') return std::nullopt;
            std::string_view port_str = authority.substr(close + 2);
            if (!port_str.empty()) {
                try {
                    unsigned long p = std::stoul(std::string(port_str));
                    if (p == 0 || p > 65535) return std::nullopt;
                    out.port = static_cast<std::uint16_t>(p);
                } catch (...) {
                    return std::nullopt;
                }
            }
        }
    } else if (auto colon = authority.rfind(':'); colon != std::string_view::npos) {
        host_part = authority.substr(0, colon);
        std::string_view port_str = authority.substr(colon + 1);
        if (!port_str.empty()) {
            try {
                unsigned long p = std::stoul(std::string(port_str));
                if (p == 0 || p > 65535) return std::nullopt;
                out.port = static_cast<std::uint16_t>(p);
            } catch (...) {
                return std::nullopt;
            }
        }
    }

    if (host_part.empty()) return std::nullopt;
    out.host = to_lower_ascii(host_part);

    // Parse path and optional query (drop common tracking params & sort canonically for dedup).
    std::string_view rest = std::string_view(trimmed).substr(auth_end);
    if (auto q_pos = rest.find('?'); q_pos != std::string_view::npos) {
        std::string_view raw_path = rest.substr(0, q_pos);
        out.path = raw_path.empty() ? "/" : remove_dot_segments(raw_path);
        std::string_view raw_q = rest.substr(q_pos + 1);
        std::vector<std::string> params;
        std::size_t p = 0;
        while (p < raw_q.size()) {
            std::size_t amp = raw_q.find('&', p);
            if (amp == std::string_view::npos) amp = raw_q.size();
            std::string_view kv = raw_q.substr(p, amp - p);
            p = amp + 1;
            if (kv.empty()) continue;
            const auto eq = kv.find('=');
            const std::string key_l = to_lower_ascii(eq == std::string_view::npos ? kv : kv.substr(0, eq));
            if (key_l.rfind("utm_", 0) == 0 || key_l == "fbclid" || key_l == "gclid" || key_l == "ref") {
                continue;
            }
            params.emplace_back(kv);
        }
        std::sort(params.begin(), params.end());
        for (std::size_t k = 0; k < params.size(); ++k) {
            if (k > 0) out.query.push_back('&');
            out.query.append(params[k]);
        }
    } else {
        out.path = rest.empty() ? "/" : remove_dot_segments(rest);
    }

    if (out.path.empty() || out.path.front() != '/') {
        out.path.insert(out.path.begin(), '/');
    }
    return out;
}

/**
 * Resolves a possibly-relative hyperlink `href` against `base` and returns
 * the canonical absolute HTTP/HTTPS URL, or std::nullopt if non-crawlable.
 */
inline std::optional<ParsedUrl> resolve(const ParsedUrl& base, std::string_view raw_href) {
    std::string href = trim_ascii(raw_href);
    if (href.empty()) return std::nullopt;
    if (href.front() == '#') return std::nullopt; // Same-page anchor only.

    // Strip fragment before checking/resolving.
    if (auto hash_pos = href.find('#'); hash_pos != std::string::npos) {
        href.resize(hash_pos);
    }
    if (href.empty()) return std::nullopt;

    // Protocol-relative URL: //cdn.example.com/page
    if (href.size() >= 2 && href[0] == '/' && href[1] == '/') {
        return parse(base.scheme + ":" + href);
    }

    // Explicit scheme check (RFC 3986: ALPHA *( ALPHA / DIGIT / "+" / "-" / "." ))
    if (auto colon = href.find(':'); colon != std::string::npos) {
        const auto slash = href.find('/');
        const auto qmark = href.find('?');
        if (slash == std::string::npos || colon < slash) {
            if (qmark == std::string::npos || colon < qmark) {
                return parse(href); // Returns nullopt for mailto:, javascript:, etc.
            }
        }
    }

    // Query-only relative URL: ?page=2
    if (href.front() == '?') {
        ParsedUrl out = base;
        out.query = href.substr(1);
        return out;
    }

    // Root-relative URL: /docs/intro
    if (href.front() == '/') {
        return parse(base.origin() + href);
    }

    // Path-relative URL: "next.html" or "../about/"
    std::string base_dir = base.path;
    if (auto slash = base_dir.rfind('/'); slash != std::string::npos) {
        base_dir.resize(slash + 1);
    } else {
        base_dir = "/";
    }
    return parse(base.origin() + base_dir + href);
}

/**
 * Deterministic 64-bit FNV-1a hash formatted as 16 lowercase hex chars.
 * Used for collision-resistant filenames under data/raw/<hash>.html.
 */
inline std::string fnv1a_hex64(std::string_view input) {
    std::uint64_t hash = 14695981039346656037ULL;
    for (unsigned char c : input) {
        hash ^= static_cast<std::uint64_t>(c);
        hash *= 1099511628211ULL;
    }
    std::ostringstream oss;
    oss << std::hex << std::setfill('0') << std::setw(16) << hash;
    return oss.str();
}

} // namespace url
} // namespace searchx
