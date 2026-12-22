#include <iostream>
#include <string>

#include "net_security.hpp"
#include "text_utils.hpp"

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const std::string& name, const std::string& detail = "") {
    if (cond) ++g_passed;
    else {
        ++g_failed;
        std::cerr << "[FAIL] " << name;
        if (!detail.empty()) std::cerr << " — " << detail;
        std::cerr << "\n";
    }
}

constexpr std::uint32_t ipv4(std::uint32_t a, std::uint32_t b, std::uint32_t c, std::uint32_t d) {
    return (a << 24) | (b << 16) | (c << 8) | d;
}

void test_ssrf_ipv4_ranges() {
    using searchx::net_security::is_blocked_ipv4_host_order;
    check(is_blocked_ipv4_host_order(ipv4(127, 0, 0, 1)), "blocks 127.0.0.1 loopback");
    check(is_blocked_ipv4_host_order(ipv4(10, 0, 0, 5)), "blocks 10.0.0.0/8");
    check(is_blocked_ipv4_host_order(ipv4(172, 16, 0, 1)), "blocks 172.16.0.1");
    check(is_blocked_ipv4_host_order(ipv4(172, 31, 255, 254)), "blocks 172.31.255.254");
    check(!is_blocked_ipv4_host_order(ipv4(172, 32, 0, 1)), "allows public 172.32.0.1");
    check(is_blocked_ipv4_host_order(ipv4(192, 168, 1, 1)), "blocks 192.168.1.1");
    check(is_blocked_ipv4_host_order(ipv4(169, 254, 169, 254)), "blocks cloud metadata 169.254.169.254");
    check(is_blocked_ipv4_host_order(ipv4(100, 64, 0, 1)), "blocks CGNAT 100.64.0.1");
    check(is_blocked_ipv4_host_order(ipv4(0, 0, 0, 0)), "blocks 0.0.0.0");
    check(is_blocked_ipv4_host_order(ipv4(224, 0, 0, 1)), "blocks multicast");
    check(!is_blocked_ipv4_host_order(ipv4(93, 184, 216, 34)), "allows public 93.184.216.34");
}

void test_ssrf_ipv6_and_hostnames() {
    using searchx::net_security::is_blocked_ipv6_bytes;
    using searchx::net_security::is_blocked_hostname_name;

    std::uint8_t loopback[16]{}; loopback[15] = 1;
    check(is_blocked_ipv6_bytes(loopback), "blocks ::1");

    std::uint8_t unspec[16]{};
    check(is_blocked_ipv6_bytes(unspec), "blocks ::");

    std::uint8_t v4mapped_local[16]{};
    v4mapped_local[10] = 0xFF; v4mapped_local[11] = 0xFF;
    v4mapped_local[12] = 127; v4mapped_local[15] = 1;
    check(is_blocked_ipv6_bytes(v4mapped_local), "blocks ::ffff:127.0.0.1");

    std::uint8_t v4mapped_pub[16]{};
    v4mapped_pub[10] = 0xFF; v4mapped_pub[11] = 0xFF;
    v4mapped_pub[12] = 93; v4mapped_pub[13] = 184; v4mapped_pub[14] = 216; v4mapped_pub[15] = 34;
    check(!is_blocked_ipv6_bytes(v4mapped_pub), "allows ::ffff:93.184.216.34");

    std::uint8_t ula[16]{}; ula[0] = 0xFC;
    check(is_blocked_ipv6_bytes(ula), "blocks fc00::/7");

    std::uint8_t ll[16]{}; ll[0] = 0xFE; ll[1] = 0x80;
    check(is_blocked_ipv6_bytes(ll), "blocks fe80::/10");

    check(is_blocked_hostname_name("localhost"), "blocks localhost");
    check(is_blocked_hostname_name("sub.LOCALHOST"), "blocks .localhost");
    check(is_blocked_hostname_name("metadata.google.internal"), "blocks metadata.google.internal");
    check(is_blocked_hostname_name("printer.local"), "blocks .local");
    check(!is_blocked_hostname_name("example.com"), "allows example.com");
}

void test_json_escape() {
    const std::string escaped = searchx::text::json_escape("C:\\coding\\\"quote\"\n\t");
    check(escaped == R"(C:\\coding\\\"quote\"\n\t)", "json_escape handles backslash, quotes, control chars",
          "got " + escaped);
}

} // namespace

int main() {
    test_ssrf_ipv4_ranges();
    test_ssrf_ipv6_and_hostnames();
    test_json_escape();
    std::cout << "Security tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return g_failed == 0 ? 0 : 1;
}
