#pragma once

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <queue>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include "compression.hpp"
#include "query_parser.hpp"
#include "text_utils.hpp"
#include "tokenizer.hpp"
#include "trie.hpp"

namespace searchx {

/**
 * Single posting inside a term's inverted list.
 *
 * `positions` stores 0-based token offsets inside the document's body stream
 * so exact "phrase" queries intersect adjacent offsets in linear time.
 * `title_tf`, `heading_tf`, and `body_tf` enable Okapi BM25F field weighting.
 */
struct Posting {
    std::uint64_t doc_id = 0;
    std::uint32_t term_freq = 0;
    std::vector<std::uint32_t> positions;
    std::uint32_t title_tf = 0;
    std::uint32_t heading_tf = 0;
    std::uint32_t body_tf = 0;
};

/**
 * Document metadata kept alongside the inverted index for BM25/BM25F/PageRank
 * ranking and query-centered snippet generation.
 */
struct DocumentMeta {
    std::uint64_t doc_id = 0;
    std::string url;
    std::string title;
    std::string snippet;
    std::string snippet_source;   // bounded clean body text for query-centered snippets
    std::uint32_t length = 0;     // total indexed token count (|D| for BM25)
    std::uint32_t title_len = 0;
    std::uint32_t heading_len = 0;
    std::uint32_t body_len = 0;
    double pagerank = 0.0;
};

struct BM25FWeights {
    double w_title = 3.0;
    double w_heading = 2.0;
    double w_body = 1.0;
    double b_title = 0.50;
    double b_heading = 0.60;
    double b_body = 0.75;
    double phrase_boost = 0.75;
};

/** Ranked query hit returned by search_bm25f() / search_bm25() / search_baseline(). */
struct QueryResult {
    std::uint64_t doc_id = 0;
    std::string url;
    std::string title;
    std::string snippet;
    double score = 0.0;
    double bm25_score = 0.0;
    double pagerank_score = 0.0;
    std::size_t matched_terms = 0;
    std::size_t matched_phrases = 0;
};

/**
 * Inverted Index (`SRHX` v3 binary format; backwards-compatible with v1 & v2).
 *
 * Supports:
 *   - Okapi BM25 (`search_bm25`) — exact classic single-field scorer.
 *   - Okapi BM25F (`search_bm25f`) — field-weighted title/heading/body scorer
 *     with exact quoted `"phrase"` intersection and query-centered snippets.
 *   - Scale-invariant normalized PageRank fusion.
 *   - Delta-ready sorted posting lists + Windows memory-mapped loading.
 */
class InvertedIndex {
public:
    static constexpr char kMagic[4] = {'S', 'R', 'H', 'X'};
    static constexpr std::uint32_t kFormatVersion = 4; // v4: delta + VarByte postings
    static constexpr std::size_t kMaxSnippetSourceBytes = 4096;

    [[nodiscard]] static std::vector<std::string> tokenize_basic(std::string_view text) {
        return Tokenizer::tokenize_raw(text, /*drop_stop_words=*/false);
    }

    /**
     * Adds a document with pre-tokenized terms (legacy single-field API).
     * Throws std::invalid_argument if `doc_id` already exists.
     */
    void add_document(std::uint64_t doc_id,
                      std::string url,
                      std::string title,
                      std::string snippet,
                      const std::vector<std::string>& tokens,
                      double pagerank = 0.0,
                      const std::vector<std::string>& display_tokens = {}) {
        ensure_unique_doc(doc_id);

        DocumentMeta meta;
        meta.doc_id = doc_id;
        meta.url = std::move(url);
        meta.title = std::move(title);
        meta.snippet = std::move(snippet);
        meta.length = static_cast<std::uint32_t>(tokens.size());
        meta.body_len = meta.length;
        meta.pagerank = pagerank;

        std::unordered_map<std::string, std::vector<std::uint32_t>> local_positions;
        for (std::size_t pos = 0; pos < tokens.size(); ++pos) {
            std::string norm = Trie::normalize_ascii(tokens[pos]);
            if (norm.empty()) continue;
            local_positions[std::move(norm)].push_back(static_cast<std::uint32_t>(pos));
        }

        for (auto& [term, positions] : local_positions) {
            Posting p;
            p.doc_id = doc_id;
            p.term_freq = static_cast<std::uint32_t>(positions.size());
            p.body_tf = p.term_freq;
            p.positions = std::move(positions);
            postings_[term].push_back(std::move(p));
        }

        for (const auto& dt : display_tokens) {
            std::string norm = Trie::normalize_ascii(dt);
            if (!norm.empty()) ++raw_vocab_[std::move(norm)];
        }

        total_tokens_ += meta.length;
        total_body_tokens_ += meta.body_len;
        max_pagerank_ = std::max(max_pagerank_, meta.pagerank);
        documents_.emplace(doc_id, std::move(meta));
    }

    /** Phase 1 convenience overload (unstemmed basic tokens). */
    void add_document_text(std::uint64_t doc_id,
                           std::string url,
                           std::string title,
                           std::string snippet,
                           std::string_view content) {
        add_document(doc_id, std::move(url), std::move(title), std::move(snippet),
                     tokenize_basic(content));
    }

    /** Phase 3 convenience overload: stop-word removal + Porter stemming + raw vocab. */
    void add_document_stemmed(std::uint64_t doc_id,
                              std::string url,
                              std::string title,
                              std::string snippet,
                              std::string_view content,
                              double pagerank = 0.0) {
        const auto raw = Tokenizer::tokenize_raw(content, /*drop_stop_words=*/true);
        std::vector<std::string> stemmed;
        stemmed.reserve(raw.size());
        for (const auto& tok : raw) stemmed.push_back(Tokenizer::stem_porter(tok));
        add_document(doc_id, std::move(url), std::move(title), std::move(snippet),
                     stemmed, pagerank, raw);
    }

    /**
     * Step B (BM25F + Phrase + Snippets) structured field ingestion API.
     * Indexes `title_text`, `headings_text`, and `body_text` separately so BM25F
     * rewards title/heading matches while keeping body `positions` for phrase search.
     */
    void add_document_fields(std::uint64_t doc_id,
                             std::string url,
                             std::string display_title,
                             std::string fallback_snippet,
                             std::string_view title_text,
                             std::string_view headings_text,
                             std::string_view body_text,
                             double pagerank = 0.0) {
        ensure_unique_doc(doc_id);

        const auto title_raw = Tokenizer::tokenize_raw(title_text, /*drop_stop_words=*/true);
        const auto heading_raw = Tokenizer::tokenize_raw(headings_text, /*drop_stop_words=*/true);
        const auto body_raw = Tokenizer::tokenize_raw(body_text, /*drop_stop_words=*/true);

        std::unordered_map<std::string, Posting> local;

        for (const auto& tok : title_raw) {
            const std::string stem = Tokenizer::stem_porter(tok);
            auto& p = local[stem];
            p.doc_id = doc_id;
            ++p.title_tf;
            ++p.term_freq;
            raw_vocab_[tok] += 5; // Title words get a 5x autocomplete salience boost!
        }

        for (const auto& tok : heading_raw) {
            const std::string stem = Tokenizer::stem_porter(tok);
            auto& p = local[stem];
            p.doc_id = doc_id;
            ++p.heading_tf;
            ++p.term_freq;
            raw_vocab_[tok] += 2; // Heading words get a 2x boost.
        }

        for (std::size_t pos = 0; pos < body_raw.size(); ++pos) {
            const std::string stem = Tokenizer::stem_porter(body_raw[pos]);
            auto& p = local[stem];
            p.doc_id = doc_id;
            ++p.body_tf;
            ++p.term_freq;
            p.positions.push_back(static_cast<std::uint32_t>(pos));
            ++raw_vocab_[body_raw[pos]];
        }

        for (auto& [term, posting] : local) {
            postings_[term].push_back(std::move(posting));
        }

        DocumentMeta meta;
        meta.doc_id = doc_id;
        meta.url = std::move(url);
        meta.title = std::move(display_title);
        meta.snippet = std::move(fallback_snippet);
        if (body_text.size() > kMaxSnippetSourceBytes) {
            meta.snippet_source.assign(body_text.substr(0, kMaxSnippetSourceBytes));
        } else {
            meta.snippet_source.assign(body_text);
        }
        meta.title_len = static_cast<std::uint32_t>(title_raw.size());
        meta.heading_len = static_cast<std::uint32_t>(heading_raw.size());
        meta.body_len = static_cast<std::uint32_t>(body_raw.size());
        meta.length = meta.title_len + meta.heading_len + meta.body_len;
        meta.pagerank = pagerank;

        total_tokens_ += meta.length;
        total_title_tokens_ += meta.title_len;
        total_heading_tokens_ += meta.heading_len;
        total_body_tokens_ += meta.body_len;
        max_pagerank_ = std::max(max_pagerank_, meta.pagerank);
        documents_.emplace(doc_id, std::move(meta));
    }

    void set_pagerank(std::uint64_t doc_id, double score) {
        if (auto it = documents_.find(doc_id); it != documents_.end()) {
            it->second.pagerank = score;
            max_pagerank_ = std::max(max_pagerank_, score);
        }
    }

    [[nodiscard]] double max_pagerank() const noexcept { return max_pagerank_; }

    /**
     * Populates a Trie with display vocabulary plus optional real query-log boosts
     * (from PostgreSQL `search_analytics`).
     */
    void populate_trie(Trie& trie,
                       const std::unordered_map<std::string, std::uint64_t>& query_boosts = {}) const {
        if (!raw_vocab_.empty()) {
            for (const auto& [word, freq] : raw_vocab_) {
                trie.insert(word, freq > 0 ? freq : 1);
            }
        } else {
            for (const auto& [term, list] : postings_) {
                std::uint64_t total_tf = 0;
                for (const auto& p : list) total_tf += p.term_freq;
                trie.insert(term, total_tf > 0 ? total_tf : 1);
            }
        }
        for (const auto& [qword, qcount] : query_boosts) {
            trie.insert(qword, qcount * 10);
        }
    }

    [[nodiscard]] const std::vector<Posting>* get_postings(std::string_view term) const {
        auto it = postings_.find(Trie::normalize_ascii(term));
        return (it != postings_.end()) ? &it->second : nullptr;
    }

    [[nodiscard]] const DocumentMeta* get_document(std::uint64_t doc_id) const {
        auto it = documents_.find(doc_id);
        return (it != documents_.end()) ? &it->second : nullptr;
    }

    [[nodiscard]] bool empty() const noexcept { return documents_.empty(); }
    [[nodiscard]] std::size_t doc_count() const noexcept { return documents_.size(); }
    [[nodiscard]] std::size_t term_count() const noexcept { return postings_.size(); }
    [[nodiscard]] std::size_t vocab_count() const noexcept { return raw_vocab_.size(); }
    [[nodiscard]] std::uint64_t total_tokens() const noexcept { return total_tokens_; }

    [[nodiscard]] double avg_doc_length() const noexcept {
        return documents_.empty() ? 0.0 : static_cast<double>(total_tokens_) / static_cast<double>(documents_.size());
    }

    [[nodiscard]] double avg_title_length() const noexcept {
        return documents_.empty() ? 1.0 : std::max(1.0, static_cast<double>(total_title_tokens_) / static_cast<double>(documents_.size()));
    }

    [[nodiscard]] double avg_heading_length() const noexcept {
        return documents_.empty() ? 1.0 : std::max(1.0, static_cast<double>(total_heading_tokens_) / static_cast<double>(documents_.size()));
    }

    [[nodiscard]] double avg_body_length() const noexcept {
        return documents_.empty() ? 1.0 : std::max(1.0, static_cast<double>(total_body_tokens_) / static_cast<double>(documents_.size()));
    }

    /**
     * Builds a query-centered snippet window (~max_chars) highlighting the
     * densest region of matching query terms inside `doc.snippet_source`.
     */
    [[nodiscard]] static std::string make_query_snippet(const DocumentMeta& doc,
                                                        const std::vector<std::string>& raw_terms,
                                                        std::size_t max_chars = 190) {
        const std::string& src = doc.snippet_source;
        if (src.empty() || raw_terms.empty()) return doc.snippet;

        // Build lowercase copy for fast substring search.
        const std::string lower = text::to_lower_ascii(src);

        std::size_t best_pos = std::string::npos;
        int best_score = 0;

        // Probe around occurrences of each query term and score density in [pos - 50, pos + max_chars - 50].
        for (const auto& raw : raw_terms) {
            if (raw.size() < 2) continue;
            const std::string needle = text::to_lower_ascii(raw);
            std::size_t found = lower.find(needle);
            int probes = 0;
            while (found != std::string::npos && probes < 6) {
                ++probes;
                const std::size_t win_start = (found > 50) ? (found - 50) : 0;
                const std::size_t win_end = std::min(lower.size(), win_start + max_chars);
                const std::string_view window(lower.data() + win_start, win_end - win_start);

                int score = 0;
                for (const auto& t : raw_terms) {
                    if (t.size() >= 2 && window.find(text::to_lower_ascii(t)) != std::string_view::npos) {
                        score += 2;
                    }
                }
                if (score > best_score) {
                    best_score = score;
                    best_pos = win_start;
                }
                found = lower.find(needle, found + needle.size());
            }
        }

        if (best_pos == std::string::npos) return doc.snippet;

        // Snap start forward to a word boundary when cutting mid-text.
        std::size_t start = best_pos;
        if (start > 0) {
            const auto sp = src.find(' ', start);
            if (sp != std::string::npos && sp < start + 24) start = sp + 1;
        }
        std::size_t end = std::min(src.size(), start + max_chars);
        if (end < src.size()) {
            const auto sp = src.rfind(' ', end);
            if (sp != std::string::npos && sp > start + max_chars / 2) end = sp;
        }

        std::string out;
        if (start > 0) out += "...";
        out.append(src.data() + start, end - start);
        if (end < src.size()) out += "...";
        return out;
    }

    /**
     * Exact quoted phrase matcher using sorted positional postings.
     * Returns map of `doc_id -> number of exact phrase occurrences`.
     *
     * Complexity: O(sum of posting positions for phrase tokens).
     */
    [[nodiscard]] std::unordered_map<std::uint64_t, std::size_t> match_phrase(
        const std::vector<std::string>& phrase_tokens) const {
        if (phrase_tokens.empty()) return {};
        auto first_it = postings_.find(phrase_tokens[0]);
        if (first_it == postings_.end()) return {};

        // Index first token's postings by doc_id -> candidate start positions.
        std::unordered_map<std::uint64_t, std::vector<std::uint32_t>> active;
        for (const auto& p : first_it->second) {
            if (!p.positions.empty()) {
                active.emplace(p.doc_id, p.positions);
            }
        }

        // Advance each step keeping only positions `pos` where `pos + 1` exists in next token.
        for (std::size_t step = 1; step < phrase_tokens.size() && !active.empty(); ++step) {
            auto next_it = postings_.find(phrase_tokens[step]);
            if (next_it == postings_.end()) return {};

            std::unordered_map<std::uint64_t, const std::vector<std::uint32_t>*> next_map;
            for (const auto& p : next_it->second) {
                next_map.emplace(p.doc_id, &p.positions);
            }

            std::unordered_map<std::uint64_t, std::vector<std::uint32_t>> updated;
            for (const auto& [doc_id, prev_positions] : active) {
                auto nm = next_map.find(doc_id);
                if (nm == next_map.end()) continue;
                const auto& curr_positions = *nm->second;

                // Two-pointer linear intersection for `curr == prev + 1`.
                std::vector<std::uint32_t> matched;
                std::size_t i = 0, j = 0;
                while (i < prev_positions.size() && j < curr_positions.size()) {
                    const std::uint32_t target = prev_positions[i] + 1;
                    if (curr_positions[j] < target) {
                        ++j;
                    } else if (curr_positions[j] > target) {
                        ++i;
                    } else {
                        matched.push_back(target);
                        ++i;
                        ++j;
                    }
                }
                if (!matched.empty()) {
                    updated.emplace(doc_id, std::move(matched));
                }
            }
            active = std::move(updated);
        }

        std::unordered_map<std::uint64_t, std::size_t> counts;
        for (const auto& [doc_id, pos_list] : active) {
            counts.emplace(doc_id, pos_list.size());
        }
        return counts;
    }

    /**
     * Step B BM25F + exact `"phrase"` search + query-centered snippets + PageRank fusion.
     */
    [[nodiscard]] std::vector<QueryResult> search_bm25f(std::string_view query,
                                                        std::size_t top_k = 10,
                                                        double k1 = 1.5,
                                                        double pagerank_weight = 0.35,
                                                        bool use_stemming = true,
                                                        const BM25FWeights& w = {}) const {
        if (documents_.empty() || top_k == 0) return {};

        const ParsedQuery pq = QueryParser::parse(query, use_stemming);
        if (pq.terms.empty() && pq.phrases.empty()) return {};

        // 1. Evaluate all quoted exact phrases (AND semantics across phrases).
        bool has_phrases = !pq.phrases.empty();
        std::unordered_map<std::uint64_t, std::size_t> phrase_matches;
        if (has_phrases) {
            for (std::size_t pi = 0; pi < pq.phrases.size(); ++pi) {
                auto hits = match_phrase(pq.phrases[pi]);
                if (hits.empty()) return {};
                if (pi == 0) {
                    phrase_matches = std::move(hits);
                } else {
                    std::unordered_map<std::uint64_t, std::size_t> inter;
                    for (const auto& [doc_id, cnt] : phrase_matches) {
                        if (auto it = hits.find(doc_id); it != hits.end()) {
                            inter.emplace(doc_id, cnt + it->second);
                        }
                    }
                    phrase_matches = std::move(inter);
                    if (phrase_matches.empty()) return {};
                }
            }
        }

        // Collect deduplicated scoring terms (free terms + phrase tokens).
        std::unordered_set<std::string> seen;
        std::vector<std::string> scoring_terms;
        for (const auto& t : pq.terms) {
            if (seen.insert(t).second) scoring_terms.push_back(t);
        }
        for (const auto& ph : pq.phrases) {
            for (const auto& t : ph) {
                if (seen.insert(t).second) scoring_terms.push_back(t);
            }
        }

        struct Accum {
            double bm25 = 0.0;
            std::size_t matched_terms = 0;
            std::size_t matched_phrases = 0;
        };
        std::unordered_map<std::uint64_t, Accum> scores;

        const double N = static_cast<double>(documents_.size());
        const double avg_t = avg_title_length();
        const double avg_h = avg_heading_length();
        const double avg_b = avg_body_length();

        for (const auto& term : scoring_terms) {
            auto it = postings_.find(term);
            if (it == postings_.end()) continue;

            const double df = static_cast<double>(it->second.size());
            const double idf = std::log(1.0 + (N - df + 0.5) / (df + 0.5));

            for (const auto& p : it->second) {
                if (has_phrases && phrase_matches.find(p.doc_id) == phrase_matches.end()) {
                    continue;
                }
                const auto& meta = documents_.at(p.doc_id);

                double pseudo_tf = 0.0;
                if (p.title_tf > 0) {
                    const double b_norm = 1.0 - w.b_title + w.b_title * (static_cast<double>(meta.title_len) / avg_t);
                    pseudo_tf += w.w_title * (static_cast<double>(p.title_tf) / std::max(0.25, b_norm));
                }
                if (p.heading_tf > 0) {
                    const double b_norm = 1.0 - w.b_heading + w.b_heading * (static_cast<double>(meta.heading_len) / avg_h);
                    pseudo_tf += w.w_heading * (static_cast<double>(p.heading_tf) / std::max(0.25, b_norm));
                }
                const std::uint32_t eff_body_tf = (p.title_tf == 0 && p.heading_tf == 0 && p.body_tf == 0)
                    ? p.term_freq : p.body_tf;
                if (eff_body_tf > 0) {
                    const double dl_b = static_cast<double>(meta.body_len > 0 ? meta.body_len : meta.length);
                    const double b_norm = 1.0 - w.b_body + w.b_body * (dl_b / avg_b);
                    pseudo_tf += w.w_body * (static_cast<double>(eff_body_tf) / std::max(0.25, b_norm));
                }

                const double term_score = idf * ((pseudo_tf * (k1 + 1.0)) / (pseudo_tf + k1));
                auto& acc = scores[p.doc_id];
                acc.bm25 += term_score;
                ++acc.matched_terms;
            }
        }

        if (scores.empty()) return {};

        auto is_better = [](const QueryResult& a, const QueryResult& b) {
            if (a.score != b.score) return a.score > b.score;
            if (a.matched_phrases != b.matched_phrases) return a.matched_phrases > b.matched_phrases;
            if (a.matched_terms != b.matched_terms) return a.matched_terms > b.matched_terms;
            return a.doc_id < b.doc_id;
        };
        std::priority_queue<QueryResult, std::vector<QueryResult>, decltype(is_better)>
            min_heap(is_better);

        for (auto& [doc_id, acc] : scores) {
            const auto& meta = documents_.at(doc_id);
            if (auto pit = phrase_matches.find(doc_id); pit != phrase_matches.end()) {
                acc.matched_phrases = pit->second;
            }
            const double norm_pr = (max_pagerank_ > 1e-12) ? (meta.pagerank / max_pagerank_) : 0.0;
            const double phrase_bonus = w.phrase_boost * std::log1p(static_cast<double>(acc.matched_phrases));
            const double final_score = acc.bm25 + phrase_bonus + pagerank_weight * norm_pr;

            QueryResult candidate{
                meta.doc_id, meta.url, meta.title,
                make_query_snippet(meta, pq.raw_terms),
                final_score, acc.bm25, meta.pagerank, acc.matched_terms, acc.matched_phrases
            };
            if (min_heap.size() < top_k) {
                min_heap.push(std::move(candidate));
            } else if (is_better(candidate, min_heap.top())) {
                min_heap.pop();
                min_heap.push(std::move(candidate));
            }
        }

        return drain_heap(min_heap);
    }

    /** Classic single-field Okapi BM25 scorer (preserved for Phase 3 closed-form tests). */
    [[nodiscard]] std::vector<QueryResult> search_bm25(std::string_view query,
                                                       std::size_t top_k = 10,
                                                       double k1 = 1.5,
                                                       double b = 0.75,
                                                       double pagerank_weight = 0.0,
                                                       bool use_stemming = true) const {
        if (documents_.empty() || top_k == 0) return {};
        const auto raw_terms = use_stemming ? Tokenizer::tokenize_and_stem(query) : tokenize_basic(query);
        if (raw_terms.empty()) return {};

        const double N = static_cast<double>(documents_.size());
        const double avgdl = std::max(1.0, avg_doc_length());

        return rank_terms(raw_terms, top_k, pagerank_weight,
                          [&](const Posting& p, const DocumentMeta& meta, double idf) {
                              const double tf = static_cast<double>(p.term_freq);
                              const double dl = static_cast<double>(meta.length);
                              const double denom = tf + k1 * (1.0 - b + b * (dl / avgdl));
                              return idf * ((tf * (k1 + 1.0)) / denom);
                          },
                          N);
    }

    /** Phase 1 baseline IDF-weighted log-TF scorer. */
    [[nodiscard]] std::vector<QueryResult> search_baseline(std::string_view query,
                                                           std::size_t top_k = 10) const {
        if (documents_.empty() || top_k == 0) return {};
        const auto raw_terms = tokenize_basic(query);
        if (raw_terms.empty()) return {};
        return rank_terms(raw_terms, top_k, 0.0,
                          [](const Posting& p, const DocumentMeta&, double idf) {
                              return idf * (1.0 + std::log(static_cast<double>(p.term_freq)));
                          },
                          static_cast<double>(documents_.size()));
    }

    /**
     * Merges another InvertedIndex segment into this one cleanly.
     * Existing `doc_id`s take precedence (idempotent merge semantics).
     */
    std::size_t merge_from(const InvertedIndex& other) {
        std::unordered_set<std::uint64_t> added_docs;
        for (const auto& [doc_id, meta] : other.documents_) {
            if (documents_.find(doc_id) != documents_.end()) continue;
            documents_.emplace(doc_id, meta);
            added_docs.insert(doc_id);
            total_tokens_ += meta.length;
            total_title_tokens_ += meta.title_len;
            total_heading_tokens_ += meta.heading_len;
            total_body_tokens_ += meta.body_len;
            max_pagerank_ = std::max(max_pagerank_, meta.pagerank);
        }
        if (added_docs.empty()) return 0;

        for (const auto& [term, list] : other.postings_) {
            auto& dst = postings_[term];
            for (const auto& p : list) {
                if (added_docs.find(p.doc_id) != added_docs.end()) {
                    dst.push_back(p);
                }
            }
            std::sort(dst.begin(), dst.end(),
                      [](const Posting& a, const Posting& b) { return a.doc_id < b.doc_id; });
        }
        for (const auto& [word, freq] : other.raw_vocab_) {
            raw_vocab_[word] += freq;
        }
        return added_docs.size();
    }

    /** Serializes the index to disk in SearchX binary format (`SRHX` v4, delta+VarByte). */
    void save_binary(const std::filesystem::path& path) const {
        if (path.has_parent_path()) {
            std::filesystem::create_directories(path.parent_path());
        }
        // Write to a sibling temp file then atomically rename so crashes never corrupt main.srhx.
        const std::filesystem::path tmp_path = path.string() + ".tmp";
        std::ofstream out(tmp_path, std::ios::binary | std::ios::trunc);
        if (!out) {
            throw std::runtime_error("Failed to open index file for writing: " + tmp_path.string());
        }

        out.write(kMagic, sizeof(kMagic));
        write_pod(out, kFormatVersion);
        write_pod(out, static_cast<std::uint64_t>(documents_.size()));
        write_pod(out, static_cast<std::uint64_t>(postings_.size()));
        write_pod(out, static_cast<std::uint64_t>(raw_vocab_.size()));

        for (const auto& [doc_id, meta] : documents_) {
            (void)doc_id;
            write_pod(out, meta.doc_id);
            codec::write_varint(out, meta.length);
            codec::write_varint(out, meta.title_len);
            codec::write_varint(out, meta.heading_len);
            codec::write_varint(out, meta.body_len);
            write_pod(out, meta.pagerank);
            write_string(out, meta.url);
            write_string(out, meta.title);
            write_string(out, meta.snippet);
            write_string(out, meta.snippet_source);
        }

        for (const auto& [term, list] : postings_) {
            write_string(out, term);
            codec::write_varint(out, list.size());

            // Sort postings by doc_id so delta gaps are strictly non-negative.
            std::vector<const Posting*> sorted;
            sorted.reserve(list.size());
            for (const auto& p : list) sorted.push_back(&p);
            std::sort(sorted.begin(), sorted.end(),
                      [](const Posting* a, const Posting* b) { return a->doc_id < b->doc_id; });

            std::uint64_t prev_doc_id = 0;
            for (const Posting* p : sorted) {
                const std::uint64_t gap = p->doc_id - prev_doc_id;
                prev_doc_id = p->doc_id;
                codec::write_varint(out, gap);
                codec::write_varint(out, p->term_freq);
                codec::write_varint(out, p->title_tf);
                codec::write_varint(out, p->heading_tf);
                codec::write_varint(out, p->body_tf);
                codec::write_delta_positions(out, p->positions);
            }
        }

        for (const auto& [word, freq] : raw_vocab_) {
            write_string(out, word);
            codec::write_varint(out, freq);
        }

        out.flush();
        if (!out) {
            out.close();
            std::error_code ec;
            std::filesystem::remove(tmp_path, ec);
            throw std::runtime_error("Write error while saving index file: " + path.string());
        }
        out.close();

        std::error_code ec;
        std::filesystem::remove(path, ec); // Windows rename fails if target exists.
        std::filesystem::rename(tmp_path, path);
    }

    /** Loads `SRHX` v1, v2, v3, or v4 (delta+VarByte) cleanly. */
    static InvertedIndex deserialize_buffer(const char* data, std::size_t size,
                                            const std::string& label = "<buffer>") {
        Cursor c{data, size, 0};
        if (c.remaining() < 4 || std::memcmp(c.ptr(), kMagic, 4) != 0) {
            throw std::runtime_error("Invalid index magic header: " + label);
        }
        c.pos += 4;

        std::uint32_t version = 0;
        std::uint64_t doc_count = 0, term_count = 0, vocab_count = 0;
        c.read_pod(version);
        if (version < 1 || version > 4) {
            throw std::runtime_error("Unsupported index format version: " + std::to_string(version));
        }
        c.read_pod(doc_count);
        c.read_pod(term_count);
        if (version >= 2) c.read_pod(vocab_count);

        InvertedIndex idx;
        idx.documents_.reserve(static_cast<std::size_t>(doc_count));
        for (std::uint64_t i = 0; i < doc_count; ++i) {
            DocumentMeta meta;
            c.read_pod(meta.doc_id);
            if (version >= 4) {
                meta.length = static_cast<std::uint32_t>(codec::read_varint(c.data, c.size, c.pos));
                meta.title_len = static_cast<std::uint32_t>(codec::read_varint(c.data, c.size, c.pos));
                meta.heading_len = static_cast<std::uint32_t>(codec::read_varint(c.data, c.size, c.pos));
                meta.body_len = static_cast<std::uint32_t>(codec::read_varint(c.data, c.size, c.pos));
            } else {
                c.read_pod(meta.length);
                if (version >= 3) {
                    c.read_pod(meta.title_len);
                    c.read_pod(meta.heading_len);
                    c.read_pod(meta.body_len);
                } else {
                    meta.body_len = meta.length;
                }
            }
            c.read_pod(meta.pagerank);
            meta.url = c.read_string();
            meta.title = c.read_string();
            meta.snippet = c.read_string();
            if (version >= 3) meta.snippet_source = c.read_string();

            idx.total_tokens_ += meta.length;
            idx.total_title_tokens_ += meta.title_len;
            idx.total_heading_tokens_ += meta.heading_len;
            idx.total_body_tokens_ += meta.body_len;
            idx.max_pagerank_ = std::max(idx.max_pagerank_, meta.pagerank);
            idx.documents_.emplace(meta.doc_id, std::move(meta));
        }

        idx.postings_.reserve(static_cast<std::size_t>(term_count));
        for (std::uint64_t i = 0; i < term_count; ++i) {
            std::string term = c.read_string();
            std::uint64_t posting_count = 0;
            if (version >= 4) posting_count = codec::read_varint(c.data, c.size, c.pos);
            else c.read_pod(posting_count);

            std::vector<Posting> list;
            list.reserve(static_cast<std::size_t>(posting_count));
            std::uint64_t prev_doc_id = 0;
            for (std::uint64_t j = 0; j < posting_count; ++j) {
                Posting p;
                if (version >= 4) {
                    prev_doc_id += codec::read_varint(c.data, c.size, c.pos);
                    p.doc_id = prev_doc_id;
                    p.term_freq = static_cast<std::uint32_t>(codec::read_varint(c.data, c.size, c.pos));
                    p.title_tf = static_cast<std::uint32_t>(codec::read_varint(c.data, c.size, c.pos));
                    p.heading_tf = static_cast<std::uint32_t>(codec::read_varint(c.data, c.size, c.pos));
                    p.body_tf = static_cast<std::uint32_t>(codec::read_varint(c.data, c.size, c.pos));
                    p.positions = codec::read_delta_positions(c.data, c.size, c.pos);
                } else {
                    std::uint32_t pos_count = 0;
                    c.read_pod(p.doc_id);
                    c.read_pod(p.term_freq);
                    if (version >= 3) {
                        c.read_pod(p.title_tf);
                        c.read_pod(p.heading_tf);
                        c.read_pod(p.body_tf);
                    } else {
                        p.body_tf = p.term_freq;
                    }
                    c.read_pod(pos_count);
                    if (static_cast<std::size_t>(pos_count) * sizeof(std::uint32_t) > c.remaining()) {
                        throw std::runtime_error("Corrupt binary index: positions overflow buffer.");
                    }
                    p.positions.resize(pos_count);
                    if (pos_count > 0) {
                        const std::size_t bytes = static_cast<std::size_t>(pos_count) * sizeof(std::uint32_t);
                        std::memcpy(p.positions.data(), c.ptr(), bytes);
                        c.pos += bytes;
                    }
                }
                list.push_back(std::move(p));
            }
            idx.postings_.emplace(std::move(term), std::move(list));
        }

        if (version >= 2) {
            idx.raw_vocab_.reserve(static_cast<std::size_t>(vocab_count));
            for (std::uint64_t i = 0; i < vocab_count; ++i) {
                std::string word = c.read_string();
                std::uint64_t freq = 0;
                if (version >= 4) freq = codec::read_varint(c.data, c.size, c.pos);
                else c.read_pod(freq);
                idx.raw_vocab_.emplace(std::move(word), freq);
            }
        }

        return idx;
    }

    static InvertedIndex load_binary_mmap(const std::filesystem::path& path) {
#ifdef _WIN32
        HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ,
                                  nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) {
            throw std::runtime_error("Failed to open index file for mmap: " + path.string());
        }
        struct FileGuard {
            HANDLE h;
            ~FileGuard() { if (h != INVALID_HANDLE_VALUE) CloseHandle(h); }
        } fg{file};

        LARGE_INTEGER fsize{};
        if (!GetFileSizeEx(file, &fsize) || fsize.QuadPart <= 0) {
            throw std::runtime_error("Index file is empty or unreadable: " + path.string());
        }
        HANDLE mapping = CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr);
        if (!mapping) return load_binary(path);
        struct MapGuard { HANDLE h; ~MapGuard() { if (h) CloseHandle(h); } } mg{mapping};

        const void* view = MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0);
        if (!view) return load_binary(path);
        struct ViewGuard { const void* v; ~ViewGuard() { if (v) UnmapViewOfFile(v); } } vg{view};

        return deserialize_buffer(static_cast<const char*>(view),
                                  static_cast<std::size_t>(fsize.QuadPart),
                                  path.string());
#else
        return load_binary(path);
#endif
    }

    static InvertedIndex load_binary(const std::filesystem::path& path) {
        std::ifstream in(path, std::ios::binary | std::ios::ate);
        if (!in) throw std::runtime_error("Failed to open index file for reading: " + path.string());
        const auto end_pos = in.tellg();
        if (end_pos <= 0) throw std::runtime_error("Index file is empty: " + path.string());
        in.seekg(0, std::ios::beg);
        std::vector<char> buf(static_cast<std::size_t>(end_pos));
        if (!in.read(buf.data(), static_cast<std::streamsize>(buf.size()))) {
            throw std::runtime_error("Failed to read index file: " + path.string());
        }
        return deserialize_buffer(buf.data(), buf.size(), path.string());
    }

private:
    static constexpr std::uint32_t kMaxStringBytes = 64u * 1024u * 1024u;

    void ensure_unique_doc(std::uint64_t doc_id) const {
        if (documents_.find(doc_id) != documents_.end()) {
            throw std::invalid_argument("Duplicate doc_id in InvertedIndex: " + std::to_string(doc_id));
        }
    }

    template <typename Heap>
    static std::vector<QueryResult> drain_heap(Heap& heap) {
        std::vector<QueryResult> results;
        results.reserve(heap.size());
        while (!heap.empty()) {
            results.push_back(heap.top());
            heap.pop();
        }
        std::reverse(results.begin(), results.end());
        return results;
    }

    template <typename ScorerFn>
    std::vector<QueryResult> rank_terms(const std::vector<std::string>& raw_terms,
                                        std::size_t top_k,
                                        double pagerank_weight,
                                        ScorerFn&& term_scorer,
                                        double N) const {
        std::unordered_set<std::string> seen;
        std::vector<std::string> unique_terms;
        unique_terms.reserve(raw_terms.size());
        for (const auto& t : raw_terms) {
            if (seen.insert(t).second) unique_terms.push_back(t);
        }

        struct Accum { double bm25 = 0.0; std::size_t matched_terms = 0; };
        std::unordered_map<std::uint64_t, Accum> scores;

        for (const auto& term : unique_terms) {
            auto it = postings_.find(term);
            if (it == postings_.end()) continue;
            const double df = static_cast<double>(it->second.size());
            const double idf = std::log(1.0 + (N - df + 0.5) / (df + 0.5));
            for (const auto& p : it->second) {
                auto& acc = scores[p.doc_id];
                acc.bm25 += term_scorer(p, documents_.at(p.doc_id), idf);
                ++acc.matched_terms;
            }
        }
        if (scores.empty()) return {};

        auto is_better = [](const QueryResult& a, const QueryResult& b) {
            if (a.score != b.score) return a.score > b.score;
            if (a.matched_terms != b.matched_terms) return a.matched_terms > b.matched_terms;
            return a.doc_id < b.doc_id;
        };
        std::priority_queue<QueryResult, std::vector<QueryResult>, decltype(is_better)>
            min_heap(is_better);

        for (const auto& [doc_id, acc] : scores) {
            const auto& meta = documents_.at(doc_id);
            const double norm_pr = (max_pagerank_ > 1e-12) ? (meta.pagerank / max_pagerank_) : 0.0;
            QueryResult candidate{
                meta.doc_id, meta.url, meta.title, meta.snippet,
                acc.bm25 + pagerank_weight * norm_pr, acc.bm25, meta.pagerank, acc.matched_terms, 0
            };
            if (min_heap.size() < top_k) min_heap.push(std::move(candidate));
            else if (is_better(candidate, min_heap.top())) {
                min_heap.pop();
                min_heap.push(std::move(candidate));
            }
        }
        return drain_heap(min_heap);
    }

    struct Cursor {
        const char* data;
        std::size_t size;
        std::size_t pos;
        [[nodiscard]] std::size_t remaining() const noexcept { return size - pos; }
        [[nodiscard]] const char* ptr() const noexcept { return data + pos; }
        template <typename T>
        void read_pod(T& out) {
            if (sizeof(T) > remaining()) throw std::runtime_error("Unexpected EOF while reading binary index.");
            std::memcpy(&out, ptr(), sizeof(T));
            pos += sizeof(T);
        }
        std::string read_string() {
            std::uint32_t len = 0;
            read_pod(len);
            if (len > kMaxStringBytes || len > remaining()) throw std::runtime_error("Corrupt binary index: string length invalid.");
            std::string s(ptr(), len);
            pos += len;
            return s;
        }
    };

    template <typename T>
    static void write_pod(std::ostream& out, const T& value) {
        out.write(reinterpret_cast<const char*>(&value), sizeof(T));
    }
    static void write_string(std::ostream& out, const std::string& s) {
        const auto len = static_cast<std::uint32_t>(s.size());
        write_pod(out, len);
        if (len > 0) out.write(s.data(), len);
    }

    std::unordered_map<std::uint64_t, DocumentMeta> documents_;
    std::unordered_map<std::string, std::vector<Posting>> postings_;
    std::unordered_map<std::string, std::uint64_t> raw_vocab_;
    std::uint64_t total_tokens_ = 0;
    std::uint64_t total_title_tokens_ = 0;
    std::uint64_t total_heading_tokens_ = 0;
    std::uint64_t total_body_tokens_ = 0;
    double max_pagerank_ = 0.0;
};

} // namespace searchx
