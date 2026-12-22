#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iomanip>
#include <iostream>
#include <string>
#include <unordered_map>
#include <vector>

#include "inverted_index.hpp"
#include "pagerank.hpp"

namespace {

struct EvalDoc {
    std::uint64_t id;
    std::string url;
    std::string title;
    std::string headings;
    std::string body;
};

struct Qrel {
    std::string query;
    std::unordered_map<std::uint64_t, int> grades; // 0..3 relevance
};

struct Metrics {
    double precision_at_k = 0.0;
    double recall_at_k = 0.0;
    double ndcg_at_k = 0.0;
    double mrr = 0.0;
};

double dcg_at_k(const std::vector<int>& gains, std::size_t k) {
    double sum = 0.0;
    const std::size_t limit = std::min(k, gains.size());
    for (std::size_t i = 0; i < limit; ++i) {
        const double num = std::pow(2.0, static_cast<double>(gains[i])) - 1.0;
        const double den = std::log2(static_cast<double>(i + 2));
        sum += num / den;
    }
    return sum;
}

Metrics evaluate_query(const std::vector<searchx::QueryResult>& hits,
                       const std::unordered_map<std::uint64_t, int>& qrel,
                       std::size_t k = 10) {
    Metrics m;
    std::size_t total_relevant = 0;
    for (const auto& [doc_id, grade] : qrel) {
        (void)doc_id;
        if (grade > 0) ++total_relevant;
    }
    if (total_relevant == 0) return m;

    const std::size_t limit = std::min(k, hits.size());
    std::size_t rel_found = 0;
    std::vector<int> actual_gains;
    actual_gains.reserve(limit);

    for (std::size_t i = 0; i < limit; ++i) {
        int grade = 0;
        if (auto it = qrel.find(hits[i].doc_id); it != qrel.end()) grade = it->second;
        actual_gains.push_back(grade);
        if (grade > 0) {
            ++rel_found;
            if (m.mrr == 0.0) m.mrr = 1.0 / static_cast<double>(i + 1);
        }
    }

    // Precision@K divides by K (standard IR convention).
    m.precision_at_k = static_cast<double>(rel_found) / static_cast<double>(k);
    m.recall_at_k = static_cast<double>(rel_found) / static_cast<double>(total_relevant);

    std::vector<int> ideal_gains;
    ideal_gains.reserve(qrel.size());
    for (const auto& [doc_id, grade] : qrel) {
        (void)doc_id;
        if (grade > 0) ideal_gains.push_back(grade);
    }
    std::sort(ideal_gains.begin(), ideal_gains.end(), std::greater<int>());

    const double idcg = dcg_at_k(ideal_gains, k);
    m.ndcg_at_k = (idcg > 0.0) ? (dcg_at_k(actual_gains, k) / idcg) : 0.0;
    return m;
}

template <typename Runner>
Metrics evaluate_system(const std::vector<Qrel>& qrels, Runner&& run_fn, std::size_t k = 10) {
    Metrics avg;
    for (const auto& qr : qrels) {
        const auto hits = run_fn(qr.query, k);
        const Metrics m = evaluate_query(hits, qr.grades, k);
        avg.precision_at_k += m.precision_at_k;
        avg.recall_at_k += m.recall_at_k;
        avg.ndcg_at_k += m.ndcg_at_k;
        avg.mrr += m.mrr;
    }
    const double n = static_cast<double>(qrels.size());
    avg.precision_at_k /= n;
    avg.recall_at_k /= n;
    avg.ndcg_at_k /= n;
    avg.mrr /= n;
    return avg;
}

void print_row(const std::string& label, const Metrics& m) {
    std::cout << std::left << std::setw(28) << label
              << std::right << std::fixed << std::setprecision(4)
              << std::setw(10) << m.precision_at_k
              << std::setw(10) << m.recall_at_k
              << std::setw(10) << m.ndcg_at_k
              << std::setw(10) << m.mrr << "\n";
}

} // namespace

int main() {
    // Reproducible offline IR benchmark corpus (isolated from production data).
    const std::vector<EvalDoc> docs = {
        {1,  "https://ir.local/bm25", "Okapi BM25 Ranking Formula", "Term Saturation Length Normalization",
         "okapi bm25 ranks documents using term frequency saturation parameter k1 and document length normalization b combined with inverse document frequency idf."},
        {2,  "https://ir.local/pagerank", "PageRank Link Analysis", "Random Surfer Damping Factor",
         "pagerank computes authority scores via power iteration on the web link graph with damping factor and dangling node redistribution."},
        {3,  "https://ir.local/inverted-index", "Inverted Index Design", "Posting Lists Positions Compression",
         "an inverted index maps every term to a sorted posting list of document ids term frequencies and positions enabling fast search and phrase queries."},
        {4,  "https://ir.local/crawler", "Multithreaded Web Crawler", "BFS Frontier Robots Politeness",
         "a polite bfs web crawler respects robots txt disallow rules throttles requests per host deduplicates canonical urls and extracts outgoing links."},
        {5,  "https://ir.local/trie", "Trie Autocomplete Data Structure", "Prefix Trees Fuzzy Levenshtein",
         "a prefix trie supports fast autocomplete completions and branch and bound levenshtein edit distance typo correction using a min heap."},
        {6,  "https://ir.local/mmap", "Memory Mapped Files in Windows", "CreateFileMapping Zero Copy",
         "memory mapped files let a search engine load binary inverted index structures rapidly through the operating system page cache."},
        {7,  "https://ir.local/postgres", "PostgreSQL Indexing and Concurrency", "BTree Skip Locked ACID",
         "postgresql stores document metadata crawl queue state link graphs and search analytics safely with transactions and parameterized queries."},
        {8,  "https://ir.local/redis", "Redis Cache Aside Pattern", "TTL Invalidation Latency",
         "redis serves frequent search results directly from ram with cache aside keys ttl expiration and invalidation after reindexing."},
        {9,  "https://ir.local/stemmer", "Porter Stemming Algorithm", "Tokenization Stop Words",
         "porter stemming reduces english words to common roots after stop word removal so plural and progressive queries match relevant documents."},
        {10, "https://ir.local/spam-bm25", "Random Notes on Blogs", "Daily Log",
         "bm25 bm25 bm25 bm25 bm25 bm25 bm25 bm25 bm25 mentioned repeatedly inside a noisy blog post unrelated to ranking formulas or length normalization."},
        {11, "https://ir.local/phrase", "Exact Phrase Search Using Positions", "Adjacent Token Intersection",
         "phrase search intersects sorted posting positions so quoted search engine queries match only adjacent words in order."},
        {12, "https://ir.local/html", "State Machine HTML Parsing", "DOM Extraction Entities",
         "a linear state machine html parser strips script style and comment tags decodes entities and extracts titles headings and links."},
        {13, "https://ir.local/ssrf", "Preventing SSRF in Web Crawlers", "Private IP Blocking DNS",
         "crawlers must block loopback private rfc1918 link local and cloud metadata ip ranges on both initial urls and every http redirect hop."},
        {14, "https://ir.local/overview", "Search Engine Architecture Overview", "Offline Online Pipelines",
         "a complete search engine combines crawling html parsing inverted index storage bm25 ranking pagerank authority redis caching and postgresql analytics."},
        {15, "https://ir.local/eval", "Information Retrieval Evaluation Metrics", "Precision Recall NDCG MRR",
         "search quality is measured objectively with precision recall ndcg and mean reciprocal rank over labeled benchmark queries."},
        {16, "https://ir.local/varbyte", "Delta and Variable Byte Compression", "Compact Posting Lists",
         "delta encoding converts sorted doc ids into small gaps compressed efficiently with variable byte encoding to shrink index size."},
        {17, "https://ir.local/ipc", "Named Pipes vs TCP Loopback IPC", "Persistent Query Daemons",
         "replacing process per query spawning with a persistent daemon over tcp loopback or named pipes removes startup overhead."},
        {18, "https://ir.local/backpressure", "Crawler Retry and Exponential Backoff", "Queue Recovery",
         "reliable crawlers recover stuck visiting rows retry transient 429 and 503 errors with exponential backoff and classify permanent failures."},
    };

    // Synthetic link graph giving core reference articles natural authority.
    const std::vector<searchx::LinkEdge> links = {
        {"https://ir.local/overview", "https://ir.local/bm25"},
        {"https://ir.local/overview", "https://ir.local/pagerank"},
        {"https://ir.local/overview", "https://ir.local/inverted-index"},
        {"https://ir.local/overview", "https://ir.local/crawler"},
        {"https://ir.local/eval", "https://ir.local/bm25"},
        {"https://ir.local/eval", "https://ir.local/pagerank"},
        {"https://ir.local/phrase", "https://ir.local/inverted-index"},
        {"https://ir.local/varbyte", "https://ir.local/inverted-index"},
        {"https://ir.local/mmap", "https://ir.local/inverted-index"},
        {"https://ir.local/ssrf", "https://ir.local/crawler"},
        {"https://ir.local/backpressure", "https://ir.local/crawler"},
        {"https://ir.local/html", "https://ir.local/crawler"},
        {"https://ir.local/stemmer", "https://ir.local/inverted-index"},
        {"https://ir.local/redis", "https://ir.local/overview"},
        {"https://ir.local/postgres", "https://ir.local/crawler"},
    };
    const auto pr = searchx::PageRank::compute({}, links, 0.85, 100, 1e-10);

    // Build baseline index (flat combined text) & BM25F index (structured fields).
    searchx::InvertedIndex flat_idx;
    searchx::InvertedIndex field_idx;
    for (const auto& d : docs) {
        const double score = pr.scores.count(d.url) ? pr.scores.at(d.url) : 0.0;
        const std::string combined = d.title + " " + d.headings + " " + d.body;
        flat_idx.add_document_stemmed(d.id, d.url, d.title, d.body, combined, score);
        field_idx.add_document_fields(d.id, d.url, d.title, d.body, d.title, d.headings, d.body, score);
    }

    const std::vector<Qrel> qrels = {
        {"bm25 ranking formula",           {{1, 3}, {14, 1}, {10, 0}}},
        {"pagerank link graph",            {{2, 3}, {14, 1}}},
        {"inverted index posting lists",   {{3, 3}, {11, 2}, {16, 2}, {14, 1}}},
        {"robots txt web crawler",         {{4, 3}, {14, 1}, {18, 1}}},
        {"autocomplete levenshtein typo",  {{5, 3}}},
        {"memory mapped binary index",     {{6, 3}, {3, 1}}},
        {"redis cache ttl",                {{8, 3}, {14, 1}}},
        {"\"search engine\"",              {{14, 3}, {6, 2}, {11, 2}}},
        {"ssrf redirect private ip",       {{13, 3}, {4, 1}}},
        {"precision recall ndcg mrr",      {{15, 3}}},
    };

    const auto m_base = evaluate_system(qrels, [&](const std::string& q, std::size_t k) {
        return flat_idx.search_baseline(q, k);
    });
    const auto m_bm25 = evaluate_system(qrels, [&](const std::string& q, std::size_t k) {
        return flat_idx.search_bm25(q, k, 1.5, 0.75, 0.0);
    });
    const auto m_bm25f = evaluate_system(qrels, [&](const std::string& q, std::size_t k) {
        return field_idx.search_bm25f(q, k, 1.5, 0.0);
    });
    const auto m_hybrid = evaluate_system(qrels, [&](const std::string& q, std::size_t k) {
        return field_idx.search_bm25f(q, k, 1.5, 0.35);
    });

    std::cout << "SearchX Evaluation Suite (" << docs.size() << " docs, " << qrels.size() << " queries, K=10)\n";
    std::cout << std::string(68, '-') << "\n";
    std::cout << std::left << std::setw(28) << "Configuration"
              << std::right << std::setw(10) << "P@10"
              << std::setw(10) << "R@10"
              << std::setw(10) << "NDCG@10"
              << std::setw(10) << "MRR" << "\n";
    std::cout << std::string(68, '-') << "\n";
    print_row("Baseline (log-TF IDF)", m_base);
    print_row("BM25 (single-field)", m_bm25);
    print_row("BM25F (title/hdg/body)", m_bm25f);
    print_row("BM25F + PageRank (0.35)", m_hybrid);
    std::cout << std::string(68, '-') << "\n";

    // Guardrail: hybrid BM25F+PR must maintain high retrieval quality.
    if (m_hybrid.ndcg_at_k < 0.90 || m_hybrid.mrr < 0.90) {
        std::cerr << "[FAIL] Hybrid ranking dropped below quality threshold!\n";
        return 1;
    }
    return 0;
}
