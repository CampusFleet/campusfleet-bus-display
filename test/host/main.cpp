// cf_core host tests: RFC 9180 A.1.3, docs/test-vectors/provision-v1.json, unit checks and robustness runs.
#include <chrono>
#include <cstdio>

#include "test_util.hpp"

namespace t {

Counters &counters()
{
    static Counters c;
    return c;
}

uint64_t g_rng_state = 0x0123456789ABCDEFull;

int test_rng(void *ctx, unsigned char *out, size_t len)
{
    (void)ctx;
    Rng r(g_rng_state);
    for (size_t i = 0; i < len; i++) {
        out[i] = r.byte();
    }
    g_rng_state = r.next();
    return 0;
}

}  // namespace t

static void run(const char *name, void (*fn)())
{
    const long before = t::counters().failures;
    const auto start = std::chrono::steady_clock::now();
    fn();
    const auto ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
    std::printf("%-12s %s (%lld ms)\n", name, t::counters().failures == before ? "ok" : "FAILED",
                static_cast<long long>(ms));
}

int main()
{
    run("rfc9180", test_rfc9180);
    run("vectors", test_vectors);
    run("units", test_units);
    run("robustness", test_fuzz);
    std::printf("%ld checks, %ld failures\n", t::counters().checks, t::counters().failures);
    return t::counters().failures == 0 ? 0 : 1;
}
