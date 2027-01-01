/* The title's picture copy (cellGcmSetTransferImage, 0x005E482C) through the real command walker and
 * the real D3D12 engine, without a window: the GPU draws into a 1280x720 surface in video memory, the
 * title's NV3062/NV3089 commands copy it to main memory in strips of 1024 columns, and the CPU side
 * looks at main memory when the label behind the copy arrives, as the title's SPUs do.
 * Then the way back, a copy inside video memory, stale surfaces, a copy of the scene read as a texture where a
 * small target once was (the shimmer above a torch), a small picture in the corner of a larger target, and an occlusion report. */
#include "../../ps3recomp/libs/video/rsx_d3d12_engine.c"
#include "rsx_test_programs.h"
#include "../../ps3recomp/libs/video/cellGcmSys.h"

extern void cellGcm_rsx_process_fifo(void);
extern void vm_write32(uint64_t addr, uint32_t v);
extern uint32_t vm_read32(uint64_t addr);
extern uint32_t ppu_vm_size, ppu_hle_inject_base;
uint8_t* vm_base;                        /* what main.cpp and the lifted game would define */
unsigned ppu_boot_frames_presented(void) { return 0; }
struct { uint64_t addr; void* fn; } function_table[1];
const size_t function_table_count = 0;

#define W 1280u
#define H 720u
#define PITCH 0x1400u
#define IO_EA   0x01000000u              /* command ring, then the main-memory pictures */
#define IO_SIZE 0x02000000u
#define CMD     0x00100000u
#define PIC_A   0x00400000u              /* IO offsets of the two main-memory pictures */
#define PIC_B   0x00800000u
#define SURF    0x00200000u              /* video-memory offsets */
#define SURF2   0x00800000u
#define VRAM    0xC0000000u
#define LABEL   0x40u

static int fails;
static uint32_t head, ctrl, cdata, lab_n;
#define CHECK(c, ...) do { const int ok_ = (c) != 0; printf("[%s] ", ok_ ? "PASS" : "FAIL"); printf(__VA_ARGS__); puts(""); fails += !ok_; } while (0)

static u32 heap = 0x00400000u;
static u32 host_alloc(u32 size, u32 align) { if (!align) align = 4; heap = (heap + align - 1) & ~(align - 1); const u32 r = heap; heap += size; return r; }
static void host_w32(u32 ea, u32 v) { vm_write32(ea, v); }

static void word(u32 v) { vm_write32(IO_EA + head, v); head += 4; }
static void m3d(u32 m, u32 v) { word(1u << 18 | m); word(v); }
static void run_fifo(void)
{
    vm_write32(cdata + 8, IO_EA + head);
    vm_write32(ctrl, head);
    for (int i = 0; i < 1000 && vm_read32(ctrl + 4) != head; i++) cellGcm_rsx_process_fifo();
    if (vm_read32(ctrl + 4) != head) { CHECK(0, "the walker stopped at 0x%X of 0x%X", vm_read32(ctrl + 4), head); }
}
/* What the title waits on before its SPUs read the copy. */
static void label(void) { m3d(0x1D6C, LABEL * 16u); m3d(0x1D70, ++lab_n); }

/* cellGcmSetTransferImage as the title's 0x005E48B4 writes it. */
static void transfer(int dst_main, u32 dst, u32 dst_pitch, u32 dx, u32 dy, int src_main, u32 src, u32 src_pitch,
                     u32 sx, u32 sy, u32 w, u32 h)
{
    word(0x00046188); word(dst_main ? 0xFEED0001u : 0xFEED0000u);
    word(0x0004C184); word(src_main ? 0xFEED0001u : 0xFEED0000u);
    word(0x0004C198); word(0x313371C3);
    for (u32 y = dy; y < dy + h;) {
        const u32 ty = y & ~1023u, ye = dy + h < ty + 1024 ? dy + h : ty + 1024;
        for (u32 x = dx; x < dx + w;) {
            const u32 tx = x & ~1023u, xe = dx + w < tx + 1024 ? dx + w : tx + 1024, bw = xe - x, bh = ye - y;
            const u32 pt = (y - ty) << 16 | (x - tx), sz = bh << 16 | bw;
            word(0x0004630C); word(dst + ty * dst_pitch + tx * 4);
            word(0x00086300); word(0xA); word(dst_pitch << 16 | dst_pitch);
            word(0x0024C2FC); word(1); word(3); word(3); word(pt); word(sz); word(pt); word(sz); word(0x100000); word(0x100000);
            word(0x0010C400); word(bh << 16 | (bw < 16 ? 16 : (bw + 1) & ~1u)); word(src_pitch | 2u << 16);
            word(src + (y - dy + sy) * src_pitch + (x - dx + sx) * 4); word(0);
            x = xe;
        }
        y = ye;
    }
}
static void surface(int in_main, u32 offset)
{
    m3d(0x0194, in_main ? 0xFEED0001u : 0xFEED0000u);
    m3d(0x0200, W << 16); m3d(0x0204, H << 16);
    m3d(0x0208, 0x100u | 2u << 5 | 8u); m3d(0x020C, PITCH); m3d(0x0210, offset); m3d(0x0220, 1u);
}
static void scissor(u32 x, u32 y, u32 w, u32 h) { m3d(0x08C0, w << 16 | x); m3d(0x08C4, h << 16 | y); }
static void clear(u32 argb, u32 mask) { m3d(0x1D90, argb); m3d(0x1D94, mask); }

/* A picture the GPU draws: each pixel's colour says where it is, to 80 x 80. */
static u32 colour(u32 x, u32 y, u32 seed) { return 0xFF000000u | (x / 80 * 15 + 5) << 16 | (y / 80 * 20 + 7) << 8 | seed; }
static void picture(u32 seed)
{
    scissor(0, 0, W, H); clear(0xFF000000u | seed, 0xF0u);
    for (u32 x = 0; x < W; x += 80) { scissor(x, 0, 80, H); clear(colour(x, 0, seed), 0x10u); }
    for (u32 y = 0; y < H; y += 80) { scissor(0, y, W, 80); clear(colour(0, y, seed), 0x20u); }
    scissor(0, 0, W, H);
}
static u32 wrong(u32 ea, u32 pitch, u32 w, u32 h, u32 ox, u32 oy, u32 seed, u32* first)
{
    u32 n = 0;
    for (u32 y = 0; y < h; y++) for (u32 x = 0; x < w; x++) {
        const u32 got = vm_read32(ea + y * pitch + x * 4);
        if (got != colour(x + ox, y + oy, seed) && !n++) *first = got;
    }
    return n;
}
static void check_picture(const char* what, u32 ea, u32 seed)
{
    u32 f = 0; const u32 n = wrong(ea, PITCH, W, H, 0, 0, seed, &f);
    CHECK(!n, "%s: %u of %u pixels wrong%s%08X", what, n, W * H, n ? ", first " : " ", n ? f : vm_read32(ea));
}
static void fill(u32 ea, u32 v) { for (u32 i = 0; i < W * H; i++) vm_write32(ea + i * 4, v); }
static u32 gpu_pixel(u32 x, u32 y)   /* of the GPU's image of SURF, the first 1280x720 target, as A8R8G8B8 */
{
    u8 b[4] = {0};
    rsx_draw_engine_flush();
    for (u32 i = 0; i < s_obj_count; i++)
        if (s_obj[i].kind == OBJ_COLOR && s_obj[i].res && s_obj[i].gw == W && s_obj[i].gh == H) { eng_readback(NULL, i + 1, x, y, 1, 1, b, 4); break; }
    return (u32)b[3] << 24 | (u32)b[0] << 16 | (u32)b[1] << 8 | b[2];
}

/* The picture at `tex` in video memory (w x h, `pitch` bytes a row), drawn over the whole of OUT and copied to PIC_A. */
#define OUT     0x00C00000u
#define PROG    0x01F00000u
static void textured_size(u32 tex, u32 w, u32 h, u32 pitch)
{
    static const float v[24] = { -1, -1, .5f, 1,  0, 1, 0, 1,   3, -1, .5f, 1,  2, 1, 0, 1,   -1, 3, .5f, 1,  0, -1, 0, 1 };
    for (u32 i = 0; i < 24; i++) { u32 u; memcpy(&u, &v[i], 4); vm_write32(IO_EA + 0x00C10000u + i * 4, u); }
    rsx_test_fp_tex_r0_tc0(vm_base + VRAM + PROG, 0);
    u8 vp[32];
    rsx_test_vp_mov_out(vp, 0, RSX_TEST_VP_SWZ_IDENT, 0, 0);
    rsx_test_vp_mov_out(vp + 16, 8, RSX_TEST_VP_SWZ_IDENT, 7, 1);
    surface(0, OUT); scissor(0, 0, W, H);
    m3d(0x0A00, W << 16); m3d(0x0A04, H << 16);
    m3d(0x1E9C, 0);
    for (u32 i = 0; i < 8; i++) { u32 ins; memcpy(&ins, vp + i * 4, 4); m3d(0x0B80 + i * 4, ins); }
    m3d(0x1EA0, 0); m3d(0x1FF0, 0x101u); m3d(0x1FF4, 0x4000u);
    m3d(0x1740, 2u | 4u << 4 | 32u << 8); m3d(0x1680, 0x80000000u | 0x00C10000u);
    m3d(0x1760, 2u | 4u << 4 | 32u << 8); m3d(0x16A0, 0x80000000u | 0x00C10010u);
    m3d(0x1A00, tex); m3d(0x1A04, 0x1A529u); m3d(0x1A08, 0x30303u); m3d(0x1A10, 0xAAE4u); m3d(0x1A14, 0x02062000u);
    m3d(0x1A18, w << 16 | h); m3d(0x1840, 1u << 20 | pitch); m3d(0x1A0C, 0x80000000u);
    m3d(0x08E4, PROG | 1u); m3d(0x1D60, 64u);
    m3d(0x0A74, 0); m3d(0x0310, 0); m3d(0x0304, 0); m3d(0x183C, 0); m3d(0x0324, 0x01010101u);
    m3d(0x1808, 5); m3d(0x1814, 2u << 24); m3d(0x1808, 0);
    m3d(0x1A0C, 0); m3d(0x1760, 2u);
    transfer(1, PIC_A, PITCH, 0, 0, 0, OUT, PITCH, 0, 0, W, H); label(); run_fifo();
}
static void textured(u32 tex) { textured_size(tex, W, H, PITCH); }
/* A target of four flat quarters: top left, top right, bottom left, bottom right. */
static void quarters(u32 offset, u32 pitch, u32 w, u32 h, const u32 c[4])
{
    surface(0, offset); m3d(0x0200, w << 16); m3d(0x0204, h << 16); m3d(0x020C, pitch);
    for (u32 i = 0; i < 4; i++) { scissor(i & 1 ? w / 2 : 0, i & 2 ? h / 2 : 0, w / 2, h / 2); clear(c[i], 0xF0u); }
}
static void check_quarters(const char* what, u32 ea, const u32 c[4])
{
    u32 bad = 0, got[4];
    for (u32 i = 0; i < 4; i++) { got[i] = vm_read32(ea + (i & 2 ? H * 3 / 4 : H / 4) * PITCH + (i & 1 ? W * 3 / 4 : W / 4) * 4); bad += got[i] != c[i]; }
    CHECK(!bad, "%s: %08X %08X / %08X %08X", what, got[0], got[1], got[2], got[3]);
}
static void small_target(u32 offset, u32 pitch)   /* 190x360 in black, as the title leaves it at 0x00B20000 */
{
    surface(0, offset); m3d(0x0200, 190u << 16); m3d(0x0204, 360u << 16); m3d(0x020C, pitch);
    scissor(0, 0, 190, 360); clear(0xFF000000u, 0xF0u);
}

static LONGLONG now_us(void) { LARGE_INTEGER c, f; QueryPerformanceCounter(&c); QueryPerformanceFrequency(&f); return c.QuadPart * 1000000 / f.QuadPart; }

int main(int argc, char** argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    _putenv("PS3RECOMP_D3D12_HEADLESS=1"); _putenv("RSX_ASYNC_SHADERS=0");
    vm_base = (uint8_t*)VirtualAlloc(NULL, 0x100000000ull, MEM_RESERVE, PAGE_NOACCESS);
    VirtualAlloc(vm_base, 0x04000000, MEM_COMMIT, PAGE_READWRITE);
    VirtualAlloc(vm_base + ppu_hle_inject_base, 0x20000, MEM_COMMIT, PAGE_READWRITE);
    VirtualAlloc(vm_base + VRAM, 0x02000000, MEM_COMMIT, PAGE_READWRITE);
    ppu_vm_size = 0xFFFFFFFFu;
    cdata = cellGcmSetupContext(host_alloc(4, 4), CMD, IO_SIZE, IO_EA, host_alloc, host_w32);
    ctrl = (u32)(uintptr_t)cellGcmGetControlRegister();
    if (rsx_d3d12_engine_init(W, H, "test") != 0) { puts("[FAIL] no engine"); return 2; }
    CHECK(rsx_draw_engine_enabled(), "the draw engine is the renderer");
    const u32 a = IO_EA + PIC_A, b = IO_EA + PIC_B;

    puts("-- the picture to main memory");
    fill(a, 0xDEADBEEFu);
    surface(0, SURF); picture(0x11); run_fifo();
    { const u32 p = gpu_pixel(700, 300); CHECK(p == colour(700, 300, 0x11), "the GPU drew it: %08X", p); }
    transfer(1, PIC_A, PITCH, 0, 0, 0, SURF, PITCH, 0, 0, W, H); label();
    run_fifo();
    CHECK(vm_read32(ppu_hle_inject_base + LABEL * 16) == (lab_n & 0xFFu) << 16, "the label behind the copy has arrived");
    check_picture("main memory has what the GPU drew", a, 0x11);

    puts("-- the next frame, other buffer");
    picture(0x22);
    run_fifo(); rsx_draw_engine_flush(); const LONGLONG t0 = now_us();
    transfer(1, PIC_B, PITCH, 0, 0, 0, SURF, PITCH, 0, 0, W, H); label();
    run_fifo();
    printf("time: a copy of 1280x720 with nothing else to wait for: %.2f ms\n", (now_us() - t0) / 1000.0);
    check_picture("the new picture", b, 0x22);

    puts("-- a part of it");
    fill(a, 0);
    transfer(1, PIC_A, 640, 0, 0, 0, SURF, PITCH, 1000, 400, 160, 90); label();
    run_fifo();
    { u32 f = 0; const u32 n = wrong(a, 640, 160, 90, 1000, 400, 0x22, &f); CHECK(!n, "160x90 at 1000,400: %u wrong", n); }

    puts("-- inside video memory, for a texture");
    transfer(0, SURF2, PITCH, 0, 0, 0, SURF, PITCH, 0, 0, W, H); label();
    run_fifo();
    check_picture("the copy", VRAM + SURF2, 0x22);

    puts("-- a surface older than the memory under it (the picture buffer, once drawn to)");
    surface(1, PIC_A); picture(0x33); run_fifo();
    surface(0, SURF); picture(0x44);
    transfer(1, PIC_A, PITCH, 0, 0, 0, SURF, PITCH, 0, 0, W, H); label(); run_fifo();
    check_picture("copied over the old surface", a, 0x44);
    for (u32 y = 0; y < H; y++) for (u32 x = 0; x < W; x++) vm_write32(a + y * PITCH + x * 4, colour(x, y, 0x55));  /* the SPUs' result */
    transfer(0, SURF, PITCH, 0, 0, 1, PIC_A, PITCH, 0, 0, W, H); label(); run_fifo();
    check_picture("video memory has the SPUs' result, not the old surface", VRAM + SURF, 0x55);
    /* A small thing drawn over it, as the title's 2D is; the copy after that takes the GPU's image. */
    surface(0, SURF); scissor(8, 8, 16, 16); clear(0xFF00FF00u, 0xF0u); scissor(0, 0, W, H);
    transfer(1, PIC_B, PITCH, 0, 0, 0, SURF, PITCH, 0, 0, W, H); label(); run_fifo();
    { u32 f = 0, bad = 0, over = 0;
      for (u32 y = 0; y < H; y++) for (u32 x = 0; x < W; x++) {
          const u32 v = vm_read32(b + y * PITCH + x * 4);
          if (x >= 8 && x < 24 && y >= 8 && y < 24) over += v == 0xFF00FF00u;
          else if (v != colour(x, y, 0x55) && !bad++) f = v;
      }
      const int scaled = getenv("RSX_SCALE") && atof(getenv("RSX_SCALE")) > 1.0;
      if (scaled) CHECK(gpu_pixel(700, 300) == colour(700, 300, 0x44), "drawn at a higher resolution: the GPU keeps its own picture");
      else CHECK(!bad && over == 256, "the GPU's image is the SPUs' result with the overlay on it: %u wrong (first %08X), overlay %u of 256", bad, f, over); }

    puts("-- main memory once drawn to, then written by the CPU or an SPU");
    surface(1, PIC_B); picture(0x66); run_fifo();
    transfer(0, SURF2, PITCH, 0, 0, 1, PIC_B, PITCH, 0, 0, W, H); label(); run_fifo();
    check_picture("a copy of the drawn picture", VRAM + SURF2, 0x66);
    picture(0x77); run_fifo();
    for (u32 y = 0; y < H; y++) for (u32 x = 0; x < W; x++) vm_write32(b + y * PITCH + x * 4, colour(x, y, 0x88));
    transfer(0, SURF2, PITCH, 0, 0, 1, PIC_B, PITCH, 0, 0, W, H); label(); run_fifo();
    check_picture("a copy of what was written after it", VRAM + SURF2, 0x88);

    puts("-- a copy of the scene, read as a texture");
    for (u32 k = 0; k < 3; k++) {
        static const char* const what[3] = { "nothing drawn there before", "over a small old target, same pitch", "over a small old target, its own pitch" };
        const u32 at = 0x01000000u + k * 0x00400000u;
        if (k) small_target(at, k == 1 ? PITCH : 768u);
        for (u32 n = 0; n < 2; n++) {
            const u32 seed = 0x90u + k * 16u + n;
            char t[80]; snprintf(t, sizeof t, "%s, %s copy", what[k], n ? "second" : "first");
            surface(0, SURF); picture(seed);
            transfer(0, at, PITCH, 0, 0, 0, SURF, PITCH, 0, 0, W, H); label();
            textured(at);
            check_picture(t, a, seed);
        }
    }
    small_target(0x01400000u, PITCH);   /* drawn again after the copies: now the target is the newest */
    transfer(1, PIC_A, PITCH, 0, 0, 0, 0x01400000u, PITCH, 0, 0, 190, 360); label(); run_fifo();
    CHECK(vm_read32(a) == 0xFF000000u && vm_read32(a + 359 * PITCH + 189 * 4) == 0xFF000000u, "a small target drawn after the copies is what a copy of it gets");

    puts("-- the scene to the SPUs' smoothing and back, a frame later, while the port smooths (two places in turn)");
    {
        const int was = rsx_smooth_mode();
        const u32 place[2] = { PIC_A, PIC_B };
        surface(0, SURF);
        for (u32 mode = 0; mode < 2; mode++) {
            const int keep = mode == 0;      /* first as the title does it, then smoothed by the port */
            g_rsx_smooth = keep ? RSX_SMOOTH_TITLE : RSX_SMOOTH_SMAA;
            u32 out = 0, kept = 0;
            for (u32 n = 0; n < 30; n++) {
                const u32 to = place[n & 1], from = place[~n & 1];
                vm_write32(IO_EA + to, 0xDEADBEEFu);
                picture(0x40u + n);
                transfer(1, to, PITCH, 0, 0, 0, SURF, PITCH, 0, 0, W, H); label(); run_fifo();
                if (vm_read32(IO_EA + to) == 0xDEADBEEFu) out++;
                transfer(0, SURF, PITCH, 0, 0, 1, from, PITCH, 0, 0, W, H); label();
                scissor(8, 8, 16, 16); clear(0xFF00FF00u, 0xF0u); scissor(0, 0, W, H); run_fifo();
                kept += gpu_pixel(600, 280) == colour(600, 280, 0x40u + n) && gpu_pixel(1239, 680) == colour(1239, 680, 0x40u + n);
            }
            if (keep) CHECK(!out, "the title smooths: every picture is brought out (%u were not)", out);
            else {
                CHECK(out == 30, "the port smooths: %u of 30 pictures are not brought out", out);
                CHECK(kept == 30, "the GPU keeps its own picture in %u of 30", kept);
            }
        }
        fill(IO_EA + 0x00C00000u, 0);
        transfer(1, 0x00C00000u, 640, 0, 0, 0, SURF, PITCH, 1000, 400, 160, 90); label(); run_fifo();
        { u32 f = 0; const u32 n = wrong(IO_EA + 0x00C00000u, 640, 160, 90, 1000, 400, 0x40u + 29u, &f);
          CHECK(n < 160 * 90 / 10, "a piece of the scene is still the scene (%u pixels on its edges smoothed)", n); }
        /* The title gives the place to something else, such as a film's planes: it stays as the title wrote it. */
        fill(IO_EA + place[1], 0x12345678u);
        transfer(0, SURF2, 640, 0, 0, 1, place[1], 640, 0, 0, 160, 90); label(); run_fifo();
        { u32 bad = 0; for (u32 i = 0; i < W * H; i++) bad += vm_read32(IO_EA + place[1] + i * 4) != 0x12345678u;
          CHECK(!bad && vm_read32(VRAM + SURF2) == 0x12345678u, "a place put to another use keeps what the title wrote: %u words changed", bad); }
        picture(0x31);
        transfer(1, place[1], PITCH, 0, 0, 0, SURF, PITCH, 0, 0, W, H); label(); run_fifo();
        check_picture("and the scene is copied there again after that", IO_EA + place[1], 0x31);
        g_rsx_smooth = RSX_SMOOTH_TITLE;      /* switched in the menu: the next picture is the title's again */
        picture(0x32); transfer(1, place[0], PITCH, 0, 0, 0, SURF, PITCH, 0, 0, W, H); label(); run_fifo();
        check_picture("the title smooths again: brought out at once", IO_EA + place[0], 0x32);
        g_rsx_smooth = was;
    }

    puts("-- a smaller picture in the corner of a larger target, read as a texture of its own size (Rioichi's running blur)");
    {
        static const u32 old[4] = { 0xFF101010u, 0xFF202020u, 0xFF303030u, 0xFF404040u }, one[4] = { 0xFFFF0000u, 0xFF00FF00u, 0xFF0000FFu, 0xFFFFFF00u },
                         two[4] = { 0xFF00FFFFu, 0xFFFF00FFu, 0xFFFFFFFFu, 0xFF800000u };
        const u32 at = 0x01610000u, pitch = 1280u;
        quarters(at, pitch, 320, 180, old);
        textured_size(at, 320, 180, pitch); check_quarters("320x180, all of the target", a, old);
        quarters(at, pitch, 160, 90, one);
        textured_size(at, 160, 90, pitch); check_quarters("160x90 in its corner", a, one);
        quarters(at, pitch, 160, 90, two);
        textured_size(at, 160, 90, pitch); check_quarters("drawn again: the new picture", a, two);
        textured_size(at, 160, 90, pitch); check_quarters("read twice", a, two);
        { const u32 both[4] = { two[3], old[1], old[2], old[3] };   /* the larger target is still there around it */
          textured_size(at, 320, 180, pitch);
          u32 got[4]; for (u32 i = 0; i < 4; i++) got[i] = vm_read32(a + (i & 2 ? H * 3 / 4 : H * 3 / 8) * PITCH + (i & 1 ? W * 3 / 4 : W * 3 / 8) * 4);
          CHECK(!memcmp(got, both, sizeof got), "the larger target keeps the rest: %08X %08X / %08X %08X", got[0], got[1], got[2], got[3]); }
    }

    puts("-- occlusion reports as the title takes them (0x00548714, 0x00548A90)");
    {
        const u32 rep = (u32)(uintptr_t)cellGcmGetReportDataAddressLocation(0, 0);
        static const float tri[12] = { -1, -1, 0.5f, 1,  1, -1, 0.5f, 1,  -1, 1, 0.5f, 1 };
        for (int i = 0; i < 12; i++) { u32 v; memcpy(&v, &tri[i], 4); vm_write32(IO_EA + 0x00C00000u + i * 4, v); }
        surface(0, SURF); m3d(0x1740, 2u | 4u << 4 | 16u << 8); m3d(0x1680, 0x80000000u | 0x00C00000u);
        for (u32 k = 0; k < 2; k++) {
            vm_write32(rep + (0x77A + k) * 16 + 12, 1);
            if (k) scissor(1264, 0, 16, 16);   /* the corner the triangle leaves out */
            else scissor(0, 0, W, H);
            m3d(0x17C8, 1);
            m3d(0x1808, 5); m3d(0x1814, 2u << 24); m3d(0x1808, 0);
            m3d(0x1800, 1u << 24 | (0x77A + k) * 16);
        }
        scissor(0, 0, W, H);
        run_fifo();
        const u32 early = vm_read32(rep + 0x77A * 16 + 12);
        rsx_draw_engine_sync_queries(); rsx_draw_engine_flush();
        for (u32 k = 0; k < 2; k++) {
            const u32 mark = vm_read32(rep + (0x77A + k) * 16 + 12), val = vm_read32(rep + (0x77A + k) * 16 + 8);
            CHECK(!mark && (k ? val == 0 : val > 1000 && val != 0xFFFF), "%s: marker %u, %u samples", k ? "hidden" : "visible", mark, val);
        }
        printf("   (marker right after the walker, before the GPU: %u)\n", early);
    }

    rsx_d3d12_engine_shutdown();
    printf("%d failed\n", fails);
    return fails != 0;
}
