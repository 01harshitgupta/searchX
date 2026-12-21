#include <cmath>
#include <iostream>
#include <string>
#include <vector>

#include "inverted_index.hpp"
#include "pagerank.hpp"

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

void test_empty_graph() {
    const auto res = searchx::PageRank::compute({}, {});
    check(res.node_count == 0 && res.converged && res.ranked.empty(),
          "empty graph returns empty and converged");
}

void test_symmetric_cycle() {
    // 3-cycle A -> B -> C -> A: symmetry forces exact PR = 1/3 each.
    const std::vector<searchx::LinkEdge> edges = {
        {"https://a", "https://b"},
        {"https://b", "https://c"},
        {"https://c", "https://a"}
    };
    const auto res = searchx::PageRank::compute({}, edges, 0.85, 100, 1e-10);
    check(res.converged, "3-cycle converges");
    check(res.dangling_nodes == 0, "3-cycle has 0 dangling nodes");
    check(std::fabs(res.score_sum - 1.0) < 1e-6, "3-cycle conserves probability sum = 1");
    check(std::fabs(res.scores.at("https://a") - (1.0 / 3.0)) < 1e-6, "node A == 1/3");
    check(std::fabs(res.scores.at("https://b") - (1.0 / 3.0)) < 1e-6, "node B == 1/3");
    check(std::fabs(res.scores.at("https://c") - (1.0 / 3.0)) < 1e-6, "node C == 1/3");
}

void test_dangling_node_closed_form() {
    // 2-node chain: A -> B (B is dangling).
    // Analytic steady state with damping d = 0.85:
    //   PR(A) = (1-d)/2 + d * PR(B)/2
    //   PR(B) = (1-d)/2 + d * PR(B)/2 + d * PR(A)
    //   PR(A) + PR(B) = 1
    // Solving: PR(A) = 1 / (2 + d) = 1 / 2.85, PR(B) = (1 + d) / (2 + d) = 1.85 / 2.85.
    const double d = 0.85;
    const double expected_a = 1.0 / (2.0 + d);
    const double expected_b = (1.0 + d) / (2.0 + d);

    const std::vector<searchx::LinkEdge> edges = {
        {"https://a", "https://b"},
        {"https://a", "https://b"}, // duplicate edge must be deduplicated
        {"https://a", "https://a"}  // self-loop must be ignored
    };
    const auto res = searchx::PageRank::compute({}, edges, d, 200, 1e-10);
    check(res.edge_count == 1, "self-loop and duplicate edge filtered out");
    check(res.dangling_nodes == 1, "detects 1 dangling node");
    check(std::fabs(res.score_sum - 1.0) < 1e-6, "dangling graph conserves sum = 1");
    check(std::fabs(res.scores.at("https://a") - expected_a) < 1e-6,
          "closed-form PR(A) exact", "got " + std::to_string(res.scores.at("https://a")));
    check(std::fabs(res.scores.at("https://b") - expected_b) < 1e-6,
          "closed-form PR(B) exact", "got " + std::to_string(res.scores.at("https://b")));
}

void test_star_hub_authority() {
    // Leaves 1..5 all link into hub; hub links nowhere.
    const std::vector<searchx::LinkEdge> edges = {
        {"https://l1", "https://hub"},
        {"https://l2", "https://hub"},
        {"https://l3", "https://hub"},
        {"https://l4", "https://hub"},
        {"https://l5", "https://hub"}
    };
    const auto res = searchx::PageRank::compute({}, edges, 0.85, 200, 1e-10);
    check(res.ranked[0].url == "https://hub", "hub ranks #1 by PageRank");
    check(res.scores.at("https://hub") > res.scores.at("https://l1") * 3.0,
          "hub significantly outranks leaves");
    check(std::fabs(res.score_sum - 1.0) < 1e-6, "star graph conserves sum = 1");
}

void test_bm25_pagerank_hybrid_fusion() {
    // Two identical-text docs: doc 2 has higher PageRank authority -> must rank #1!
    searchx::InvertedIndex idx;
    idx.add_document_stemmed(1, "https://low-auth", "Low Authority", "Same text",
                             "search engine ranking guide", 0.05);
    idx.add_document_stemmed(2, "https://high-auth", "High Authority", "Same text",
                             "search engine ranking guide", 0.50);

    const auto pure_bm25 = idx.search_bm25("search engine", 2, 1.5, 0.75, 0.0);
    check(std::fabs(pure_bm25[0].bm25_score - pure_bm25[1].bm25_score) < 1e-9,
          "pure BM25 ties identical documents");

    const auto hybrid = idx.search_bm25("search engine", 2, 1.5, 0.75, 0.35);
    check(hybrid[0].doc_id == 2 && hybrid[0].score > hybrid[1].score,
          "normalized PageRank breaks tie cleanly in favor of higher authority doc");
    check(std::fabs((hybrid[0].score - hybrid[0].bm25_score) - 0.35) < 1e-6,
          "highest PageRank doc receives full pagerank_weight boost");
}

} // namespace

int main() {
    test_empty_graph();
    test_symmetric_cycle();
    test_dangling_node_closed_form();
    test_star_hub_authority();
    test_bm25_pagerank_hybrid_fusion();

    std::cout << "Phase 4 tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}
