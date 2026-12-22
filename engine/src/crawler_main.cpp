#include <filesystem>
#include <iomanip>
#include <iostream>
#include <string>
#include <string_view>

#include "crawler.hpp"
#include "env_loader.hpp"
#include "http_client.hpp"
#include "pg_store.hpp"
#include "text_utils.hpp"

namespace {

void print_usage(const char* prog) {
    std::cout
        << "SearchX Crawler CLI (Phase 2)\n"
        << "Usage:\n"
        << "  " << prog << " --seed <url> [options]\n\n"
        << "Options:\n"
        << "  --seed <url>           Seed URL to begin BFS crawl (repeatable)\n"
        << "  --max-pages <n>        Max pages to claim/crawl (default: 10)\n"
        << "  --max-depth <d>        Max BFS link depth from seeds (default: 2)\n"
        << "  --threads <t>          Worker thread count (default: 4)\n"
        << "  --delay-ms <ms>        Minimum politeness delay per host (default: 500)\n"
        << "  --allow-external       Follow links outside seed host(s)\n"
        << "  --raw-dir <path>       Directory for raw HTML files (default from .env)\n"
        << "  --env <path>           Path to .env file (default: C:\\coding\\web\\first\\.env)\n"
        << "  --db-stats             Only print current PostgreSQL crawler stats\n"
        << "  --help                 Show this message\n";
}

} // namespace

int main(int argc, char* argv[]) {
    searchx::CrawlerConfig cfg;
    std::filesystem::path env_path = R"(C:\coding\web\first\.env)";
    std::filesystem::path raw_dir_override;
    bool db_stats_only = false;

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
        } else if (arg == "--seed") {
            cfg.seed_urls.push_back(require_value("--seed"));
        } else if (arg == "--max-pages") {
            cfg.max_pages = std::stoull(require_value("--max-pages"));
        } else if (arg == "--max-depth") {
            cfg.max_depth = std::stoi(require_value("--max-depth"));
        } else if (arg == "--threads") {
            cfg.threads = std::stoull(require_value("--threads"));
        } else if (arg == "--delay-ms") {
            cfg.min_delay_ms = std::stoi(require_value("--delay-ms"));
        } else if (arg == "--allow-external") {
            cfg.same_host_only = false;
        } else if (arg == "--raw-dir") {
            raw_dir_override = require_value("--raw-dir");
        } else if (arg == "--env") {
            env_path = require_value("--env");
        } else if (arg == "--db-stats") {
            db_stats_only = true;
        } else {
            std::cerr << "Error: unknown argument '" << arg << "'\n";
            print_usage(argv[0]);
            return 2;
        }
    }

    const auto env = searchx::EnvConfig::load(env_path);
    cfg.raw_dir = !raw_dir_override.empty()
        ? raw_dir_override
        : std::filesystem::path(env.get("SEARCHX_RAW_DIR", R"(C:\coding\web\first\data\raw)"));

    const std::string pg_host = env.get("PGHOST", "localhost");
    const std::string pg_port = env.get("PGPORT", "5432");
    const std::string pg_db   = env.get("PGDATABASE", "searchx");
    const std::string pg_user = env.get("PGUSER", "postgres");
    const std::string pg_pass = env.get("PGPASSWORD", "");

    if (pg_pass.empty() || pg_pass == "YOUR_POSTGRES_PASSWORD") {
        std::cerr << "Error: PGPASSWORD is not set in " << env_path.string() << "\n";
        return 1;
    }

    try {
        searchx::PgStore store(pg_host, pg_port, pg_db, pg_user, pg_pass);

        if (db_stats_only) {
            const auto st = store.stats();
            std::cout << "{\"mode\":\"db_stats\""
                      << ",\"documents\":" << st.documents
                      << ",\"pending\":" << st.pending
                      << ",\"visiting\":" << st.visiting
                      << ",\"completed\":" << st.completed
                      << ",\"failed\":" << st.failed
                      << ",\"links\":" << st.links
                      << "}\n";
            return 0;
        }

        if (cfg.seed_urls.empty()) {
            std::cerr << "Error: provide at least one --seed <url> (or --db-stats)\n";
            return 2;
        }

        searchx::HttpClient client;
        if (!client.valid()) {
            std::cerr << "Error: failed to initialize WinHTTP client\n";
            return 1;
        }

        searchx::Crawler crawler(std::move(cfg), store, client);
        const auto summary = crawler.run();
        const auto st = store.stats();

        std::cout << std::fixed << std::setprecision(2)
                  << "{\"mode\":\"crawl\""
                  << ",\"pages_saved\":" << summary.pages_saved
                  << ",\"pages_failed\":" << summary.pages_failed
                  << ",\"skipped_robots\":" << summary.skipped_robots
                  << ",\"skipped_non_html\":" << summary.skipped_non_html
                  << ",\"links_discovered\":" << summary.links_discovered
                  << ",\"elapsed_ms\":" << summary.elapsed_ms
                  << ",\"db\":{\"documents\":" << st.documents
                  << ",\"pending\":" << st.pending
                  << ",\"visiting\":" << st.visiting
                  << ",\"completed\":" << st.completed
                  << ",\"failed\":" << st.failed
                  << ",\"links\":" << st.links
                  << "}}\n";
        return 0;
    } catch (const std::exception& ex) {
        std::cerr << "{\"error\":\"" << searchx::text::json_escape(ex.what()) << "\"}\n";
        return 1;
    }
}
