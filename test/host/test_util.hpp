// Minimal test helpers for the cf_core host tests (no framework needed).
#pragma once

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace t {

struct Counters {
    long checks = 0;
    long failures = 0;
};

Counters &counters();

inline bool check(bool ok, const char *expr, const char *file, int line)
{
    counters().checks++;
    if (!ok) {
        counters().failures++;
        std::fprintf(stderr, "FAIL %s:%d: %s\n", file, line, expr);
    }
    return ok;
}

inline std::vector<uint8_t> hex(const std::string &s)
{
    std::vector<uint8_t> out;
    auto nib = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    if (s.size() % 2 != 0) {
        std::fprintf(stderr, "bad hex literal in a test: %s\n", s.c_str());
        std::abort();
    }
    for (size_t i = 0; i < s.size(); i += 2) {
        const int hi = nib(s[i]);
        const int lo = nib(s[i + 1]);
        if (hi < 0 || lo < 0) {
            std::fprintf(stderr, "bad hex literal in a test: %s\n", s.c_str());
            std::abort();
        }
        out.push_back(static_cast<uint8_t>((hi << 4) | lo));
    }
    return out;
}

inline std::string to_hex(const uint8_t *p, size_t n)
{
    static const char *d = "0123456789abcdef";
    std::string s;
    for (size_t i = 0; i < n; i++) {
        s += d[p[i] >> 4];
        s += d[p[i] & 15];
    }
    return s;
}

inline std::string to_hex(const std::vector<uint8_t> &v)
{
    return to_hex(v.data(), v.size());
}

inline bool same(const uint8_t *a, const std::vector<uint8_t> &b, size_t n)
{
    // memcmp with a null pointer is undefined even for n == 0 (an empty vector's data() may be null).
    return b.size() == n && (n == 0 || std::memcmp(a, b.data(), n) == 0);
}

/** splitmix64: deterministic inputs for the robustness tests. */
struct Rng {
    uint64_t s;
    explicit Rng(uint64_t seed) : s(seed) {}
    uint64_t next()
    {
        uint64_t z = (s += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31);
    }
    uint32_t below(uint32_t n) { return n == 0 ? 0 : static_cast<uint32_t>(next() % n); }
    uint8_t byte() { return static_cast<uint8_t>(next()); }
};

/** cf_rng_fn for mbedtls' scalar blinding (any bytes work; results do not depend on them). */
int test_rng(void *ctx, unsigned char *out, size_t len);
extern uint64_t g_rng_state;

}  // namespace t

#define CHECK(expr) t::check(static_cast<bool>(expr), #expr, __FILE__, __LINE__)
#define CHECK_HEX(ptr, n, hexstr) \
    t::check(t::to_hex((ptr), (n)) == std::string(hexstr), #ptr " == " #hexstr, __FILE__, __LINE__)
#define CHECK_STR(a, b) t::check(std::string(a) == std::string(b), #a " == " #b, __FILE__, __LINE__)

void test_rfc9180();
void test_vectors();
void test_units();
void test_fuzz();
