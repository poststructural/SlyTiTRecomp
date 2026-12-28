/*
 * First-use race between a PPU store and an SPU reservation, with the runtime's own functions.
 *
 * Each round takes a 128-byte line no SPU has reserved yet. One thread, as the PPU, sets a bit in the line's
 * first doubleword (mode cas: ldarx/stdcx., as cellSpursEventFlagWait registers its waiter; mode store: a plain
 * std to the second doubleword). Another, as an SPU, does GETLLAR, sets a different bit, PUTLLC, until it
 * succeeds (as a job sets the event flag). Both updates must be there at the end, whichever came first.
 *
 * mode tear: a line read while another SPU commits it. A SPURS taskset keeps a task's bit in exactly one of its state
 * sets, and the scheduler (pm_taskset 0xE60..0xF00) halts its SPU when a GETLLAR shows it in two or in none. One SPU
 * moves the bit with GETLLAR/PUTLLC, others read the line and apply the scheduler's check.
 *
 * mode sched: a whole taskset. A PPU creates tasks (enabled, then ready), five SPUs pick and end them as the
 * scheduler does; running and ready have to lie inside enabled in every copy.
 *
 * mode join: the PPU takes ended tasks out of a Taskset2 as cellSpursJoinTask2 does: the running bit, then the
 * enabled bit, each with its own store-conditional. No copy may show a task running that is not enabled.
 *
 *   resv_race_test sched <tasks>
 *   resv_race_test join <tasks>
 *   resv_race_test tear <commits> [putlluc]
 *   resv_race_test <cas|store> <rounds> [reuse]    reuse: lines an SPU has reserved before (the control)
 */
#include "libsre_recomp.h"
#include "win32_compat.h"
#include "../../ps3recomp/runtime/spu/spu_context.h"
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <atomic>
#include <intrin.h>
#undef vm_write64

extern "C" {
uint8_t* vm_base = nullptr;
extern uint32_t ppu_vm_size;
void ppu_resv_register(ppu_context* c);
int  ppu_stwcx32_ctx(ppu_context* self, uint64_t ea, uint32_t expected, uint32_t val);
int  ppu_stdcx64_ctx(ppu_context* self, uint64_t ea, uint64_t expected, uint64_t val);
void vm_write64(uint64_t a, uint64_t v);
void spu_wrch(spu_context* ctx, uint32_t channel, u128 value);
unsigned ppu_boot_frames_presented(void) { return 0; }
extern const uint64_t function_table_count = 0;
extern const uint64_t function_table[4] = {0};
}

static const uint32_t LO = 0x50000000u, SPAN = 0x20000000u;      /* 4 M lines */
static const uint64_t PPU_BIT = 0x0000000080000000ull, SPU_BIT = 0x8000000000000000ull;
static bool s_cas, s_reuse;
static uint32_t s_rounds;
static std::atomic<uint32_t> s_go{0}, s_ppu_done{0}, s_spu_done{0};
static spu_context* s_spu;

static uint64_t be(uint64_t v) { return _byteswap_uint64(v); }
static uint32_t line(uint32_t i) { return LO + i * 128u; }
static void wr(uint32_t ch, uint32_t v) { u128 q = {}; q._u32[0] = v; spu_wrch(s_spu, ch, q); }
static void atomic_op(uint32_t cmd, uint32_t ea)
{
    wr(16, 0x1000); wr(17, 0); wr(18, ea); wr(19, 128); wr(20, 0); wr(21, cmd);
}
static void jitter(uint32_t& r, uint32_t mask)
{
    r ^= r << 13; r ^= r >> 17; r ^= r << 5;
    for (uint32_t n = r & mask; n; n--) _mm_pause();
}

static DWORD WINAPI spu_side(LPVOID)
{
    uint32_t r = 0x1234567;
    for (uint32_t i = 0; i < s_rounds; i++) {
        while (s_go.load(std::memory_order_acquire) != i + 1) _mm_pause();
        jitter(r, 7);
        do {
            atomic_op(0xD0, line(i));
            *(uint64_t*)(s_spu->ls + 0x1000) |= be(SPU_BIT);
            atomic_op(0xB4, line(i));
        } while (s_spu->atomic_stat);
        s_spu_done.store(i + 1, std::memory_order_release);
    }
    return 0;
}

/* ---- mode tear ---- */
static const uint32_t T_LINE = LO;
static std::atomic<uint32_t> s_stop{0}, s_reads{0}, s_torn{0}, s_ready{0};
static void op(spu_context* c, uint32_t cmd, uint32_t ea)
{
    const uint32_t v[6] = { 0x1000, 0, ea, 128, 0, cmd };
    for (uint32_t i = 0; i < 6; i++) { u128 q = {}; q._u32[0] = v[i]; spu_wrch(c, 16 + i, q); }
}
static spu_context* new_spu(uint32_t id)
{
    spu_context* c = (spu_context*)_aligned_malloc(sizeof(spu_context), 128);
    spu_context_init(c, id);
    return c;
}
static DWORD WINAPI tear_reader(LPVOID p)
{
    spu_context* c = new_spu(1 + (uint32_t)(uintptr_t)p);
    uint32_t r = 0x777 + (uint32_t)(uintptr_t)p, n = 0, bad = 0;
    s_ready++;
    while (!s_stop.load(std::memory_order_relaxed)) {
        op(c, 0xD0, T_LINE);
        uint64_t s[12]; memcpy(s, c->ls + 0x1000, 96);
        uint64_t hit = 0;   /* sets: 0 running 1 ready 2 pending 3 enabled 4 signalled 5 waiting */
        for (int k = 0; k < 2; k++) {
            const uint64_t run = s[0 + k], rdy = s[2 + k], pnd = s[4 + k], ena = s[6 + k], sig = s[8 + k], wai = s[10 + k];
            hit |= ((run | rdy | pnd | sig | wai) & ~ena) | (run & wai) | (rdy & pnd);
        }
        if (hit) { if (!bad++) fprintf(stderr, "  a copy the scheduler halts on: running %016llX waiting %016llX\n", _byteswap_uint64(s[0]), _byteswap_uint64(s[10])); }
        n++; jitter(r, 63);   /* the pause also keeps the poll back-off out of it */
    }
    s_reads += n; s_torn += bad;
    return 0;
}
static int tear(uint32_t commits, const char* how)
{
    enum { READERS = 3 };
    spu_context* w = new_spu(0);
    uint64_t* m = (uint64_t*)(vm_base + T_LINE);
    m[6] = be(1ull << 63); m[0] = m[6];             /* enabled and running */
    HANDLE h[READERS];
    for (int i = 0; i < READERS; i++) h[i] = CreateThread(nullptr, 0, tear_reader, (LPVOID)(uintptr_t)i, 0, nullptr);
    while (s_ready != READERS) _mm_pause();
    uint32_t r = 0x4242, failed = 0;
    const uint32_t cmd = !how ? 0xB4u : !strcmp(how, "put") ? 0x20u : 0xB0u;
    for (uint32_t i = 0; i < commits; i++) {
        do {
            op(w, 0xD0, T_LINE);
            uint64_t* s = (uint64_t*)(w->ls + 0x1000);
            const uint64_t t = s[0]; s[0] = s[10]; s[10] = t;     /* running <-> waiting */
            op(w, cmd, T_LINE);
        } while (!how && w->atomic_stat && ++failed);
        jitter(r, 127);
    }
    s_stop = 1;
    WaitForMultipleObjects(READERS, h, TRUE, INFINITE);
    printf("tear %s: %u commits (%u retried), %u reads, %u torn\n", how ? how : "putllc", commits, failed, s_reads.load(), s_torn.load());
    return s_torn != 0;
}

/* ---- mode sched ---- */
static void sched_check(spu_context* c, const uint64_t* s, uint32_t& bad, const char* where)
{
    if (!((s[0] | s[2]) & ~s[6])) return;       /* running and ready lie inside enabled */
    if (bad++ < 3) fprintf(stderr, "  spu %u at %s: running %016llX ready %016llX enabled %016llX\n", c->spu_id, where,
                           _byteswap_uint64(s[0]), _byteswap_uint64(s[2]), _byteswap_uint64(s[6]));
}
static DWORD WINAPI sched_spu(LPVOID p)
{
    spu_context* c = new_spu(1 + (uint32_t)(uintptr_t)p);
    uint64_t* s = (uint64_t*)(c->ls + 0x1000);
    uint32_t r = 0x999 + 77 * (uint32_t)(uintptr_t)p, n = 0, bad = 0;
    s_ready++;
    while (!s_stop.load(std::memory_order_relaxed)) {
        uint64_t bit;
        op(c, 0xD0, T_LINE); n++; sched_check(c, s, bad, "select");
        const uint64_t cand = be(s[2] & ~s[0]);
        if (!cand) { jitter(r, 255); continue; }
        bit = be(1ull << (63 - __lzcnt64(cand)));
        s[0] |= bit;
        op(c, 0xB4, T_LINE);
        if (c->atomic_stat) continue;
        jitter(r, 1023);                        /* the task */
        do {
            op(c, 0xD0, T_LINE); n++; sched_check(c, s, bad, "exit");
            s[0] &= ~bit; s[2] &= ~bit; s[6] &= ~bit;
            op(c, 0xB4, T_LINE);
        } while (c->atomic_stat);
    }
    s_reads += n; s_torn += bad;
    return 0;
}
static void ppu_set(ppu_context* ctx, uint32_t ea, uint32_t bit)
{
    for (;;) {
        ctx->reserve_addr = ea;
        const uint32_t v = _byteswap_ulong(__atomic_load_n((uint32_t*)(vm_base + ea), __ATOMIC_SEQ_CST));
        if (ppu_stwcx32_ctx(ctx, ea, v, v | bit)) return;
    }
}
static int sched(uint32_t tasks)
{
    enum { SPUS = 5 };
    static ppu_context ctx;
    ppu_resv_register(&ctx);
    HANDLE h[SPUS];
    for (int i = 0; i < SPUS; i++) h[i] = CreateThread(nullptr, 0, sched_spu, (LPVOID)(uintptr_t)i, 0, nullptr);
    while (s_ready != SPUS) _mm_pause();
    uint32_t r = 0x4242;
    for (uint32_t i = 0; i < tasks; i++) {
        const uint32_t bit = 0x80000000u >> (i & 31);
        while (_byteswap_ulong(*(volatile uint32_t*)(vm_base + T_LINE + 0x30)) & bit) _mm_pause();
        ppu_set(&ctx, T_LINE + 0x30, bit);
        ppu_set(&ctx, T_LINE + 0x10, bit);
        jitter(r, 255);
    }
    while (*(volatile uint32_t*)(vm_base + T_LINE + 0x30)) Sleep(1);
    s_stop = 1;
    WaitForMultipleObjects(SPUS, h, TRUE, INFINITE);
    printf("sched: %u tasks, %u reads, %u bad copies\n", tasks, s_reads.load(), s_torn.load());
    return s_torn != 0;
}

/* ---- mode join ---- */
static void ppu_change(ppu_context* ctx, uint32_t ea, uint32_t bit, bool set)
{
    for (;;) {
        ctx->reserve_addr = ea;
        const uint32_t v = _byteswap_ulong(__atomic_load_n((uint32_t*)(vm_base + ea), __ATOMIC_SEQ_CST));
        if (ppu_stwcx32_ctx(ctx, ea, v, set ? v | bit : v & ~bit)) return;
    }
}
static DWORD WINAPI join_reader(LPVOID p)
{
    spu_context* c = new_spu(1 + (uint32_t)(uintptr_t)p);
    const uint64_t* s = (const uint64_t*)(c->ls + 0x1000);
    uint32_t r = 0x777 + (uint32_t)(uintptr_t)p, n = 0, bad = 0;
    s_ready++;
    while (!s_stop.load(std::memory_order_relaxed)) {
        op(c, 0xD0, T_LINE); n++;
        if (s[0] & ~s[6] && bad++ < 2) fprintf(stderr, "  a copy the scheduler halts on: running %016llX enabled %016llX\n", _byteswap_uint64(s[0]), _byteswap_uint64(s[6]));
        jitter(r, 63);
    }
    s_reads += n; s_torn += bad;
    return 0;
}
static int join(uint32_t rounds)
{
    enum { READERS = 3 };
    static ppu_context ctx;
    ppu_resv_register(&ctx);
    HANDLE h[READERS];
    for (int i = 0; i < READERS; i++) h[i] = CreateThread(nullptr, 0, join_reader, (LPVOID)(uintptr_t)i, 0, nullptr);
    while (s_ready != READERS) _mm_pause();
    uint32_t r = 0x4242;
    for (uint32_t i = 0; i < rounds; i++) {
        const uint32_t bit = 0x80000000u >> (i & 31);
        ppu_change(&ctx, T_LINE + 0x30, bit, true);  ppu_change(&ctx, T_LINE, bit, true);
        jitter(r, 127);
        ppu_change(&ctx, T_LINE, bit, false);        ppu_change(&ctx, T_LINE + 0x30, bit, false);
        jitter(r, 127);
    }
    s_stop = 1;
    WaitForMultipleObjects(READERS, h, TRUE, INFINITE);
    printf("join: %u tasks, %u reads, %u bad copies\n", rounds, s_reads.load(), s_torn.load());
    return s_torn != 0;
}

int main(int argc, char** argv)
{
    if (argc < 3) return 2;
    s_cas = !strcmp(argv[1], "cas"); s_rounds = strtoul(argv[2], 0, 0); s_reuse = argc > 3;
    if (s_rounds > SPAN / 128) s_rounds = SPAN / 128;
    vm_base = (uint8_t*)VirtualAlloc(nullptr, 0x100010000ull, MEM_RESERVE, PAGE_READWRITE);
    if (!vm_base || !VirtualAlloc(vm_base + LO, SPAN, MEM_COMMIT, PAGE_READWRITE)) { printf("no memory\n"); return 2; }
    memset(vm_base + LO, 0, SPAN);
    ppu_vm_size = 0xFFFF0000u;
    if (!strcmp(argv[1], "tear")) return tear(strtoul(argv[2], 0, 0), argc > 3 ? argv[3] : nullptr);
    if (!strcmp(argv[1], "join")) return join(strtoul(argv[2], 0, 0));
    if (!strcmp(argv[1], "sched")) return sched(strtoul(argv[2], 0, 0));
    s_spu = (spu_context*)_aligned_malloc(sizeof(spu_context), 128);
    spu_context_init(s_spu, 0);
    static ppu_context ctx;
    ppu_resv_register(&ctx);
    if (s_reuse)
        for (uint32_t i = 0; i < s_rounds; i++) atomic_op(0xD0, line(i));
    HANDLE h = CreateThread(nullptr, 0, spu_side, nullptr, 0, nullptr);
    uint32_t r = 0x89ABCDE, lost_ppu = 0, lost_spu = 0, retried = 0;
    for (uint32_t i = 0; i < s_rounds; i++) {
        const uint32_t ea = line(i);
        s_go.store(i + 1, std::memory_order_release);
        jitter(r, 31);
        if (s_cas) {
            for (;; retried++) {
                ctx.reserve_addr = ea;                       /* ldarx */
                const uint64_t v = be(__atomic_load_n((uint64_t*)(vm_base + ea), __ATOMIC_SEQ_CST));
                if (ppu_stdcx64_ctx(&ctx, ea, v, v | PPU_BIT)) break;
            }
        } else vm_write64(ea + 8, PPU_BIT);
        while (s_spu_done.load(std::memory_order_acquire) != i + 1) _mm_pause();
        const uint64_t a = be(*(uint64_t*)(vm_base + ea)), b = be(*(uint64_t*)(vm_base + ea + 8));
        lost_ppu += !((s_cas ? a : b) & PPU_BIT);
        lost_spu += !(a & SPU_BIT);
    }
    WaitForSingleObject(h, INFINITE);
    printf("%s %s: %u rounds, %u PPU updates lost, %u SPU updates lost, %u PPU retries\n", argv[1],
           s_reuse ? "reserved before" : "first use", s_rounds, lost_ppu, lost_spu, retried);
    return lost_ppu || lost_spu;
}
