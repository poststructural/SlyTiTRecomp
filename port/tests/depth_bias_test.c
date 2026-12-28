/* The polygon offset (NV4097 0x0A60..0x0A7C) on the real D3D12 backend without a window: draws go in as
 * the title's would, the depth they leave is read back.
 *   1. flat triangles: the constant part, Z16 and Z24S8, near 0.75 and near 0.3
 *   2. a tilted plane in a 64x64 Z16 shadow map with the title's own values (factor 1, 98.304 units):
 *      how much of the plane the map then puts in its own shadow (stripes), which has to be none.
 * PS3RECOMP_ENG_POLY_OFFSET=0 shows the picture without it. */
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
static void check(const char* what, double got, double want, double tol)
{
    const int ok = fabs(got - want) <= tol;
    printf("[%s] %s: %.9f, want %.9f\n", ok ? "PASS" : "FAIL", what, got, want);
    fails += !ok;
}

/* One full-screen triangle whose depth is z0 at the left edge and z1 at the right, into a cleared zeta
 * of its own; out: the depth map, as the title's DEPTH16 texture (z16) or as drawn. */
static u32 s_zeta = 0x100000u;
static int draw(u32 zfmt, int fill, float factor, float units, float z0, float z1, int z16, float* out)
{
    s_zeta += 0x20000u;
    M(0x0194, 0xFEED0000u); M(0x0198, 0xFEED0000u);          /* colour A and zeta: local memory */
    M(0x0210, 0x40000u); M(0x020C, N * 4); M(0x0214, s_zeta); M(0x022C, N * 4);
    M(0x0220, 1u); M(0x0200, N << 16); M(0x0204, N << 16);
    M(0x0208, 8u | zfmt << 5 | 1u << 8);                     /* A8R8G8B8, linear */
    M(0x08C0, 4096u << 16); M(0x08C4, 4096u << 16);
    M(0x0A00, N << 16); M(0x0A04, N << 16);
    M(0x1740, 2u | 4u << 4 | 48u << 8); M(0x1680, 0x80010000u);
    M(0x1744, 2u | 4u << 4 | 48u << 8); M(0x1684, 0x80010010u);
    M(0x1760, 2u | 4u << 4 | 48u << 8); M(0x16A0, 0x80010020u);
    const float zr = z0 + 2.0f * (z1 - z0);                  /* the corner at x = 3 */
    const float v[36] = { -1, -1, z0, 1,  .25f, .5f, .75f, 1,  0, 0, 0, 1,
                           3, -1, zr, 1,  .25f, .5f, .75f, 1,  0, 0, 0, 1,
                          -1,  3, z0, 1,  .25f, .5f, .75f, 1,  0, 0, 0, 1 };
    for (u32 i = 0; i < 36; i++) be_float(vm_base + 0x10000 + i * 4, v[i]);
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
    M(0x1D8C, zfmt == 1u ? 0xFFFFu : 0xFFFFFF00u); M(0x1D94, 3u);
    M(0x0A68, fill ? 1u : 0u); M(0x0A78, bits(factor)); M(0x0A7C, bits(units));
    M(0x1808, RSX_PRIMITIVE_TRIANGLES); M(0x1814, 2u << 24); M(0x1808, 0u);
    rsx_draw_engine_flush();
    u32 z = 0;
    for (u32 i = 0; i < s_obj_count; i++) if (s_obj[i].kind == OBJ_DEPTH && s_obj[i].res) z = i + 1;   /* the newest */
    if (!z) { puts("[FAIL] no depth target"); fails++; return 0; }
    const u32 ds = z16 ? eng_depth_snapshot_z16(NULL, z, 0, N, N, 0) : eng_depth_snapshot(NULL, z, N, N);
    rsx_draw_engine_flush();
    eng_submit_and_wait(NULL, 0);
    eng_readback(NULL, ds, 0, 0, N, N, out, N * 4);
    eng_obj_release(NULL, ds);
    return 1;
}

static float s_map[N * N];
static double centre(void) { return s_map[N / 2 * N + N / 2]; }

int main(void)
{
    _putenv("PS3RECOMP_D3D12_HEADLESS=1"); _putenv("RSX_ASYNC_SHADERS=0");
    vm_base = (uint8_t*)VirtualAlloc(NULL, 0x100000000ull, MEM_RESERVE, PAGE_NOACCESS);
    VirtualAlloc(vm_base, 0x01000000, MEM_COMMIT, PAGE_READWRITE);
    VirtualAlloc(vm_base + 0xC0000000u, 0x01000000, MEM_COMMIT, PAGE_READWRITE);
    if (rsx_d3d12_engine_init(1280, 720, "test") != 0) { puts("[FAIL] no engine"); return 2; }
    const double z16 = 1.0 / 65536.0, z24 = 1.0 / 16777216.0;

    puts("-- flat, constant offset");
    if (draw(2, 0, 1.0f, 256.0f, .75f, .75f, 0, s_map)) check("off", centre(), .75, 1e-7);
    if (draw(2, 1, 0.0f, 256.0f, .75f, .75f, 0, s_map)) check("256 units on Z24S8", centre(), .75 + 256 * z24, 1e-7);
    if (draw(1, 1, 0.0f, 98.304f, .75f, .75f, 0, s_map)) check("98.304 units on Z16", centre(), .75 + 98.304 * z16, 1e-6);
    if (draw(1, 1, 0.0f, -4.0f, .75f, .75f, 0, s_map)) check("-4 units on Z16", centre(), .75 - 4 * z16, 1e-7);
    if (draw(1, 1, 1.0f, 0.0f, .75f, .75f, 0, s_map)) check("the factor alone, no slope", centre(), .75, 1e-7);
    if (draw(1, 0, 1.0f, 98.304f, .75f, .75f, 0, s_map)) check("off again", centre(), .75, 1e-7);
    if (draw(1, 1, 0.0f, 98.304f, .30f, .30f, 0, s_map))   /* D32F: smaller steps nearer 0; how far off, not a verdict */
        printf("[INFO] 98.304 units on Z16 at 0.30: offset %.6f of the %.6f asked for\n", centre() - .30, 98.304 * z16);

    puts("-- a tilted plane shading itself");
    static const float tilt[3][2] = { { .55f, .60f }, { .55f, .95f }, { .10f, .30f } };
    for (int t = 0; t < 3; t++) {
        const float a = tilt[t][0], b = tilt[t][1];
        if (!draw(1, 1, 1.0f, 98.304f, a, b, 1, s_map)) break;
        u32 dark = 0, all = 0;
        for (u32 y = 8; y < N - 8; y++) for (u32 x = 8 * 8; x < (N - 8) * 8; x++, all++) {   /* 8 points a texel */
            const float zp = a + (b - a) * ((x + .5f) / 8.0f) / N;                            /* the plane there */
            dark += zp > s_map[y * N + x / 8];
        }
        printf("[%s] depth %.2f to %.2f: %.1f%% of the plane in its own shadow, want 0\n", dark ? "FAIL" : "PASS", a, b, 100.0 * dark / all);
        fails += dark != 0;
    }
    rsx_d3d12_engine_shutdown();
    printf("%d failed\n", fails);
    return fails != 0;
}
