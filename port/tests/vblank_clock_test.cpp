/* port/vblank_clock.h on a made-up clock. clang-cl /EHsc /I.. vblank_clock_test.cpp */
#include "../vblank_clock.h"
#include <cstdio>
static int fails;
static void check(bool ok, const char* what) { printf("[%s] %s\n", ok ? "PASS" : "FAIL", what); fails += !ok; }
int main()
{
    VblankClock c; const uint64_t t0 = 123456789ull; uint64_t now = t0; unsigned n = c.due(now), most = 0;
    for (; now < t0 + 600ull * 1000000000ull; now += 3700000ull) { unsigned k = c.due(now); n += k; if (k > most) most = k; }
    printf("    %u vblanks in 600 s: %.3f a second\n", n, n / 600.0);
    check(n >= 35963 && n <= 35965, "59.94 a second over ten minutes, no drift");
    check(most == 1, "one at a time while polled every 3.7 ms");
    check(c.due(now) == 0 || c.due(now) == 0, "none twice");
    now += 100000000ull; n = c.due(now);
    check(n == 5 || n == 6, "a 100 ms stall makes all its vblanks due");
    now += 60000000000ull; n = c.due(now);
    check(n == 0, "a minute's stall starts afresh");
    check(c.wait_ms(now, 4) == 4 && c.wait_ms(now + 16000000ull, 4) == 1 && c.wait_ms(now + 17000000ull, 4) == 0, "sleeps no further than the next one");
    printf("%d failed\n", fails); return fails != 0;
}
