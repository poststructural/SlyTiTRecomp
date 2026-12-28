/* The depth-bounds test (NV4097 0x0380..0x0388) on the real D3D12 backend without a window: a full-screen
 * draw goes over a stored depth that runs from 0 at the left to 1 at the right, and the colour it leaves
 * is read back. Only pixels whose STORED depth is inside the bounds may change.
 * PS3RECOMP_ENG_DEPTH_BOUNDS=shader tests the fallback for a card without it; RSX_SCALE=2 RSX_SCALE_MIN=1 the scaled
 * target; PS3RECOMP_ENG_DEPTH_BOUNDS=0 shows the picture without it. */
#include "../../ps3recomp/libs/video/rsx_d3d12_engine.c"
#include "rsx_test_programs.h"

#define M(r, v) rsx_draw_engine_method((r), (v))
#define N 64u
static int fails;
uint8_t* vm_base;                        /* what main.cpp and the lifted game would define */
unsigned ppu_boot_frames_presented(void) { return 0; }
struct { uint64_t addr; void* fn; } function_table[1];
const size_t function_table_count = 0;

static u32 bits(float f) { u32 u; memcpy(&u, &f, 4); return u; }
static void be_float(u8* p, float f) { const u32 v = bits(f); p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
static void tri(float z0, float z1, float r)
{
    const float zr = z0 + 2.0f * (z1 - z0);                  /* the corner at x = 3 */
    const float v[36] = { -1, -1, z0, 1,  r, r, r, 1,  0, 0, 0, 1,
                           3, -1, zr, 1,  r, r, r, 1,  0, 0, 0, 1,
                          -1,  3, z0, 1,  r, r, r, 1,  0, 0, 0, 1 };
    static u32 at = 0x10000u;                                /* the engine reads the vertices at the flush */
    at += 0x100u;
    for (u32 i = 0; i < 36; i++) be_float(vm_base + at + i * 4, v[i]);
    M(0x1680, 0x80000000u | at); M(0x1684, 0x80000000u | (at + 16)); M(0x16A0, 0x80000000u | (at + 32));
    M(0x1808, RSX_PRIMITIVE_TRIANGLES); M(0x1814, 2u << 24); M(0x1808, 0u);
}

static u32 s_zeta = 0x100000u;
static u8 s_px[N * N * 4];
/* A ramp of depth in black, then white over it with the bounds; want: the first and last column left white. */
static void run(const char* what, int enable, float lo, float hi, float z, int ztest, u32 x0, u32 x1)
{
    s_zeta += 0x20000u;
    M(0x0194, 0xFEED0000u); M(0x0198, 0xFEED0000u);          /* colour A and zeta: local memory */
    M(0x0210, 0x40000u); M(0x020C, N * 4); M(0x0214, s_zeta); M(0x022C, N * 4);
    M(0x0220, 1u); M(0x0200, N << 16); M(0x0204, N << 16);
    M(0x0208, 8u | 2u << 5 | 1u << 8);                       /* A8R8G8B8, Z24S8, linear */
    M(0x08C0, 4096u << 16); M(0x08C4, 4096u << 16);
    M(0x0A00, N << 16); M(0x0A04, N << 16);
    M(0x1740, 2u | 4u << 4 | 48u << 8); M(0x1744, 2u | 4u << 4 | 48u << 8); M(0x1760, 2u | 4u << 4 | 48u << 8);
    u8 vp[48];
    rsx_test_vp_mov_out(vp, 0, RSX_TEST_VP_SWZ_IDENT, 0, 0);
    rsx_test_vp_mov_out(vp + 16, 1, RSX_TEST_VP_SWZ_IDENT, 1, 0);
    rsx_test_vp_mov_out(vp + 32, 8, RSX_TEST_VP_SWZ_IDENT, 7, 1);
    M(0x1E9C, 0);
    for (u32 i = 0; i < 12; i++) { u32 w; memcpy(&w, vp + i * 4, 4); M(0x0B80 + i * 4, w); }
    M(0x1EA0, 0);
    rsx_test_fp_mov_r0_col0(vm_base + 0x60000, RSX_TEST_FP_SWZ_IDENT);
    M(0x08E4, 0x60002u); M(0x1D60, 64u);
    M(0x0A6C, 0x207u); M(0x0A70, 1u); M(0x0A74, 1u);         /* depth: ALWAYS, written, on */
    M(0x1D8C, 0xFFFFFF00u); M(0x1D94, 0xF3u);
    M(0x0380, 0u);
    tri(0.0f, 1.0f, 0.0f);
    M(0x0A70, 0u); M(0x0A74, (u32)ztest);                    /* as the title's passes: no write */
    M(0x0384, bits(lo)); M(0x0388, bits(hi)); M(0x0380, (u32)enable);
    tri(z, z, 1.0f);
    rsx_draw_engine_flush();
    u32 c = 0;
    for (u32 i = 0; i < s_obj_count; i++) if (s_obj[i].kind == OBJ_COLOR && s_obj[i].res && s_obj[i].gw == N) c = i + 1;
    if (!c) { printf("[FAIL] %s: no colour target\n", what); fails++; return; }
    eng_submit_and_wait(NULL, 0);
    eng_readback(NULL, c, 0, 0, N, N, s_px, N * 4);
    u32 bad = 0, first = N, last = 0;
    for (u32 y = 0; y < N; y++) for (u32 x = 0; x < N; x++) {
        const int white = s_px[(y * N + x) * 4 + 1] > 127;
        bad += white != (x >= x0 && x < x1);
        if (white && x < first) first = x;
        if (white && x + 1 > last) last = x + 1;
    }
    printf("[%s] %s: columns %u to %u, want %u to %u\n", bad ? "FAIL" : "PASS", what, first, last, x0, x1);
    fails += bad != 0;
}

int main(void)
{
    _putenv("PS3RECOMP_D3D12_HEADLESS=1"); _putenv("RSX_ASYNC_SHADERS=0");
    vm_base = (uint8_t*)VirtualAlloc(NULL, 0x100000000ull, MEM_RESERVE, PAGE_NOACCESS);
    VirtualAlloc(vm_base, 0x01000000, MEM_COMMIT, PAGE_READWRITE);
    VirtualAlloc(vm_base + 0xC0000000u, 0x01000000, MEM_COMMIT, PAGE_READWRITE);
    if (rsx_d3d12_engine_init(1280, 720, "test") != 0) { puts("[FAIL] no engine"); return 2; }
    run("off",                          0, .25f, .75f, .5f, 0, 0, N);
    run("the near half",                1, 0.0f, .50f, .5f, 0, 0, N / 2);
    run("the far half",                 1, .50f, 1.0f, .5f, 0, N / 2, N);     /* with the near half: no seam, no overlap */
    run("the middle",                   1, .25f, .75f, .5f, 0, N / 4, 3 * N / 4);
    run("the draw's own depth outside", 1, .25f, .75f, .9f, 0, N / 4, 3 * N / 4);
    run("with the depth test on too",   1, .25f, .75f, .5f, 1, N / 4, 3 * N / 4);   /* func ALWAYS */
    run("off again",                    0, .25f, .75f, .5f, 0, 0, N);
    rsx_d3d12_engine_shutdown();
    printf("%d failed\n", fails);
    return fails != 0;
}
