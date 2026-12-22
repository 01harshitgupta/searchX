#pragma once

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

#include "url.hpp"

namespace searchx {

/**
 * Structured output of parsing one HTML document.
 */
struct ParsedPage {
    std::string title;
    std::string headings;            // concatenated <h1>..<h6> text for BM25F field weighting
    std::string meta_description;
    std::string text;                // normalized visible body text
    std::vector<std::string> links;  // deduplicated canonical absolute http/https URLs
};

/**
 * Pure-C++20 state-machine HTML parser built from first principles.
 *
 * Why a state machine instead of regex?
 *   Real-world HTML has nested tags, quoted attributes containing '>',
 *   multi-line comments, and raw-text <script>/<style> blocks. A regex breaks
 *   silently on all of these; a linear O(N) character scanner handles them
 *   deterministically without catastrophic backtracking or heap bloat.
 *
 * Extracts:
 *   - <title> text (decoded entities, collapsed whitespace)
 *   - <meta name="description" content="...">
 *   - <base href="..."> (used to resolve relative links)
 *   - Visible body text (skips <script>, <style>, <noscript>, <svg>, comments)
 *   - Outgoing <a href="..."> links (resolved, canonicalized, deduplicated)
 */
class HtmlParser {
public:
    static ParsedPage parse(std::string_view html, const ParsedUrl& page_url) {
        ParsedPage result;
        ParsedUrl base_url = page_url;
        std::unordered_set<std::string> seen_links;

        bool in_title = false;
        bool in_heading = false;
        int skip_depth = 0;           // inside <script>/<style>/<noscript>/<svg>
        std::string skip_tag_name;
        std::string raw_title;
        std::string raw_headings;
        std::string raw_text;
        raw_text.reserve(html.size() / 2);

        std::size_t i = 0;
        while (i < html.size()) {
            // Skip HTML comments <!-- ... -->
            if (skip_depth == 0 && starts_with(html, i, "<!--")) {
                const auto end = html.find("-->", i + 4);
                i = (end == std::string_view::npos) ? html.size() : (end + 3);
                continue;
            }

            if (html[i] == '<') {
                // Inside raw-text tags like <script> or <style>, only match their closing tag.
                if (skip_depth > 0) {
                    const std::string close_pat = "</" + skip_tag_name;
                    if (starts_with_ci(html, i, close_pat)) {
                        std::size_t after = i + close_pat.size();
                        if (after < html.size() &&
                            (html[after] == '>' || std::isspace(static_cast<unsigned char>(html[after])))) {
                            const auto gt = html.find('>', after);
                            skip_depth = 0;
                            skip_tag_name.clear();
                            i = (gt == std::string_view::npos) ? html.size() : (gt + 1);
                            continue;
                        }
                    }
                    ++i;
                    continue;
                }

                // Skip declarations like <!DOCTYPE html> or <?xml ...?>
                if (i + 1 < html.size() && (html[i + 1] == '!' || html[i + 1] == '?')) {
                    const auto gt = find_tag_end(html, i + 2);
                    i = (gt == std::string_view::npos) ? html.size() : (gt + 1);
                    continue;
                }

                const auto gt = find_tag_end(html, i + 1);
                if (gt == std::string_view::npos) break;

                std::string_view inner = html.substr(i + 1, gt - (i + 1));
                i = gt + 1;

                // Parse tag name and closing flag.
                std::size_t p = 0;
                while (p < inner.size() && std::isspace(static_cast<unsigned char>(inner[p]))) ++p;
                bool is_closing = false;
                if (p < inner.size() && inner[p] == '/') {
                    is_closing = true;
                    ++p;
                    while (p < inner.size() && std::isspace(static_cast<unsigned char>(inner[p]))) ++p;
                }

                const std::size_t name_start = p;
                while (p < inner.size() &&
                       (std::isalnum(static_cast<unsigned char>(inner[p])) || inner[p] == '-' || inner[p] == ':')) {
                    ++p;
                }
                const std::string tag = url::to_lower_ascii(inner.substr(name_start, p - name_start));
                if (tag.empty()) continue;

                // Block-level tags insert a space boundary so "Hello</p><p>World" won't merge.
                if (is_block_tag(tag)) {
                    raw_text.push_back(' ');
                }

                const bool is_heading_tag =
                    (tag.size() == 2 && tag[0] == 'h' && tag[1] >= '1' && tag[1] <= '6');

                if (is_closing) {
                    if (tag == "title") in_title = false;
                    else if (is_heading_tag) {
                        in_heading = false;
                        raw_headings.push_back(' ');
                    }
                    continue;
                }

                const bool self_closing = !inner.empty() && inner.back() == '/';
                if (tag == "title") {
                    in_title = true;
                } else if (is_heading_tag && !self_closing) {
                    in_heading = true;
                } else if (!self_closing && (tag == "script" || tag == "style" || tag == "noscript" || tag == "svg")) {
                    skip_depth = 1;
                    skip_tag_name = tag;
                } else if (tag == "a") {
                    const std::string href = extract_attr(inner.substr(p), "href");
                    if (!href.empty()) {
                        const std::string decoded_href = decode_entities(href);
                        if (auto resolved = url::resolve(base_url, decoded_href)) {
                            const std::string canon = resolved->to_string();
                            if (seen_links.insert(canon).second) {
                                result.links.push_back(canon);
                            }
                        }
                    }
                } else if (tag == "base") {
                    const std::string href = extract_attr(inner.substr(p), "href");
                    if (!href.empty()) {
                        if (auto resolved = url::resolve(page_url, decode_entities(href))) {
                            base_url = *resolved;
                        }
                    }
                } else if (tag == "meta" && result.meta_description.empty()) {
                    const std::string name = url::to_lower_ascii(extract_attr(inner.substr(p), "name"));
                    if (name == "description") {
                        const std::string content = extract_attr(inner.substr(p), "content");
                        if (!content.empty()) {
                            result.meta_description = collapse_whitespace(decode_entities(content));
                        }
                    }
                }
                continue;
            }

            if (skip_depth > 0) {
                ++i;
                continue;
            }

            // Accumulate text node up to next '<'.
            const auto next_lt = html.find('<', i);
            const std::size_t end = (next_lt == std::string_view::npos) ? html.size() : next_lt;
            std::string_view chunk = html.substr(i, end - i);
            if (in_title) {
                raw_title.append(chunk);
            } else {
                if (in_heading) raw_headings.append(chunk);
                raw_text.append(chunk);
            }
            i = end;
        }

        result.title = collapse_whitespace(decode_entities(raw_title));
        result.headings = collapse_whitespace(decode_entities(raw_headings));
        result.text = collapse_whitespace(decode_entities(raw_text));
        return result;
    }

    /** Generates a clean snippet up to `max_chars` preferring meta_description when non-empty. */
    static std::string make_snippet(const ParsedPage& page, std::size_t max_chars = 180) {
        const std::string& src = !page.meta_description.empty() ? page.meta_description : page.text;
        if (src.size() <= max_chars) return src;
        std::size_t cut = src.rfind(' ', max_chars);
        if (cut == std::string::npos || cut < max_chars / 2) cut = max_chars;
        return src.substr(0, cut) + "...";
    }

    /** Decodes common named HTML entities and numeric decimal/hex character references. */
    static std::string decode_entities(std::string_view s) {
        std::string out;
        out.reserve(s.size());
        for (std::size_t i = 0; i < s.size(); ++i) {
            if (s[i] == '&') {
                const auto semi = s.find(';', i + 1);
                if (semi != std::string_view::npos && semi - i <= 10) {
                    std::string_view ent = s.substr(i + 1, semi - i - 1);
                    if (ent == "amp") { out.push_back('&'); i = semi; continue; }
                    if (ent == "lt") { out.push_back('<'); i = semi; continue; }
                    if (ent == "gt") { out.push_back('>'); i = semi; continue; }
                    if (ent == "quot") { out.push_back('"'); i = semi; continue; }
                    if (ent == "apos" || ent == "#39") { out.push_back('\''); i = semi; continue; }
                    if (ent == "nbsp") { out.push_back(' '); i = semi; continue; }
                    if (ent.size() >= 2 && ent[0] == '#') {
                        std::uint32_t cp = 0;
                        bool ok = false;
                        if (ent[1] == 'x' || ent[1] == 'X') {
                            ok = parse_int(ent.substr(2), 16, cp);
                        } else {
                            ok = parse_int(ent.substr(1), 10, cp);
                        }
                        if (ok && cp > 0 && cp <= 0x10FFFF) {
                            append_utf8(out, cp);
                            i = semi;
                            continue;
                        }
                    }
                }
            }
            out.push_back(s[i]);
        }
        return out;
    }

private:
    static bool starts_with(std::string_view s, std::size_t pos, std::string_view prefix) {
        return s.size() >= pos + prefix.size() && s.substr(pos, prefix.size()) == prefix;
    }

    static bool starts_with_ci(std::string_view s, std::size_t pos, std::string_view prefix) {
        if (s.size() < pos + prefix.size()) return false;
        for (std::size_t k = 0; k < prefix.size(); ++k) {
            if (std::tolower(static_cast<unsigned char>(s[pos + k])) !=
                std::tolower(static_cast<unsigned char>(prefix[k]))) {
                return false;
            }
        }
        return true;
    }

    static bool is_block_tag(std::string_view tag) {
        static const std::unordered_set<std::string_view> kBlocks = {
            "p", "div", "br", "li", "ul", "ol", "h1", "h2", "h3", "h4", "h5", "h6",
            "article", "section", "header", "footer", "nav", "main", "tr", "td", "th",
            "blockquote", "pre", "title", "aside"
        };
        return kBlocks.find(tag) != kBlocks.end();
    }

    /** Finds '>' while respecting single/double-quoted attribute values. */
    static std::size_t find_tag_end(std::string_view s, std::size_t pos) {
        char quote = '\0';
        for (std::size_t i = pos; i < s.size(); ++i) {
            const char c = s[i];
            if (quote != '\0') {
                if (c == quote) quote = '\0';
            } else {
                if (c == '"' || c == '\'') quote = c;
                else if (c == '>') return i;
            }
        }
        return std::string_view::npos;
    }

    /** Extracts an attribute value case-insensitively (handles double, single, and unquoted). */
    static std::string extract_attr(std::string_view attrs, std::string_view target_name) {
        std::size_t i = 0;
        while (i < attrs.size()) {
            while (i < attrs.size() && (std::isspace(static_cast<unsigned char>(attrs[i])) || attrs[i] == '/')) ++i;
            const std::size_t ns = i;
            while (i < attrs.size() && attrs[i] != '=' &&
                   !std::isspace(static_cast<unsigned char>(attrs[i])) && attrs[i] != '/') {
                ++i;
            }
            const std::string name = url::to_lower_ascii(attrs.substr(ns, i - ns));
            if (name.empty()) break;

            while (i < attrs.size() && std::isspace(static_cast<unsigned char>(attrs[i]))) ++i;
            if (i >= attrs.size() || attrs[i] != '=') {
                continue; // Boolean attribute without value (e.g. "disabled").
            }
            ++i;
            while (i < attrs.size() && std::isspace(static_cast<unsigned char>(attrs[i]))) ++i;

            std::string value;
            if (i < attrs.size() && (attrs[i] == '"' || attrs[i] == '\'')) {
                const char q = attrs[i++];
                const std::size_t vs = i;
                while (i < attrs.size() && attrs[i] != q) ++i;
                value.assign(attrs.substr(vs, i - vs));
                if (i < attrs.size()) ++i;
            } else {
                const std::size_t vs = i;
                while (i < attrs.size() && !std::isspace(static_cast<unsigned char>(attrs[i])) && attrs[i] != '>') ++i;
                value.assign(attrs.substr(vs, i - vs));
            }

            if (name == target_name) return value;
        }
        return {};
    }

    static std::string collapse_whitespace(std::string_view s) {
        std::string out;
        out.reserve(s.size());
        bool prev_space = true; // trims leading whitespace automatically
        for (unsigned char c : s) {
            if (std::isspace(c)) {
                if (!prev_space) {
                    out.push_back(' ');
                    prev_space = true;
                }
            } else {
                out.push_back(static_cast<char>(c));
                prev_space = false;
            }
        }
        if (!out.empty() && out.back() == ' ') out.pop_back();
        return out;
    }

    static bool parse_int(std::string_view s, int base, std::uint32_t& out) {
        if (s.empty()) return false;
        std::uint32_t val = 0;
        for (char c : s) {
            std::uint32_t d = 0;
            if (c >= '0' && c <= '9') d = static_cast<std::uint32_t>(c - '0');
            else if (base == 16 && c >= 'a' && c <= 'f') d = static_cast<std::uint32_t>(10 + c - 'a');
            else if (base == 16 && c >= 'A' && c <= 'F') d = static_cast<std::uint32_t>(10 + c - 'A');
            else return false;
            val = val * static_cast<std::uint32_t>(base) + d;
            if (val > 0x10FFFF) return false;
        }
        out = val;
        return true;
    }

    static void append_utf8(std::string& out, std::uint32_t cp) {
        if (cp <= 0x7F) {
            out.push_back(static_cast<char>(cp));
        } else if (cp <= 0x7FF) {
            out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp <= 0xFFFF) {
            out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else {
            out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }
};

} // namespace searchx
