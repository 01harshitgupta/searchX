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
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include "tokenizer.hpp"
#include "trie.hpp"

namespace searchx {

/**
 * Single posting inside a term's inverted list.
 *
 * `positions` stores 0-based token offsets inside the document so future phases
 * can support phrase queries ("search engine") and proximity boosts without
 * changing the index layout.
 */
struct Posting {
    std::uint64_t doc_id = 0;
    std::uint32_t term_freq = 0;
    std::vector<std::uint32_t> positions;
};

/**
 * Document metadata kept alongside the inverted index for BM25/PageRank ranking
 * and snippet rendering.
 */
struct DocumentMeta {
    std::uint64_t doc_id = 0;
    std::string url;
    std::string title;
    std::string snippet;
    std::uint32_t length = 0;   // total indexed token count (|D| for BM25)
    double pagerank = 0.0;      // populated in Phase 4
};

/**
 * Ranked query hit returned by InvertedIndex::search_bm25() / search_baseline().
 */
struct QueryResult {
    std::uint64_t doc_id = 0;
    std::string url;
    std::string title;
    std::string snippet;
    double score = 0.0;         // final score (BM25 + optional PageRank fusion)
    double bm25_score = 0.0;
    double pagerank_score = 0.0;
    std::size_t matched_terms = 0;
};

/**
 * Inverted Index: maps normalized/stemmed Term -> PostingList.
 *
 * Why an inverted index?
 *   A naive linear scan checks every document for every query: O(total_tokens).
 *   Inverting the relationship (term -> docs containing term) reduces lookup
 *   to O(sum of posting lengths for query terms), just like a book's index.
 *
 * Okapi BM25 Relevance Formula (Phase 3):
 *   For query Q and document D in a corpus of N documents:
 *
 *     BM25(D, Q) = sum_{t in Q} IDF(t) * [ tf * (k1 + 1) ]
 *                                       / [ tf + k1 * (1 - b + b * (|D| / avgdl)) ]
 *
 *     IDF(t)     = ln( 1 + (N - df(t) + 0.5) / (df(t) + 0.5) )
 *
 *   Parameter intuition:
 *     - `k1` (default 1.5, typical range 1.2..2.0): Term-Frequency SATURATION.
 *       Repeating a word 2x helps a lot; repeating it 50x hits diminishing
 *       returns and approaches the asymptote `(k1 + 1)`. Defeats keyword stuffing!
 *     - `b` (default 0.75, range 0.0..1.0): Document Length NORMALIZATION.
 *       Longer documents naturally contain more words. `b = 1` fully penalizes
 *       length relative to `avgdl`; `b = 0` disables length normalization.
 *     - `+1` inside `ln(...)` keeps IDF strictly non-negative even on small
 *       corpora where a term appears in more than half of all documents.
 *
 * Top-K Selection:
 *   Uses a bounded Min-Heap of size K so selecting the top K matching documents
 *   out of M candidates runs in O(M log K) instead of sorting all M in O(M log M).
 *
 * Binary Persistence Format (`SRHX` v2, little-endian fixed-width fields):
 *   Header:  magic[4]="SRHX", version(u32=2), doc_count(u64), term_count(u64),
 *            vocab_count(u64) [v2]
 *   Docs:    doc_id(u64), length(u32), pagerank(f64), len-prefixed url/title/snippet
 *   Terms:   len-prefixed term, posting_count(u64),
 *            postings: doc_id(u64), term_freq(u32), pos_count(u32), pos[](u32)
 *   Vocab:   [v2] unstemmed display words -> corpus_freq(u64) for crisp Trie
 *            autocomplete & Levenshtein spell-correction.
 *
 *   Loaded via Windows CreateFileMapping / MapViewOfFile (`load_binary_mmap`)
 *   so the OS page cache serves bytes directly without user-space buffer churn.
 */
class InvertedIndex {
public:
    static constexpr char kMagic[4] = {'S', 'R', 'H', 'X'};
    static constexpr std::uint32_t kFormatVersion = 2;

    /** Phase 1 basic tokenizer kept for backward compatibility. */
    [[nodiscard]] static std::vector<std::string> tokenize_basic(std::string_view text) {
        return Tokenizer::tokenize_raw(text, /*drop_stop_words=*/false);
    }

    /**
     * Adds a document with pre-tokenized indexed terms and optional unstemmed
     * `display_tokens` (used to populate human-readable autocomplete suggestions).
     *
     * Throws std::invalid_argument if `doc_id` already exists.
     */
    void add_document(std::uint64_t doc_id,
                      std::string url,
                      std::string title,
                      std::string snippet,
                      const std::vector<std::string>& tokens,
                      double pagerank = 0.0,
                      const std::vector<std::string>& display_tokens = {}) {
        if (documents_.find(doc_id) != documents_.end()) {
            throw std::invalid_argument("Duplicate doc_id in InvertedIndex: " +
                                        std::to_string(doc_id));
        }

        DocumentMeta meta;
        meta.doc_id = doc_id;
        meta.url = std::move(url);
        meta.title = std::move(title);
        meta.snippet = std::move(snippet);
        meta.length = static_cast<std::uint32_t>(tokens.size());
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
            p.positions = std::move(positions);
            postings_[term].push_back(std::move(p));
        }

        for (const auto& dt : display_tokens) {
            std::string norm = Trie::normalize_ascii(dt);
            if (!norm.empty()) {
                ++raw_vocab_[std::move(norm)];
            }
        }

        total_tokens_ += meta.length;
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
        for (const auto& tok : raw) {
            stemmed.push_back(Tokenizer::stem_porter(tok));
        }
        add_document(doc_id, std::move(url), std::move(title), std::move(snippet),
                     stemmed, pagerank, raw);
    }

    /** Updates a document's PageRank score (Phase 4 hook). */
    void set_pagerank(std::uint64_t doc_id, double score) {
        if (auto it = documents_.find(doc_id); it != documents_.end()) {
            it->second.pagerank = score;
            max_pagerank_ = std::max(max_pagerank_, score);
        }
    }

    [[nodiscard]] double max_pagerank() const noexcept { return max_pagerank_; }

    /**
     * Populates a Trie for autocomplete & typo correction.
     * Prefers unstemmed `raw_vocab_` when present so suggestions look like real words.
     */
    void populate_trie(Trie& trie) const {
        if (!raw_vocab_.empty()) {
            for (const auto& [word, freq] : raw_vocab_) {
                trie.insert(word, freq > 0 ? freq : 1);
            }
            return;
        }
        for (const auto& [term, list] : postings_) {
            std::uint64_t total_tf = 0;
            for (const auto& p : list) total_tf += p.term_freq;
            trie.insert(term, total_tf > 0 ? total_tf : 1);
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
        if (documents_.empty()) return 0.0;
        return static_cast<double>(total_tokens_) / static_cast<double>(documents_.size());
    }

    /**
     * Phase 3 Okapi BM25 search with optional PageRank authority fusion.
     * Stems and filters query terms identically to indexing (`use_stemming = true`).
     */
    [[nodiscard]] std::vector<QueryResult> search_bm25(std::string_view query,
                                                       std::size_t top_k = 10,
                                                       double k1 = 1.5,
                                                       double b = 0.75,
                                                       double pagerank_weight = 0.0,
                                                       bool use_stemming = true) const {
        if (documents_.empty() || top_k == 0) return {};

        const std::vector<std::string> raw_terms = use_stemming
            ? Tokenizer::tokenize_and_stem(query)
            : tokenize_basic(query);
        if (raw_terms.empty()) return {};

        // Deduplicate query terms so repeating a word doesn't distort BM25.
        std::unordered_map<std::string, bool> seen;
        std::vector<std::string> unique_terms;
        unique_terms.reserve(raw_terms.size());
        for (const auto& t : raw_terms) {
            if (seen.emplace(t, true).second) unique_terms.push_back(t);
        }

        struct Accum {
            double bm25 = 0.0;
            std::size_t matched_terms = 0;
        };
        std::unordered_map<std::uint64_t, Accum> scores;

        const double N = static_cast<double>(documents_.size());
        const double avgdl = std::max(1.0, avg_doc_length());

        for (const auto& term : unique_terms) {
            auto it = postings_.find(term);
            if (it == postings_.end()) continue;

            const double df = static_cast<double>(it->second.size());
            const double idf = std::log(1.0 + (N - df + 0.5) / (df + 0.5));

            for (const auto& posting : it->second) {
                const auto& meta = documents_.at(posting.doc_id);
                const double tf = static_cast<double>(posting.term_freq);
                const double dl = static_cast<double>(meta.length);
                const double denom = tf + k1 * (1.0 - b + b * (dl / avgdl));
                const double term_score = idf * ((tf * (k1 + 1.0)) / denom);

                auto& acc = scores[posting.doc_id];
                acc.bm25 += term_score;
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
            // Scale-invariant authority fusion: normalizes PageRank into [0, 1]
            // relative to max_pagerank_ so `pagerank_weight` has consistent meaning
            // whether the graph has 5 nodes or 500,000 nodes.
            const double norm_pr = (max_pagerank_ > 1e-12) ? (meta.pagerank / max_pagerank_) : 0.0;
            const double final_score = acc.bm25 + pagerank_weight * norm_pr;
            QueryResult candidate{
                meta.doc_id, meta.url, meta.title, meta.snippet,
                final_score, acc.bm25, meta.pagerank, acc.matched_terms
            };
            if (min_heap.size() < top_k) {
                min_heap.push(std::move(candidate));
            } else if (is_better(candidate, min_heap.top())) {
                min_heap.pop();
                min_heap.push(std::move(candidate));
            }
        }

        std::vector<QueryResult> results;
        results.reserve(min_heap.size());
        while (!min_heap.empty()) {
            results.push_back(min_heap.top());
            min_heap.pop();
        }
        std::reverse(results.begin(), results.end());
        return results;
    }

    /** Phase 1 baseline IDF-weighted log-TF scorer (preserved for Phase 1 tests). */
    [[nodiscard]] std::vector<QueryResult> search_baseline(std::string_view query,
                                                           std::size_t top_k = 10) const {
        if (documents_.empty() || top_k == 0) return {};
        const std::vector<std::string> raw_terms = tokenize_basic(query);
        if (raw_terms.empty()) return {};

        std::unordered_map<std::string, bool> seen;
        std::vector<std::string> unique_terms;
        for (const auto& t : raw_terms) {
            if (seen.emplace(t, true).second) unique_terms.push_back(t);
        }

        struct Accum {
            double score = 0.0;
            std::size_t matched_terms = 0;
        };
        std::unordered_map<std::uint64_t, Accum> scores;
        const double N = static_cast<double>(documents_.size());

        for (const auto& term : unique_terms) {
            auto it = postings_.find(term);
            if (it == postings_.end()) continue;
            const double df = static_cast<double>(it->second.size());
            const double idf = std::log(1.0 + (N - df + 0.5) / (df + 0.5));
            for (const auto& posting : it->second) {
                auto& acc = scores[posting.doc_id];
                acc.score += idf * (1.0 + std::log(static_cast<double>(posting.term_freq)));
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
            QueryResult candidate{
                meta.doc_id, meta.url, meta.title, meta.snippet,
                acc.score, acc.score, meta.pagerank, acc.matched_terms
            };
            if (min_heap.size() < top_k) {
                min_heap.push(std::move(candidate));
            } else if (is_better(candidate, min_heap.top())) {
                min_heap.pop();
                min_heap.push(std::move(candidate));
            }
        }

        std::vector<QueryResult> results;
        results.reserve(min_heap.size());
        while (!min_heap.empty()) {
            results.push_back(min_heap.top());
            min_heap.pop();
        }
        std::reverse(results.begin(), results.end());
        return results;
    }

    /** Serializes the index to disk in SearchX binary format (`SRHX` v2). */
    void save_binary(const std::filesystem::path& path) const {
        if (path.has_parent_path()) {
            std::filesystem::create_directories(path.parent_path());
        }
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        if (!out) {
            throw std::runtime_error("Failed to open index file for writing: " + path.string());
        }

        out.write(kMagic, sizeof(kMagic));
        write_pod(out, kFormatVersion);
        write_pod(out, static_cast<std::uint64_t>(documents_.size()));
        write_pod(out, static_cast<std::uint64_t>(postings_.size()));
        write_pod(out, static_cast<std::uint64_t>(raw_vocab_.size()));

        for (const auto& [doc_id, meta] : documents_) {
            (void)doc_id;
            write_pod(out, meta.doc_id);
            write_pod(out, meta.length);
            write_pod(out, meta.pagerank);
            write_string(out, meta.url);
            write_string(out, meta.title);
            write_string(out, meta.snippet);
        }

        for (const auto& [term, list] : postings_) {
            write_string(out, term);
            write_pod(out, static_cast<std::uint64_t>(list.size()));
            for (const auto& p : list) {
                write_pod(out, p.doc_id);
                write_pod(out, p.term_freq);
                write_pod(out, static_cast<std::uint32_t>(p.positions.size()));
                for (std::uint32_t pos : p.positions) {
                    write_pod(out, pos);
                }
            }
        }

        for (const auto& [word, freq] : raw_vocab_) {
            write_string(out, word);
            write_pod(out, freq);
        }

        if (!out) {
            throw std::runtime_error("Write error while saving index file: " + path.string());
        }
    }

    /** Loads an `SRHX` v1 or v2 index from a contiguous byte buffer (used by mmap loader). */
    static InvertedIndex deserialize_buffer(const char* data, std::size_t size,
                                            const std::string& label = "<buffer>") {
        Cursor c{data, size, 0};

        if (c.remaining() < 4 || std::memcmp(c.ptr(), kMagic, 4) != 0) {
            throw std::runtime_error("Invalid index magic header: " + label);
        }
        c.pos += 4;

        std::uint32_t version = 0;
        std::uint64_t doc_count = 0;
        std::uint64_t term_count = 0;
        std::uint64_t vocab_count = 0;

        c.read_pod(version);
        if (version != 1 && version != 2) {
            throw std::runtime_error("Unsupported index format version: " +
                                     std::to_string(version));
        }
        c.read_pod(doc_count);
        c.read_pod(term_count);
        if (version >= 2) {
            c.read_pod(vocab_count);
        }

        InvertedIndex idx;
        idx.documents_.reserve(static_cast<std::size_t>(doc_count));
        for (std::uint64_t i = 0; i < doc_count; ++i) {
            DocumentMeta meta;
            c.read_pod(meta.doc_id);
            c.read_pod(meta.length);
            c.read_pod(meta.pagerank);
            meta.url = c.read_string();
            meta.title = c.read_string();
            meta.snippet = c.read_string();
            idx.total_tokens_ += meta.length;
            idx.max_pagerank_ = std::max(idx.max_pagerank_, meta.pagerank);
            idx.documents_.emplace(meta.doc_id, std::move(meta));
        }

        idx.postings_.reserve(static_cast<std::size_t>(term_count));
        for (std::uint64_t i = 0; i < term_count; ++i) {
            std::string term = c.read_string();
            std::uint64_t posting_count = 0;
            c.read_pod(posting_count);

            std::vector<Posting> list;
            list.reserve(static_cast<std::size_t>(posting_count));
            for (std::uint64_t j = 0; j < posting_count; ++j) {
                Posting p;
                std::uint32_t pos_count = 0;
                c.read_pod(p.doc_id);
                c.read_pod(p.term_freq);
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
                list.push_back(std::move(p));
            }
            idx.postings_.emplace(std::move(term), std::move(list));
        }

        if (version >= 2) {
            idx.raw_vocab_.reserve(static_cast<std::size_t>(vocab_count));
            for (std::uint64_t i = 0; i < vocab_count; ++i) {
                std::string word = c.read_string();
                std::uint64_t freq = 0;
                c.read_pod(freq);
                idx.raw_vocab_.emplace(std::move(word), freq);
            }
        }

        return idx;
    }

    /**
     * Loads an index file via memory-mapped I/O on Windows (CreateFileMapping /
     * MapViewOfFile), falling back to standard buffered read if unavailable.
     */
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
        if (!mapping) {
            return load_binary(path);
        }
        struct MapGuard {
            HANDLE h;
            ~MapGuard() { if (h) CloseHandle(h); }
        } mg{mapping};

        const void* view = MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0);
        if (!view) {
            return load_binary(path);
        }
        struct ViewGuard {
            const void* v;
            ~ViewGuard() { if (v) UnmapViewOfFile(v); }
        } vg{view};

        return deserialize_buffer(static_cast<const char*>(view),
                                  static_cast<std::size_t>(fsize.QuadPart),
                                  path.string());
#else
        return load_binary(path);
#endif
    }

    /** Standard stream-based binary loader (cross-platform baseline). */
    static InvertedIndex load_binary(const std::filesystem::path& path) {
        std::ifstream in(path, std::ios::binary | std::ios::ate);
        if (!in) {
            throw std::runtime_error("Failed to open index file for reading: " + path.string());
        }
        const auto end_pos = in.tellg();
        if (end_pos <= 0) {
            throw std::runtime_error("Index file is empty: " + path.string());
        }
        const std::size_t size = static_cast<std::size_t>(end_pos);
        in.seekg(0, std::ios::beg);
        std::vector<char> buf(size);
        if (!in.read(buf.data(), static_cast<std::streamsize>(size))) {
            throw std::runtime_error("Failed to read index file: " + path.string());
        }
        return deserialize_buffer(buf.data(), buf.size(), path.string());
    }

private:
    static constexpr std::uint32_t kMaxStringBytes = 64u * 1024u * 1024u;

    struct Cursor {
        const char* data;
        std::size_t size;
        std::size_t pos;

        [[nodiscard]] std::size_t remaining() const noexcept { return size - pos; }
        [[nodiscard]] const char* ptr() const noexcept { return data + pos; }

        template <typename T>
        void read_pod(T& out) {
            if (sizeof(T) > remaining()) {
                throw std::runtime_error("Unexpected EOF while reading binary index.");
            }
            std::memcpy(&out, ptr(), sizeof(T));
            pos += sizeof(T);
        }

        std::string read_string() {
            std::uint32_t len = 0;
            read_pod(len);
            if (len > kMaxStringBytes || len > remaining()) {
                throw std::runtime_error("Corrupt binary index: string length invalid.");
            }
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
    double max_pagerank_ = 0.0;
};

} // namespace searchx
