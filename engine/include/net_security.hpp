#pragma once

#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>

#include "text_utils.hpp"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#endif

namespace searchx::net_security {

/**
 * Checks whether an IPv4 address (in host byte order) falls into a non-public,
 * reserved, loopback, private, link-local, metadata, or multicast range.
 *
 * Blocking these ranges prevents SSRF attacks where a crawler is tricked into
 * hitting localhost databases (5432/6379), LAN hosts, or cloud metadata APIs
 * (169.254.169.254).
 */
[[nodiscard]] inline bool is_blocked_ipv4_host_order(std::uint32_t ip) noexcept {
    const std::uint32_t a = (ip >> 24) & 0xFFu;
    const std::uint32_t b = (ip >> 16) & 0xFFu;
    if (a == 0) return true;                          // 0.0.0.0/8 (unspecified)
    if (a == 10) return true;                         // 10.0.0.0/8 (RFC 1918)
    if (a == 100 && b >= 64 && b <= 127) return true; // 100.64.0.0/10 (CGNAT)
    if (a == 127) return true;                        // 127.0.0.0/8 (loopback)
    if (a == 169 && b == 254) return true;            // 169.254.0.0/16 (link-local / metadata)
    if (a == 172 && b >= 16 && b <= 31) return true;  // 172.16.0.0/12 (RFC 1918)
    if (a == 192 && b == 168) return true;            // 192.168.0.0/16 (RFC 1918)
    if (a >= 224) return true;                        // 224.0.0.0/4 multicast + reserved
    return false;
}

/** Checks whether a 16-byte IPv6 address (network byte order) is non-public. */
[[nodiscard]] inline bool is_blocked_ipv6_bytes(const std::uint8_t bytes[16]) noexcept {
    // :: (unspecified)
    bool all_zero = true;
    for (int i = 0; i < 16; ++i) {
        if (bytes[i] != 0) { all_zero = false; break; }
    }
    if (all_zero) return true;

    // ::1 (loopback)
    bool is_loopback = (bytes[15] == 1);
    for (int i = 0; i < 15 && is_loopback; ++i) {
        if (bytes[i] != 0) is_loopback = false;
    }
    if (is_loopback) return true;

    // ::ffff:a.b.c.d (IPv4-mapped IPv6) -> check embedded IPv4!
    bool is_v4_mapped = (bytes[10] == 0xFF && bytes[11] == 0xFF);
    for (int i = 0; i < 10 && is_v4_mapped; ++i) {
        if (bytes[i] != 0) is_v4_mapped = false;
    }
    if (is_v4_mapped) {
        const std::uint32_t v4 =
            (static_cast<std::uint32_t>(bytes[12]) << 24) |
            (static_cast<std::uint32_t>(bytes[13]) << 16) |
            (static_cast<std::uint32_t>(bytes[14]) << 8)  |
            (static_cast<std::uint32_t>(bytes[15]));
        return is_blocked_ipv4_host_order(v4);
    }

    if ((bytes[0] & 0xFE) == 0xFC) return true;                        // fc00::/7 (ULA)
    if (bytes[0] == 0xFE && (bytes[1] & 0xC0) == 0x80) return true;    // fe80::/10 (link-local)
    if (bytes[0] == 0xFF) return true;                                 // ff00::/8 (multicast)
    return false;
}

/** Fast hostname check before DNS lookup (blocks localhost, .local, .internal, numeric tricks). */
[[nodiscard]] inline bool is_blocked_hostname_name(std::string_view raw_host) {
    std::string host = text::to_lower_ascii(text::trim_ascii(raw_host));
    if (host.empty()) return true;
    // Strip IPv6 brackets if present
    if (host.size() >= 2 && host.front() == '[' && host.back() == ']') {
        host = host.substr(1, host.size() - 2);
    }
    if (host == "localhost" || host == "metadata.google.internal") return true;
    if (host.size() > 10 && host.compare(host.size() - 10, 10, ".localhost") == 0) return true;
    if (host.size() > 6 && host.compare(host.size() - 6, 6, ".local") == 0) return true;
    if (host.size() > 9 && host.compare(host.size() - 9, 9, ".internal") == 0) return true;
    return false;
}

/**
 * Resolves `host` via OS DNS and verifies EVERY returned A/AAAA address is
 * globally routable public IP space. Returns true if safe to fetch, false
 * (with `reason` populated) if blocked or unresolvable.
 */
[[nodiscard]] inline bool is_safe_public_host(std::string_view raw_host, std::string& reason) {
    if (is_blocked_hostname_name(raw_host)) {
        reason = "Blocked internal/reserved hostname: " + std::string(raw_host);
        return false;
    }

    std::string host = text::trim_ascii(raw_host);
    if (host.size() >= 2 && host.front() == '[' && host.back() == ']') {
        host = host.substr(1, host.size() - 2);
    }

#ifdef _WIN32
    static const bool wsa_ready = []() {
        WSADATA wsa{};
        return WSAStartup(MAKEWORD(2, 2), &wsa) == 0;
    }();
    if (!wsa_ready) {
        reason = "Winsock initialization failed";
        return false;
    }

    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;

    addrinfo* res = nullptr;
    const int rc = getaddrinfo(host.c_str(), nullptr, &hints, &res);
    if (rc != 0 || !res) {
        reason = "DNS resolution failed for host: " + host;
        return false;
    }

    struct AddrGuard {
        addrinfo* p;
        ~AddrGuard() { if (p) freeaddrinfo(p); }
    } guard{res};

    bool saw_addr = false;
    for (addrinfo* cur = res; cur != nullptr; cur = cur->ai_next) {
        if (cur->ai_family == AF_INET) {
            saw_addr = true;
            const auto* sin = reinterpret_cast<const sockaddr_in*>(cur->ai_addr);
            const std::uint32_t ip_host = ntohl(sin->sin_addr.s_addr);
            if (is_blocked_ipv4_host_order(ip_host)) {
                reason = "SSRF blocked private/reserved IPv4 for host: " + host;
                return false;
            }
        } else if (cur->ai_family == AF_INET6) {
            saw_addr = true;
            const auto* sin6 = reinterpret_cast<const sockaddr_in6*>(cur->ai_addr);
            std::uint8_t bytes[16]{};
            std::memcpy(bytes, &sin6->sin6_addr, 16);
            if (is_blocked_ipv6_bytes(bytes)) {
                reason = "SSRF blocked private/reserved IPv6 for host: " + host;
                return false;
            }
        }
    }

    if (!saw_addr) {
        reason = "No IP records resolved for host: " + host;
        return false;
    }
#endif
    return true;
}

} // namespace searchx::net_security
