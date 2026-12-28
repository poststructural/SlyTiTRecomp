/*
 * First-boot diagnostics: a crash report, a heartbeat and timed thread dumps.
 *
 * The template's main.cpp has none of this, and a crash without it leaves only
 * an exit code. Host addresses are printed as RVAs of the executable; turn them
 * into names with port/tools/symbolize.py and the linker map.
 *
 * Reports go straight to the stderr handle with WriteFile: a thread stopped in
 * the middle of a print owns the C stream's lock, and waiting for it here would
 * hang the whole program.
 */
#include "ppu_recomp.h"
#include "diag.h"

#include <windows.h>
#include <tlhelp32.h>
#include <psapi.h>
#include <crtdbg.h>
#include <csignal>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>

extern "C" {
extern PPU_THREAD_LOCAL ppu_context* g_active_ctx;
extern uint32_t    g_last_hle_nid;
extern const char* g_last_hle_name;
extern const char* g_hle_inflight[];          /* 64 entries, ppu_hle.cpp */
void     ppu_dump_guest_stack(ppu_context* ctx, const char* tag);
void     ppu_report_guest_lrs(void);
unsigned cellGcm_flip_request_count(void);
unsigned ppu_boot_frames_presented(void);
void     spu_report_contexts(const char* ls_dir, int n);
void     ps3_stdio_flush_crash(void);
}

static ULONGLONG s_t0;
static double now_s() { return (double)(GetTickCount64() - s_t0) / 1000.0; }

static void out(const char* fmt, ...)
{
    char b[1024];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    if (n <= 0) return;
    if (n >= (int)sizeof b) n = (int)sizeof b - 1;
    DWORD w;
    WriteFile(GetStdHandle(STD_ERROR_HANDLE), b, (DWORD)n, &w, nullptr);
}

/* Exact unwind from a register set, through the .pdata tables. A thread stopped at a bad moment can have a stack pointer that points
 * nowhere, and Windows' own unwinder then faults (run 339, in a thread dump): that ends the list, not the game. */
static int unwind(CONTEXT c, uintptr_t* pcs, int max)
{
    volatile int n = 0;
    __try {
        while (n < max && c.Rip) {
            pcs[n] = (uintptr_t)c.Rip; n = n + 1;
            DWORD64 base = 0;
            PRUNTIME_FUNCTION rf = RtlLookupFunctionEntry(c.Rip, &base, nullptr);
            if (!rf) {                               /* leaf, or a call to a bad address */
                uintptr_t ret = 0;
                SIZE_T got = 0;
                if (n > 1 || !ReadProcessMemory(GetCurrentProcess(), (void*)c.Rsp, &ret, sizeof ret, &got)) break;
                c.Rip = ret;
                c.Rsp += 8;
                continue;
            }
            void* hd;
            DWORD64 ef;
            RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, c.Rip, rf, &c, &hd, &ef, nullptr);
        }
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
    }
    return n;
}

static void print_pc(const char* tag, int i, uintptr_t pc)
{
    HMODULE m = nullptr;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (LPCSTR)pc, &m);
    if (m && m == GetModuleHandleA(nullptr)) {
        out("[%s]   #%-2d rva=0x%llX\n", tag, i, (unsigned long long)(pc - (uintptr_t)m));
        return;
    }
    char path[MAX_PATH] = "?";
    if (m) GetModuleFileNameA(m, path, sizeof path);
    const char* s = strrchr(path, '\\');
    out("[%s]   #%-2d %s+0x%llX\n", tag, i, s ? s + 1 : path, (unsigned long long)(pc - (uintptr_t)m));
}

/* ---- crash report ------------------------------------------------------ */
/* Written by a thread of its own, so a stack overflow can be reported too. */
static HANDLE s_go, s_done;
static LONG   s_reported;
static struct { const char* what; EXCEPTION_RECORD er; CONTEXT c; ppu_context* guest; DWORD tid; } s_crash;

static DWORD WINAPI reporter(LPVOID)
{
    WaitForSingleObject(s_go, INFINITE);
    const EXCEPTION_RECORD& er = s_crash.er;
    ps3_stdio_flush_crash();
    out("\n[CRASH] %s at %.2f s, host thread %lu, code 0x%08lX\n", s_crash.what, now_s(), s_crash.tid, er.ExceptionCode);
    if (er.ExceptionCode == EXCEPTION_ACCESS_VIOLATION && er.NumberParameters >= 2)
        out("[CRASH] %s of 0x%llX (guest memory starts at 0x%llX)\n",
            er.ExceptionInformation[0] == 8 ? "execute" : er.ExceptionInformation[0] ? "write" : "read",
            (unsigned long long)er.ExceptionInformation[1], (unsigned long long)(uintptr_t)vm_base);
    out("[CRASH] last HLE call by any thread: 0x%08X %s\n", g_last_hle_nid, g_last_hle_name ? g_last_hle_name : "");
    uintptr_t pcs[48];
    int n = unwind(s_crash.c, pcs, 48);
    for (int i = 0; i < n; i++) print_pc("CRASH", i, pcs[i]);
    if (ppu_context* g = s_crash.guest) {
        out("[CRASH] guest thread %u: lr=0x%08X ctr=0x%08X r1=0x%08X r2=0x%08X r3=0x%08X\n", (unsigned)g->thread_id,
            (uint32_t)g->lr, (uint32_t)g->ctr, (uint32_t)g->gpr[1], (uint32_t)g->gpr[2], (uint32_t)g->gpr[3]);
        SetEvent(s_done);                        /* the part above must not wait for the part below */
        ppu_dump_guest_stack(g, "crash");
        ps3_stdio_flush_crash();
    } else {
        out("[CRASH] no guest context on this thread (SPU or host thread)\n");
    }
    out("[CRASH] end of report\n");
    SetEvent(s_done);
    return 0;
}

static void report(const char* what, const EXCEPTION_RECORD* er, const CONTEXT* c)
{
    if (InterlockedExchange(&s_reported, 1)) return;
    s_crash.what = what;
    s_crash.er = *er;
    s_crash.c = *c;
    s_crash.guest = g_active_ctx;
    s_crash.tid = GetCurrentThreadId();
    SetEvent(s_go);
    WaitForSingleObject(s_done, 3000);
    Sleep(500);                                  /* the guest stack dump that follows the first event */
}

static LONG WINAPI on_unhandled(EXCEPTION_POINTERS* ep)
{
    report("unhandled exception", ep->ExceptionRecord, ep->ContextRecord);
    /* Without a console nothing else would tell the player. Only the first thread to fall says it. */
    static volatile LONG said; const char* off = getenv("SLY4_NO_BOX");
    if (!(off && *off) && !InterlockedExchange(&said, 1)) {
        static char text[1200], log[1024]; const DWORD n = GetFinalPathNameByHandleA(GetStdHandle(STD_ERROR_HANDLE), log, sizeof log, 0);
        snprintf(text, sizeof text, "The game has stopped because of a fault.%s%s", n && n < sizeof log ? "\n\nThe log says more:\n" : "", n && n < sizeof log ? log + (strncmp(log, "\\\\?\\", 4) ? 0 : 4) : "");
        MessageBoxA(nullptr, text, "Sly Cooper: Thieves in Time", MB_OK | MB_ICONERROR | MB_SETFOREGROUND);
    }
    return EXCEPTION_EXECUTE_HANDLER;
}

/* Codes that end the process without reaching the filter above. */
static LONG WINAPI on_vectored(EXCEPTION_POINTERS* ep)
{
    switch (ep->ExceptionRecord->ExceptionCode) {
    case 0xC00000FD: report("stack overflow", ep->ExceptionRecord, ep->ContextRecord); break;
    case 0xC0000374: report("heap corruption", ep->ExceptionRecord, ep->ContextRecord); break;
    case 0xC0000409: report("fail fast", ep->ExceptionRecord, ep->ContextRecord); break;
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

static void report_here(const char* what)
{
    EXCEPTION_RECORD er = {};
    CONTEXT c;
    RtlCaptureContext(&c);
    report(what, &er, &c);
}

static void on_abort(int) { report_here("abort()"); }

/* The CRT's default is to end the process at once. Log it and let the call
 * return its error instead. */
static void on_invalid_parameter(const wchar_t*, const wchar_t*, const wchar_t*, unsigned, uintptr_t)
{
    static LONG n;
    if (InterlockedIncrement(&n) > 8) return;
    CONTEXT c;
    RtlCaptureContext(&c);
    uintptr_t pcs[24];
    int k = unwind(c, pcs, 24);
    out("[CRT] invalid parameter passed to a C library call at %.2f s\n", now_s());
    for (int i = 0; i < k; i++) print_pc("CRT", i, pcs[i]);
}

/* ---- heartbeat and thread dumps ---------------------------------------- */
/* SLY4_DUMP_MEM=<hex addr>:<hex bytes>,... : guest memory printed with every thread dump, as big-endian
 * words. @<addr> takes the address from the word at <addr>. */
static bool guest_word(uint32_t a, uint32_t* v)
{
    MEMORY_BASIC_INFORMATION m;
    if (!vm_base || (a & 3) || !VirtualQuery(vm_base + a, &m, sizeof m) || m.State != MEM_COMMIT ||
        (m.Protect & (PAGE_NOACCESS | PAGE_GUARD)))
        return false;
    memcpy(v, vm_base + a, 4);
    *v = _byteswap_ulong(*v);
    return true;
}

static void dump_memory()
{
    const char* p = getenv("SLY4_DUMP_MEM");
    while (p && *p) {
        const bool deref = *p == '@';
        char* end;
        uint32_t a = strtoul(p + deref, &end, 16), n = *end == ':' ? strtoul(end + 1, &end, 16) : 0x40, v;
        if (deref) {
            if (!guest_word(a, &v)) v = 0;
            out("[MEM] word at %08X -> %08X\n", a, v);
            a = v & ~3u;
        }
        for (uint32_t o = 0; o < n && o < 0x1000; o += 32) {
            char line[128];
            int k = 0;
            for (uint32_t i = 0; i < 32 && o + i < n; i += 4)
                k += guest_word(a + o + i, &v) ? snprintf(line + k, sizeof line - k, " %08X", v)
                                               : snprintf(line + k, sizeof line - k, " --------");
            out("[MEM] %08X:%s\n", a + o, line);
        }
        p = *end == ',' ? end + 1 : nullptr;
    }
}

static void dump_threads(bool ls = false)     /* ls: also write each SPU's registers and local store */
{
    out("[DUMP] ==== threads at %.2f s; last HLE call 0x%08X %s\n", now_s(), g_last_hle_nid,
        g_last_hle_name ? g_last_hle_name : "");
    for (int i = 0; i < 64; i++)
        if (const char* n = g_hle_inflight[i]) out("[DUMP] guest thread %d is inside %s\n", i, n);

    const DWORD me = GetCurrentThreadId(), pid = GetCurrentProcessId();
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    THREADENTRY32 te;
    te.dwSize = sizeof te;
    if (snap != INVALID_HANDLE_VALUE && Thread32First(snap, &te)) {
        do {
            if (te.th32OwnerProcessID != pid || te.th32ThreadID == me) continue;
            HANDLE th = OpenThread(THREAD_GET_CONTEXT | THREAD_SUSPEND_RESUME, FALSE, te.th32ThreadID);
            if (!th) continue;
            uintptr_t pcs[40];
            int n = 0;
            CONTEXT c;
            c.ContextFlags = CONTEXT_FULL;
            if (SuspendThread(th) != (DWORD)-1) {
                if (GetThreadContext(th, &c)) n = unwind(c, pcs, 40);
                ResumeThread(th);
            }
            CloseHandle(th);
            const uintptr_t exe = (uintptr_t)GetModuleHandleA(nullptr);
            bool ours = false;
            for (int i = 0; i < n; i++) ours |= pcs[i] - exe < 0x40000000u;
            if (!ours) continue;                 /* driver and system pool threads */
            out("[DUMP] host thread %lu\n", te.th32ThreadID);
            for (int i = 0; i < n; i++) print_pc("DUMP", i, pcs[i]);
        } while (Thread32Next(snap, &te));
    }
    if (snap != INVALID_HANDLE_VALUE) CloseHandle(snap);
    ppu_report_guest_lrs();
    static int n_dump;
    spu_report_contexts(ls ? getenv("SLY4_LS_DIR") : nullptr, ++n_dump);
    dump_memory();
    out("[DUMP] ==== end\n");
}

static volatile bool s_standing;
void sly4_diag_standing(bool on) { s_standing = on; }

static DWORD WINAPI heartbeat(LPVOID)
{
    double at[8];
    int n = 0, next = 0;
    const char* e = getenv("SLY4_DUMP_AT");      /* seconds, for example 6,14,21 */
    for (const char* p = e ? e : ""; *p && n < 8;) {
        char* end;
        at[n] = strtod(p, &end);
        if (end == p) break;
        n++;
        p = *end == ',' ? end + 1 : end;
    }
    const char* now_file = getenv("SLY4_DUMP_NOW");        /* a dump when this file appears; it is removed */
    unsigned last_flips = 0, stalls = 0;
    double flip_at = now_s();
    for (;;) {
        Sleep(1000);
        if (s_reported) return 0;
        PROCESS_MEMORY_COUNTERS_EX mem = {};
        K32GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*)&mem, sizeof mem);
        const unsigned flips = cellGcm_flip_request_count();
        out("[beat] %.1f s: %u flips, %u frames shown, %llu MB private, last HLE %s\n", now_s(), flips,
            ppu_boot_frames_presented(), (unsigned long long)(mem.PrivateUsage >> 20), g_last_hle_name ? g_last_hle_name : "");
        if (flips != last_flips || s_standing) { last_flips = flips; flip_at = now_s(); stalls = 0; }
        if (now_s() - flip_at >= (stalls ? 20.0 * stalls : 5.0) && stalls < 4) {
            stalls++;
            out("[beat] no flip for %.1f s\n", now_s() - flip_at);
            dump_threads(true);
        }
        if (now_file && GetFileAttributesA(now_file) != INVALID_FILE_ATTRIBUTES) {
            DeleteFileA(now_file);
            dump_threads(true);
        }
        if (next < n && now_s() >= at[next]) { next++; dump_threads(); }
    }
}

void sly4_diag_install(void)
{
    s_t0 = GetTickCount64();
    s_go = CreateEventA(nullptr, TRUE, FALSE, nullptr);
    s_done = CreateEventA(nullptr, FALSE, FALSE, nullptr);
    CreateThread(nullptr, 0, reporter, nullptr, 0, nullptr);
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    SetUnhandledExceptionFilter(on_unhandled);
    AddVectoredExceptionHandler(0, on_vectored);
    ULONG keep = 256 * 1024;
    SetThreadStackGuarantee(&keep);
    signal(SIGABRT, on_abort);
    _set_invalid_parameter_handler(on_invalid_parameter);
    atexit([] { out("[diag] exit() at %.2f s\n", now_s()); });
}

void sly4_diag_start(void) { CreateThread(nullptr, 0, heartbeat, nullptr, 0, nullptr); }
