#include <chrono>
#include <cstddef>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <string_view>

#include "inverted_index.hpp"
#include "trie.hpp"

namespace {

/** Minimal RFC-8259 JSON string escaper so the CLI needs zero external deps. */
std::string json_escape(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (unsigned char c : s) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    std::ostringstream hex;
                    hex << "\\u" << std::hex << std::setw(4) << std::setfill('0')
                        << static_cast<int>(c);
                    out += hex.str();
                } else {
                    out.push_back(static_cast<char>(c));
                }
        }
    }
    return out;
}

void print_usage(const char* prog) {
    std::cout
        << "SearchX Engine CLI (Phase 3 BM25 + mmap)\n"
        << "Usage:\n"
        << "  " << prog << " [options]\n\n"
        << "Options:\n"
        << "  --index <path>         Load a binary SRHX index file via mmap (starts empty if omitted)\n"
        << "  --query <text>         Search using Okapi BM25 (+ optional PageRank weight)\n"
        << "  --autocomplete <pfx>   Return top-K Trie prefix completions\n"
        << "  --suggest <word>       Return top-K Levenshtein typo corrections\n"
        << "  --k <int>              Max results to return (default: 10)\n"
        << "  --k1 <float>           BM25 TF saturation parameter (default: 1.5)\n"
        << "  --b <float>            BM25 length normalization parameter (default: 0.75)\n"
        << "  --pr-weight <float>    Normalized PageRank weight added to BM25 (default: 0.35)\n"
        << "  --max-dist <int>       Max edit distance for --suggest (default: 2)\n"
        << "  --stats                Print index metadata as JSON\n"
        << "  --help                 Show this message\n\n"
        << "Rule 4 (No Dummy Data): without a populated --index file, the engine\n"
        << "reports an empty index and returns zero results.\n";
}

} // namespace

int main(int argc, char* argv[]) {
    std::filesystem::path index_path;
    std::string mode;
    std::string input_text;
    std::size_t top_k = 10;
    std::size_t max_dist = 2;
    double bm25_k1 = 1.5;
    double bm25_b = 0.75;
    double pr_weight = 0.35;

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        auto require_value = [&](const char* flag) -> std::string {
            if (i + 1 >= argc) {
                std::cerr << "Error: missing value for " << flag << "\n";
                std::exit(2);
            }
            return argv[++i];
        };

        if (arg == "--help" || arg == "-h") {
            print_usage(argv[0]);
            return 0;
        } else if (arg == "--index") {
            index_path = require_value("--index");
        } else if (arg == "--query") {
            mode = "query";
            input_text = require_value("--query");
        } else if (arg == "--autocomplete") {
            mode = "autocomplete";
            input_text = require_value("--autocomplete");
        } else if (arg == "--suggest") {
            mode = "suggest";
            input_text = require_value("--suggest");
        } else if (arg == "--stats") {
            mode = "stats";
        } else if (arg == "--k") {
            top_k = std::stoull(require_value("--k"));
        } else if (arg == "--k1") {
            bm25_k1 = std::stod(require_value("--k1"));
        } else if (arg == "--b") {
            bm25_b = std::stod(require_value("--b"));
        } else if (arg == "--pr-weight") {
            pr_weight = std::stod(require_value("--pr-weight"));
        } else if (arg == "--max-dist") {
            max_dist = std::stoull(require_value("--max-dist"));
        } else {
            std::cerr << "Error: unknown argument '" << arg << "'\n";
            print_usage(argv[0]);
            return 2;
        }
    }

    if (mode.empty()) {
        print_usage(argv[0]);
        return 0;
    }

    using Clock = std::chrono::steady_clock;
    const auto load_start = Clock::now();

    searchx::InvertedIndex index;
    searchx::Trie trie;
    bool index_loaded = false;
    std::string load_note;

    if (!index_path.empty()) {
        if (!std::filesystem::exists(index_path)) {
            load_note = "Index file not found; running with empty index.";
        } else {
            try {
                index = searchx::InvertedIndex::load_binary_mmap(index_path);
                if (mode == "autocomplete" || mode == "suggest") {
                    index.populate_trie(trie);
                }
                index_loaded = true;
            } catch (const std::exception& ex) {
                std::cerr << "{\"error\":\"" << json_escape(ex.what()) << "\"}\n";
                return 1;
            }
        }
    }

    const auto load_end = Clock::now();
    const double load_ms =
        std::chrono::duration<double, std::milli>(load_end - load_start).count();

    const auto query_start = Clock::now();
    std::ostringstream json;
    json << std::fixed << std::setprecision(4);

    if (mode == "stats") {
        const auto query_end = Clock::now();
        const double latency_ms =
            std::chrono::duration<double, std::milli>(query_end - query_start).count();
        json << "{"
             << "\"mode\":\"stats\","
             << "\"index_loaded\":" << (index_loaded ? "true" : "false") << ","
             << "\"doc_count\":" << index.doc_count() << ","
             << "\"term_count\":" << index.term_count() << ","
             << "\"vocab_count\":" << index.vocab_count() << ","
             << "\"total_tokens\":" << index.total_tokens() << ","
             << "\"avg_doc_length\":" << index.avg_doc_length() << ","
             << "\"load_ms\":" << load_ms << ","
             << "\"latency_ms\":" << latency_ms;
        if (!load_note.empty()) json << ",\"note\":\"" << json_escape(load_note) << "\"";
        json << "}";
    } else if (mode == "query") {
        const auto results = index.search_bm25(input_text, top_k, bm25_k1, bm25_b, pr_weight);
        const auto query_end = Clock::now();
        const double latency_ms =
            std::chrono::duration<double, std::milli>(query_end - query_start).count();

        json << "{"
             << "\"mode\":\"query\","
             << "\"ranker\":\"bm25\","
             << "\"k1\":" << bm25_k1 << ","
             << "\"b\":" << bm25_b << ","
             << "\"pr_weight\":" << pr_weight << ","
             << "\"query\":\"" << json_escape(input_text) << "\","
             << "\"index_loaded\":" << (index_loaded ? "true" : "false") << ","
             << "\"doc_count\":" << index.doc_count() << ","
             << "\"result_count\":" << results.size() << ","
             << "\"load_ms\":" << load_ms << ","
             << "\"latency_ms\":" << latency_ms;
        if (!load_note.empty()) json << ",\"note\":\"" << json_escape(load_note) << "\"";
        json << ",\"results\":[";
        for (std::size_t i = 0; i < results.size(); ++i) {
            if (i > 0) json << ",";
            const auto& r = results[i];
            json << "{"
                 << "\"doc_id\":" << r.doc_id << ","
                 << "\"url\":\"" << json_escape(r.url) << "\","
                 << "\"title\":\"" << json_escape(r.title) << "\","
                 << "\"snippet\":\"" << json_escape(r.snippet) << "\","
                 << "\"score\":" << r.score << ","
                 << "\"bm25_score\":" << r.bm25_score << ","
                 << "\"pagerank_score\":" << r.pagerank_score << ","
                 << "\"matched_terms\":" << r.matched_terms
                 << "}";
        }
        json << "]}";
    } else if (mode == "autocomplete") {
        const auto suggestions = trie.autocomplete(input_text, top_k);
        const auto query_end = Clock::now();
        const double latency_ms =
            std::chrono::duration<double, std::milli>(query_end - query_start).count();

        json << "{"
             << "\"mode\":\"autocomplete\","
             << "\"prefix\":\"" << json_escape(input_text) << "\","
             << "\"index_loaded\":" << (index_loaded ? "true" : "false") << ","
             << "\"term_count\":" << trie.size() << ","
             << "\"result_count\":" << suggestions.size() << ","
             << "\"load_ms\":" << load_ms << ","
             << "\"latency_ms\":" << latency_ms;
        if (!load_note.empty()) json << ",\"note\":\"" << json_escape(load_note) << "\"";
        json << ",\"suggestions\":[";
        for (std::size_t i = 0; i < suggestions.size(); ++i) {
            if (i > 0) json << ",";
            json << "{"
                 << "\"term\":\"" << json_escape(suggestions[i].term) << "\","
                 << "\"frequency\":" << suggestions[i].frequency
                 << "}";
        }
        json << "]}";
    } else if (mode == "suggest") {
        const auto matches = trie.fuzzy_suggest(input_text, max_dist, top_k);
        const auto query_end = Clock::now();
        const double latency_ms =
            std::chrono::duration<double, std::milli>(query_end - query_start).count();

        json << "{"
             << "\"mode\":\"suggest\","
             << "\"query\":\"" << json_escape(input_text) << "\","
             << "\"max_distance\":" << max_dist << ","
             << "\"index_loaded\":" << (index_loaded ? "true" : "false") << ","
             << "\"term_count\":" << trie.size() << ","
             << "\"result_count\":" << matches.size() << ","
             << "\"load_ms\":" << load_ms << ","
             << "\"latency_ms\":" << latency_ms;
        if (!load_note.empty()) json << ",\"note\":\"" << json_escape(load_note) << "\"";
        json << ",\"matches\":[";
        for (std::size_t i = 0; i < matches.size(); ++i) {
            if (i > 0) json << ",";
            json << "{"
                 << "\"term\":\"" << json_escape(matches[i].term) << "\","
                 << "\"distance\":" << matches[i].distance << ","
                 << "\"frequency\":" << matches[i].frequency
                 << "}";
        }
        json << "]}";
    }

    std::cout << json.str() << "\n";
    return 0;
}
