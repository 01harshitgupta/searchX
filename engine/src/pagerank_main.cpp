#include <chrono>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "env_loader.hpp"
#include "pagerank.hpp"
#include "pg_store.hpp"

namespace {

std::string json_escape(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 4);
    for (unsigned char c : s) {
        if (c == '"') out += "\\\"";
        else if (c == '\\') out += "\\\\";
        else out.push_back(static_cast<char>(c));
    }
    return out;
}

void print_usage(const char* prog) {
    std::cout
        << "SearchX PageRank CLI (Phase 4)\n"
        << "Usage:\n"
        << "  " << prog << " [options]\n\n"
        << "Options:\n"
        << "  --damping <float>   Damping factor d (default: 0.85)\n"
        << "  --max-iter <int>    Max power iterations (default: 100)\n"
        << "  --eps <float>       L1 convergence tolerance (default: 1e-8)\n"
        << "  --top <int>         Top N URLs to print in JSON report (default: 10)\n"
        << "  --env <path>        Path to .env file (default: C:\\coding\\web\\first\\.env)\n"
        << "  --help              Show this message\n";
}

} // namespace

int main(int argc, char* argv[]) {
    std::filesystem::path env_path = R"(C:\coding\web\first\.env)";
    double damping = 0.85;
    std::size_t max_iter = 100;
    double epsilon = 1e-8;
    std::size_t top_n = 10;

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
        } else if (arg == "--damping") {
            damping = std::stod(require_value("--damping"));
        } else if (arg == "--max-iter") {
            max_iter = std::stoull(require_value("--max-iter"));
        } else if (arg == "--eps") {
            epsilon = std::stod(require_value("--eps"));
        } else if (arg == "--top") {
            top_n = std::stoull(require_value("--top"));
        } else if (arg == "--env") {
            env_path = require_value("--env");
        } else {
            std::cerr << "Error: unknown argument '" << arg << "'\n";
            print_usage(argv[0]);
            return 2;
        }
    }

    const auto env = searchx::EnvConfig::load(env_path);
    const std::string pg_host = env.get("PGHOST", "localhost");
    const std::string pg_port = env.get("PGPORT", "5432");
    const std::string pg_db   = env.get("PGDATABASE", "searchx");
    const std::string pg_user = env.get("PGUSER", "postgres");
    const std::string pg_pass = env.get("PGPASSWORD", "");

    if (pg_pass.empty() || pg_pass == "YOUR_POSTGRES_PASSWORD") {
        std::cerr << "Error: PGPASSWORD is not set in " << env_path.string() << "\n";
        return 1;
    }

    using Clock = std::chrono::steady_clock;
    const auto start = Clock::now();

    try {
        searchx::PgStore store(pg_host, pg_port, pg_db, pg_user, pg_pass);
        const auto docs = store.fetch_all_documents();
        const auto edges = store.fetch_all_links();

        std::vector<std::string> doc_urls;
        doc_urls.reserve(docs.size());
        for (const auto& d : docs) doc_urls.push_back(d.url);

        const auto pr = searchx::PageRank::compute(doc_urls, edges, damping, max_iter, epsilon);

        std::vector<std::pair<std::string, double>> db_updates;
        db_updates.reserve(docs.size());
        for (const auto& d : docs) {
            if (auto it = pr.scores.find(d.url); it != pr.scores.end()) {
                db_updates.emplace_back(d.url, it->second);
            }
        }
        const std::size_t updated_docs = store.update_pagerank_scores(db_updates);
        const auto end = Clock::now();
        const double elapsed_ms = std::chrono::duration<double, std::milli>(end - start).count();

        std::cout << std::fixed << std::setprecision(6)
                  << "{\"mode\":\"pagerank\""
                  << ",\"node_count\":" << pr.node_count
                  << ",\"edge_count\":" << pr.edge_count
                  << ",\"dangling_nodes\":" << pr.dangling_nodes
                  << ",\"damping\":" << damping
                  << ",\"iterations\":" << pr.iterations
                  << ",\"converged\":" << (pr.converged ? "true" : "false")
                  << ",\"final_delta\":" << std::scientific << pr.final_delta << std::fixed
                  << ",\"score_sum\":" << pr.score_sum
                  << ",\"updated_documents\":" << updated_docs
                  << ",\"elapsed_ms\":" << std::setprecision(3) << elapsed_ms
                  << ",\"top\":[";

        const std::size_t limit = std::min(top_n, pr.ranked.size());
        for (std::size_t i = 0; i < limit; ++i) {
            if (i > 0) std::cout << ",";
            const auto& e = pr.ranked[i];
            std::cout << std::setprecision(6)
                      << "{\"url\":\"" << json_escape(e.url) << "\""
                      << ",\"score\":" << e.score
                      << ",\"in_degree\":" << e.in_degree
                      << ",\"out_degree\":" << e.out_degree << "}";
        }
        std::cout << "]}\n";
        return 0;
    } catch (const std::exception& ex) {
        std::cerr << "{\"error\":\"" << json_escape(ex.what()) << "\"}\n";
        return 1;
    }
}
