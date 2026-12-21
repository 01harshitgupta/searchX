#pragma once

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "url.hpp"

namespace searchx {

/**
 * RFC 9309-inspired robots.txt parser and rule matcher.
 *
 * Matching Algorithm (Longest-Match Precedence):
 *   1. Select the most specific matching User-agent group:
 *        - Exact token match against our bot name (e.g. "searchxbot") beats "*".
 *        - Multiple groups for the same agent are merged.
 *   2. Test every Allow / Disallow pattern against the URL target ("/path?query").
 *        - Patterns support '*' (match any sequence) and trailing '$' (end anchor).
 *        - Among all matching rules, the LONGEST pattern wins (Google/RFC 9309).
 *        - On a length tie, Allow wins over Disallow.
 *        - Empty Disallow ("Disallow:") means allow everything.
 *   3. If no rule matches, crawling is ALLOWED by default.
 */
class RobotsRules {
public:
    struct Rule {
        bool allow = false;
        std::string pattern;
    };

    /** Returns a permissive ruleset (e.g. when robots.txt returns HTTP 404). */
    static RobotsRules allow_all() { return RobotsRules{}; }

    /** Returns a fully restrictive ruleset (e.g. on 5xx / transient error). */
    static RobotsRules disallow_all() {
        RobotsRules r;
        r.rules_.push_back(Rule{false, "/"});
        return r;
    }

    /** Parses raw robots.txt text for the given `user_agent` token (e.g. "SearchXBot"). */
    static RobotsRules parse(std::string_view content, std::string_view user_agent = "SearchXBot") {
        const std::string bot_lower = url::to_lower_ascii(user_agent);

        std::vector<Rule> specific_rules;
        std::vector<Rule> wildcard_rules;
        std::optional<double> specific_delay;
        std::optional<double> wildcard_delay;

        bool seen_directive_after_ua = false;
        bool in_specific_group = false;
        bool in_wildcard_group = false;

        std::size_t pos = 0;
        while (pos <= content.size()) {
            std::size_t nl = content.find('\n', pos);
            std::string_view line = (nl == std::string_view::npos)
                ? content.substr(pos)
                : content.substr(pos, nl - pos);
            pos = (nl == std::string_view::npos) ? (content.size() + 1) : (nl + 1);

            // Strip inline comments (#...) and whitespace.
            if (auto hash = line.find('#'); hash != std::string_view::npos) {
                line = line.substr(0, hash);
            }
            std::string clean = url::trim_ascii(line);
            if (clean.empty()) continue;

            const auto colon = clean.find(':');
            if (colon == std::string::npos) continue;

            const std::string field = url::to_lower_ascii(
                url::trim_ascii(std::string_view(clean).substr(0, colon)));
            const std::string value = url::trim_ascii(
                std::string_view(clean).substr(colon + 1));

            if (field == "user-agent") {
                if (seen_directive_after_ua) {
                    in_specific_group = false;
                    in_wildcard_group = false;
                    seen_directive_after_ua = false;
                }
                const std::string agent = url::to_lower_ascii(value);
                if (agent == "*") {
                    in_wildcard_group = true;
                } else if (!agent.empty() && bot_lower.find(agent) != std::string::npos) {
                    in_specific_group = true;
                }
            } else if (field == "allow" || field == "disallow") {
                seen_directive_after_ua = true;
                if (value.empty()) continue; // Empty Disallow grants all.
                const bool is_allow = (field == "allow");
                if (in_specific_group) {
                    specific_rules.push_back(Rule{is_allow, value});
                } else if (in_wildcard_group) {
                    wildcard_rules.push_back(Rule{is_allow, value});
                }
            } else if (field == "crawl-delay") {
                seen_directive_after_ua = true;
                try {
                    const double delay = std::stod(value);
                    if (delay >= 0.0 && delay <= 60.0) {
                        if (in_specific_group) specific_delay = delay;
                        else if (in_wildcard_group) wildcard_delay = delay;
                    }
                } catch (...) {
                    // Ignore malformed Crawl-delay values safely.
                }
            }
        }

        RobotsRules out;
        if (!specific_rules.empty() || specific_delay.has_value()) {
            out.rules_ = std::move(specific_rules);
            out.crawl_delay_sec_ = specific_delay;
        } else {
            out.rules_ = std::move(wildcard_rules);
            out.crawl_delay_sec_ = wildcard_delay;
        }
        return out;
    }

    /** Returns true if `target` (e.g. "/docs/page?x=1") is permitted by these rules. */
    [[nodiscard]] bool is_allowed(std::string_view target) const {
        const Rule* best = nullptr;
        for (const auto& rule : rules_) {
            if (!pattern_matches(rule.pattern, target)) continue;
            if (!best ||
                rule.pattern.size() > best->pattern.size() ||
                (rule.pattern.size() == best->pattern.size() && rule.allow && !best->allow)) {
                best = &rule;
            }
        }
        return best ? best->allow : true;
    }

    /** Optional Crawl-delay directive in seconds, if specified. */
    [[nodiscard]] std::optional<double> crawl_delay_seconds() const noexcept {
        return crawl_delay_sec_;
    }

private:
    /**
     * Glob matcher for robots.txt patterns supporting '*' (any chars) and
     * trailing '$' (anchor at end of target). Iterative O(P * T) worst-case.
     */
    static bool pattern_matches(std::string_view pattern, std::string_view text) {
        bool end_anchor = false;
        if (!pattern.empty() && pattern.back() == '$') {
            end_anchor = true;
            pattern.remove_suffix(1);
        }

        std::size_t pi = 0;
        std::size_t ti = 0;
        std::size_t star_p = std::string_view::npos;
        std::size_t star_t = 0;

        while (ti < text.size()) {
            if (pi < pattern.size() && pattern[pi] == '*') {
                star_p = pi++;
                star_t = ti;
            } else if (pi < pattern.size() && pattern[pi] == text[ti]) {
                ++pi;
                ++ti;
            } else if (star_p != std::string_view::npos) {
                pi = star_p + 1;
                ti = ++star_t;
            } else {
                // Prefix match succeeded only if we reached the end of an unanchored pattern!
                return !end_anchor && pi == pattern.size();
            }
        }

        while (pi < pattern.size() && pattern[pi] == '*') ++pi;
        return pi == pattern.size();
    }

    std::vector<Rule> rules_;
    std::optional<double> crawl_delay_sec_;
};

} // namespace searchx
