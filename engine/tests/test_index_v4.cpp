#include <cstdint>
#include <filesystem>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

#include "compression.hpp"
#include "inverted_index.hpp"
#include "segment_manager.hpp"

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

void test_varbyte_codec() {
    const std::vector<std::uint64_t> values = {
        0, 1, 127, 128, 255, 16383, 16384, 1000000, std::numeric_limits<std::uint64_t>::max()
    };
    std::ostringstream oss(std::ios::binary);
    for (auto v : values) searchx::codec::write_varint(oss, v);
    const std::string bytes = oss.str();

    std::size_t pos = 0;
    for (auto expected : values) {
        const auto got = searchx::codec::read_varint(bytes.data(), bytes.size(), pos);
        check(got == expected, "varint round-trip " + std::to_string(expected));
    }
    check(pos == bytes.size(), "varint stream consumed exactly");

    // Truncated stream must throw loudly.
    bool threw = false;
    try {
        const char truncated[1] = {static_cast<char>(0x80)};
        std::size_t p = 0;
        (void)searchx::codec::read_varint(truncated, 1, p);
    } catch (const std::runtime_error&) {
        threw = true;
    }
    check(threw, "truncated varint throws runtime_error");
}

void test_v4_round_trip_and_segments() {
    const auto base_dir = std::filesystem::temp_directory_path() / "searchx_seg_test";
    std::error_code ec;
    std::filesystem::remove_all(base_dir, ec);

    searchx::SegmentManager mgr(base_dir);
    searchx::InvertedIndex seg1;
    seg1.add_document_fields(1, "https://a", "Search Systems", "", "Search Systems", "Indexes",
                             "search engine fast inverted index");
    mgr.add_segment(seg1);

    searchx::InvertedIndex seg2;
    seg2.add_document_fields(2, "https://b", "Ranking Math", "", "Ranking Math", "BM25",
                             "bm25 ranking search engine formulas");
    // Duplicate doc_id 1 inside seg2 should be ignored idempotently during merge.
    seg2.add_document_fields(1, "https://dup", "Duplicate", "", "Duplicate", "", "ignored");
    mgr.add_segment(seg2);

    check(mgr.list_segments().size() == 2, "manifest tracks 2 immutable segments");

    const auto out_path = base_dir / "merged.srhx";
    mgr.compact_to(out_path);

    const auto loaded = searchx::InvertedIndex::load_binary_mmap(out_path);
    check(loaded.doc_count() == 2, "compacted SRHX v4 index has 2 unique docs");
    check(loaded.get_document(1)->title == "Search Systems", "merge keeps first doc_id=1 cleanly");

    const auto phrase_hits = loaded.search_bm25f("\"search engine\"", 5, 1.5, 0.0);
    check(phrase_hits.size() == 2, "delta+VarByte positions preserve exact phrase matches");

    std::filesystem::remove_all(base_dir, ec);
}

} // namespace

int main() {
    test_varbyte_codec();
    test_v4_round_trip_and_segments();
    std::cout << "Index v4 & segment tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return g_failed == 0 ? 0 : 1;
}
