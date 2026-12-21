#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include "inverted_index.hpp"
#include "trie.hpp"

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

void test_trie_basics_and_autocomplete() {
    searchx::Trie trie;
    check(trie.empty(), "trie starts empty");
    check(trie.size() == 0, "trie initial size is 0");
    check(trie.autocomplete("sea", 5).empty(), "empty trie autocomplete returns empty");

    trie.insert("Search", 50);
    trie.insert("search", 25); // duplicate accumulates weight -> 75
    trie.insert("searchx", 10);
    trie.insert("server", 40);
    trie.insert("seed", 15);
    trie.insert("security", 30);
    trie.insert("alpha", 100);

    check(trie.size() == 6, "trie unique term count", "got " + std::to_string(trie.size()));
    check(trie.contains("SEARCH"), "trie case-insensitive lookup");
    check(!trie.contains("sear"), "partial prefix is not marked terminal");
    check(trie.frequency("search") == 75, "duplicate insert sums frequency");

    const auto top3 = trie.autocomplete("SE", 3);
    check(top3.size() == 3, "autocomplete respects top_k limit");
    check(top3[0].term == "search" && top3[0].frequency == 75, "autocomplete #1 is search");
    check(top3[1].term == "server" && top3[1].frequency == 40, "autocomplete #2 is server");
    check(top3[2].term == "security" && top3[2].frequency == 30, "autocomplete #3 is security");

    check(trie.autocomplete("xyz", 5).empty(), "missing prefix returns empty");
    check(trie.autocomplete("se", 0).empty(), "top_k=0 returns empty");
}

void test_trie_levenshtein_and_fuzzy() {
    check(searchx::Trie::levenshtein_distance("search", "search") == 0, "levenshtein equal");
    check(searchx::Trie::levenshtein_distance("serch", "search") == 1, "levenshtein insertion");
    check(searchx::Trie::levenshtein_distance("searchx", "search") == 1, "levenshtein deletion");
    check(searchx::Trie::levenshtein_distance("kitten", "sitting") == 3, "levenshtein classic");
    check(searchx::Trie::levenshtein_distance("", "abc") == 3, "levenshtein empty lhs");

    // Differential test: verify Trie branch-and-bound pruning matches brute-force Levenshtein.
    const std::vector<std::pair<std::string, std::uint64_t>> dict = {
        {"search", 100}, {"seraph", 10}, {"server", 60}, {"service", 80},
        {"searchx", 35}, {"march", 20}, {"perch", 15}, {"index", 90}, {"pagerank", 50}
    };
    searchx::Trie trie;
    for (const auto& [w, f] : dict) trie.insert(w, f);

    const std::string query = "serch";
    constexpr std::size_t max_d = 2;
    const auto fuzzy = trie.fuzzy_suggest(query, max_d, 10);

    std::size_t brute_count = 0;
    for (const auto& [w, f] : dict) {
        (void)f;
        if (searchx::Trie::levenshtein_distance(query, w) <= max_d) ++brute_count;
    }

    check(fuzzy.size() == brute_count, "fuzzy pruning matches brute-force count",
          "fuzzy=" + std::to_string(fuzzy.size()) + " brute=" + std::to_string(brute_count));
    check(!fuzzy.empty() && fuzzy[0].term == "search" && fuzzy[0].distance == 1,
          "fuzzy top match for 'serch' is 'search' (dist 1)");

    // Ensure non-decreasing distance ordering and tie-breaking by frequency descending.
    bool ordered = true;
    for (std::size_t i = 1; i < fuzzy.size(); ++i) {
        const auto& prev = fuzzy[i - 1];
        const auto& curr = fuzzy[i];
        if (prev.distance > curr.distance ||
            (prev.distance == curr.distance && prev.frequency < curr.frequency)) {
            ordered = false;
        }
    }
    check(ordered, "fuzzy matches ordered by (distance asc, frequency desc)");
}

void test_inverted_index_and_ranking() {
    searchx::InvertedIndex index;
    check(index.empty(), "index starts empty");
    check(index.search_baseline("search engine").empty(),
          "empty index returns zero results (no dummy data)");

    index.add_document_text(1, "https://example.org/a", "Intro to Search",
                            "How inverted indexes work",
                            "search search engine inverted index guide");
    index.add_document_text(2, "https://example.org/b", "Web Crawlers",
                            "Multithreaded BFS crawler notes",
                            "crawler fetches pages follows links robots queue");
    index.add_document_text(3, "https://example.org/c", "Ranking Basics",
                            "BM25 and PageRank fundamentals",
                            "search ranking bm25 pagerank authority engine");

    check(index.doc_count() == 3, "index doc_count == 3");
    check(std::fabs(index.avg_doc_length() - 6.333333) < 0.01, "avg_doc_length computed");

    const auto* search_posts = index.get_postings("SEARCH");
    check(search_posts != nullptr && search_posts->size() == 2, "postings for 'search' has 2 docs");
    if (search_posts && !search_posts->empty()) {
        const searchx::Posting* doc1_post = nullptr;
        for (const auto& p : *search_posts) {
            if (p.doc_id == 1) doc1_post = &p;
        }
        check(doc1_post != nullptr && doc1_post->term_freq == 2 &&
              doc1_post->positions.size() == 2 &&
              doc1_post->positions[0] == 0 && doc1_post->positions[1] == 1,
              "doc 1 posting stores exact tf and positions [0,1]");
    }

    const auto hits = index.search_baseline("search engine", 2);
    check(hits.size() == 2, "search_baseline respects top_k=2");
    check(hits[0].doc_id == 1, "doc 1 outranks doc 3 for 'search engine' (higher tf)");
    check(hits[1].doc_id == 3, "doc 3 is #2 for 'search engine'");
    check(hits[0].score > hits[1].score, "scores strictly ordered descending");
    check(index.search_baseline("nonexistentterm").empty(), "unmatched query returns empty");

    bool threw_dup = false;
    try {
        index.add_document_text(1, "https://dup", "Dup", "", "duplicate");
    } catch (const std::invalid_argument&) {
        threw_dup = true;
    }
    check(threw_dup, "duplicate doc_id rejected loudly");
}

void test_binary_persistence_round_trip() {
    const std::filesystem::path tmp_path =
        std::filesystem::temp_directory_path() / "searchx_phase1_roundtrip.srhx";
    const std::filesystem::path bad_path =
        std::filesystem::temp_directory_path() / "searchx_phase1_corrupt.srhx";

    searchx::InvertedIndex orig;
    orig.add_document_text(42, "https://example.org/42", "Binary Format",
                           "Round-trip persistence check",
                           "binary index persistence memory map fast load");
    orig.save_binary(tmp_path);

    const searchx::InvertedIndex loaded = searchx::InvertedIndex::load_binary(tmp_path);
    check(loaded.doc_count() == orig.doc_count(), "loaded doc_count matches");
    check(loaded.term_count() == orig.term_count(), "loaded term_count matches");
    check(loaded.total_tokens() == orig.total_tokens(), "loaded total_tokens matches");

    const auto* doc = loaded.get_document(42);
    check(doc != nullptr && doc->title == "Binary Format" && doc->length == 7,
          "loaded doc metadata matches");

    const auto hits = loaded.search_baseline("binary persistence", 5);
    check(hits.size() == 1 && hits[0].doc_id == 42, "loaded index answers queries");

    // Verify populate_trie bridges index terms cleanly into Trie.
    searchx::Trie trie;
    loaded.populate_trie(trie);
    check(trie.contains("persistence"), "populate_trie inserts indexed terms");

    // Corrupt header must throw rather than silently load garbage.
    {
        std::ofstream bad(bad_path, std::ios::binary | std::ios::trunc);
        bad << "NOPE0000";
    }
    bool threw_bad = false;
    try {
        (void)searchx::InvertedIndex::load_binary(bad_path);
    } catch (const std::runtime_error&) {
        threw_bad = true;
    }
    check(threw_bad, "corrupt index header rejected");

    std::error_code ec;
    std::filesystem::remove(tmp_path, ec);
    std::filesystem::remove(bad_path, ec);
}

} // namespace

int main() {
    test_trie_basics_and_autocomplete();
    test_trie_levenshtein_and_fuzzy();
    test_inverted_index_and_ranking();
    test_binary_persistence_round_trip();

    std::cout << "Phase 1 tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}
