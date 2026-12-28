/* The FPS counter: the pictures shown in the last half second (this is called once for each), as seven-stroke digits in the corner of the window. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d12.h>
#include "startup.h"
#include "rsx_draw_engine.h"

static void draw(const rsx_overlay_frame* f, void*)
{
    static LARGE_INTEGER per_s, since; static unsigned frames, shown; LARGE_INTEGER now;
    if (!per_s.QuadPart) { QueryPerformanceFrequency(&per_s); QueryPerformanceCounter(&since); }
    frames++;
    QueryPerformanceCounter(&now);
    if (const double s = double(now.QuadPart - since.QuadPart) / per_s.QuadPart; s >= 0.5) {
        shown = unsigned(frames / s + 0.5); frames = 0; since = now; if (shown > 999) shown = 999;
    }
    D3D12_RECT dark[21], light[21]; UINT n = 0;
    const int u = f->height > 540 ? int(f->height / 270) : 2, w = 5 * u, step = w + 2 * u;      /* a stroke's width; a digit is 5 by 9 of them */
    static const unsigned char STROKES[10] = {0x77, 0x24, 0x5D, 0x6D, 0x2E, 0x6B, 0x7B, 0x25, 0x7F, 0x6F};       /* top, left, right, middle, left, right, bottom */
    static const signed char AT[7][4] = {{0, 0, 5, 1}, {0, 0, 1, 5}, {4, 0, 5, 5}, {0, 4, 5, 5}, {0, 4, 1, 9}, {4, 4, 5, 9}, {0, 8, 5, 9}};
    unsigned v = shown; int x = int(f->width) - 4 * u - w;
    do {
        for (int i = 0; i < 7; i++) if (STROKES[v % 10] >> i & 1) {
            light[n] = {x + AT[i][0] * u, 4 * u + AT[i][1] * u, x + AT[i][2] * u, 4 * u + AT[i][3] * u};
            dark[n] = {light[n].left - u / 2 - 1, light[n].top - u / 2 - 1, light[n].right + u / 2 + 1, light[n].bottom + u / 2 + 1}; n++;
        }
        v /= 10; x -= step;
    } while (v);
    static const float BLACK[4] = {0, 0, 0, 1}, WHITE[4] = {1, 1, 1, 1};
    auto* list = (ID3D12GraphicsCommandList*)f->list; const D3D12_CPU_DESCRIPTOR_HANDLE to{(SIZE_T)f->target};
    list->ClearRenderTargetView(to, BLACK, n, dark); list->ClearRenderTargetView(to, WHITE, n, light);
}
void fps_counter(bool on) { rsx_overlay_set(on ? draw : nullptr, nullptr); }
