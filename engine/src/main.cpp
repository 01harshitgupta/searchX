#include <chrono>
#include <cstddef>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#endif

#include "inverted_index.hpp"
#include "text_utils.hpp"
#include "trie.hpp"

namespace {

using Clock = std::chrono::steady_clock;
using searchx::text::json_escape;

struct EngineRequest {
    std::string mode;
    std::string text;
    std::size_t top_k = 10;
    std::size_t max_dist = 2;
    double k1 = 1.5;
    double b = 0.75;
    double pr_weight = 0.35;
};

/** Tiny zero-dep JSON field extractor for the loopback daemon protocol. */
std::string extract_json_string(std::string_view line, std::string_view key) {
    const std::string pat = "\"" + std::string(key) + "\"";
    const auto kpos = line.find(pat);
    if (kpos == std::string_view::npos) return {};
    const auto colon = line.find(':', kpos + pat.size());
    if (colon == std::string_view::npos) return {};
    std::size_t p = colon + 1;
    while (p < line.size() && (line[p] == ' ' || line[p] == '\t')) ++p;
    if (p >= line.size() || line[p] != '"') return {};
    ++p;
    std::string out;
    while (p < line.size()) {
        if (line[p] == '\\' && p + 1 < line.size()) {
            const char esc = line[++p];
            switch (esc) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                default: out.push_back(esc); break;
            }
        } else if (line[p] == '"') {
            break;
        } else {
            out.push_back(line[p]);
        }
        ++p;
    }
    return out;
}

double extract_json_number(std::string_view line, std::string_view key, double fallback) {
    const std::string pat = "\"" + std::string(key) + "\"";
    const auto kpos = line.find(pat);
    if (kpos == std::string_view::npos) return fallback;
    const auto colon = line.find(':', kpos + pat.size());
    if (colon == std::string_view::npos) return fallback;
    std::size_t p = colon + 1;
    while (p < line.size() && (line[p] == ' ' || line[p] == '\t')) ++p;
    std::size_t end = p;
    while (end < line.size() &&
           (std::isdigit(static_cast<unsigned char>(line[end])) ||
            line[end] == '.' || line[end] == '-' || line[end] == '+')) {
        ++end;
    }
    if (end == p) return fallback;
    try {
        return std::stod(std::string(line.substr(p, end - p)));
    } catch (...) {
        return fallback;
    }
}

std::string execute_request(const searchx::InvertedIndex& index,
                            const searchx::Trie& trie,
                            bool index_loaded,
                            const std::string& load_note,
                            double load_ms,
                            const EngineRequest& req) {
    const auto qstart = Clock::now();
    std::ostringstream json;
    json << std::fixed << std::setprecision(4);

    if (req.mode == "stats") {
        const double latency_ms = std::chrono::duration<double, std::milli>(Clock::now() - qstart).count();
        json << "{\"mode\":\"stats\""
             << ",\"index_loaded\":" << (index_loaded ? "true" : "false")
             << ",\"doc_count\":" << index.doc_count()
             << ",\"term_count\":" << index.term_count()
             << ",\"vocab_count\":" << index.vocab_count()
             << ",\"total_tokens\":" << index.total_tokens()
             << ",\"avg_doc_length\":" << index.avg_doc_length()
             << ",\"load_ms\":" << load_ms
             << ",\"latency_ms\":" << latency_ms;
        if (!load_note.empty()) json << ",\"note\":\"" << json_escape(load_note) << "\"";
        json << "}";
    } else if (req.mode == "query") {
        const auto results = index.search_bm25f(req.text, req.top_k, req.k1, req.pr_weight);
        const double latency_ms = std::chrono::duration<double, std::milli>(Clock::now() - qstart).count();
        json << "{\"mode\":\"query\",\"ranker\":\"bm25f\""
             << ",\"k1\":" << req.k1
             << ",\"b\":" << req.b
             << ",\"pr_weight\":" << req.pr_weight
             << ",\"query\":\"" << json_escape(req.text) << "\""
             << ",\"index_loaded\":" << (index_loaded ? "true" : "false")
             << ",\"doc_count\":" << index.doc_count()
             << ",\"result_count\":" << results.size()
             << ",\"load_ms\":" << load_ms
             << ",\"latency_ms\":" << latency_ms;
        if (!load_note.empty()) json << ",\"note\":\"" << json_escape(load_note) << "\"";
        json << ",\"results\":[";
        for (std::size_t i = 0; i < results.size(); ++i) {
            if (i > 0) json << ",";
            const auto& r = results[i];
            json << "{\"doc_id\":" << r.doc_id
                 << ",\"url\":\"" << json_escape(r.url) << "\""
                 << ",\"title\":\"" << json_escape(r.title) << "\""
                 << ",\"snippet\":\"" << json_escape(r.snippet) << "\""
                 << ",\"score\":" << r.score
                 << ",\"bm25_score\":" << r.bm25_score
                 << ",\"pagerank_score\":" << r.pagerank_score
                 << ",\"matched_terms\":" << r.matched_terms
                 << ",\"matched_phrases\":" << r.matched_phrases << "}";
        }
        json << "]}";
    } else if (req.mode == "autocomplete") {
        const auto suggestions = trie.autocomplete(req.text, req.top_k);
        const double latency_ms = std::chrono::duration<double, std::milli>(Clock::now() - qstart).count();
        json << "{\"mode\":\"autocomplete\""
             << ",\"prefix\":\"" << json_escape(req.text) << "\""
             << ",\"index_loaded\":" << (index_loaded ? "true" : "false")
             << ",\"term_count\":" << trie.size()
             << ",\"result_count\":" << suggestions.size()
             << ",\"load_ms\":" << load_ms
             << ",\"latency_ms\":" << latency_ms;
        if (!load_note.empty()) json << ",\"note\":\"" << json_escape(load_note) << "\"";
        json << ",\"suggestions\":[";
        for (std::size_t i = 0; i < suggestions.size(); ++i) {
            if (i > 0) json << ",";
            json << "{\"term\":\"" << json_escape(suggestions[i].term) << "\""
                 << ",\"frequency\":" << suggestions[i].frequency << "}";
        }
        json << "]}";
    } else if (req.mode == "suggest") {
        const auto matches = trie.fuzzy_suggest(req.text, req.max_dist, req.top_k);
        const double latency_ms = std::chrono::duration<double, std::milli>(Clock::now() - qstart).count();
        json << "{\"mode\":\"suggest\""
             << ",\"query\":\"" << json_escape(req.text) << "\""
             << ",\"max_distance\":" << req.max_dist
             << ",\"index_loaded\":" << (index_loaded ? "true" : "false")
             << ",\"term_count\":" << trie.size()
             << ",\"result_count\":" << matches.size()
             << ",\"load_ms\":" << load_ms
             << ",\"latency_ms\":" << latency_ms;
        if (!load_note.empty()) json << ",\"note\":\"" << json_escape(load_note) << "\"";
        json << ",\"matches\":[";
        for (std::size_t i = 0; i < matches.size(); ++i) {
            if (i > 0) json << ",";
            json << "{\"term\":\"" << json_escape(matches[i].term) << "\""
                 << ",\"distance\":" << matches[i].distance
                 << ",\"frequency\":" << matches[i].frequency << "}";
        }
        json << "]}";
    } else {
        json << "{\"error\":\"unknown mode: " << json_escape(req.mode) << "\"}";
    }

    return json.str();
}

void load_state(const std::filesystem::path& index_path,
                bool need_trie,
                searchx::InvertedIndex& index,
                searchx::Trie& trie,
                bool& index_loaded,
                std::string& load_note,
                double& load_ms) {
    const auto start = Clock::now();
    searchx::InvertedIndex next_idx;
    searchx::Trie next_trie;
    index_loaded = false;
    load_note.clear();

    if (!index_path.empty()) {
        if (!std::filesystem::exists(index_path)) {
            load_note = "Index file not found; running with empty index.";
        } else {
            next_idx = searchx::InvertedIndex::load_binary_mmap(index_path);
            if (need_trie) next_idx.populate_trie(next_trie);
            index_loaded = true;
        }
    }
    index = std::move(next_idx);
    if (need_trie) trie = std::move(next_trie);
    load_ms = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

#ifdef _WIN32
int run_tcp_daemon(const std::filesystem::path& index_path, int port) {
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        std::cerr << "{\"error\":\"WSAStartup failed\"}\n";
        return 1;
    }

    searchx::InvertedIndex index;
    searchx::Trie trie;
    bool index_loaded = false;
    std::string load_note;
    double load_ms = 0.0;
    try {
        load_state(index_path, true, index, trie, index_loaded, load_note, load_ms);
    } catch (const std::exception& ex) {
        std::cerr << "{\"error\":\"" << json_escape(ex.what()) << "\"}\n";
        WSACleanup();
        return 1;
    }

    SOCKET listen_sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listen_sock == INVALID_SOCKET) {
        WSACleanup();
        return 1;
    }
    int opt = 1;
    setsockopt(listen_sock, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&opt), sizeof(opt));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(static_cast<u_short>(port));
    inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr); // loopback ONLY!

    if (bind(listen_sock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == SOCKET_ERROR ||
        listen(listen_sock, 16) == SOCKET_ERROR) {
        std::cerr << "{\"error\":\"Failed to bind 127.0.0.1:" << port << "\"}\n";
        closesocket(listen_sock);
        WSACleanup();
        return 1;
    }

    std::cout << "{\"mode\":\"daemon\",\"listen\":\"127.0.0.1:" << port
              << "\",\"index_loaded\":" << (index_loaded ? "true" : "false")
              << ",\"doc_count\":" << index.doc_count()
              << ",\"load_ms\":" << std::fixed << std::setprecision(3) << load_ms << "}\n"
              << std::flush;

    for (;;) {
        SOCKET client = accept(listen_sock, nullptr, nullptr);
        if (client == INVALID_SOCKET) continue;

        std::string buf;
        char chunk[4096];
        for (;;) {
            const int n = recv(client, chunk, sizeof(chunk), 0);
            if (n <= 0) break;
            buf.append(chunk, static_cast<std::size_t>(n));
            if (buf.size() > 65536) break;

            std::size_t nl = std::string::npos;
            while ((nl = buf.find('\n')) != std::string::npos) {
                std::string line = buf.substr(0, nl);
                buf.erase(0, nl + 1);
                if (line.empty()) continue;

                EngineRequest req;
                req.mode = extract_json_string(line, "mode");
                req.text = extract_json_string(line, "query");
                if (req.text.empty()) req.text = extract_json_string(line, "prefix");
                req.top_k = static_cast<std::size_t>(std::max(1.0, extract_json_number(line, "k", 10.0)));
                req.max_dist = static_cast<std::size_t>(std::max(1.0, extract_json_number(line, "max_dist", 2.0)));
                req.k1 = extract_json_number(line, "k1", 1.5);
                req.b = extract_json_number(line, "b", 0.75);
                req.pr_weight = extract_json_number(line, "pr_weight", 0.35);

                std::string reply;
                if (req.mode == "reload") {
                    try {
                        load_state(index_path, true, index, trie, index_loaded, load_note, load_ms);
                        reply = "{\"mode\":\"reload\",\"ok\":true,\"doc_count\":" +
                                std::to_string(index.doc_count()) + "}";
                    } catch (const std::exception& ex) {
                        reply = "{\"mode\":\"reload\",\"ok\":false,\"error\":\"" +
                                json_escape(ex.what()) + "\"}";
                    }
                } else {
                    reply = execute_request(index, trie, index_loaded, load_note, 0.0, req);
                }
                reply.push_back('\n');
                send(client, reply.data(), static_cast<int>(reply.size()), 0);
            }
        }
        closesocket(client);
    }

    closesocket(listen_sock);
    WSACleanup();
    return 0;
}
#endif

void print_usage(const char* prog) {
    std::cout
        << "SearchX Engine CLI (BM25F + mmap + Loopback Daemon)\n"
        << "Usage:\n"
        << "  " << prog << " [options]\n\n"
        << "Options:\n"
        << "  --index <path>         Load SRHX binary index via mmap (starts empty if omitted)\n"
        << "  --serve <port>         Run persistent JSON-lines daemon on 127.0.0.1:<port>\n"
        << "  --query <text>         Search using BM25F + exact \"phrase\" + PageRank\n"
        << "  --autocomplete <pfx>   Return top-K Trie prefix completions\n"
        << "  --suggest <word>       Return top-K Levenshtein typo corrections\n"
        << "  --k <int>              Max results to return (default: 10)\n"
        << "  --k1 <float>           BM25F TF saturation (default: 1.5)\n"
        << "  --b <float>            BM25 length norm (default: 0.75)\n"
        << "  --pr-weight <float>    Normalized PageRank weight (default: 0.35)\n"
        << "  --max-dist <int>       Max edit distance for --suggest (default: 2)\n"
        << "  --stats                Print index metadata as JSON\n"
        << "  --help                 Show this message\n";
}

} // namespace

int main(int argc, char* argv[]) {
    std::filesystem::path index_path;
    EngineRequest req;
    int serve_port = 0;

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        auto require_value = [&](const char* flag) -> std::string {
            if (i + 1 >= argc) {
                std::cerr << "Error: missing value for " << flag << "\n";
                std::exit(2);
            }
            return argv[++i];
        };

        if (arg == "--help" || arg == "-h") { print_usage(argv[0]); return 0; }
        else if (arg == "--index") index_path = require_value("--index");
        else if (arg == "--serve") serve_port = std::stoi(require_value("--serve"));
        else if (arg == "--query") { req.mode = "query"; req.text = require_value("--query"); }
        else if (arg == "--autocomplete") { req.mode = "autocomplete"; req.text = require_value("--autocomplete"); }
        else if (arg == "--suggest") { req.mode = "suggest"; req.text = require_value("--suggest"); }
        else if (arg == "--stats") { req.mode = "stats"; }
        else if (arg == "--k") req.top_k = std::stoull(require_value("--k"));
        else if (arg == "--k1") req.k1 = std::stod(require_value("--k1"));
        else if (arg == "--b") req.b = std::stod(require_value("--b"));
        else if (arg == "--pr-weight") req.pr_weight = std::stod(require_value("--pr-weight"));
        else if (arg == "--max-dist") req.max_dist = std::stoull(require_value("--max-dist"));
        else {
            std::cerr << "Error: unknown argument '" << arg << "'\n";
            print_usage(argv[0]);
            return 2;
        }
    }

#ifdef _WIN32
    if (serve_port > 0) {
        return run_tcp_daemon(index_path, serve_port);
    }
#endif

    if (req.mode.empty()) {
        print_usage(argv[0]);
        return 0;
    }

    searchx::InvertedIndex index;
    searchx::Trie trie;
    bool index_loaded = false;
    std::string load_note;
    double load_ms = 0.0;

    try {
        const bool need_trie = (req.mode == "autocomplete" || req.mode == "suggest");
        load_state(index_path, need_trie, index, trie, index_loaded, load_note, load_ms);
    } catch (const std::exception& ex) {
        std::cerr << "{\"error\":\"" << json_escape(ex.what()) << "\"}\n";
        return 1;
    }

    std::cout << execute_request(index, trie, index_loaded, load_note, load_ms, req) << "\n";
    return 0;
}
