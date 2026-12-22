#pragma once

#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winhttp.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

#include "net_security.hpp"
#include "url.hpp"

namespace searchx {

/**
 * Result of a single HTTP/HTTPS GET request.
 */
struct HttpResponse {
    bool ok = false;                // transport succeeded (even if HTTP 404/500)
    int status_code = 0;
    std::string final_url;          // after redirects
    std::string content_type;       // lowercased Content-Type header value
    std::string body;
    std::string error;

    [[nodiscard]] bool is_html() const {
        return content_type.find("text/html") != std::string::npos ||
               content_type.find("application/xhtml+xml") != std::string::npos;
    }
};

/**
 * RAII HTTP/HTTPS client backed by Windows native WinHTTP.
 *
 * Why WinHTTP?
 *   - Built straight into Windows with OS-managed TLS 1.3 & root certificates.
 *   - Zero OpenSSL/libcurl DLL bundling headaches on localhost (₹0 budget).
 *   - Every HINTERNET handle is owned by std::unique_ptr with WinHttpCloseHandle
 *     so handles can never leak on errors or exceptions (Rule 1).
 */
class HttpClient {
public:
    static constexpr std::size_t kDefaultMaxBodyBytes = 2u * 1024u * 1024u; // 2 MiB safety cap
    static constexpr int kDefaultTimeoutMs = 10000;
    static constexpr int kMaxRedirects = 5;

    explicit HttpClient(std::wstring user_agent = L"SearchXBot/1.0 (+http://localhost/searchx)",
                        int timeout_ms = kDefaultTimeoutMs,
                        std::size_t max_body_bytes = kDefaultMaxBodyBytes)
        : timeout_ms_(timeout_ms),
          max_body_bytes_(max_body_bytes),
          session_(WinHttpOpen(user_agent.c_str(),
                               WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                               WINHTTP_NO_PROXY_NAME,
                               WINHTTP_NO_PROXY_BYPASS,
                               0)) {
        if (session_) {
            WinHttpSetTimeouts(session_.get(), timeout_ms_, timeout_ms_, timeout_ms_, timeout_ms_);
            // Handle redirects manually so we capture the final canonical URL.
            DWORD redirects = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
            WinHttpSetOption(session_.get(), WINHTTP_OPTION_REDIRECT_POLICY,
                             &redirects, sizeof(redirects));
        }
    }

    [[nodiscard]] bool valid() const noexcept { return static_cast<bool>(session_); }

    /**
     * Fetches `initial_url` following up to `kMaxRedirects` HTTP 30x redirects.
     * Note: WinHttp session handles are thread-safe for concurrent requests.
     */
    HttpResponse get(const ParsedUrl& initial_url) const {
        HttpResponse resp;
        if (!session_) {
            resp.error = "WinHTTP session failed to initialize";
            return resp;
        }

        ParsedUrl current = initial_url;
        for (int hop = 0; hop <= kMaxRedirects; ++hop) {
            if (!allow_private_hosts_) {
                std::string block_reason;
                if (!net_security::is_safe_public_host(current.host, block_reason)) {
                    resp.ok = false;
                    resp.error = block_reason;
                    return resp;
                }
            }

            resp = fetch_once(current);
            if (!resp.ok) return resp;

            const bool is_redirect = (resp.status_code == 301 || resp.status_code == 302 ||
                                      resp.status_code == 303 || resp.status_code == 307 ||
                                      resp.status_code == 308);
            if (!is_redirect || resp.final_url.empty()) {
                resp.final_url = current.to_string();
                return resp;
            }
            auto next = url::resolve(current, resp.final_url);
            if (!next) {
                resp.ok = false;
                resp.error = "Invalid redirect target: " + resp.final_url;
                return resp;
            }
            current = *next;
        }

        resp.ok = false;
        resp.error = "Exceeded max redirects";
        return resp;
    }

private:
    struct HandleDeleter {
        void operator()(void* h) const noexcept {
            if (h) WinHttpCloseHandle(static_cast<HINTERNET>(h));
        }
    };
    using HandlePtr = std::unique_ptr<void, HandleDeleter>;

    static std::wstring to_wide(std::string_view utf8) {
        if (utf8.empty()) return {};
        const int needed = MultiByteToWideChar(CP_UTF8, 0, utf8.data(),
                                               static_cast<int>(utf8.size()), nullptr, 0);
        if (needed <= 0) return {};
        std::wstring out(static_cast<std::size_t>(needed), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, utf8.data(),
                            static_cast<int>(utf8.size()), out.data(), needed);
        return out;
    }

    static std::string to_utf8(std::wstring_view wide) {
        if (wide.empty()) return {};
        const int needed = WideCharToMultiByte(CP_UTF8, 0, wide.data(),
                                               static_cast<int>(wide.size()),
                                               nullptr, 0, nullptr, nullptr);
        if (needed <= 0) return {};
        std::string out(static_cast<std::size_t>(needed), '\0');
        WideCharToMultiByte(CP_UTF8, 0, wide.data(),
                            static_cast<int>(wide.size()),
                            out.data(), needed, nullptr, nullptr);
        return out;
    }

    static std::string query_header_utf8(HINTERNET request, DWORD header_flag) {
        DWORD size = 0;
        WinHttpQueryHeaders(request, header_flag, WINHTTP_HEADER_NAME_BY_INDEX,
                            nullptr, &size, WINHTTP_NO_HEADER_INDEX);
        if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || size == 0) return {};
        std::wstring buf(size / sizeof(wchar_t), L'\0');
        if (!WinHttpQueryHeaders(request, header_flag, WINHTTP_HEADER_NAME_BY_INDEX,
                                 buf.data(), &size, WINHTTP_NO_HEADER_INDEX)) {
            return {};
        }
        while (!buf.empty() && buf.back() == L'\0') buf.pop_back();
        return to_utf8(buf);
    }

    HttpResponse fetch_once(const ParsedUrl& u) const {
        HttpResponse resp;
        const std::wstring w_host = to_wide(u.host);
        const std::wstring w_target = to_wide(u.target());

        HandlePtr conn(WinHttpConnect(session_.get(), w_host.c_str(),
                                      static_cast<INTERNET_PORT>(u.port), 0));
        if (!conn) {
            resp.error = "WinHttpConnect failed (err=" + std::to_string(GetLastError()) + ")";
            return resp;
        }

        const DWORD flags = (u.scheme == "https") ? WINHTTP_FLAG_SECURE : 0;
        HandlePtr req(WinHttpOpenRequest(conn.get(), L"GET", w_target.c_str(),
                                         nullptr, WINHTTP_NO_REFERER,
                                         WINHTTP_DEFAULT_ACCEPT_TYPES, flags));
        if (!req) {
            resp.error = "WinHttpOpenRequest failed (err=" + std::to_string(GetLastError()) + ")";
            return resp;
        }

        if (!WinHttpSendRequest(req.get(), WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                                WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
            !WinHttpReceiveResponse(req.get(), nullptr)) {
            resp.error = "HTTP request failed (err=" + std::to_string(GetLastError()) + ")";
            return resp;
        }

        DWORD status = 0;
        DWORD status_size = sizeof(status);
        if (!WinHttpQueryHeaders(req.get(),
                                 WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                 WINHTTP_HEADER_NAME_BY_INDEX,
                                 &status, &status_size, WINHTTP_NO_HEADER_INDEX)) {
            resp.error = "Failed to read HTTP status code";
            return resp;
        }

        resp.ok = true;
        resp.status_code = static_cast<int>(status);
        resp.content_type = url::to_lower_ascii(query_header_utf8(req.get(), WINHTTP_QUERY_CONTENT_TYPE));

        // Populate redirect Location header in final_url temporarily for get() to follow.
        if (resp.status_code == 301 || resp.status_code == 302 ||
            resp.status_code == 303 || resp.status_code == 307 ||
            resp.status_code == 308) {
            resp.final_url = query_header_utf8(req.get(), WINHTTP_QUERY_LOCATION);
            return resp;
        }

        // Stream response body up to max_body_bytes_.
        resp.body.reserve(16384);
        for (;;) {
            DWORD avail = 0;
            if (!WinHttpQueryDataAvailable(req.get(), &avail)) break;
            if (avail == 0) break;

            const std::size_t remaining = (max_body_bytes_ > resp.body.size())
                ? (max_body_bytes_ - resp.body.size()) : 0;
            if (remaining == 0) break;

            const DWORD chunk_size = static_cast<DWORD>(std::min<std::size_t>(avail, remaining));
            const std::size_t old_size = resp.body.size();
            resp.body.resize(old_size + chunk_size);
            DWORD downloaded = 0;
            if (!WinHttpReadData(req.get(), resp.body.data() + old_size, chunk_size, &downloaded)) {
                resp.body.resize(old_size);
                break;
            }
            resp.body.resize(old_size + downloaded);
        }

        resp.final_url = u.to_string();
        return resp;
    }

    int timeout_ms_;
    std::size_t max_body_bytes_;
    bool allow_private_hosts_ = false;
    HandlePtr session_;
};

} // namespace searchx

#endif // _WIN32
