#pragma once

#include <libpq-fe.h>

#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "pagerank.hpp"

namespace searchx {

struct StoredDocument {
    std::int64_t id = 0;
    std::string url;
    std::string title;
    std::string snippet;
    std::string raw_path;
    double pagerank_score = 0.0;
};

struct PgStats {
    std::int64_t documents = 0;
    std::int64_t pending = 0;
    std::int64_t visiting = 0;
    std::int64_t completed = 0;
    std::int64_t failed = 0;
    std::int64_t links = 0;
};

/**
 * Thread-safe PostgreSQL storage adapter using libpq + parameterized queries.
 *
 * Security & Memory Safety:
 *   - Uses PQexecParams() exclusively — crawled URLs, titles, and snippets are
 *     NEVER interpolated into SQL strings (prevents SQL injection completely).
 *   - PGconn and PGresult are owned by std::unique_ptr custom deleters so
 *     connections and result buffers cannot leak on exceptions (Rule 1).
 *   - Serializes libpq calls with a std::mutex (libpq PGconn is not safe for
 *     simultaneous use across threads without synchronization).
 */
class PgStore {
public:
    PgStore(const std::string& host,
            const std::string& port,
            const std::string& dbname,
            const std::string& user,
            const std::string& password) {
        const char* keywords[] = {"host", "port", "dbname", "user", "password", "connect_timeout", nullptr};
        const char* values[] = {
            host.c_str(), port.c_str(), dbname.c_str(),
            user.c_str(), password.c_str(), "5", nullptr
        };
        conn_.reset(PQconnectdbParams(keywords, values, 0));
        if (!conn_ || PQstatus(conn_.get()) != CONNECTION_OK) {
            const std::string err = conn_ ? PQerrorMessage(conn_.get()) : "out of memory";
            throw std::runtime_error("PostgreSQL connection failed: " + err);
        }
    }

    PgStore(const PgStore&) = delete;
    PgStore& operator=(const PgStore&) = delete;

    /** Inserts a discovered URL into crawl_queue (no-op if already known). */
    void enqueue_url(const std::string& url, int depth) {
        const std::string depth_str = std::to_string(depth);
        const char* params[2] = {url.c_str(), depth_str.c_str()};
        exec_params(
            "INSERT INTO crawl_queue (url, status, depth) "
            "VALUES ($1, 'pending', $2::int) "
            "ON CONFLICT (url) DO NOTHING",
            2, params);
    }

    /** Atomically marks a URL as 'visiting' (inserting it first if needed). */
    void mark_visiting(const std::string& url, int depth) {
        const std::string depth_str = std::to_string(depth);
        const char* params[2] = {url.c_str(), depth_str.c_str()};
        exec_params(
            "INSERT INTO crawl_queue (url, status, depth, updated_at) "
            "VALUES ($1, 'visiting', $2::int, NOW()) "
            "ON CONFLICT (url) DO UPDATE "
            "SET status = 'visiting', updated_at = NOW()",
            2, params);
    }

    /** Marks a URL as 'completed'. */
    void mark_completed(const std::string& url) {
        const char* params[1] = {url.c_str()};
        exec_params(
            "UPDATE crawl_queue "
            "SET status = 'completed', updated_at = NOW(), error_message = NULL "
            "WHERE url = $1",
            1, params);
    }

    /** Marks a URL as 'failed' with a diagnostic message. */
    void mark_failed(const std::string& url, const std::string& error_message,
                     const std::string& error_class = "permanent") {
        const char* params[3] = {url.c_str(), error_message.c_str(), error_class.c_str()};
        exec_params(
            "UPDATE crawl_queue "
            "SET status = 'failed', updated_at = NOW(), error_message = $2, error_class = $3 "
            "WHERE url = $1",
            3, params);
    }

    /** Marks a URL as 'skipped' (robots.txt disallow, non-HTML, SSRF block). */
    void mark_skipped(const std::string& url, const std::string& reason,
                      const std::string& error_class = "skipped") {
        const char* params[3] = {url.c_str(), reason.c_str(), error_class.c_str()};
        exec_params(
            "UPDATE crawl_queue "
            "SET status = 'skipped', updated_at = NOW(), error_message = $2, error_class = $3 "
            "WHERE url = $1",
            3, params);
    }

    /**
     * Schedules an exponential-backoff retry for transient errors (429/503/timeout)
     * while retry_count < max_retries; otherwise marks permanently 'failed'.
     */
    void mark_retry_or_fail(const std::string& url,
                            const std::string& error_message,
                            const std::string& error_class = "transient") {
        const char* params[3] = {url.c_str(), error_message.c_str(), error_class.c_str()};
        exec_params(
            "UPDATE crawl_queue SET "
            "  retry_count = retry_count + 1, "
            "  error_message = $2, "
            "  error_class = $3, "
            "  updated_at = NOW(), "
            "  status = CASE WHEN retry_count + 1 >= max_retries THEN 'failed' ELSE 'pending' END, "
            "  next_retry_at = CASE WHEN retry_count + 1 >= max_retries THEN NULL "
            "    ELSE NOW() + make_interval(secs => LEAST(3600, 30 * (1 << LEAST(retry_count, 6)))) END "
            "WHERE url = $1",
            3, params);
    }

    /** Recovers rows stuck in 'visiting' after a crash back to 'pending'. */
    std::size_t recover_stale_visiting(int stale_minutes = 15) {
        const std::string mins = std::to_string(stale_minutes);
        const char* params[1] = {mins.c_str()};
        ResultPtr res = exec_params(
            "UPDATE crawl_queue "
            "SET status = 'pending', updated_at = NOW(), error_class = 'recovered' "
            "WHERE status = 'visiting' AND updated_at < NOW() - make_interval(mins => $1::int)",
            1, params);
        const char* affected = PQcmdTuples(res.get());
        return (affected && *affected != '\0') ? static_cast<std::size_t>(std::stoull(affected)) : 0;
    }

    /** Loads already-completed URLs to avoid redundant re-crawling across runs. */
    [[nodiscard]] std::vector<std::string> fetch_completed_urls() {
        ResultPtr res = exec_params(
            "SELECT url FROM crawl_queue WHERE status = 'completed'",
            0, nullptr, /*expect_tuples=*/true);
        const int rows = PQntuples(res.get());
        std::vector<std::string> urls;
        urls.reserve(static_cast<std::size_t>(rows));
        for (int i = 0; i < rows; ++i) urls.emplace_back(PQgetvalue(res.get(), i, 0));
        return urls;
    }

    /** Upserts crawled document metadata and returns its database id. */
    std::int64_t upsert_document(const std::string& url,
                                 const std::string& title,
                                 const std::string& snippet,
                                 const std::string& raw_path,
                                 std::int64_t content_length) {
        const std::string len_str = std::to_string(content_length);
        const char* params[5] = {
            url.c_str(), title.c_str(), snippet.c_str(), raw_path.c_str(), len_str.c_str()
        };
        ResultPtr res = exec_params(
            "INSERT INTO documents (url, title, snippet, raw_path, content_length, last_crawled) "
            "VALUES ($1, $2, $3, $4, $5::int, NOW()) "
            "ON CONFLICT (url) DO UPDATE SET "
            "  title = EXCLUDED.title, "
            "  snippet = EXCLUDED.snippet, "
            "  raw_path = EXCLUDED.raw_path, "
            "  content_length = EXCLUDED.content_length, "
            "  last_crawled = NOW() "
            "RETURNING id",
            5, params, /*expect_tuples=*/true);
        return std::stoll(PQgetvalue(res.get(), 0, 0));
    }

    /** Stores outgoing directed edges (source_url -> target_url) for Phase 4 PageRank. */
    void insert_links(const std::string& source_url, const std::vector<std::string>& targets) {
        if (targets.empty()) return;
        std::lock_guard<std::mutex> lock(mu_);
        exec_raw_locked("BEGIN");
        try {
            for (const auto& target : targets) {
                if (target == source_url) continue; // ignore self-loops in link graph
                const char* params[2] = {source_url.c_str(), target.c_str()};
                exec_params_locked(
                    "INSERT INTO links (source_url, target_url) "
                    "VALUES ($1, $2) ON CONFLICT DO NOTHING",
                    2, params, false);
            }
            exec_raw_locked("COMMIT");
        } catch (...) {
            try { exec_raw_locked("ROLLBACK"); } catch (...) {}
            throw;
        }
    }

    /** Fetches all crawled documents for Phase 3 indexing & Phase 4 PageRank. */
    [[nodiscard]] std::vector<StoredDocument> fetch_all_documents() {
        ResultPtr res = exec_params(
            "SELECT id, url, title, snippet, COALESCE(raw_path, ''), pagerank_score "
            "FROM documents ORDER BY id ASC",
            0, nullptr, /*expect_tuples=*/true);
        const int rows = PQntuples(res.get());
        std::vector<StoredDocument> docs;
        docs.reserve(static_cast<std::size_t>(rows));
        for (int i = 0; i < rows; ++i) {
            StoredDocument d;
            d.id = std::stoll(PQgetvalue(res.get(), i, 0));
            d.url = PQgetvalue(res.get(), i, 1);
            d.title = PQgetvalue(res.get(), i, 2);
            d.snippet = PQgetvalue(res.get(), i, 3);
            d.raw_path = PQgetvalue(res.get(), i, 4);
            d.pagerank_score = std::stod(PQgetvalue(res.get(), i, 5));
            docs.push_back(std::move(d));
        }
        return docs;
    }

    /** Fetches all directed link graph edges for Phase 4 PageRank. */
    [[nodiscard]] std::vector<LinkEdge> fetch_all_links() {
        ResultPtr res = exec_params(
            "SELECT source_url, target_url FROM links",
            0, nullptr, /*expect_tuples=*/true);
        const int rows = PQntuples(res.get());
        std::vector<LinkEdge> edges;
        edges.reserve(static_cast<std::size_t>(rows));
        for (int i = 0; i < rows; ++i) {
            edges.push_back(LinkEdge{
                PQgetvalue(res.get(), i, 0),
                PQgetvalue(res.get(), i, 1)
            });
        }
        return edges;
    }

    /** Persists computed PageRank scores onto matching `documents` rows atomically. */
    std::size_t update_pagerank_scores(const std::vector<std::pair<std::string, double>>& scores) {
        if (scores.empty()) return 0;
        std::lock_guard<std::mutex> lock(mu_);
        std::size_t updated = 0;
        exec_raw_locked("BEGIN");
        try {
            for (const auto& [url, score] : scores) {
                const std::string score_str = std::to_string(score);
                const char* params[2] = {score_str.c_str(), url.c_str()};
                ResultPtr res = exec_params_locked(
                    "UPDATE documents SET pagerank_score = $1::double precision WHERE url = $2",
                    2, params, false);
                const char* affected = PQcmdTuples(res.get());
                if (affected && *affected != '\0') {
                    updated += static_cast<std::size_t>(std::stoull(affected));
                }
            }
            exec_raw_locked("COMMIT");
        } catch (...) {
            try { exec_raw_locked("ROLLBACK"); } catch (...) {}
            throw;
        }
        return updated;
    }

    /** Returns live row counts across crawler tables. */
    [[nodiscard]] PgStats stats() {
        PgStats s;
        ResultPtr res = exec_params(
            "SELECT "
            "  (SELECT COUNT(*) FROM documents), "
            "  (SELECT COUNT(*) FROM crawl_queue WHERE status = 'pending'), "
            "  (SELECT COUNT(*) FROM crawl_queue WHERE status = 'visiting'), "
            "  (SELECT COUNT(*) FROM crawl_queue WHERE status = 'completed'), "
            "  (SELECT COUNT(*) FROM crawl_queue WHERE status = 'failed'), "
            "  (SELECT COUNT(*) FROM links)",
            0, nullptr, /*expect_tuples=*/true);
        s.documents = std::stoll(PQgetvalue(res.get(), 0, 0));
        s.pending   = std::stoll(PQgetvalue(res.get(), 0, 1));
        s.visiting  = std::stoll(PQgetvalue(res.get(), 0, 2));
        s.completed = std::stoll(PQgetvalue(res.get(), 0, 3));
        s.failed    = std::stoll(PQgetvalue(res.get(), 0, 4));
        s.links     = std::stoll(PQgetvalue(res.get(), 0, 5));
        return s;
    }

private:
    struct ConnDeleter {
        void operator()(PGconn* c) const noexcept { if (c) PQfinish(c); }
    };
    struct ResultDeleter {
        void operator()(PGresult* r) const noexcept { if (r) PQclear(r); }
    };
    using ConnPtr = std::unique_ptr<PGconn, ConnDeleter>;
    using ResultPtr = std::unique_ptr<PGresult, ResultDeleter>;

    void exec_raw_locked(const char* sql) {
        ResultPtr res(PQexec(conn_.get(), sql));
        const auto status = PQresultStatus(res.get());
        if (status != PGRES_COMMAND_OK && status != PGRES_TUPLES_OK) {
            throw std::runtime_error(std::string("SQL error: ") + PQerrorMessage(conn_.get()));
        }
    }

    ResultPtr exec_params_locked(const char* sql,
                                 int n_params,
                                 const char* const* params,
                                 bool expect_tuples) {
        ResultPtr res(PQexecParams(conn_.get(), sql, n_params, nullptr, params,
                                   nullptr, nullptr, 0));
        const auto expected = expect_tuples ? PGRES_TUPLES_OK : PGRES_COMMAND_OK;
        if (!res || PQresultStatus(res.get()) != expected) {
            throw std::runtime_error(std::string("SQL error: ") + PQerrorMessage(conn_.get()));
        }
        return res;
    }

    ResultPtr exec_params(const char* sql,
                          int n_params,
                          const char* const* params,
                          bool expect_tuples = false) {
        std::lock_guard<std::mutex> lock(mu_);
        return exec_params_locked(sql, n_params, params, expect_tuples);
    }

    ConnPtr conn_;
    std::mutex mu_;
};

} // namespace searchx
