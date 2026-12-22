#include <filesystem>
#include <iostream>
#include <string>

#include "html_parser.hpp"
#include "inverted_index.hpp"
#include "query_parser.hpp"

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const std::string& name, const std::string& detail = "") {
    if (cond) ++g_passed;
    else {
        ++g_failed;
        std::cerr << "[FAIL] " << name;
        if (!detail.empty()) std::cerr << " — " << detail;
        std::cerr << "\n";
    }
}

void test_html_headings_extraction() {
    const auto url = *searchx::url::parse("https://example.org/doc");
    const std::string html =
        "<html><head><title>Doc Title</title></head>"
        "<body><h1>Inverted Indexes</h1><p>Intro text.</p><h2>BM25 Formula</h2><p>Body.</p></body></html>";
    const auto parsed = searchx::HtmlParser::parse(html, url);
    check(parsed.title == "Doc Title", "extracts title");
    check(parsed.headings.find("Inverted Indexes") != std::string::npos &&
          parsed.headings.find("BM25 Formula") != std::string::npos,
          "extracts h1 and h2 into headings", "got '" + parsed.headings + "'");
}

void test_bm25f_field_weighting() {
    searchx::InvertedIndex idx;
    idx.add_document_fields(1, "https://body", "Generic Guide", "Body snippet",
                            "Generic Guide", "Overview", "quantum computing fundamentals");
    idx.add_document_fields(2, "https://heading", "Generic Guide", "Heading snippet",
                            "Generic Guide", "Quantum Computing", "fundamentals explained");
    idx.add_document_fields(3, "https://title", "Quantum Computing", "Title snippet",
                            "Quantum Computing", "Overview", "fundamentals explained");

    const auto hits = idx.search_bm25f("quantum computing", 3, 1.5, 0.0);
    check(hits.size() == 3, "BM25F returns 3 docs");
    check(hits[0].doc_id == 3, "title match ranks #1");
    check(hits[1].doc_id == 2, "heading match ranks #2");
    check(hits[2].doc_id == 1, "body-only match ranks #3");
}

void test_exact_phrase_search() {
    searchx::InvertedIndex idx;
    idx.add_document_fields(1, "https://exact", "Doc 1", "", "Doc 1", "",
                            "building a fast search engine in cpp");
    idx.add_document_fields(2, "https://reversed", "Doc 2", "", "Doc 2", "",
                            "engine optimization for web search tools");
    idx.add_document_fields(3, "https://separated", "Doc 3", "", "Doc 3", "",
                            "search systems and modern ranking engine design");

    const auto hits = idx.search_bm25f("\"search engine\"", 5, 1.5, 0.0);
    check(hits.size() == 1 && hits[0].doc_id == 1, "exact phrase matches only adjacent terms",
          "got count=" + std::to_string(hits.size()));
    check(!hits.empty() && hits[0].matched_phrases == 1, "records matched_phrases == 1");
}

void test_query_centered_snippet() {
    const std::string long_body =
        "This introductory paragraph contains filler words about architecture and servers "
        "that are not relevant to the query whatsoever. Let us continue filling space to "
        "exceed the default one hundred and eighty character snippet window significantly. "
        "Near the end of the article we discuss Albert Einstein and relativity equations clearly.";

    searchx::InvertedIndex idx;
    idx.add_document_fields(10, "https://long", "Long Article", "Fallback top snippet",
                            "Long Article", "", long_body);
    const auto hits = idx.search_bm25f("albert einstein", 1, 1.5, 0.0);
    check(!hits.empty(), "finds long doc");
    check(hits[0].snippet.find("Einstein") != std::string::npos,
          "snippet centers around query match near end of doc",
          "got '" + hits[0].snippet + "'");
    check(hits[0].snippet.rfind("...", 0) == 0, "leading ellipsis added when windowed mid-doc");
}

void test_autocomplete_title_and_query_boost_and_srhx_v3() {
    searchx::InvertedIndex idx;
    idx.add_document_fields(1, "https://a", "Algorithm Design", "", "Algorithm Design", "",
                            "alpha alpha alpha footer");
    const std::filesystem::path tmp = std::filesystem::temp_directory_path() / "searchx_v3.srhx";
    idx.save_binary(tmp);
    const auto loaded = searchx::InvertedIndex::load_binary_mmap(tmp);

    searchx::Trie trie;
    loaded.populate_trie(trie, {{"alpha", 2}}); // +20 boost pushes alpha up
    check(trie.frequency("algorithm") == 5, "title word gets 5x salience weight",
          "got " + std::to_string(trie.frequency("algorithm")));
    check(trie.frequency("alpha") == 23, "query boost adds 10x log frequency",
          "got " + std::to_string(trie.frequency("alpha")));

    const auto hits = loaded.search_bm25f("algorithm", 1, 1.5, 0.0);
    check(hits.size() == 1 && hits[0].doc_id == 1, "SRHX v3 mmap round-trip works");

    std::error_code ec;
    std::filesystem::remove(tmp, ec);
}

} // namespace

int main() {
    test_html_headings_extraction();
    test_bm25f_field_weighting();
    test_exact_phrase_search();
    test_query_centered_snippet();
    test_autocomplete_title_and_query_boost_and_srhx_v3();

    std::cout << "Search quality tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return g_failed == 0 ? 0 : 1;
}
