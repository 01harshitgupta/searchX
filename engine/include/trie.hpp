#pragma once

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <queue>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace searchx {

/**
 * Autocomplete suggestion returned by Trie::autocomplete().
 */
struct Suggestion {
    std::string term;
    std::uint64_t frequency = 0;
};

/**
 * Typo-correction candidate returned by Trie::fuzzy_suggest().
 */
struct FuzzyMatch {
    std::string term;
    std::size_t distance = 0;
    std::uint64_t frequency = 0;
};

/**
 * Prefix Tree (Trie) for SearchX autocomplete and typo correction.
 *
 * Design & Engineering Rationale:
 *   - Memory ownership uses std::unique_ptr<Node> exclusively so destruction
 *     is deterministic, exception-safe, and leak-free (Rule 1).
 *   - All terms are ASCII-lowercased on insert/lookup so queries like
 *     "Search" and "search" share the same path.
 *   - Note on C++ stack depth: iterative destruction avoids potential stack
 *     overflow if an untrusted crawl ever inserts extremely long strings.
 *
 * Core Algorithms:
 *   1. Prefix Autocomplete — O(P + M log K)
 *      Walks the prefix of length P, then DFS-collects the M terminal nodes in
 *      that subtree while keeping a bounded Min-Heap of size K ordered by
 *      (frequency ascending, term descending). The weakest kept candidate sits
 *      at top(), so evicting it guarantees the K strongest completions remain.
 *
 *   2. Trie-Pruned Levenshtein Distance — O(visited nodes * L)
 *      Standard Levenshtein DP computes edit distance D(i, j) = minimum number
 *      of single-character insertions, deletions, or substitutions to transform
 *      query[0..j-1] into word[0..i-1]:
 *        - If word[i-1] == query[j-1]: D(i, j) = D(i-1, j-1)
 *        - Else: D(i, j) = 1 + min(
 *              D(i-1, j),    // deletion from word
 *              D(i, j-1),    // insertion into word
 *              D(i-1, j-1)   // substitution
 *          )
 *      Because words sharing a prefix share the first i rows of the DP table,
 *      we compute one row per Trie edge during DFS. Crucially, edit distance
 *      can only stay the same or increase as we append characters: if
 *      min(current_row) > max_distance, NO descendant can match within
 *      max_distance, so we prune the entire subtree immediately.
 */
class Trie {
public:
    Trie() : root_(std::make_unique<Node>()) {}

    Trie(const Trie&) = delete;
    Trie& operator=(const Trie&) = delete;
    Trie(Trie&&) noexcept = default;
    Trie& operator=(Trie&&) noexcept = default;

    ~Trie() {
        // Iterative teardown avoids deep recursion on very long terms.
        if (!root_) return;
        std::vector<std::unique_ptr<Node>> stack;
        stack.push_back(std::move(root_));
        while (!stack.empty()) {
            std::unique_ptr<Node> curr = std::move(stack.back());
            stack.pop_back();
            for (auto& [ch, child] : curr->children) {
                (void)ch;
                if (child) stack.push_back(std::move(child));
            }
        }
    }

    /**
     * Inserts a word into the Trie and increments its frequency by `weight`.
     * Time: O(L), where L = word.size().
     */
    void insert(std::string_view word, std::uint64_t weight = 1) {
        const std::string normalized = normalize_ascii(word);
        if (normalized.empty()) return;

        Node* curr = root_.get();
        for (char ch : normalized) {
            auto& next = curr->children[ch];
            if (!next) {
                next = std::make_unique<Node>();
            }
            curr = next.get();
        }
        if (!curr->is_end) {
            curr->is_end = true;
            ++word_count_;
        }
        curr->frequency += weight;
    }

    /** Returns true if the exact normalized word exists in the Trie. */
    [[nodiscard]] bool contains(std::string_view word) const {
        const Node* node = find_node(normalize_ascii(word));
        return node != nullptr && node->is_end;
    }

    /** Returns the recorded frequency for `word`, or 0 if absent. */
    [[nodiscard]] std::uint64_t frequency(std::string_view word) const {
        const Node* node = find_node(normalize_ascii(word));
        return (node != nullptr && node->is_end) ? node->frequency : 0;
    }

    /** Number of distinct normalized words stored. */
    [[nodiscard]] std::size_t size() const noexcept { return word_count_; }

    [[nodiscard]] bool empty() const noexcept { return word_count_ == 0; }

    /**
     * Returns up to `top_k` completions sharing `prefix`, sorted by:
     *   1. frequency descending
     *   2. term ascending (deterministic tie-break)
     */
    [[nodiscard]] std::vector<Suggestion> autocomplete(std::string_view prefix,
                                                       std::size_t top_k = 10) const {
        if (top_k == 0 || word_count_ == 0) return {};

        const std::string norm_prefix = normalize_ascii(prefix);
        const Node* start = find_node(norm_prefix);
        if (!start) return {};

        // Min-heap comparator: returns true when `a` is "worse" than `b`?
        // In std::priority_queue, top() is the element for which Comp(x, top) is true
        // for no x — i.e., putting the WEAKEST kept candidate on top means:
        //   higher frequency is worse-to-evict (should sit deeper),
        //   lower frequency is easier-to-evict (should sit at top()).
        auto is_better_than = [](const Suggestion& a, const Suggestion& b) {
            if (a.frequency != b.frequency) return a.frequency > b.frequency;
            return a.term < b.term;
        };
        std::priority_queue<Suggestion, std::vector<Suggestion>, decltype(is_better_than)>
            min_heap(is_better_than);

        std::string buffer = norm_prefix;
        dfs_collect(start, buffer, top_k, min_heap);

        std::vector<Suggestion> results;
        results.reserve(min_heap.size());
        while (!min_heap.empty()) {
            results.push_back(min_heap.top());
            min_heap.pop();
        }
        std::reverse(results.begin(), results.end());
        return results;
    }

    /**
     * Returns up to `top_k` terms within Levenshtein edit distance `<= max_distance`
     * from `query`, ordered by:
     *   1. edit distance ascending
     *   2. frequency descending
     *   3. term ascending (deterministic tie-break)
     */
    [[nodiscard]] std::vector<FuzzyMatch> fuzzy_suggest(std::string_view query,
                                                        std::size_t max_distance = 2,
                                                        std::size_t top_k = 5) const {
        if (top_k == 0 || word_count_ == 0) return {};
        const std::string target = normalize_ascii(query);
        if (target.empty()) return {};

        // Heap keeps the worst of the current top_k at top() for O(log K) eviction.
        auto is_better_than = [](const FuzzyMatch& a, const FuzzyMatch& b) {
            if (a.distance != b.distance) return a.distance < b.distance;
            if (a.frequency != b.frequency) return a.frequency > b.frequency;
            return a.term < b.term;
        };
        std::priority_queue<FuzzyMatch, std::vector<FuzzyMatch>, decltype(is_better_than)>
            heap(is_better_than);

        // Initial DP row for empty prefix "" vs target[0..m-1]:
        //   row[j] = j (cost of inserting j characters to match target[0..j-1]).
        std::vector<std::size_t> initial_row(target.size() + 1);
        for (std::size_t j = 0; j <= target.size(); ++j) {
            initial_row[j] = j;
        }

        std::string buffer;
        for (const auto& [ch, child] : root_->children) {
            buffer.push_back(ch);
            dfs_fuzzy(child.get(), ch, target, initial_row, buffer, max_distance, top_k, heap);
            buffer.pop_back();
        }

        std::vector<FuzzyMatch> results;
        results.reserve(heap.size());
        while (!heap.empty()) {
            results.push_back(heap.top());
            heap.pop();
        }
        std::reverse(results.begin(), results.end());
        return results;
    }

    /**
     * Standalone Levenshtein distance helper — useful for testing and verification.
     * Space: O(min(m, n)) rolling-row DP. Time: O(m * n).
     */
    [[nodiscard]] static std::size_t levenshtein_distance(std::string_view a,
                                                          std::string_view b) {
        if (a.size() < b.size()) std::swap(a, b);
        const std::size_t n = b.size();
        std::vector<std::size_t> prev(n + 1), curr(n + 1);
        for (std::size_t j = 0; j <= n; ++j) prev[j] = j;

        for (std::size_t i = 1; i <= a.size(); ++i) {
            curr[0] = i;
            for (std::size_t j = 1; j <= n; ++j) {
                const std::size_t sub_cost = (a[i - 1] == b[j - 1]) ? 0 : 1;
                curr[j] = std::min({
                    prev[j] + 1,          // deletion from a
                    curr[j - 1] + 1,      // insertion into a
                    prev[j - 1] + sub_cost
                });
            }
            std::swap(prev, curr);
        }
        return prev[n];
    }

    /** Lowercases ASCII characters without locale-dependent UB. */
    [[nodiscard]] static std::string normalize_ascii(std::string_view input) {
        std::string out;
        out.reserve(input.size());
        for (unsigned char c : input) {
            out.push_back(static_cast<char>(std::tolower(c)));
        }
        return out;
    }

private:
    struct Node {
        std::unordered_map<char, std::unique_ptr<Node>> children;
        bool is_end = false;
        std::uint64_t frequency = 0;
    };

    [[nodiscard]] const Node* find_node(std::string_view norm_word) const {
        const Node* curr = root_.get();
        for (char ch : norm_word) {
            auto it = curr->children.find(ch);
            if (it == curr->children.end()) return nullptr;
            curr = it->second.get();
        }
        return curr;
    }

    template <typename Heap>
    static void dfs_collect(const Node* node,
                            std::string& buffer,
                            std::size_t top_k,
                            Heap& min_heap) {
        if (node->is_end) {
            Suggestion candidate{buffer, node->frequency};
            if (min_heap.size() < top_k) {
                min_heap.push(std::move(candidate));
            } else {
                const Suggestion& worst = min_heap.top();
                const bool better = (candidate.frequency != worst.frequency)
                    ? (candidate.frequency > worst.frequency)
                    : (candidate.term < worst.term);
                if (better) {
                    min_heap.pop();
                    min_heap.push(std::move(candidate));
                }
            }
        }
        for (const auto& [ch, child] : node->children) {
            buffer.push_back(ch);
            dfs_collect(child.get(), buffer, top_k, min_heap);
            buffer.pop_back();
        }
    }

    template <typename Heap>
    static void dfs_fuzzy(const Node* node,
                          char ch,
                          const std::string& target,
                          const std::vector<std::size_t>& prev_row,
                          std::string& buffer,
                          std::size_t max_distance,
                          std::size_t top_k,
                          Heap& heap) {
        const std::size_t cols = target.size() + 1;
        std::vector<std::size_t> curr_row(cols);
        curr_row[0] = prev_row[0] + 1;

        std::size_t row_min = curr_row[0];
        for (std::size_t j = 1; j < cols; ++j) {
            const std::size_t sub_cost = (target[j - 1] == ch) ? 0 : 1;
            curr_row[j] = std::min({
                prev_row[j] + 1,           // deletion from candidate
                curr_row[j - 1] + 1,       // insertion into candidate
                prev_row[j - 1] + sub_cost // substitution / match
            });
            row_min = std::min(row_min, curr_row[j]);
        }

        // Branch-and-bound pruning: no descendant can achieve distance < row_min.
        if (row_min > max_distance) return;

        const std::size_t edit_dist = curr_row.back();
        if (node->is_end && edit_dist <= max_distance) {
            FuzzyMatch candidate{buffer, edit_dist, node->frequency};
            if (heap.size() < top_k) {
                heap.push(std::move(candidate));
            } else {
                const FuzzyMatch& worst = heap.top();
                const bool better = (candidate.distance != worst.distance)
                    ? (candidate.distance < worst.distance)
                    : (candidate.frequency != worst.frequency)
                        ? (candidate.frequency > worst.frequency)
                        : (candidate.term < worst.term);
                if (better) {
                    heap.pop();
                    heap.push(std::move(candidate));
                }
            }
        }

        for (const auto& [next_ch, child] : node->children) {
            buffer.push_back(next_ch);
            dfs_fuzzy(child.get(), next_ch, target, curr_row, buffer, max_distance, top_k, heap);
            buffer.pop_back();
        }
    }

    std::unique_ptr<Node> root_;
    std::size_t word_count_ = 0;
};

} // namespace searchx
