#include <chrono>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <string_view>

#include "env_loader.hpp"
#include "html_parser.hpp"
#include "inverted_index.hpp"
#include "pg_store.hpp"
#include "text_utils.hpp"
#include "url.hpp"

namespace {

std::string read_file_all(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) return {};
    const auto end = in.tellg();
    if (end <= 0) return {};
    std::string content(static_cast<std::size_t>(end), '\0');
    in.seekg(0, std::ios::beg);
    in.read(content.data(), static_cast<std::streamsize>(content.size()));
    return content;
}

void print_usage(const char* prog) {
    std::cout
        << "SearchX Indexer CLI (Phase 3)\n"
        << "Usage:\n"
        << "  " << prog << " [options]\n\n"
        << "Options:\n"
        << "  --env <path>      Path to .env file (default: C:\\coding\\web\\first\\.env)\n"
        << "  --out <path>      Output SRHX index path (default from .env)\n"
        << "  --help            Show this message\n";
}

} // namespace

int main(int argc, char* argv[]) {
    std::filesystem::path env_path = R"(C:\coding\web\first\.env)";
    std::filesystem::path out_override;

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--help" || arg == "-h") {
            print_usage(argv[0]);
            return 0;
        } else if (arg == "--env" && i + 1 < argc) {
            env_path = argv[++i];
        } else if (arg == "--out" && i + 1 < argc) {
            out_override = argv[++i];
        } else {
            std::cerr << "Error: invalid argument '" << arg << "'\n";
            print_usage(argv[0]);
            return 2;
        }
    }

    const auto env = searchx::EnvConfig::load(env_path);
    const std::filesystem::path out_path = !out_override.empty()
        ? out_override
        : std::filesystem::path(env.get("SEARCHX_INDEX_PATH",
                                        R"(C:\coding\web\first\data\index\main.srhx)"));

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

        searchx::InvertedIndex index;
        std::size_t indexed_docs = 0;
        std::size_t missing_raw = 0;

        for (const auto& doc : docs) {
            if (doc.raw_path.empty() || !std::filesystem::exists(doc.raw_path)) {
                ++missing_raw;
                continue;
            }
            const std::string html = read_file_all(doc.raw_path);
            if (html.empty()) {
                ++missing_raw;
                continue;
            }
            const auto parsed_url = searchx::url::parse(doc.url);
            if (!parsed_url) continue;

            const auto parsed = searchx::HtmlParser::parse(html, *parsed_url);
            // Weight title gently by including it once before body text.
            const std::string combined = parsed.title + " " + parsed.text;
            const std::string title = !doc.title.empty() ? doc.title : parsed.title;
            const std::string snippet = !doc.snippet.empty()
                ? doc.snippet
                : searchx::HtmlParser::make_snippet(parsed);

            index.add_document_stemmed(
                static_cast<std::uint64_t>(doc.id),
                doc.url,
                title,
                snippet,
                combined,
                doc.pagerank_score);
            ++indexed_docs;
        }

        const auto build_end = Clock::now();
        index.save_binary(out_path);
        const auto save_end = Clock::now();

        const auto file_bytes = std::filesystem::exists(out_path)
            ? std::filesystem::file_size(out_path) : 0;
        const double build_ms = std::chrono::duration<double, std::milli>(build_end - start).count();
        const double save_ms = std::chrono::duration<double, std::milli>(save_end - build_end).count();
        const double total_ms = std::chrono::duration<double, std::milli>(save_end - start).count();

        std::cout << std::fixed << std::setprecision(3)
                  << "{\"mode\":\"index\""
                  << ",\"index_path\":\"" << searchx::text::json_escape(out_path.generic_string()) << "\""
                  << ",\"index_bytes\":" << file_bytes
                  << ",\"db_documents\":" << docs.size()
                  << ",\"indexed_documents\":" << indexed_docs
                  << ",\"missing_raw_files\":" << missing_raw
                  << ",\"term_count\":" << index.term_count()
                  << ",\"vocab_count\":" << index.vocab_count()
                  << ",\"total_tokens\":" << index.total_tokens()
                  << ",\"avg_doc_length\":" << index.avg_doc_length()
                  << ",\"build_ms\":" << build_ms
                  << ",\"save_ms\":" << save_ms
                  << ",\"total_ms\":" << total_ms
                  << "}\n";
        return 0;
    } catch (const std::exception& ex) {
        std::cerr << "{\"error\":\"" << searchx::text::json_escape(ex.what()) << "\"}\n";
        return 1;
    }
}
