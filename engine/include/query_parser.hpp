#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "tokenizer.hpp"

namespace searchx {

/**
 * Parsed representation of a user search query.
 *
 * Supports:
 *   - Quoted exact phrases:  "deep thoughts" -> phrases = [["deep", "thought"]]
 *   - Free terms:            albert einstein -> terms = ["albert", "einstein"]
 *   - Raw unstemmed tokens:  kept for query-centered snippet windowing.
 */
struct ParsedQuery {
    std::vector<std::string> terms;                   // stemmed non-quoted terms
    std::vector<std::vector<std::string>> phrases;    // stemmed exact phrase token sequences
    std::vector<std::string> raw_terms;               // unstemmed lowercase terms for snippets
};

class QueryParser {
public:
    [[nodiscard]] static ParsedQuery parse(std::string_view input, bool use_stemming = true) {
        ParsedQuery pq;
        std::size_t i = 0;

        while (i < input.size()) {
            const auto quote_start = input.find('"', i);
            if (quote_start == std::string_view::npos) {
                append_free_text(input.substr(i), use_stemming, pq);
                break;
            }
            if (quote_start > i) {
                append_free_text(input.substr(i, quote_start - i), use_stemming, pq);
            }

            const auto quote_end = input.find('"', quote_start + 1);
            if (quote_end == std::string_view::npos) {
                // Unclosed quote: treat remainder as normal free text.
                append_free_text(input.substr(quote_start + 1), use_stemming, pq);
                break;
            }

            const std::string_view phrase_text =
                input.substr(quote_start + 1, quote_end - quote_start - 1);
            // Match the indexing tokenizer's stop-word handling so phrase token
            // offsets align strictly with stored inverted-index `positions`.
            auto raw_phrase = Tokenizer::tokenize_raw(phrase_text, /*drop_stop_words=*/use_stemming);
            if (!raw_phrase.empty()) {
                for (const auto& w : raw_phrase) pq.raw_terms.push_back(w);
                std::vector<std::string> phrase_tokens;
                phrase_tokens.reserve(raw_phrase.size());
                for (const auto& w : raw_phrase) {
                    phrase_tokens.push_back(use_stemming ? Tokenizer::stem_porter(w) : w);
                }
                if (phrase_tokens.size() >= 2) {
                    pq.phrases.push_back(std::move(phrase_tokens));
                } else {
                    pq.terms.push_back(std::move(phrase_tokens[0]));
                }
            }
            i = quote_end + 1;
        }
        return pq;
    }

private:
    static void append_free_text(std::string_view chunk, bool use_stemming, ParsedQuery& pq) {
        auto raw = Tokenizer::tokenize_raw(chunk, /*drop_stop_words=*/use_stemming);
        for (const auto& w : raw) {
            pq.raw_terms.push_back(w);
            pq.terms.push_back(use_stemming ? Tokenizer::stem_porter(w) : w);
        }
    }
};

} // namespace searchx
