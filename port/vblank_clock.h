/* When the next vblanks are due: 59.94 a second, the rate the game divides its vblank count by (0x10C5A34).
 * Deadlines are counted from a start, so rounding never adds up. After a stall every missed vblank is due, as on
 * the console, whose display does not stop; only a gap over four seconds starts afresh. Tested by tests/vblank_clock_test.cpp. */
#pragma once
#include <cstdint>

struct VblankClock {
    static constexpr uint64_t NUM = 1001ull * 1000000000ull, DEN = 60000ull;   /* one vblank in ns, as a fraction */
    uint64_t start = 0, count = 0;
    bool     started = false;

    uint64_t deadline() const { return start + (count + 1) * NUM / DEN; }
    /* How many vblanks have come due by now_ns since the last call. */
    unsigned due(uint64_t now_ns)
    {
        if (!started) { start = now_ns; started = true; }
        if (now_ns > deadline() + 4000000000ull) { start = now_ns; count = 0; }
        unsigned n = 0;
        while (now_ns >= deadline()) { count++; n++; }
        return n;
    }
    /* Whole ms to sleep without passing the next one, at most most_ms. */
    unsigned wait_ms(uint64_t now_ns, unsigned most_ms) const
    {
        if (!started || now_ns >= deadline()) return 0;
        const uint64_t ms = (deadline() - now_ns + 999999ull) / 1000000ull;
        return ms < most_ms ? (unsigned)ms : most_ms;
    }
};
