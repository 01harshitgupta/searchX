#include <iostream>
#include <string>

#include "html_parser.hpp"
#include "robots.hpp"
#include "url.hpp"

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

void test_url_canonicalization_and_resolution() {
    auto u1 = searchx::url::parse("HTTPS://Example.COM:443/a/b/../c#section");
    check(u1.has_value(), "parse valid HTTPS URL");
    check(u1->to_string() == "https://example.com/a/c",
          "canonicalize scheme, host, default port, dot segments, fragment",
          "got " + (u1 ? u1->to_string() : "<null>"));

    auto u_custom = searchx::url::parse("http://localhost:8080/search?q=cpp");
    check(u_custom.has_value() && u_custom->origin() == "http://localhost:8080",
          "preserve non-default port");
    check(u_custom->target() == "/search?q=cpp", "preserve query in target");

    check(!searchx::url::parse("mailto:user@example.com").has_value(), "reject mailto");
    check(!searchx::url::parse("javascript:void(0)").has_value(), "reject javascript");

    auto base = searchx::url::parse("https://docs.example.org/guide/intro/index.html");
    check(searchx::url::resolve(*base, "next.html")->to_string() ==
          "https://docs.example.org/guide/intro/next.html", "resolve sibling relative link");
    check(searchx::url::resolve(*base, "../ref/")->to_string() ==
          "https://docs.example.org/guide/ref/", "resolve parent relative link");
    check(searchx::url::resolve(*base, "/home")->to_string() ==
          "https://docs.example.org/home", "resolve root-relative link");
    check(searchx::url::resolve(*base, "//cdn.example.org/a.html")->to_string() ==
          "https://cdn.example.org/a.html", "resolve protocol-relative link");
    check(!searchx::url::resolve(*base, "#top").has_value(), "ignore pure fragment link");
    check(searchx::url::resolve(*base, "?page=2")->to_string() ==
          "https://docs.example.org/guide/intro/index.html?page=2", "resolve query-only link");

    const std::string h1 = searchx::url::fnv1a_hex64("https://example.com/");
    const std::string h2 = searchx::url::fnv1a_hex64("https://example.com/other");
    check(h1.size() == 16 && h1 != h2, "fnv1a_hex64 produces distinct 16-char hashes");

    auto u_track = searchx::url::parse("https://example.com/page?b=2&utm_source=x&fbclid=123&a=1");
    check(u_track.has_value() && u_track->to_string() == "https://example.com/page?a=1&b=2",
          "strips tracking params and sorts query params canonically",
          "got " + (u_track ? u_track->to_string() : "<null>"));
}

void test_robots_txt_rules() {
    const std::string sample = R"(
# Global rules
User-agent: *
Disallow: /admin
Disallow: /private/
Allow: /private/public-page
Disallow: /*.pdf$
Crawl-delay: 1.5

User-agent: SearchXBot
Disallow: /secret/
Allow: /secret/ok
)";

    const auto rules = searchx::RobotsRules::parse(sample, "SearchXBot");
    check(!rules.is_allowed("/secret/file"), "specific UA group disallows /secret/file");
    check(rules.is_allowed("/secret/ok"), "longest-match Allow overrides Disallow");
    check(rules.is_allowed("/admin"), "specific UA group overrides wildcard group");

    const auto wild = searchx::RobotsRules::parse(sample, "OtherBot");
    check(!wild.is_allowed("/admin/panel"), "wildcard disallows /admin/panel");
    check(!wild.is_allowed("/private/secret"), "wildcard disallows /private/secret");
    check(wild.is_allowed("/private/public-page"), "wildcard Allow beats shorter Disallow");
    check(!wild.is_allowed("/docs/report.pdf"), "wildcard suffix $ anchor blocks .pdf");
    check(wild.is_allowed("/docs/report.pdf?download=1"), "$ anchor allows when not at end");
    check(wild.crawl_delay_seconds().has_value() && *wild.crawl_delay_seconds() == 1.5,
          "parse Crawl-delay directive");

    const auto empty = searchx::RobotsRules::parse("User-agent: *\nDisallow:\n", "SearchXBot");
    check(empty.is_allowed("/anything"), "empty Disallow permits all");
}

void test_html_parser() {
    const std::string html = R"(
<!DOCTYPE html>
<html>
<head>
  <title>SearchX &amp; C++ Guide</title>
  <meta name="description" content="Learn how inverted indexes &amp; crawlers work.">
  <style>.hidden { display: none; }</style>
</head>
<body>
  <script>var secret = "DO_NOT_INDEX_ME"; if (a < b && c > d) {}</script>
  <!-- HTML comment DO_NOT_INDEX_COMMENT -->
  <h1>Welcome</h1>
  <p>Hello&nbsp;world! Building a <b>search engine</b>.</p>
  <a href="/about#team">About</a>
  <a href="guide/bm25.html">BM25</a>
  <a href="guide/bm25.html">BM25 duplicate</a>
  <a href="mailto:test@example.com">Email</a>
  <a href="https://other.org/page?a=1&amp;b=2">External</a>
</body>
</html>
)";
    const auto page_url = *searchx::url::parse("https://example.org/docs/start.html");
    const auto parsed = searchx::HtmlParser::parse(html, page_url);

    check(parsed.title == "SearchX & C++ Guide", "HTML title extracted and entity-decoded",
          "got '" + parsed.title + "'");
    check(parsed.meta_description == "Learn how inverted indexes & crawlers work.",
          "meta description extracted");
    check(parsed.text.find("Hello world!") != std::string::npos, "visible text decoded &nbps;");
    check(parsed.text.find("DO_NOT_INDEX_ME") == std::string::npos, "script block stripped");
    check(parsed.text.find("display: none") == std::string::npos, "style block stripped");
    check(parsed.text.find("DO_NOT_INDEX_COMMENT") == std::string::npos, "comment stripped");

    check(parsed.links.size() == 3, "links deduplicated and mailto skipped",
          "got " + std::to_string(parsed.links.size()));
    check(parsed.links[0] == "https://example.org/about", "root-relative link resolved");
    check(parsed.links[1] == "https://example.org/docs/guide/bm25.html",
          "relative link resolved against page directory");
    check(parsed.links[2] == "https://other.org/page?a=1&b=2",
          "href &amp; entity decoded properly");

    const std::string snip = searchx::HtmlParser::make_snippet(parsed, 180);
    check(snip == "Learn how inverted indexes & crawlers work.", "snippet prefers meta description");
}

} // namespace

int main() {
    test_url_canonicalization_and_resolution();
    test_robots_txt_rules();
    test_html_parser();

    std::cout << "Phase 2 tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}
