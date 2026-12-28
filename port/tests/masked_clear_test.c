/* CLEAR_SURFACE with only some colour channels, on the real D3D12 backend without a window
 * (PS3RECOMP_D3D12_HEADLESS=1): the RSX methods go in as the title's would, pixels are read back.
 * The title clears the alpha of its scene image alone (0x80); that must leave the picture. */
#include "../../ps3recomp/libs/video/rsx_d3d12_engine.c"

#define M(r, v) rsx_draw_engine_method((r), (v))
#define SIZE 256u
static int fails;
uint8_t* vm_base;                        /* what main.cpp and the lifted game would define */
unsigned ppu_boot_frames_presented(void) { return 0; }
struct { uint64_t addr; void* fn; } function_table[1];
const size_t function_table_count = 0;

static u32 target(void)   /* the backend's handle of the one 256x256 colour target */
{
    for (u32 i = 0; i < s_obj_count; i++)
        if (s_obj[i].kind == OBJ_COLOR && s_obj[i].res && s_obj[i].gw == SIZE && s_obj[i].gh == SIZE) return i + 1;
    return 0;
}
static float half(u16 h)
{
    const int e = (h >> 10) & 31, m = h & 1023;
    return (float)((h >> 15 ? -1.0 : 1.0) * (e ? ldexp(1.0 + m / 1024.0, e - 15) : ldexp(m / 1024.0, -14)));
}
static u32 pixel(u32 h, u32 x, u32 y)   /* as A8R8G8B8 */
{
    u8 b[8] = {0};
    rsx_draw_engine_flush();
    eng_readback(NULL, h, x, y, 1, 1, b, 8);
    if (s_obj[h - 1].fmt == DXGI_FORMAT_R16G16B16A16_FLOAT) {
        u16 f[4]; memcpy(f, b, 8);
        for (int i = 0; i < 4; i++) b[i] = (u8)(half(f[i]) * 255.0f + 0.5f);
    }
    return (u32)b[3] << 24 | (u32)b[0] << 16 | (u32)b[1] << 8 | b[2];
}
static void want(const char* what, u32 x, u32 y, u32 v)
{
    const u32 got = pixel(target(), x, y);
    printf("[%s] %s at %u,%u: %08X, want %08X\n", got == v ? "PASS" : "FAIL", what, x, y, got, v);
    fails += got != v;
}
static void clear(u32 argb, u32 mask) { M(0x1D90, argb); M(0x1D94, mask); }
static void scissor(u32 x, u32 y, u32 w, u32 h) { M(0x08C0, w << 16 | x); M(0x08C4, h << 16 | y); }

static void run(const char* name, u32 color_format, u32 offset)
{
    printf("-- %s\n", name);
    M(0x0194, 0xFEED0000u); M(0x0200, SIZE << 16); M(0x0204, SIZE << 16);
    M(0x0208, 0x100u | 2u << 5 | color_format); M(0x0210, offset); M(0x0220, 1u);
    scissor(0, 0, 4096, 4096);
    clear(0xFF336699u, 0xF0u);
    want("whole clear", 128, 128, 0xFF336699u);
    clear(0x40000000u, 0x80u);
    want("alpha only keeps the picture", 128, 128, 0x40336699u);
    clear(0x00FF00FFu, 0x10u);
    want("red only", 128, 128, 0x40FF6699u);
    scissor(64, 32, 64, 32);
    clear(0xCC000000u, 0x80u);
    want("alpha under a scissor, inside", 64, 32, 0xCCFF6699u);
    want("inside, last pixel", 127, 63, 0xCCFF6699u);
    want("left of it", 63, 40, 0x40FF6699u);
    want("right of it", 128, 40, 0x40FF6699u);
    want("above it", 100, 31, 0x40FF6699u);
    want("below it", 100, 64, 0x40FF6699u);
    scissor(300, 0, 16, 16);
    clear(0u, 0x80u);
    want("scissor outside: nothing", 64, 32, 0xCCFF6699u);
    scissor(0, 0, 4096, 4096);
    clear(0x11223344u, 0xF0u);
    want("whole clear again", 5, 250, 0x11223344u);
}

/* A target with a second image: its MSAA twin, or the full-size image of a display buffer. */
static void run_twin(const char* name, int out)
{
    printf("-- %s\n", name);
    const u32 h = target(); EngObj* o = &s_obj[h - 1];
    if (out) s_out_scale = 2.0f; else s_ms_n = 4;
    rsx_draw_engine_flush();
    if (!(out ? eng_out_ready(h) : eng_ms_make(h))) { puts("[FAIL] no second image"); fails++; return; }
    if (out) o->out_cur = 1;
    clear(0xFF336699u, 0xF0u);
    want("whole clear", 128, 128, 0xFF336699u);
    scissor(64, 32, 64, 32);
    clear(0x40000000u, 0x80u);
    if (out) printf("   (read from the %ux%u image)\n", o->out_w, o->out_h);
    want("alpha only, inside", 64, 32, 0x40336699u);
    want("inside, last pixel", 127, 63, 0x40336699u);
    want("outside", 128, 64, 0xFF336699u);
    if (!out) { printf("[%s] the twin is refreshed before its next pass\n", o->ms_stale ? "PASS" : "FAIL"); fails += !o->ms_stale; }
    if (out) { o->out_cur = 0; want("the scene-sized image too", 64, 32, 0x40336699u); }
    scissor(0, 0, 4096, 4096);
}

int main(int argc, char** argv)
{
    _putenv("PS3RECOMP_D3D12_HEADLESS=1");
    vm_base = (uint8_t*)VirtualAlloc(NULL, 0x100000000ull, MEM_RESERVE, PAGE_NOACCESS);
    VirtualAlloc(vm_base, 0x01000000, MEM_COMMIT, PAGE_READWRITE);
    VirtualAlloc(vm_base + 0xC0000000u, 0x01000000, MEM_COMMIT, PAGE_READWRITE);
    if (rsx_d3d12_engine_init(1280, 720, "test") != 0) { puts("[FAIL] no engine"); return 2; }
    run("A8R8G8B8", 8, 0x40000u);
    run_twin("with an MSAA twin", 0);
    run_twin("a display buffer with a full-size image", 1);
    const u32 first = target();
    if (first) s_obj[first - 1].gw = 0;   /* out of target()'s way */
    if (argc > 1) run("half float", 11, 0x200000u);
    rsx_d3d12_engine_shutdown();
    printf("%d failed\n", fails);
    return fails != 0;
}
