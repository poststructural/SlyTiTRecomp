/* F9, "something looks wrong here": marks the moment in the log, and saves the picture and the whole frame, however the game was started.
 * Started by Play Sly 4.cmd, port/tools/watch_play.py takes the pictures and starts the capture (RSX_CAPTURE is set then); in every other
 * case this file does it: <play sessions>\f9_<start>\look_<n>.png and frame_<n>.rsxcap, for rsx_replay.
 * The play sessions are work\logs\play of the port's folder where there is one, else logs\play of the data folder.
 * Nothing is ever deleted: with 2 GB in the folder of the play sessions, F9 goes on marking the log and saves no more. */
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
#include <wincodec.h>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>
#include "look_here.h"
namespace fs = std::filesystem;

#ifndef LOOK_HERE_LIMIT
#define LOOK_HERE_LIMIT (2ull << 30)
#endif
static constexpr uintmax_t LIMIT = LOOK_HERE_LIMIT;
static fs::path s_all, s_mine;                  /* the play sessions; this session's folder, made at the first F9 */
static std::atomic<bool> s_busy;

void look_here_start(const fs::path& home, const fs::path& data)
{
    if (getenv("RSX_CAPTURE") || getenv("PS3RECOMP_FRAME_GRAB")) return;        /* somebody else takes the pictures */
    std::error_code e;
    s_all = fs::is_directory(home / "work" / "logs" / "play", e) ? home / "work" / "logs" / "play" : data / "logs" / "play";
    char name[40]; const time_t t = time(nullptr); strftime(name, sizeof name, "f9_%Y%m%d_%H%M%S", localtime(&t));
    s_mine = s_all / name;
    _putenv_s("RSX_CAPTURE", (s_mine / "frame_%d.rsxcap").string().c_str());
    _putenv_s("RSX_CAPTURE_FRAMES", "2");
    _putenv_s("RSX_CAPTURE_TRIGGER", (s_mine / "capture").string().c_str());
    _putenv_s("PS3RECOMP_FRAME_GRAB", (s_mine / "picture").string().c_str());
}

/* The engine's own dump (P6) as a PNG. */
static bool to_png(const fs::path& ppm, const fs::path& png)
{
    FILE* f = _wfopen(ppm.c_str(), L"rb"); if (!f) return false;
    unsigned w = 0, h = 0; std::vector<uint8_t> px; bool ok = fscanf(f, "P6 %u %u 255", &w, &h) == 2 && w && h && w <= 16384 && h <= 16384 && fgetc(f) != EOF;
    if (ok) { px.resize((size_t)w * h * 3); ok = fread(px.data(), 1, px.size(), f) == px.size(); }
    fclose(f); if (!ok) return false;
    for (size_t i = 0; i < px.size(); i += 3) std::swap(px[i], px[i + 2]);
    IWICImagingFactory* make = nullptr; IWICStream* out = nullptr; IWICBitmapEncoder* enc = nullptr; IWICBitmapFrameEncode* page = nullptr;
    GUID kind = GUID_WICPixelFormat24bppBGR;
    ok = SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&make))) && SUCCEEDED(make->CreateStream(&out)) &&
         SUCCEEDED(out->InitializeFromFilename(png.c_str(), GENERIC_WRITE)) && SUCCEEDED(make->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc)) &&
         SUCCEEDED(enc->Initialize(out, WICBitmapEncoderNoCache)) && SUCCEEDED(enc->CreateNewFrame(&page, nullptr)) && SUCCEEDED(page->Initialize(nullptr)) &&
         SUCCEEDED(page->SetSize(w, h)) && SUCCEEDED(page->SetPixelFormat(&kind)) && IsEqualGUID(kind, GUID_WICPixelFormat24bppBGR) &&
         SUCCEEDED(page->WritePixels(h, w * 3, (UINT)px.size(), px.data())) && SUCCEEDED(page->Commit()) && SUCCEEDED(enc->Commit());
    if (page) page->Release(); if (enc) enc->Release(); if (out) out->Release(); if (make) make->Release();
    return ok;
}

static void save(int n)
{
    std::error_code e; uintmax_t size = 0;
    for (fs::recursive_directory_iterator i(s_all, fs::directory_options::skip_permission_denied, e), end; !e && i != end; i.increment(e))
        if (std::error_code f; i->is_regular_file(f)) if (const uintmax_t s = i->file_size(f); !f) size += s;
    if (size >= LIMIT) fprintf(stderr, "[look here] %s holds %llu MB: nothing saved, only marked\n", s_all.string().c_str(), (unsigned long long)(size >> 20));
    else {
        fs::create_directories(s_mine, e);
        const fs::path ppm = s_mine / "picture.ppm", png = s_mine / ("look_" + std::to_string(n) + ".png");
        for (const char* ask : {"picture.req", "capture"}) if (FILE* f = _wfopen((s_mine / ask).c_str(), L"wb")) fclose(f);
        for (int i = 0; i < 300 && !fs::exists(ppm, e); i++) Sleep(10);        /* the engine writes it aside and renames it */
        const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)), ok = to_png(ppm, png);
        if (com) CoUninitialize();
        if (ok) fs::remove(ppm, e);
        fprintf(stderr, "[look here] %d: %s\n", n, ok ? png.string().c_str() : "no picture");
    }
    fflush(stderr); s_busy = false;
}

void look_here_mark(int n)
{
    if (s_mine.empty()) return;
    if (s_busy.exchange(true)) { fprintf(stderr, "[look here] %d: still saving the one before\n", n); return; }
    std::thread(save, n).detach();
}
