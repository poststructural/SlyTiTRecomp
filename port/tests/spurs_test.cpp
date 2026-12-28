/*
 * SPURS job-chain test: the lifted libsre, the lifted SPURS kernel and policy
 * modules, and the runtime, without the game. It makes the same libsre calls,
 * with the same arguments, as the title does at boot for the job chain it first
 * waits on (guest 0056D430, 0056E36C, 0056E108): one copy job that sets an event
 * flag. No window, no game PPU code, no game files except the job's own bytes,
 * read from the owner's EBOOT.
 *
 *   spurs_test <EBOOT.elf> [seconds]     exit code 0: the job ran and the flag came
 *
 * SPURS_JOBS=<file> runs the title's own jobs instead, on guest memory saved from a run
 * (port/tests/job_compare.py): the file names the saved memory, the jobs and the output.
 */
#include "libsre_recomp.h"
#include "win32_compat.h"
#include "../diag.h"
#include "../smoothing_start.h"
#include <windows.h>
#include <tlhelp32.h>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>

extern "C" {
uint8_t* vm_base = nullptr;
extern uint32_t ppu_vm_size;
void ppu_hle_init(void);
void ppu_sysprx_register(void);
void lv2_init_syscalls(void);
void ps3_load_prx_modules(void);
int  ppu_run(uint32_t entry_opd, uint32_t stack_top);
void ppu_register_function(uint64_t addr, void (*fn)(ppu_context*));
void ps3_indirect_call(ppu_context* ctx);
void ps3_hle_call(uint32_t nid, ppu_context* ctx);
void spu_line_ring_dump(void);
unsigned ppu_boot_frames_presented(void) { return 0; }
/* the game's lifted function table: empty here */
extern const uint64_t function_table_count = 0;
extern const uint64_t function_table[4] = {0};
typedef void (*ps3_guest_caller_fn)(uint32_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);
extern ps3_guest_caller_fn g_ps3_guest_caller;
uint64_t ppu_guest_call(uint32_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);
}

static const uint64_t VM_SIZE = 0x100010000ull;
static LONG WINAPI commit(EXCEPTION_POINTERS* ep)
{
    if (ep->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && vm_base) {
        uint8_t* f = (uint8_t*)ep->ExceptionRecord->ExceptionInformation[1];
        if (f >= vm_base && f < vm_base + VM_SIZE &&
            VirtualAlloc((void*)((uintptr_t)f & ~(uintptr_t)0xFFFF), 0x10000, MEM_COMMIT, PAGE_READWRITE))
            return EXCEPTION_CONTINUE_EXECUTION;
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

static void     w8 (uint32_t a, uint8_t v)  { vm_base[a] = v; }
static void     w16(uint32_t a, uint16_t v) { v = _byteswap_ushort(v); memcpy(vm_base + a, &v, 2); }
static void     w32(uint32_t a, uint32_t v) { v = _byteswap_ulong(v);  memcpy(vm_base + a, &v, 4); }
static void     w64(uint32_t a, uint64_t v) { v = _byteswap_uint64(v); memcpy(vm_base + a, &v, 8); }
static uint32_t r32(uint32_t a) { uint32_t v; memcpy(&v, vm_base + a, 4); return _byteswap_ulong(v); }

static const uint32_t ENTRY = 0x00020000, ENTRY_OPD = 0x00020100, NAME = 0x00020200, PRIO = 0x00020240;
static const uint32_t SPURS = 0x405ADD00, CHAIN = 0x405AED80, WORK = 0x0116B680;
static const uint32_t FLAG = WORK + 0x200 /* 0116B880 */, GUARD = WORK + 0x180, DESC = 0x405B3000;
static uint32_t LIST = 0x405AEEA0;   /* the title's: 16-byte aligned, in the job chain's last line. SPURS_LIST (hex) */
static uint32_t SRC = 0x41200000, DST = 0x40910000, LEN = 0x1000;   /* SPURS_DST, SPURS_LEN (hex) */

static bool s_quiet;
static char s_out[600];   /* SPURS_JOBS: the output file */
static volatile int s_run;
static volatile uint32_t s_flag = WORK + 0x200;

static const struct { uint32_t nid, opd; } EXPORTS[] = {
#include "libsre_exports.inc"
};
/* A libsre export, through the runtime's import dispatcher as the title's import stubs go.
 * SPURS_DIRECT=1 enters the firmware code directly instead, as this test first did: that
 * skipped the dispatcher, and with it the bug the title hung on. */
static uint32_t call(ppu_context* ctx, const char* what, uint32_t opd, std::initializer_list<uint64_t> a)
{
    const uint64_t toc = ctx->gpr[2];
    int i = 0;
    for (uint64_t v : a) { if (i < 8) ctx->gpr[3 + i] = v; else w64((uint32_t)ctx->gpr[1] + 0x70 + (i - 8) * 8, v); i++; }
    static const bool direct = getenv("SPURS_DIRECT") != nullptr;
    uint32_t nid = 0;
    for (auto& e : EXPORTS) if (e.opd == opd) nid = e.nid;
    if (nid && !direct) ps3_hle_call(nid, ctx);
    else {
        ctx->ctr = r32(0x30000000u + opd);
        ctx->gpr[2] = r32(0x30000000u + opd + 4);
        ps3_indirect_call(ctx);
    }
    ctx->gpr[2] = toc;
    if (!s_quiet || (uint32_t)ctx->gpr[3]) printf("[test] %-40s -> %08X\n", what, (uint32_t)ctx->gpr[3]);
    return (uint32_t)ctx->gpr[3];
}

static void dump(const char* what, uint32_t a, uint32_t n)
{
    printf("[test] %s %08X:", what, a);
    for (uint32_t i = 0; i < n; i += 4) printf("%s%08X", i % 32 ? " " : "\n        ", r32(a + i));
    printf("\n");
}

static int s_seconds = 6;
static DWORD WINAPI limit(LPVOID)
{
    for (int last = -1; last != s_run; ) { last = s_run; Sleep(s_seconds * 1000); }   /* no progress */
    printf("[test] FAILED: no event flag after %d s, run %d; copied %s\n", s_seconds, s_run,
           memcmp(vm_base + SRC, vm_base + DST, LEN) ? "no" : "yes");
    dump("SPURS", SPURS, 0x100); dump("wklInfo", SPURS + 0xB00, 0x60); dump("chain", CHAIN, 0x100);
    dump("list", LIST, 0x20); dump("flag", s_flag, 0x80);
    spu_line_ring_dump();   /* SPU_LINE_RING */
    if (getenv("SPURS_SMOOTH")) { dump("taskset", 0x40822400, 0x80); dump("barrier", 0x40823D00, 0x20);
        for (uint32_t i = 0; i < 5; i++) printf("[test] task %u saved lr %08X\n", i, r32(0x40824000 + i * 0xC00)); }
    fflush(stdout); fflush(stderr);
    TerminateProcess(GetCurrentProcess(), 3);
    return 0;
}

/* 0053B0C0: the title's frame job chain, which stops at its guard at once. SPURS_GUARD=1. */
static void guarded_chain(ppu_context* ctx, uint32_t attr)
{
    const uint32_t c = 0x010F1400, g = c + 0x380;
    const uint32_t cmd[8] = {g | 0xF, (c + 0x400) | 6, 2, (c + 0x440) | 3, g | 0xF, (c + 0x410) | 6, 2, (c + 0x420) | 3};
    for (int i = 0; i < 8; i++) w64(c + 0x420 + i * 8, cmd[i]);
    w32(c + 0x404, 0x100); w64(c + 0x408, c + 0x480);
    w32(c + 0x414, 0x100); w64(c + 0x418, 0x01121880);
    for (int i = 0; i < 8; i++) w8(PRIO + 0x10 + i, i < 3);
    call(ctx, "_cellSpursJobChainAttributeInitialize", 0x318CC,
         {3, 0x330000, attr, c + 0x420, 0x100, 0x10, PRIO + 0x10, 5, 1, 0, 1, 0, 0x100, 0});
    call(ctx, "cellSpursJobChainAttributeSetName", 0x318D4, {attr, NAME});
    call(ctx, "cellSpursJobChainAttributeSetHaltOnError", 0x318DC, {attr});
    call(ctx, "cellSpursCreateJobChainWithAttribute", 0x318F4, {SPURS, c, attr});
    call(ctx, "cellSpursJobGuardInitialize", 0x318A4, {c, g, 1, 0, 1});
    call(ctx, "cellSpursRunJobChain", 0x3191C, {c});
}

/* 0060E134: the EDGE MLAA taskset, a barrier and five tasks of ELF 00E4C380. SPURS_MLAA=1. */
static void mlaa(ppu_context* ctx, uint32_t attr, uint32_t tattr)
{
    const uint32_t ts = 0x40822400, m = ts + 0x1A00, elf = 0x00E4C380, pat = 0x00AFB248;
    /* the title's block is reused heap memory. SPURS_DIRTY=<seed> */
    if (const char* e = getenv("SPURS_DIRTY")) { srand(atoi(e)); for (uint32_t i = 0; i < 0x8000; i++) w8(ts + i, (uint8_t)(rand() >> 4)); }
    for (int i = 0; i < 8; i++) w8(PRIO + 0x20 + i, 12);
    call(ctx, "_cellSpursTasksetAttributeInitialize", 0x31724, {attr, 1, 0x330000, 0, PRIO + 0x20, 5});
    call(ctx, "cellSpursTasksetAttributeSetName", 0x3170C, {attr, NAME});
    call(ctx, "cellSpursCreateTasksetWithAttribute", 0x3175C, {SPURS, ts, attr});
    call(ctx, "cellSpursBarrierInitialize", 0x31874, {ts, ts + 0x1900, 5});
    for (uint32_t i = 0; i < 5; i++) {
        const uint32_t save = m + i * 12, arg = m + 0x3C + i * 16;
        call(ctx, "cellSpursTaskGetContextSaveAreaSize", 0x31704, {save + 4, pat});
        w32(save + 8, pat); w32(save, m + 0x200 + i * 0xC00); w32(arg, m + 0xA0 + i * 64);
        call(ctx, "_cellSpursTaskAttributeInitialize", 0x315DC, {tattr, 1, 0x330000, elf, save, arg});
        call(ctx, "cellSpursCreateTaskWithAttribute", 0x31624, {ts, m + 0x8C + i * 4, tattr});
    }
}

/* 0060DF04, 0060E09C: the smoothing of one picture, SPURS_SMOOTH=<frames> times, on memory saved from a run
 * (SPURS_JOBS). The five commands are the title's own, as saved. Each frame starts from the same picture. */
static double ms_now(void)
{
    LARGE_INTEGER f, t; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&t);
    return t.QuadPart * 1000.0 / f.QuadPart;
}
static uint8_t s_smooth_cmd[5 * 64];
static int s_waits, s_wait_failed;
static int64_t s_wait_most;
static void smooth(ppu_context* ctx, int frames)
{
    const uint32_t ts = 0x40822400, m = ts + 0x1A00, bytes = 0x1400 * 768;
    memcpy(vm_base + m + 0xA0, s_smooth_cmd, sizeof s_smooth_cmd);
    const uint32_t pic = r32(m + 0xA0 + 12), label = r32(m + 0xA0 + 4), done = r32(m + 0xA0 + 8);
    uint8_t* first = (uint8_t*)malloc(bytes);
    memcpy(first, vm_base + pic, bytes);
    printf("[test] picture %08X, label %08X, done word %08X\n", pic, label, done);
    Sleep(300);
    s_quiet = true;
    double sum = 0, best = 1e9, worst = 0;
    for (int n = 0; n < frames; n++) {
        s_run = n;
        memcpy(vm_base + pic, first, bytes);
        w32(m + 0xA0, 1000 + n); w32(done, 0);
        /* SPURS_GAP=<pauses>: up to that many pauses instead of 8 ms, so that the next signals reach tasks on their way to sleep */
        static const int gap = getenv("SPURS_GAP") ? atoi(getenv("SPURS_GAP")) : -1;
        if (n && gap < 0) Sleep(8);
        else if (n && gap) for (int p = (int)(__rdtsc() / 64 % gap); p; p--) _mm_pause();
        /* SPURS_SETTLE=1: start as the port does (smoothing_start.h) */
        static const bool settle = getenv("SPURS_SETTLE") != nullptr;
        if (settle) { const int64_t w = smoothing_workers_wait(vm_base, ts, 0xF8000000, 1000); s_waits += w != 0; if (w > s_wait_most) s_wait_most = w; s_wait_failed += w < 0; }
        const double t0 = ms_now();
        for (uint32_t i = 0; i < 5; i++) call(ctx, "_cellSpursSendSignal", 0x31634, {ts, r32(m + 0x8C + i * 4)});
        /* SPURS_WAIT_DONE=1: wait as the title does (0060E050): for worker 0's done word, looked at every 30 us */
        static const bool on_done = getenv("SPURS_WAIT_DONE") != nullptr;
        if (on_done) while (!*(volatile uint32_t*)(vm_base + done)) { const double u = ms_now(); while (ms_now() - u < 0.03) _mm_pause(); }
        else while (*(volatile uint32_t*)(vm_base + label) != _byteswap_ulong(1000 + n)) _mm_pause();
        const double t = ms_now() - t0;
        if (n >= frames / 4) { sum += t; if (t < best) best = t; if (t > worst) worst = t; }
    }
    s_quiet = false;
    printf("[test] smoothing: waited for the workers %d times, longest %lld us, gave up %d\n", s_waits, (long long)s_wait_most, s_wait_failed);
    printf("[test] smoothing: mean %.2f ms, best %.2f, worst %.2f over %d pictures; pixels changed %s\n",
           sum / (frames - frames / 4), best, worst, frames - frames / 4, memcmp(first, vm_base + pic, bytes) ? "yes" : "no");
    free(first);
    if (FILE* f = s_out[0] ? fopen(s_out, "wb") : nullptr) { fwrite(vm_base + pic, 1, bytes, f); fclose(f); }
}

/* 007A5540, 0060DD80, 0060DE70, 0060DA90: the title's inflate taskset (ELF 00E42E80) and
 * SPURS_INFLATE blocks through it, each a raw deflate stored block. */
static const uint32_t IQ = 0x40697A00, IFLAG = 0x40697980;
static void inflate_wait(ppu_context* ctx, int n);
static void inflate_block(ppu_context* ctx, int n, bool wait = true)
{
    const uint32_t sp = (uint32_t)ctx->gpr[1], cmd = sp + 0x400, count = sp + 0x450;
    const uint32_t in = 0x40830000, back = 0x40838000, len = 0x1000;
    w8(in, 1); w8(in + 1, len & 255); w8(in + 2, len >> 8); w8(in + 3, ~len & 255); w8(in + 4, (~len >> 8) & 255);
    for (uint32_t i = 0; i < len; i++) { w8(in + 5 + i, (uint8_t)(i * 3 + n)); w8(back + i, 0); }
    w32(count, 1);
    call(ctx, "cellSpursEventFlagClear", 0x317C4, {IFLAG, 1});
    memset(vm_base + cmd, 0, 32);
    w32(cmd, in); w32(cmd + 4, back); w32(cmd + 8, len + 5); w32(cmd + 12, len); w32(cmd + 16, count | 1);
    w32(cmd + 20, IFLAG); w16(cmd + 24, 1);
    call(ctx, "cellSpursQueuePushBody", 0x3184C, {IQ, cmd, 3});
    if (wait) inflate_wait(ctx, n);
}
static void inflate_wait(ppu_context* ctx, int n)
{
    const uint32_t mask = (uint32_t)ctx->gpr[1] + 0x440, in = 0x40830000, back = 0x40838000, len = 0x1000;
    w16(mask, 1);
    call(ctx, "cellSpursEventFlagWait (inflate)", 0x317B4, {IFLAG, mask, 1});
    if (memcmp(vm_base + in + 5, vm_base + back, len)) printf("[test] inflate %d: wrong output\n", n);
}
static void inflate_setup(ppu_context* ctx, uint32_t attr)
{
    const uint32_t ts = 0x40696080, sp = (uint32_t)ctx->gpr[1], id = sp + 0x460, arg = sp + 0x470;
    for (int i = 0; i < 8; i++) w8(PRIO + 0x30 + i, 15);
    call(ctx, "_cellSpursTasksetAttributeInitialize", 0x31724, {attr, 1, 0x330000, 0, PRIO + 0x30, 8});
    call(ctx, "cellSpursTasksetAttributeSetName", 0x3170C, {attr, NAME});
    call(ctx, "cellSpursCreateTasksetWithAttribute", 0x3175C, {SPURS, ts, attr});
    call(ctx, "_cellSpursEventFlagInitialize", 0x31794, {SPURS, 0, IFLAG, 0, 1});
    call(ctx, "cellSpursEventFlagAttachLv2EventQueue", 0x3179C, {IFLAG});
    call(ctx, "_cellSpursQueueInitialize", 0x31844, {SPURS | 1, IQ, IQ + 0x80, 0x20, 12, 3});
    call(ctx, "cellSpursQueueAttachLv2EventQueue", 0x3185C, {IQ});
    w32(arg, IQ);
    call(ctx, "cellSpursCreateTask", 0x3162C, {ts, id, 0x00E42E80, 0x40697C80, 0xC00, 0x00AFB238, arg});
}

/* SPURS_STOP=<n>: a thread that stops the other threads at random points, up to n thousand pauses at a time, as a
 * busy machine or a thread dump does. */
static DWORD WINAPI stopper(LPVOID p)
{
    static HANDLE h[64]; int n = 0;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    THREADENTRY32 e = {sizeof e};
    for (BOOL ok = Thread32First(snap, &e); ok && n < 64; ok = Thread32Next(snap, &e))
        if (e.th32OwnerProcessID == GetCurrentProcessId() && e.th32ThreadID != GetCurrentThreadId())
            if ((h[n] = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, e.th32ThreadID))) n++;
    alignas(16) static CONTEXT c;
    uint32_t r = 0x13579;
    for (unsigned k = 0;; k++) {
        r ^= r << 13; r ^= r >> 17; r ^= r << 5;
        HANDLE t = h[r % n];
        if (SuspendThread(t) == (DWORD)-1) continue;
        c.ContextFlags = CONTEXT_CONTROL; GetThreadContext(t, &c);   /* it has stopped once this returns */
        for (uint32_t w = (r >> 8) % ((uint32_t)(uintptr_t)p * 1000); w; w--) _mm_pause();
        ResumeThread(t);
    }
}

/* SPURS_TASKS=<n>: n tasks that end at once, in bursts, on a taskset of their own: every one is picked, started and
 * taken out of the taskset's sets by the scheduler on up to five SPUs while the PPU adds the next. */
static void short_tasks(ppu_context* ctx, uint32_t attr, int n)
{
    const uint32_t ts = 0x40840400, elf = 0x40846000, sp = (uint32_t)ctx->gpr[1], id = sp + 0x460, arg = sp + 0x470;
    /* il $4,SPURS_TASK_LEN; ai $4,$4,-1; brnz $4,-4; il $3,0; bra 0xA70: the task library's exit */
    const uint32_t len = getenv("SPURS_TASK_LEN") ? atoi(getenv("SPURS_TASK_LEN")) : 1;
    const uint32_t code[8] = {0x40800004 | len << 7, 0x1CFFC204, 0x217FFF84, 0x40800003, 0x30014E00};
    memset(vm_base + elf, 0, 0x100);
    w32(elf, 0x7F454C46); w32(elf + 4, 0x01020100); w32(elf + 16, 0x00020017); w32(elf + 20, 1);
    w32(elf + 24, 0x3000); w32(elf + 28, 0x34); w16(elf + 40, 0x34); w16(elf + 42, 0x20); w16(elf + 44, 1);
    const uint32_t ph[8] = {1, 0x80, 0x3000, 0x3000, 0x80, 0x80, 5, 0x80};
    for (int i = 0; i < 8; i++) { w32(elf + 0x34 + i * 4, ph[i]); w32(elf + 0x80 + i * 4, code[i]); }
    for (int i = 0; i < 8; i++) w8(PRIO + 0x38 + i, 8);
    call(ctx, "_cellSpursTasksetAttributeInitialize", 0x31724, {attr, 1, 0x330000, 0, PRIO + 0x38, 5});
    call(ctx, "cellSpursTasksetAttributeSetName", 0x3170C, {attr, NAME});
    call(ctx, "cellSpursCreateTasksetWithAttribute", 0x3175C, {SPURS, ts, attr});
    if (const char* e = getenv("SPURS_STOP")) { Sleep(200); CreateThread(NULL, 0, stopper, (LPVOID)(uintptr_t)atoi(e), 0, NULL); }
    s_quiet = true;
    int made = 0, full = 0; uint32_t last = 0;
    while (made < n && full < 200000) {
        for (int b = (int)(__rdtsc() / 64 % 12); b >= 0; b--) {
            last = (uint32_t)call(ctx, "cellSpursCreateTask", 0x3162C, {ts, id, elf, 0, 0, 0, arg});
            if (last) { full++; Sleep(0); break; }
            full = 0; s_run = ++made;
        }
        for (int p = (int)(__rdtsc() / 64 % 400); p; p--) _mm_pause();
    }
    for (int w = 0; w < 500 && r32(ts + 0x30); w++) Sleep(10);
    s_quiet = false;
    printf("[test] %d short tasks made (last result %08X)\n", made, last);
    dump("their taskset", ts, 0x80);
    if (r32(ts + 0x30)) { printf("[test] FAILED: tasks left\n"); fflush(stdout); fflush(stderr); TerminateProcess(GetCurrentProcess(), 5); }
}

/* SPURS_JOBS: as the title's frame job chain (0053B0C0), which fetches 16 jobs at once */
static uint32_t s_desc_size = 0x80, s_grab = 1;

/* 0056D430: a job chain with its command list, its end-of-list flag, guard and signal job.
 * `obj` is the title's object: signal job at +80, flag at +100, guard at +180. */
static void copy_chain(ppu_context* ctx, uint32_t attr, uint32_t spurs, uint32_t chain, uint32_t list, uint32_t obj, int contention)
{
    for (int i = 0; i < 8; i++) w8(PRIO + i, i < contention ? 8 : 0);
    call(ctx, "_cellSpursJobChainAttributeInitialize", 0x318CC,
         {3, 0x330000, attr, list, s_desc_size, s_grab, PRIO, (uint64_t)contention, 1, 0, 1, 0, 0x100, 0});
    call(ctx, "cellSpursJobChainAttributeSetName", 0x318D4, {attr, NAME});
    call(ctx, "cellSpursCreateJobChainWithAttribute", 0x318F4, {spurs, chain, attr});
    call(ctx, "_cellSpursEventFlagInitialize", 0x31794, {spurs, 0, obj + 0x100, 0, 1});
    call(ctx, "cellSpursEventFlagAttachLv2EventQueue", 0x3179C, {obj + 0x100});
    call(ctx, "cellSpursJobGuardInitialize", 0x318A4, {chain, obj + 0x180, 1, 1, 1});
    memset(vm_base + obj + 0x80, 0, 0x30);
    w16(obj + 0x88, 0x14C); w64(obj + 0x80, 0x00D72900); w64(obj + 0xB0, obj + 0x100); w64(obj + 0xB8, 1);
    for (uint32_t i = 0; i < 0x3FE0; i += 8) w64(list + i, 0x7F);
    w64(list + 0x3FE0, 2); w64(list + 0x3FE8, obj + 0x80); w64(list + 0x3FF0, (obj + 0x180) | 0xF); w64(list + 0x3FF8, list | 3);
}

/* The title's second SPURS instance: one SPU. SPURS_TWO=1. */
static void second_spurs(ppu_context* ctx, uint32_t attr)
{
    call(ctx, "_cellSpursAttributeInitialize", 0x3124C, {attr, 2, 0x330000, 1, 101, 101, 0});
    call(ctx, "cellSpursAttributeSetNamePrefix", 0x31244, {attr, NAME, 7});
    call(ctx, "cellSpursAttributeSetSpuThreadGroupType", 0x3122C, {attr, 0x18});
    call(ctx, "cellSpursInitializeWithAttribute2", 0x31274, {0x405F7000, attr});
    copy_chain(ctx, attr, 0x405F7000, 0x405F8080, 0x405F81A0, 0x0116B900, 1);
}

/* SPURS_JOBS: text lines "mem <guest address> <size> <file offset> <file>", "job <descriptor address>",
 * "out <file>", all numbers in hex. Jobs run in the chain's order, a SYNC after every SPURS_JOBS_SYNC (1; 0:
 * none). Only without one between them does an SPU load the next job into the upper half of its local store,
 * as it does in the title. With
 * SPURS_JOBS_INTERP=1 each job's program is first copied to an address nothing was lifted for, so the
 * interpreter runs all of it. The memory afterwards goes to the out file, region after region. */
static struct { uint32_t a, n; } s_mem[256];
static uint32_t s_job[0x3F0];
static int s_mems, s_jobs;
static void jobs_load(const char* path)
{
    char line[900], name[600];
    FILE* f = fopen(path, "r");
    if (!f) { printf("[test] no job file\n"); _exit(2); }
    while (fgets(line, sizeof line, f)) {
        unsigned a, n; unsigned long long off;
        if (sscanf(line, "mem %x %x %llx %599[^\r\n]", &a, &n, &off, name) == 4) {
            VirtualAlloc(vm_base + a, n, MEM_COMMIT, PAGE_READWRITE);
            FILE* m = fopen(name, "rb");
            if (!m || _fseeki64(m, off, SEEK_SET) || fread(vm_base + a, 1, n, m) != n) { printf("[test] cannot read %s\n", name); _exit(2); }
            fclose(m);
            s_mem[s_mems].a = a; s_mem[s_mems++].n = n;
        } else if (sscanf(line, "job %x", &a) == 1 && s_jobs < 0x3F0) s_job[s_jobs++] = a;
        else sscanf(line, "out %599[^\r\n]", s_out);
    }
    fclose(f);
    memcpy(s_smooth_cmd, vm_base + 0x40822400 + 0x1A00 + 0xA0, sizeof s_smooth_cmd);
    /* the title's SPURS, chain and list, and the signal jobs' flags, are made anew */
    memset(vm_base + SPURS, 0, LIST + 0x4000 - SPURS);
    memset(vm_base + 0x0116B600, 0, 0x480);
}
static void jobs_run(ppu_context* ctx, uint32_t out)
{
    uint32_t from[32], to[32], at = 0x50000000, desc = 0x5F000000, n_bin = 0;
    const bool interp = getenv("SPURS_JOBS_INTERP") != nullptr;
    const int every = getenv("SPURS_JOBS_SYNC") ? atoi(getenv("SPURS_JOBS_SYNC")) : 1;
    uint32_t at_cmd = 0;
    for (int i = 0; i < s_jobs; i++, desc += 0x100) {
        memcpy(vm_base + desc, vm_base + s_job[i], 0x100);
        const uint32_t bin = r32(desc + 4), size = (uint32_t)(r32(desc + 8) >> 16) * 16;
        if (interp) {
            uint32_t k = 0;
            while (k < n_bin && from[k] != bin) k++;
            if (k == n_bin && n_bin < 32) {
                memcpy(vm_base + at, vm_base + bin, size);
                from[n_bin] = bin; to[n_bin++] = at; at += (size + 0xFFFF) & ~0xFFFFu;
            }
            w32(desc + 4, to[k]);
        }
        w64(LIST + at_cmd++ * 8, desc);
        if (every && i % every == every - 1) w64(LIST + at_cmd++ * 8, 2);
    }
    w64(LIST + at_cmd++ * 8, 2);
    memset(vm_base + desc, 0, 0x80);
    w16(desc + 0x08, 0x14C); w64(desc, 0x00D72900); w64(desc + 0x30, FLAG); w64(desc + 0x38, 0x8000);
    w64(LIST + at_cmd * 8, desc);
    const double t0 = (double)GetTickCount64();
    call(ctx, "cellSpursRunJobChain", 0x3191C, {CHAIN});
    w16(out, 0x8000);
    call(ctx, "cellSpursEventFlagWait", 0x317B4, {FLAG, out, 1});
    printf("[test] %d jobs done in %.0f ms\n", s_jobs, (double)GetTickCount64() - t0);
    if (FILE* f = s_out[0] ? fopen(s_out, "wb") : nullptr) {
        for (int i = 0; i < s_mems; i++) fwrite(vm_base + s_mem[i].a, 1, s_mem[i].n, f);
        fclose(f);
    }
}

static void entry(ppu_context* ctx)
{
    if (getenv("HLE_LOG_CHECK")) {   /* what a run logs for failed calls and host pointers handed to the game */
        const struct { uint32_t nid; const char* what; uint64_t a[2]; } c[] = {
            {0x8572BCE2, "cellGcmGetReportDataAddressLocation", {0, 0}}, {0xE315A0B2, "cellGcmGetConfiguration", {0, 0}},
            {0x5A41C10F, "cellGcmGetTimeStamp", {0, 0}}, {0x3548F483, "_cellSpursJobChainAttributeInitialize", {0, 0}} };
        for (auto& x : c) for (int i = 0; i < 5; i++) {
            ctx->gpr[3] = x.a[0]; ctx->gpr[4] = x.a[1]; ctx->lr = 0x1234;
            ps3_hle_call(x.nid, ctx);
            printf("[test] %s -> 0x%llX\n", x.what, (unsigned long long)ctx->gpr[3]);
        }
        fflush(stderr); _exit(0);
    }
    ctx->gpr[1] -= 0x1000;
    const uint32_t sp = (uint32_t)ctx->gpr[1], attr = sp + 0x200, out = sp + 0x100;
    CreateThread(NULL, 0, limit, NULL, 0, NULL);

    call(ctx, "_cellSpursAttributeInitialize", 0x3124C, {attr, 2, 0x330000, 5, 100, 100, 0});
    call(ctx, "cellSpursAttributeSetNamePrefix", 0x31244, {attr, NAME, 7});
    if (getenv("SPURS_PRINTF")) call(ctx, "cellSpursAttributeEnableSpuPrintfIfAvailable", 0x31234, {attr});
    call(ctx, "cellSpursAttributeSetSpuThreadGroupType", 0x3122C, {attr, 0x18});
    call(ctx, "cellSpursInitializeWithAttribute2", 0x31274, {SPURS, attr});

    /* SPURS_JOBS_SPUS=1: one job at a time in a fixed order, so two runs can be compared byte by byte */
    copy_chain(ctx, attr, SPURS, CHAIN, LIST, 0x0116B600, getenv("SPURS_JOBS_SPUS") ? atoi(getenv("SPURS_JOBS_SPUS")) : 5);
    call(ctx, "_cellSpursEventFlagInitialize", 0x31794, {SPURS, 0, FLAG, 0, 1});
    call(ctx, "cellSpursEventFlagAttachLv2EventQueue", 0x3179C, {FLAG});

    if (getenv("SPURS_JOBS")) {
        if (const char* e = getenv("SPURS_SMOOTH")) { mlaa(ctx, attr, sp + 0x500); smooth(ctx, atoi(e)); }
        else jobs_run(ctx, out);
        printf("[test] PASSED\n");
        fflush(stdout); fflush(stderr);
        TerminateProcess(GetCurrentProcess(), 0);
    }
    const int blocks = getenv("SPURS_INFLATE") ? atoi(getenv("SPURS_INFLATE")) : 0;
    if (getenv("SPURS_TWO")) second_spurs(ctx, attr);
    if (blocks) inflate_setup(ctx, attr);
    for (int n = 0; n < blocks; n++) { s_quiet = n > 0; inflate_block(ctx, n); }
    s_quiet = false;
    if (getenv("SPURS_GUARD")) guarded_chain(ctx, attr);
    if (getenv("SPURS_MLAA")) mlaa(ctx, attr, sp + 0x500);

    if (const char* e = getenv("SPURS_TASKS")) short_tasks(ctx, attr, atoi(e));

    /* SPURS_DETACH=<n>: take an event flag's queue off SPURS and put it back, n times. An SPU has 64 event
     * ports; the title gives two back while it loads. */
    if (const char* e = getenv("SPURS_DETACH")) {
        s_quiet = true;
        int k = 0;
        for (const int n = atoi(e); k < n; k++) {
            if (call(ctx, "cellSpursEventFlagDetachLv2EventQueue", 0x317A4, {FLAG})) break;
            if (call(ctx, "cellSpursEventFlagAttachLv2EventQueue", 0x3179C, {FLAG})) break;
        }
        s_quiet = false;
        printf("[test] event queue put back %d of %s times\n", k, e);
    }

    /* SPURS_SIGNAL=<n>: signal the five MLAA tasks, which wait at their barrier, n times each. Every signal
     * makes the taskset's scheduler run the task and park it again, on up to five SPUs at once; the title's
     * main thread does the like with another taskset every frame. */
    if (const char* e = getenv("SPURS_SIGNAL")) {
        const uint32_t ts = 0x40822400, ids = ts + 0x1A00 + 0x8C;
        const int n = atoi(e);
        Sleep(300);
        s_quiet = true;
        for (int k = 0; k < n; k++) {
            s_run = k;
            for (uint32_t i = 0; i < 5; i++) call(ctx, "_cellSpursSendSignal", 0x31634, {ts, r32(ids + i * 4)});
            for (int p = (int)(__rdtsc() / 64 % 300); p; p--) _mm_pause();
        }
        Sleep(100);
        dump("taskset after the signals", ts, 0x80);
        s_quiet = false;
    }

    /* 0056E36C: the copy job, 0056E108: queue it and run the chain. SPURS_IDLE_MS
     * lets the SPUs go idle first, as they have long done when the title gets here. */
    const int idle = getenv("SPURS_IDLE_MS") ? atoi(getenv("SPURS_IDLE_MS")) : 0;
    const int runs = getenv("SPURS_RUNS") ? atoi(getenv("SPURS_RUNS")) : 1;
    const int fresh = getenv("SPURS_FRESH") ? atoi(getenv("SPURS_FRESH")) : 0;
    if (fresh) VirtualAlloc(vm_base + 0x50000000, 0x40000, MEM_COMMIT, PAGE_READWRITE);
    for (int n = 0; n < runs; n++) {
        s_run = n;
        if (idle) Sleep(idle);
        /* SPURS_FRESH=<pauses>: each run's flag is a copy on a line no SPU has reserved, as the title's is on
         * its first copy, and the wait starts up to that many pauses after the copy has landed. */
        const uint32_t flag = fresh ? 0x50000000 + n * 0x80 : FLAG;
        if (fresh) memcpy(vm_base + flag, vm_base + FLAG, 0x80);
        memset(vm_base + DESC, 0, 0x80);
        w64(DESC + 0x00, 0x00D67C00); w16(DESC + 0x08, 0x164); w16(DESC + 0x1E, 0x400);
        w64(DESC + 0x30, DST); w64(DESC + 0x38, SRC); w64(DESC + 0x40, LEN); w64(DESC + 0x48, flag); w64(DESC + 0x50, 0x8000);
        for (uint32_t i = 0; i < LEN; i++) w8(SRC + i, (uint8_t)(i * 7 + 1 + n));
        w64(LIST + (n % 0x7F0) * 8, DESC);
        s_quiet = n > 0;
        if (blocks && runs > 1) inflate_block(ctx, n, false);   /* both kinds of work at once */
        call(ctx, "cellSpursRunJobChain", 0x3191C, {CHAIN});
        w16(out, 0x8000);
        if (fresh) {
            for (int k = 0; k < 2000000 && *(volatile uint8_t*)(vm_base + DST + LEN - 1) != vm_base[SRC + LEN - 1]; k++) _mm_pause();
            for (int k = (int)(__rdtsc() / 64 % fresh); k; k--) _mm_pause();
        }
        s_flag = flag;
        call(ctx, "cellSpursEventFlagWait", 0x317B4, {flag, out, 1});
        if (memcmp(vm_base + SRC, vm_base + DST, LEN)) {
            printf("[test] FAILED: flag came without the copy, run %d\n", n);
            fflush(stdout); fflush(stderr);
            TerminateProcess(GetCurrentProcess(), 4);
        }
        if (blocks && runs > 1) inflate_wait(ctx, n);
        if ((n % 0x7F0) == 0x7EF) break;   /* the END commands run out here */
    }
    printf("[test] PASSED: %d run(s)\n", s_run + 1);
    fflush(stdout); fflush(stderr);
    TerminateProcess(GetCurrentProcess(), 0);
}

/* 0x1640 bytes, trailer included: the job reads its reload list there on a rerun. */
/* Bytes of the executable by guest address, read as data. */
static bool load(const char* elf, uint32_t ea, uint32_t n)
{
    FILE* f = fopen(elf, "rb");
    if (!f) return false;
    uint8_t h[64] = {0}, p[56];
    bool ok = false;
    fread(h, 1, 64, f);
    auto b64 = [](const uint8_t* q) { uint64_t v; memcpy(&v, q, 8); return _byteswap_uint64(v); };
    for (int i = 0, c = h[56] << 8 | h[57]; i < c && !ok; i++) {
        _fseeki64(f, b64(h + 32) + i * 56, SEEK_SET);
        fread(p, 1, 56, f);
        const uint64_t off = b64(p + 8), va = b64(p + 16), fs = b64(p + 32);
        if (p[3] == 1 && ea >= va && ea + n <= va + fs) {
            _fseeki64(f, off + (ea - va), SEEK_SET);
            ok = fread(vm_base + ea, 1, n, f) == n;
        }
    }
    fclose(f);
    return ok;
}

int main(int argc, char** argv)
{
    if (argc < 2) return 2;
    if (const char* e = getenv("SPURS_DST")) DST = strtoul(e, 0, 16);
    if (const char* e = getenv("SPURS_LIST")) LIST = strtoul(e, 0, 16);
    if (const char* e = getenv("SPURS_SRC")) SRC = strtoul(e, 0, 16);
    if (const char* e = getenv("SPURS_LEN")) LEN = strtoul(e, 0, 16);
    if (argc > 2) s_seconds = atoi(argv[2]);
    setvbuf(stdout, NULL, _IONBF, 0);
    sly4_diag_install();
    AddVectoredExceptionHandler(1, commit);
    for (uintptr_t at = 0x1000000000ull; !vm_base; at += 0x100000000ull)
        vm_base = (uint8_t*)VirtualAlloc((void*)at, VM_SIZE, MEM_RESERVE, PAGE_READWRITE);
    ppu_vm_size = 0;
    for (uint32_t a : {0x00020000u, 0x40690000u, 0x405F0000u, 0x00D60000u, 0x00AF0000u, 0x00E40000u, 0x00E50000u, 0x010F0000u, 0x01120000u, 0x01160000u})
        VirtualAlloc(vm_base + a, 0x20000, MEM_COMMIT, PAGE_READWRITE);
    VirtualAlloc(vm_base + 0x40820000, 0x20000, MEM_COMMIT, PAGE_READWRITE);
    VirtualAlloc(vm_base + SRC, LEN + 0x10000, MEM_COMMIT, PAGE_READWRITE);
    if (!getenv("SPURS_NODST")) VirtualAlloc(vm_base + DST, LEN + 0x10000, MEM_COMMIT, PAGE_READWRITE);
    VirtualAlloc(vm_base + 0x405A0000, 0x40000, MEM_COMMIT, PAGE_READWRITE);
    if (!load(argv[1], 0x00D67C00, 0x1640) || !load(argv[1], 0x00E4C380, 34900) || !load(argv[1], 0x00AFB238, 32) || !load(argv[1], 0x00E42E80, 0x9500)) { printf("[test] could not read the job\n"); return 2; }

    if (const char* e = getenv("SPURS_JOBS")) { jobs_load(e); s_desc_size = 0x100; s_grab = 16; }
    ps3_load_prx_modules();
    ppu_hle_init();
    ppu_sysprx_register();
    lv2_init_syscalls();
    g_ps3_guest_caller = [](uint32_t o, uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f, uint64_t g, uint64_t h) {
        ppu_guest_call(o, a, b, c, d, e, f, g, h); };
    sly4_diag_start();

    strcpy((char*)vm_base + NAME, "ApeCore");
    for (int i = 0; i < 5; i++) w8(PRIO + i, 8);
    ppu_register_function(ENTRY, entry);
    w32(ENTRY_OPD, ENTRY); w32(ENTRY_OPD + 4, 0);
    return ppu_run(ENTRY_OPD, 0x0FF00000);
}
