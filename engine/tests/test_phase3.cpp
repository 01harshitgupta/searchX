#include <chrono>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

#include "inverted_index.hpp"
#include "tokenizer.hpp"

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const std::string& name, const std::string& detail = "") {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "[FAIL] " << name;
        if (!detail.empty()) std::cerr << " — " << detail;
        std::cerr << "\n";
    }
}

void test_tokenizer_and_porter_stemmer() {
    check(searchx::Tokenizer::is_stop_word("the"), "stop word 'the'");
    check(searchx::Tokenizer::is_stop_word("and"), "stop word 'and'");
    check(!searchx::Tokenizer::is_stop_word("search"), "non-stop word 'search'");

    const auto raw = searchx::Tokenizer::tokenize_raw("The quick brown fox and the lazy dog!");
    check(raw.size() == 5, "stop words removed leaving 5 content words",
          "got " + std::to_string(raw.size()));

    check(searchx::Tokenizer::stem_porter("cats") == "cat", "stem cats -> cat");
    check(searchx::Tokenizer::stem_porter("caresses") == "caress", "stem caresses -> caress");
    check(searchx::Tokenizer::stem_porter("studies") == "studi", "stem studies -> studi");
    check(searchx::Tokenizer::stem_porter("running") == "run", "stem running -> run");
    check(searchx::Tokenizer::stem_porter("happiness") == "happi", "stem happiness -> happi");
    check(searchx::Tokenizer::stem_porter("relational") == "relat", "stem relational -> relat");
    check(searchx::Tokenizer::stem_porter("thoughts") == "thought", "stem thoughts -> thought");
    check(searchx::Tokenizer::stem_porter("engines") == "engin", "stem engines -> engin");
    check(searchx::Tokenizer::stem_porter("engine") == "engin", "stem engine -> engin");
}

void test_bm25_math_and_properties() {
    // Closed-form check with 2 documents:
    //   doc 1 (len 4): "alpha beta gamma delta" (tf(alpha)=1)
    //   doc 2 (len 8): "alpha alpha alpha alpha beta gamma delta epsilon" (tf(alpha)=4)
    // avgdl = 6, N = 2, df(alpha) = 2
    //   IDF = ln(1 + (2 - 2 + 0.5) / (2 + 0.5)) = ln(1.2)
    searchx::InvertedIndex idx;
    idx.add_document(1, "https://a", "A", "", {"alpha", "beta", "gamma", "delta"});
    idx.add_document(2, "https://b", "B", "",
                     {"alpha", "alpha", "alpha", "alpha", "beta", "gamma", "delta", "epsilon"});

    constexpr double k1 = 1.5;
    constexpr double b = 0.75;
    const double idf = std::log(1.0 + (2.0 - 2.0 + 0.5) / (2.0 + 0.5));
    const double avgdl = 6.0;
    const double expected_d1 = idf * (1.0 * (k1 + 1.0)) / (1.0 + k1 * (1.0 - b + b * (4.0 / avgdl)));
    const double expected_d2 = idf * (4.0 * (k1 + 1.0)) / (4.0 + k1 * (1.0 - b + b * (8.0 / avgdl)));

    const auto hits = idx.search_bm25("alpha", 2, k1, b, 0.0, /*use_stemming=*/false);
    check(hits.size() == 2, "BM25 returns 2 docs");
    check(hits[0].doc_id == 2 && std::fabs(hits[0].bm25_score - expected_d2) < 1e-6,
          "BM25 doc 2 matches closed-form formula");
    check(hits[1].doc_id == 1 && std::fabs(hits[1].bm25_score - expected_d1) < 1e-6,
          "BM25 doc 1 matches closed-form formula");

    // Verify TF saturation: 4x frequency produces far less than 4x score!
    check(hits[0].bm25_score < hits[1].bm25_score * 3.0,
          "BM25 TF saturation prevents linear spam boost");

    // Verify length normalization: same tf=1, shorter doc strictly beats longer doc!
    const auto beta_hits = idx.search_bm25("beta", 2, k1, b, 0.0, /*use_stemming=*/false);
    check(beta_hits[0].doc_id == 1 && beta_hits[0].bm25_score > beta_hits[1].bm25_score,
          "BM25 length normalization favors concise document when tf ties");

    // Verify stemming lets plural query match singular document!
    searchx::InvertedIndex stem_idx;
    stem_idx.add_document_stemmed(10, "https://s", "Stemming", "Test",
                                  "The search engine is running fast thoughts");
    const auto stem_hits = stem_idx.search_bm25("engines run thought", 5);
    check(stem_hits.size() == 1 && stem_hits[0].matched_terms == 3,
          "stemming matches all 3 morphological query variants");
}

void test_mmap_v2_round_trip_and_latency_benchmark() {
    const std::filesystem::path tmp_path =
        std::filesystem::temp_directory_path() / "searchx_phase3_bench.srhx";

    // Build a deterministic 500-document test corpus (strictly inside unit tests).
    searchx::InvertedIndex idx;
    const std::vector<std::string> vocab = {
        "search", "engine", "crawler", "parser", "index", "inverted", "ranking",
        "bm25", "pagerank", "graph", "memory", "mapping", "trie", "autocomplete",
        "levenshtein", "distance", "threads", "mutex", "postgres", "redis",
        "latency", "benchmark", "cache", "stemming", "tokenizer", "algorithm"
    };
    for (std::uint64_t d = 1; d <= 500; ++d) {
        std::string text;
        text.reserve(400);
        for (std::size_t k = 0; k < 60; ++k) {
            text += vocab[(d * 7 + k * 3) % vocab.size()] + " ";
        }
        if (d == 250) {
            text += "uniquequantumneedle special ranking benchmark";
        }
        idx.add_document_stemmed(d, "https://bench.local/" + std::to_string(d),
                                 "Doc " + std::to_string(d), "Benchmark doc", text,
                                 0.002 * static_cast<double>(d % 10));
    }
    idx.save_binary(tmp_path);

    using Clock = std::chrono::steady_clock;
    const auto t0 = Clock::now();
    const auto loaded = searchx::InvertedIndex::load_binary_mmap(tmp_path);
    const auto t1 = Clock::now();
    const auto hits = loaded.search_bm25("uniquequantumneedle ranking benchmark", 10);
    const auto t2 = Clock::now();

    const double load_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    const double query_ms = std::chrono::duration<double, std::milli>(t2 - t1).count();

    check(loaded.doc_count() == 500, "mmap loaded 500 docs");
    check(loaded.vocab_count() > 0, "mmap loaded unstemmed display vocab");
    check(!hits.empty() && hits[0].doc_id == 250, "mmap BM25 finds top needle document #250");
    check((load_ms + query_ms) < 100.0,
          "500-doc mmap load + BM25 query under 100ms budget",
          "total=" + std::to_string(load_ms + query_ms) + "ms");

    std::cout << "Benchmark (500 docs, mmap): load=" << load_ms
              << "ms, query=" << query_ms << "ms, total=" << (load_ms + query_ms) << "ms\n";

    std::error_code ec;
    std::filesystem::remove(tmp_path, ec);
}

} // namespace

int main() {
    test_tokenizer_and_porter_stemmer();
    test_bm25_math_and_properties();
    test_mmap_v2_round_trip_and_latency_benchmark();

    std::cout << "Phase 3 tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}
