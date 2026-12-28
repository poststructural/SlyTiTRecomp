/* Exercises diag.cpp without the game: crash | overflow | abort | crt | hang | wildstack.
 * wildstack: a thread dump while a thread's stack pointer points nowhere (set SLY4_DUMP_AT=1); it must end with code 0.
 * Opens a window like the port does, so run.py's capture can be tried on it. */
#include "ppu_recomp.h"
#include "../diag.h"
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>

uint8_t* vm_base;
extern "C" {
PPU_THREAD_LOCAL ppu_context* g_active_ctx;
uint32_t    g_last_hle_nid = 0x1234;
const char* g_last_hle_name = "testCall";
const char* g_hle_inflight[64] = {nullptr, "testWait"};
void ppu_dump_guest_stack(ppu_context*, const char* tag) { fprintf(stderr, "[GSTACK:%s] guest stack here\n", tag); }
void ppu_report_guest_lrs(void) { fprintf(stderr, "guest threads here\n"); }
unsigned cellGcm_flip_request_count(void) { return 7; }
unsigned ppu_boot_frames_presented(void) { return 5; }
void ps3_stdio_flush_crash(void) { fflush(stderr); }
void spu_report_contexts(const char* dir, int n) { fprintf(stderr, "SPU contexts here, dump %d, local stores to %s\n", n, dir ? dir : "nowhere"); }
}
__declspec(noinline) int recurse(int n) { volatile char b[4096]; b[n % 4096] = 1; return recurse(n + 1) + b[0]; }
__declspec(noinline) void bad_store(int* p) { *p = 1; }
static DWORD WINAPI window(LPVOID)
{
    WNDCLASSA wc = {};
    wc.lpfnWndProc = DefWindowProcA;
    wc.lpszClassName = "diag_test";
    wc.hbrBackground = CreateSolidBrush(RGB(200, 40, 40));
    RegisterClassA(&wc);
    CreateWindowA("diag_test", "diag test", WS_OVERLAPPEDWINDOW | WS_VISIBLE, CW_USEDEFAULT, CW_USEDEFAULT, 640, 360, 0, 0, 0, 0);
    MSG m;
    while (GetMessageA(&m, 0, 0, 0)) DispatchMessageA(&m);
    return 0;
}
/* A thread that a dump can stop with no readable stack, as in run 339. */
static volatile long s_wild = 1;
__declspec(noinline) static DWORD WINAPI wild(LPVOID)
{
    volatile char room[256]; room[0] = 1;
    asm volatile("movq %%rsp, %%rbx\n movq $0x10000, %%rsp\n 1: cmpl $0, (%0)\n jne 1b\n movq %%rbx, %%rsp" : : "r"(&s_wild) : "rbx", "memory", "cc");
    return room[0];
}
int main()
{
    sly4_diag_install();
    static ppu_context ctx;
    ctx.thread_id = 1; ctx.lr = 0x10200; g_active_ctx = &ctx;
    sly4_diag_start();
    const char* what = getenv("DIAG_TEST");
    if (!strcmp(what, "wildstack")) {
        HANDLE t = CreateThread(0, 0, wild, 0, 0, 0); Sleep(4000); s_wild = 0;
        const bool back = WaitForSingleObject(t, 2000) == WAIT_OBJECT_0; fprintf(stderr, "went on, thread %s\n", back ? "ended" : "stuck"); return back ? 0 : 1;
    }
    CreateThread(0, 0, window, 0, 0, 0);
    fprintf(stderr, "mode %s, cwd ok\n", what);
    Sleep(1500);
    if (!strcmp(what, "crash")) bad_store((int*)0x10);
    if (!strcmp(what, "badcall")) ((void (*)())(uintptr_t)0x1230)();
    if (!strcmp(what, "overflow")) printf("%d", recurse(0));
    if (!strcmp(what, "abort")) abort();
    if (!strcmp(what, "crt")) { printf(nullptr); fprintf(stderr, "went on\n"); exit(9); }
    Sleep(60000);
}
