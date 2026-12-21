#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace searchx {

struct LinkEdge {
    std::string source_url;
    std::string target_url;
};

struct PageRankEntry {
    std::string url;
    double score = 0.0;
    std::size_t in_degree = 0;
    std::size_t out_degree = 0;
};

struct PageRankResult {
    std::unordered_map<std::string, double> scores;
    std::vector<PageRankEntry> ranked;   // sorted by score descending
    std::size_t node_count = 0;
    std::size_t edge_count = 0;
    std::size_t dangling_nodes = 0;
    std::size_t iterations = 0;
    double final_delta = 0.0;            // L1 norm ||r_{t+1} - r_t||_1
    double score_sum = 0.0;              // conservation invariant: should be ~1.0
    bool converged = false;
};

/**
 * Iterative PageRank (Power Iteration) over a directed web link graph.
 *
 * Intuition (Random Surfer Model):
 *   Imagine a surfer randomly clicking links on the web:
 *     - With probability `d` (default 0.85), they click a random outgoing link
 *       from the current page.
 *     - With probability `1 - d` (0.15), they get bored and teleport to a
 *       uniformly random page in the graph.
 *   A page's PageRank is the long-run probability that the surfer lands on it —
 *   meaning a link FROM an already-important page transfers more authority than
 *   a link from an obscure page.
 *
 * Formula (Iteration t -> t+1):
 *   PR_{t+1}(u) = (1 - d) / N
 *               + d * [ (DanglingSum_t / N) + sum_{v -> u} PR_t(v) / outdeg(v) ]
 *
 * Handling Edge Cases:
 *   - Dangling nodes (outdeg == 0, "rank sinks"): without redistributing their
 *     mass uniformly across all N nodes, total probability shrinks toward 0!
 *   - Self-loops (u -> u) and duplicate edges (u -> v twice) are deduplicated so
 *     a single page cannot artificially inflate its own or another page's rank.
 *   - Convergence stops when L1 delta sum_u |PR_{t+1}(u) - PR_t(u)| < epsilon.
 *
 * Complexity: O(iterations * (V + E)) time, O(V + E) space.
 */
class PageRank {
public:
    static PageRankResult compute(const std::vector<std::string>& extra_nodes,
                                  const std::vector<LinkEdge>& raw_edges,
                                  double damping = 0.85,
                                  std::size_t max_iterations = 100,
                                  double epsilon = 1e-8) {
        PageRankResult result;

        // 1. Collect unique nodes (URL -> compact integer ID 0..N-1).
        std::unordered_map<std::string, std::size_t> url_to_id;
        std::vector<std::string> id_to_url;
        auto ensure_node = [&](const std::string& url) -> std::size_t {
            auto it = url_to_id.find(url);
            if (it != url_to_id.end()) return it->second;
            const std::size_t id = id_to_url.size();
            url_to_id.emplace(url, id);
            id_to_url.push_back(url);
            return id;
        };

        for (const auto& u : extra_nodes) {
            if (!u.empty()) (void)ensure_node(u);
        }

        // Deduplicate directed edges and skip self-loops.
        std::vector<std::unordered_set<std::size_t>> out_sets;
        auto ensure_adj_size = [&]() {
            if (out_sets.size() < id_to_url.size()) {
                out_sets.resize(id_to_url.size());
            }
        };
        ensure_adj_size();

        for (const auto& e : raw_edges) {
            if (e.source_url.empty() || e.target_url.empty()) continue;
            if (e.source_url == e.target_url) continue;
            const std::size_t src = ensure_node(e.source_url);
            const std::size_t dst = ensure_node(e.target_url);
            ensure_adj_size();
            out_sets[src].insert(dst);
        }

        const std::size_t N = id_to_url.size();
        result.node_count = N;
        if (N == 0) {
            result.converged = true;
            return result;
        }

        // Build compact out-degree & incoming-adjacency lists for cache-friendly iteration.
        std::vector<std::size_t> out_degree(N, 0);
        std::vector<std::vector<std::size_t>> incoming(N);
        std::size_t edge_count = 0;
        std::size_t dangling_count = 0;

        for (std::size_t src = 0; src < N; ++src) {
            out_degree[src] = out_sets[src].size();
            if (out_degree[src] == 0) {
                ++dangling_count;
            } else {
                for (std::size_t dst : out_sets[src]) {
                    incoming[dst].push_back(src);
                    ++edge_count;
                }
            }
        }
        result.edge_count = edge_count;
        result.dangling_nodes = dangling_count;

        // 2. Power iteration initialized uniformly: PR_0(u) = 1 / N.
        const double inv_n = 1.0 / static_cast<double>(N);
        std::vector<double> rank(N, inv_n);
        std::vector<double> next(N, 0.0);
        const double teleport_base = (1.0 - damping) * inv_n;

        double delta = 0.0;
        std::size_t iter = 0;
        for (; iter < max_iterations; ++iter) {
            double dangling_mass = 0.0;
            for (std::size_t u = 0; u < N; ++u) {
                if (out_degree[u] == 0) dangling_mass += rank[u];
            }
            const double dangling_share = damping * dangling_mass * inv_n;

            delta = 0.0;
            for (std::size_t u = 0; u < N; ++u) {
                double link_sum = 0.0;
                for (std::size_t v : incoming[u]) {
                    link_sum += rank[v] / static_cast<double>(out_degree[v]);
                }
                next[u] = teleport_base + dangling_share + damping * link_sum;
                delta += std::abs(next[u] - rank[u]);
            }

            std::swap(rank, next);
            if (delta < epsilon) {
                ++iter;
                result.converged = true;
                break;
            }
        }

        result.iterations = iter;
        result.final_delta = delta;

        // 3. Populate lookup map & descending authority leaderboard.
        double sum = 0.0;
        result.scores.reserve(N);
        result.ranked.reserve(N);
        for (std::size_t u = 0; u < N; ++u) {
            sum += rank[u];
            result.scores.emplace(id_to_url[u], rank[u]);
            result.ranked.push_back(PageRankEntry{
                id_to_url[u], rank[u], incoming[u].size(), out_degree[u]
            });
        }
        result.score_sum = sum;

        std::sort(result.ranked.begin(), result.ranked.end(),
                  [](const PageRankEntry& a, const PageRankEntry& b) {
                      if (a.score != b.score) return a.score > b.score;
                      return a.url < b.url;
                  });

        return result;
    }
};

} // namespace searchx
