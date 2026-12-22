#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <queue>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "html_parser.hpp"
#include "http_client.hpp"
#include "pg_store.hpp"
#include "robots.hpp"
#include "url.hpp"

namespace searchx {

struct CrawlerConfig {
    std::vector<std::string> seed_urls;
    std::filesystem::path raw_dir = "data/raw";
    std::size_t max_pages = 20;
    int max_depth = 2;
    std::size_t threads = 4;
    int min_delay_ms = 500;         // politeness delay per host
    bool same_host_only = true;     // safety default so local tests stay bounded
    bool respect_robots = true;
    std::string user_agent = "SearchXBot";
};

struct CrawlSummary {
    std::size_t pages_saved = 0;
    std::size_t pages_failed = 0;
    std::size_t skipped_robots = 0;
    std::size_t skipped_non_html = 0;
    std::size_t links_discovered = 0;
    double elapsed_ms = 0.0;
};

/**
 * Multithreaded BFS Web Crawler.
 *
 * Architecture & Concurrency Design:
 *   - Shared FIFO frontier queue gives Breadth-First Search order (explores
 *     depth 0, then depth 1, etc. — avoids getting trapped in deep infinite paths).
 *   - Strict lock discipline: NO thread ever holds two mutexes simultaneously
 *     (eliminates deadlocks by construction).
 *       * `frontier_mu_` guards `frontier_`, `seen_urls_`, and `active_workers_`.
 *       * `robots_mu_`   guards the per-origin `robots_cache_`.
 *       * `rate_mu_`     guards per-host `next_allowed_time_`.
 *   - Politeness: sleeps per-host until max(min_delay_ms, robots Crawl-delay)
 *     has elapsed before issuing the next GET to that domain.
 *   - Clean Termination: workers sleep on `frontier_cv_` when the queue is empty
 *     while other threads are still active; once `active_workers_ == 0` with an
 *     empty queue (or `pages_saved_ >= max_pages`), every thread exits cleanly.
 */
class Crawler {
public:
    Crawler(CrawlerConfig config, PgStore& store, const HttpClient& client)
        : cfg_(std::move(config)), store_(store), client_(client) {}

    CrawlSummary run() {
        const auto start = std::chrono::steady_clock::now();
        std::filesystem::create_directories(cfg_.raw_dir);

        // Crash recovery & cross-run deduplication before seeding.
        store_.recover_stale_visiting(15);
        for (const auto& done_url : store_.fetch_completed_urls()) {
            seen_urls_.insert(done_url);
        }

        // Seed canonicalized URLs and record allowed hosts if same_host_only is set.
        for (const auto& raw : cfg_.seed_urls) {
            auto parsed = url::parse(raw);
            if (!parsed) {
                std::cerr << "[WARN] Ignoring invalid seed URL: " << raw << "\n";
                continue;
            }
            if (cfg_.same_host_only) {
                allowed_hosts_.insert(parsed->host);
            }
            const std::string canon = parsed->to_string();
            if (seen_urls_.insert(canon).second) {
                frontier_.push(QueueItem{*parsed, 0});
                store_.enqueue_url(canon, 0);
            }
        }

        if (frontier_.empty()) {
            return {};
        }

        const std::size_t worker_count = std::max<std::size_t>(1, std::min(cfg_.threads, cfg_.max_pages));
        std::vector<std::thread> workers;
        workers.reserve(worker_count);
        for (std::size_t i = 0; i < worker_count; ++i) {
            workers.emplace_back([this]() { worker_loop(); });
        }
        for (auto& t : workers) {
            t.join();
        }

        const auto end = std::chrono::steady_clock::now();
        CrawlSummary summary;
        summary.pages_saved = pages_saved_.load();
        summary.pages_failed = pages_failed_.load();
        summary.skipped_robots = skipped_robots_.load();
        summary.skipped_non_html = skipped_non_html_.load();
        summary.links_discovered = links_discovered_.load();
        summary.elapsed_ms = std::chrono::duration<double, std::milli>(end - start).count();
        return summary;
    }

private:
    struct QueueItem {
        ParsedUrl url;
        int depth = 0;
    };

    void worker_loop() {
        for (;;) {
            QueueItem item;
            {
                std::unique_lock<std::mutex> lock(frontier_mu_);
                frontier_cv_.wait(lock, [this]() {
                    return stop_.load() ||
                           !frontier_.empty() ||
                           active_workers_ == 0;
                });

                if (stop_.load() || pages_claimed_.load() >= cfg_.max_pages) {
                    stop_.store(true);
                    frontier_cv_.notify_all();
                    return;
                }
                if (frontier_.empty()) {
                    if (active_workers_ == 0) {
                        frontier_cv_.notify_all();
                        return;
                    }
                    continue;
                }

                item = std::move(frontier_.front());
                frontier_.pop();
                ++active_workers_;
                ++pages_claimed_;
            }

            process_url(item);

            {
                std::lock_guard<std::mutex> lock(frontier_mu_);
                --active_workers_;
                frontier_cv_.notify_all();
            }
        }
    }

    RobotsRules get_robots(const ParsedUrl& target) {
        if (!cfg_.respect_robots) return RobotsRules::allow_all();
        const std::string origin = target.origin();

        // Coalesce concurrent requests for the same origin so /robots.txt is fetched once.
        {
            std::unique_lock<std::mutex> lock(robots_mu_);
            robots_cv_.wait(lock, [this, &origin]() {
                return robots_inflight_.find(origin) == robots_inflight_.end();
            });
            if (auto it = robots_cache_.find(origin); it != robots_cache_.end()) {
                return it->second;
            }
            robots_inflight_.insert(origin);
        }

        // Fetch /robots.txt politely outside the lock.
        auto robots_url = url::parse(origin + "/robots.txt");
        RobotsRules rules = RobotsRules::allow_all();
        if (robots_url) {
            enforce_politeness(target.host_key(), cfg_.min_delay_ms);
            const HttpResponse resp = client_.get(*robots_url);
            if (!resp.ok || resp.status_code >= 500) {
                rules = RobotsRules::disallow_all();
            } else if (resp.status_code >= 200 && resp.status_code < 300) {
                rules = RobotsRules::parse(resp.body, cfg_.user_agent);
            } else {
                rules = RobotsRules::allow_all();
            }
        }

        {
            std::lock_guard<std::mutex> lock(robots_mu_);
            robots_cache_.emplace(origin, rules);
            robots_inflight_.erase(origin);
        }
        robots_cv_.notify_all();
        return rules;
    }

    void enforce_politeness(const std::string& host_key, int delay_ms) {
        if (delay_ms <= 0) return;
        std::chrono::steady_clock::time_point sleep_until;
        const auto now = std::chrono::steady_clock::now();
        {
            std::lock_guard<std::mutex> lock(rate_mu_);
            auto& next = next_allowed_time_[host_key];
            if (now >= next) {
                sleep_until = now;
                next = now + std::chrono::milliseconds(delay_ms);
            } else {
                sleep_until = next;
                next = sleep_until + std::chrono::milliseconds(delay_ms);
            }
        }
        if (sleep_until > now) {
            std::this_thread::sleep_until(sleep_until);
        }
    }

    void process_url(const QueueItem& item) {
        const std::string canon_url = item.url.to_string();

        try {
            // 1. Check robots.txt
            const RobotsRules rules = get_robots(item.url);
            if (!rules.is_allowed(item.url.target())) {
                ++skipped_robots_;
                store_.mark_skipped(canon_url, "Blocked by robots.txt", "robots");
                return;
            }

            // 2. Mark visiting & enforce host politeness delay
            store_.mark_visiting(canon_url, item.depth);
            int delay_ms = cfg_.min_delay_ms;
            if (auto cd = rules.crawl_delay_seconds()) {
                delay_ms = std::max(delay_ms, static_cast<int>(*cd * 1000.0));
            }
            enforce_politeness(item.url.host_key(), delay_ms);

            // 3. Fetch HTTP/HTTPS response (SSRF-guarded on initial URL + every redirect hop)
            const HttpResponse resp = client_.get(item.url);
            if (!resp.ok) {
                if (resp.error.find("SSRF") != std::string::npos ||
                    resp.error.find("Blocked internal") != std::string::npos) {
                    ++skipped_robots_;
                    store_.mark_skipped(canon_url, resp.error, "ssrf");
                } else {
                    ++pages_failed_;
                    store_.mark_retry_or_fail(canon_url, resp.error, "transient_network");
                }
                return;
            }
            if (resp.status_code == 429 || resp.status_code == 502 ||
                resp.status_code == 503 || resp.status_code == 504) {
                ++pages_failed_;
                store_.mark_retry_or_fail(canon_url, "HTTP " + std::to_string(resp.status_code), "transient_http");
                return;
            }
            if (resp.status_code < 200 || resp.status_code >= 300) {
                ++pages_failed_;
                store_.mark_failed(canon_url, "HTTP " + std::to_string(resp.status_code), "permanent_http");
                return;
            }
            if (!resp.is_html()) {
                ++skipped_non_html_;
                store_.mark_skipped(canon_url, "Non-HTML Content-Type: " + resp.content_type, "non_html");
                return;
            }

            // 4. Parse HTML (title, visible text, outgoing links)
            const ParsedUrl effective_url = url::parse(resp.final_url).value_or(item.url);
            const ParsedPage parsed = HtmlParser::parse(resp.body, effective_url);
            const std::string title = parsed.title.empty() ? effective_url.host : parsed.title;
            const std::string snippet = HtmlParser::make_snippet(parsed);

            // 5. Persist raw HTML under data/raw/<hash>.html
            const std::string hash = url::fnv1a_hex64(canon_url);
            const std::filesystem::path raw_file = cfg_.raw_dir / (hash + ".html");
            {
                std::ofstream out(raw_file, std::ios::binary | std::ios::trunc);
                if (!out) {
                    throw std::runtime_error("Failed to write raw HTML file: " + raw_file.string());
                }
                out.write(resp.body.data(), static_cast<std::streamsize>(resp.body.size()));
            }

            // 6. Store document metadata & outgoing link edges in PostgreSQL
            store_.upsert_document(canon_url, title, snippet, raw_file.string(),
                                   static_cast<std::int64_t>(resp.body.size()));
            store_.insert_links(canon_url, parsed.links);
            store_.mark_completed(canon_url);
            ++pages_saved_;
            links_discovered_ += parsed.links.size();

            // 7. Enqueue newly discovered links if within max_depth
            if (item.depth < cfg_.max_depth && !stop_.load()) {
                for (const auto& link : parsed.links) {
                    auto next_url = url::parse(link);
                    if (!next_url) continue;
                    if (cfg_.same_host_only &&
                        allowed_hosts_.find(next_url->host) == allowed_hosts_.end()) {
                        continue;
                    }

                    bool is_new = false;
                    {
                        std::lock_guard<std::mutex> lock(frontier_mu_);
                        if (seen_urls_.insert(link).second) {
                            frontier_.push(QueueItem{*next_url, item.depth + 1});
                            is_new = true;
                        }
                    }
                    if (is_new) {
                        store_.enqueue_url(link, item.depth + 1);
                        frontier_cv_.notify_one();
                    }
                }
            }
        } catch (const std::exception& ex) {
            ++pages_failed_;
            try { store_.mark_failed(canon_url, ex.what()); } catch (...) {}
        }
    }

    CrawlerConfig cfg_;
    PgStore& store_;
    const HttpClient& client_;

    std::unordered_set<std::string> allowed_hosts_;

    std::mutex frontier_mu_;
    std::condition_variable frontier_cv_;
    std::queue<QueueItem> frontier_;
    std::unordered_set<std::string> seen_urls_;
    std::size_t active_workers_ = 0;

    std::mutex robots_mu_;
    std::condition_variable robots_cv_;
    std::unordered_map<std::string, RobotsRules> robots_cache_;
    std::unordered_set<std::string> robots_inflight_;

    std::mutex rate_mu_;
    std::unordered_map<std::string, std::chrono::steady_clock::time_point> next_allowed_time_;

    std::atomic<bool> stop_{false};
    std::atomic<std::size_t> pages_claimed_{0};
    std::atomic<std::size_t> pages_saved_{0};
    std::atomic<std::size_t> pages_failed_{0};
    std::atomic<std::size_t> skipped_robots_{0};
    std::atomic<std::size_t> skipped_non_html_{0};
    std::atomic<std::size_t> links_discovered_{0};
};

} // namespace searchx
