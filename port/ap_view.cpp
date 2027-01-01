/* Archipelago's messages and tracker over the picture. Windows writes the text (GDI), here it is put together as a picture in
 * memory once for each change, and the graphics card lays it over the frame, pixel for pixel. */
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include "archipelago.h"
#include "ap_form.h"
#include "rsx_draw_engine.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>
#ifdef _MSC_VER
#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "d3dcompiler.lib")
#endif

namespace {
constexpr uint32_t COLOUR[AP_COLOURS] = {0xFFFFFF, 0xFFFFFF, 0xFFC94D, 0xFFE9B0, 0xC9A6FF, 0x8FB4FF, 0x7FE3E8, 0xFF8A78};      /* RRGGBB; about Archipelago's own */
constexpr uint32_t BLUE = 0x0B1A3A, LINE = 0x2F5FB8, GOLD = 0xFFC94D, GREY = 0x8795B3, GREEN = 0x7BE08B;

std::wstring wide(const std::string& s)
{
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0); std::wstring w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n); return w;
}

/* A picture, its colours already multiplied by how much they cover. */
struct Canvas {
    int w, h; std::vector<uint32_t> px; HDC dc; HBITMAP bmp; HGDIOBJ old; uint32_t* mask; HGDIOBJ font0;
    Canvas(int w_, int h_) : w(std::max(w_, 1)), h(std::max(h_, 1)), px(size_t(w) * h), mask(nullptr)
    {
        BITMAPINFO bi{}; bi.bmiHeader = {sizeof bi.bmiHeader, w, -h, 1, 32, BI_RGB};
        dc = CreateCompatibleDC(nullptr); bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void**)&mask, nullptr, 0);
        old = SelectObject(dc, bmp); font0 = GetCurrentObject(dc, OBJ_FONT); SetBkMode(dc, TRANSPARENT); SetTextColor(dc, RGB(255, 255, 255)); SetTextAlign(dc, TA_LEFT | TA_TOP);
        if (mask) memset(mask, 0, size_t(w) * h * 4);
    }
    ~Canvas() { SelectObject(dc, font0); SelectObject(dc, old); DeleteObject(bmp); DeleteDC(dc); }
    Canvas(const Canvas&) = delete;
    void over(int x, int y, uint32_t rgb, int a)
    {
        uint32_t& p = px[size_t(y) * w + x]; uint32_t r = 0; const int k = 255 - a;
        for (int c = 0; c < 4; c++) {               /* red first in memory, alpha last */
            const int s = c == 3 ? 255 : rgb >> (16 - 8 * c) & 255; r |= uint32_t((s * a + int(p >> 8 * c & 255) * k + 127) / 255) << 8 * c;
        }
        p = r;
    }
    void box(int x0, int y0, int x1, int y1, uint32_t rgb, int a)
    {
        for (int y = std::max(y0, 0); y < std::min(y1, h); y++) for (int x = std::max(x0, 0); x < std::min(x1, w); x++) over(x, y, rgb, a);
    }
    void font(HFONT f) { SelectObject(dc, f); }
    int width(const std::wstring& s) const { SIZE z{}; GetTextExtentPoint32W(dc, s.data(), (int)s.size(), &z); return z.cx; }
    int height() const { TEXTMETRICW t{}; GetTextMetricsW(dc, &t); return t.tmHeight; }
    int text(int x, int y, const std::wstring& s, uint32_t rgb)
    {
        if (!mask || s.empty()) return 0;
        const int tw = width(s); TextOutW(dc, x, y, s.data(), (int)s.size()); GdiFlush();
        const int x0 = std::max(x - 3, 0), x1 = std::min(x + tw + 4, w), y0 = std::max(y, 0), y1 = std::min(y + height() + 1, h);
        for (int j = y0; j < y1; j++) for (int i = x0; i < x1; i++) { uint32_t& m = mask[size_t(j) * w + i]; if (const int a = m >> 8 & 255) over(i, j, rgb, a); m = 0; }
        return tw;
    }
    std::wstring fit(std::wstring s, int room) const { if (width(s) <= room) return s; while (!s.empty() && width(s + L"\x2026") > room) s.pop_back(); return s + L"\x2026"; }
};
HFONT make_font(int px, int weight) { return CreateFontW(-px, 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI"); }

/* words in their colours, in lines no wider than `room` */
struct Word { std::wstring s; int colour; bool space; int x, line; };
int lay_out(const Canvas& c, const std::string& text, int room, std::vector<Word>& out)
{
    int colour = AP_PLAIN; std::string part; bool space = false; out.clear();
    auto end = [&] { if (!part.empty()) { out.push_back({wide(part), colour, space, 0, 0}); part.clear(); space = false; } };
    for (char ch : text) { if (ch >= AP_PLAIN && ch < AP_COLOURS) { end(); colour = ch; } else if (ch == ' ') { end(); space = true; } else part += ch; }
    end();
    int x = 0, line = 0; const int gap = c.width(L" ");
    for (Word& w : out) { const int tw = c.width(w.s), at = x + (w.space && x ? gap : 0); if (x && at + tw > room) { line++; x = 0; } else x = at; w.x = x; w.line = line; x += tw; }
    return line + 1;
}

/* ---- the graphics card's side ---- */
constexpr char SHADER[] =
    "cbuffer C : register(b0) { float2 window; float2 at; uint2 size; float alpha; };\n"
    "StructuredBuffer<uint> px : register(t0);\n"
    "float4 vs(uint i : SV_VertexID) : SV_Position { float2 p = at + float2(i & 1, i >> 1) * float2(size); return float4(p.x / window.x * 2 - 1, 1 - p.y / window.y * 2, 0, 1); }\n"
    "float4 ps(float4 pos : SV_Position) : SV_Target { uint2 p = min(uint2(max(pos.xy - at, 0)), size - 1); uint c = px[p.y * size.x + p.x];\n"
    "  return float4(c & 255, c >> 8 & 255, c >> 16 & 255, c >> 24) / 255 * alpha; }\n";
struct Constants { float window[2], at[2]; uint32_t size[2]; float alpha; };
ID3D12Device* s_dev; ID3D12RootSignature* s_root; ID3D12PipelineState* s_pso; DXGI_FORMAT s_format; bool s_broken;
uint64_t s_frame; std::vector<std::pair<uint64_t, ID3D12Resource*>> s_retired;      /* pictures the card may still be reading, and until which frame */

bool failed(const char* what, HRESULT hr) { if (SUCCEEDED(hr)) return false; fprintf(stderr, "[archipelago] no messages on screen: %s failed (%08lX)\n", what, (unsigned long)hr); return s_broken = true; }
bool ready(const rsx_overlay_frame* f)
{
    auto* dev = (ID3D12Device*)f->device;
    if (s_pso && dev == s_dev && f->format == (UINT)s_format) return true;
    ID3DBlob *sig = nullptr, *vs = nullptr, *ps = nullptr, *err = nullptr;
    if (!s_root || dev != s_dev) {
        D3D12_ROOT_PARAMETER p[2]{}; p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS; p[0].Constants.Num32BitValues = sizeof(Constants) / 4;
        p[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV; p[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_ROOT_SIGNATURE_DESC d{2, p, 0, nullptr, D3D12_ROOT_SIGNATURE_FLAG_NONE};
        if (failed("D3D12SerializeRootSignature", D3D12SerializeRootSignature(&d, D3D_ROOT_SIGNATURE_VERSION_1, &sig, &err))) return false;
        const HRESULT hr = dev->CreateRootSignature(0, sig->GetBufferPointer(), sig->GetBufferSize(), IID_PPV_ARGS(&s_root)); sig->Release();
        if (failed("CreateRootSignature", hr)) return false;
        s_dev = dev;
    }
    if (failed("the vertex shader", D3DCompile(SHADER, sizeof SHADER - 1, nullptr, nullptr, nullptr, "vs", "vs_5_0", 0, 0, &vs, &err)) ||
        failed("the pixel shader", D3DCompile(SHADER, sizeof SHADER - 1, nullptr, nullptr, nullptr, "ps", "ps_5_0", 0, 0, &ps, &err))) { if (err) fprintf(stderr, "%s\n", (const char*)err->GetBufferPointer()); return false; }
    D3D12_GRAPHICS_PIPELINE_STATE_DESC d{}; d.pRootSignature = s_root; d.VS = {vs->GetBufferPointer(), vs->GetBufferSize()}; d.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
    auto& b = d.BlendState.RenderTarget[0]; b.BlendEnable = TRUE; b.SrcBlend = b.SrcBlendAlpha = D3D12_BLEND_ONE; b.DestBlend = b.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
    b.BlendOp = b.BlendOpAlpha = D3D12_BLEND_OP_ADD; b.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    d.SampleMask = ~0u; d.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID; d.RasterizerState.CullMode = D3D12_CULL_MODE_NONE; d.RasterizerState.DepthClipEnable = TRUE;
    d.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE; d.NumRenderTargets = 1; d.RTVFormats[0] = (DXGI_FORMAT)f->format; d.SampleDesc.Count = 1;
    /* an old pipeline (the window went to another format) is left to the end of the process: the card may still use it */
    s_pso = nullptr; const HRESULT hr = dev->CreateGraphicsPipelineState(&d, IID_PPV_ARGS(&s_pso)); vs->Release(); ps->Release();
    s_format = (DXGI_FORMAT)f->format; return !failed("CreateGraphicsPipelineState", hr);
}
struct Picture { ID3D12Resource* res = nullptr; int w = 0, h = 0; };
void retire(Picture& p, uint32_t in_flight) { if (p.res) s_retired.push_back({s_frame + in_flight + 1, p.res}); p = {}; }
Picture upload(const Canvas& c)
{
    Picture p; D3D12_HEAP_PROPERTIES heap{}; heap.Type = D3D12_HEAP_TYPE_UPLOAD;
    D3D12_RESOURCE_DESC d{}; d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; d.Width = c.px.size() * 4; d.Height = d.DepthOrArraySize = d.MipLevels = 1; d.SampleDesc.Count = 1; d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    if (failed("the picture's memory", s_dev->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&p.res)))) return {};
    void* to = nullptr; const D3D12_RANGE none{0, 0}; if (failed("Map", p.res->Map(0, &none, &to))) { p.res->Release(); return {}; }
    memcpy(to, c.px.data(), c.px.size() * 4); p.res->Unmap(0, nullptr); p.w = c.w; p.h = c.h; return p;
}
void lay(const rsx_overlay_frame* f, const Picture& p, float x, float y, float alpha)
{
    if (!p.res) return;
    auto* list = (ID3D12GraphicsCommandList*)f->list; const Constants k{{(float)f->width, (float)f->height}, {x, y}, {(uint32_t)p.w, (uint32_t)p.h}, alpha};
    list->SetGraphicsRoot32BitConstants(0, sizeof k / 4, &k, 0); list->SetGraphicsRootShaderResourceView(1, p.res->GetGPUVirtualAddress()); list->DrawInstanced(4, 1, 0, 0);
}

/* ---- what it looks like ---- */
struct Fonts { int height = 0; HFONT fine = nullptr, body = nullptr, title = nullptr; } s_fonts;
int unit(int px) { return std::max(1, px * s_fonts.height / 1080); }                  /* sizes are for a window of 1080 lines */
void fonts(int height)
{
    if (s_fonts.height == height) return;
    for (HFONT f : {s_fonts.fine, s_fonts.body, s_fonts.title}) if (f) DeleteObject(f);
    s_fonts.height = height; s_fonts.fine = make_font(std::max(unit(23), 12), FW_NORMAL); s_fonts.body = make_font(std::max(unit(27), 13), FW_SEMIBOLD); s_fonts.title = make_font(std::max(unit(42), 18), FW_BOLD);
}
Picture toast(const std::string& text, int window_w)
{
    const int room = std::max(window_w * 36 / 100, 120), pad = unit(16); std::vector<Word> words;
    Canvas probe(1, 1); probe.font(s_fonts.body); const int lines = std::min(lay_out(probe, text, room, words), 4), lh = probe.height();
    int w = 0; for (Word& x : words) if (x.line < lines) w = std::max(w, x.x + probe.width(x.s));
    Canvas c(std::min(w, room) + 2 * pad + unit(6), lines * lh + pad); c.font(s_fonts.body);
    c.box(0, 0, c.w, c.h, BLUE, 215); c.box(0, 0, unit(6), c.h, GOLD, 255);
    for (Word& x : words) if (x.line < lines) c.text(unit(6) + pad + x.x, pad / 2 + x.line * lh, x.s, COLOUR[x.colour]);
    return upload(c);
}
Picture board(const ApFeed& feed, int turned, int ww, int wh)
{
    Canvas c(ww * 88 / 100, wh * 88 / 100); const ApTracker& t = feed.tracker; const auto pages = ap_pages(t);
    const int n = (int)pages.size(), now = ((turned % n) + n) % n; const ApPage& p = pages[now];
    const int m = unit(40), right = c.w - m; c.box(0, 0, c.w, c.h, BLUE, 240); const int e = unit(3);
    c.box(0, 0, c.w, e, LINE, 255); c.box(0, c.h - e, c.w, c.h, LINE, 255); c.box(0, 0, e, c.h, LINE, 255); c.box(c.w - e, 0, c.w, c.h, LINE, 255);

    c.font(s_fonts.title); int y = unit(24); const int th = c.height();
    std::string title = "Archipelago", beside;
    if (p.kind == ApPage::Checks) { const ApSection& s = t.sections[p.section]; title = s.name; beside = std::to_string(s.count(AP_FOUND)) + " of " + std::to_string(s.checks.size()) + " found" + (s.note.empty() ? "" : "   " + s.note); }
    if (p.kind == ApPage::Items) { title = "Items Received"; }
    const int tw = c.text(m, y, wide(title), GOLD); c.font(s_fonts.body); const int bh = c.height();
    const std::wstring page = std::to_wstring(now + 1) + L" / " + std::to_wstring(n); c.text(right - c.width(page), y + th - bh - unit(4), page, GREY);
    if (!beside.empty()) c.text(m + tw + unit(28), y + th - bh - unit(4), c.fit(wide(beside), right - m - tw - unit(160)), 0xFFFFFF);
    y += th + unit(8); c.box(m, y, right, y + std::max(1, unit(2)), LINE, 255); y += unit(18);

    c.font(s_fonts.fine); const int sh = c.height(), foot = c.h - unit(22) - sh;
    c.text(m, foot, n > 1 ? L"Cross or Return: next page      Circle or Escape: close" : L"Circle or Escape: close", GREY);

    if (p.kind == ApPage::Overview) {
        c.font(s_fonts.body);
        const std::string status = !feed.client ? "Not connected. Options, PC, Archipelago is where the server's address and your name go." : feed.refused ? "This Sly 4 Client does not fit this version of the game." : feed.status.empty() ? "The Sly 4 Client is connected." : feed.status;
        std::vector<Word> words; int lines = std::min(lay_out(c, status, right - m, words), 2);
        for (Word& w : words) if (w.line < lines) c.text(m + w.x, y + w.line * bh, w.s, COLOUR[w.colour]);
        y += lines * bh + unit(4);
        for (auto& note : t.notes) { c.text(m, y, c.fit(wide(note), right - m), COLOUR[AP_FILLER]); y += bh; }
        y += unit(14);
        const int rows = std::max<int>(1, (int)t.sections.size()), step = std::min((foot - unit(16) - y) / rows, bh + unit(26));
        for (auto& s : t.sections) {
            if (y + bh > foot) break;
            const int found = s.count(AP_FOUND), open = s.count(AP_OPEN), all = (int)s.checks.size(), bar = m + (right - m) * 62 / 100, by = y + bh / 2 - unit(7), bw = right - bar;
            c.text(m, y, c.fit(wide(s.name), (right - m) * 20 / 100), 0xFFFFFF); c.text(m + (right - m) * 21 / 100, y, c.fit(wide(s.note), (right - m) * 19 / 100), GREY);
            const int nx = m + (right - m) * 41 / 100; const int nw = c.text(nx, y, std::to_wstring(found) + L" / " + std::to_wstring(all), 0xFFFFFF);
            if (open) c.text(nx + nw + unit(16), y, std::to_wstring(open) + L" open", GREEN);
            c.box(bar, by, right, by + unit(14), 0xFFFFFF, 30);
            if (all) { const int a = bw * found / all, b = bw * (found + open) / all; c.box(bar, by, bar + a, by + unit(14), GOLD, 255); c.box(bar + a, by, bar + b, by + unit(14), GREEN, 150); }
            y += step;
        }
        return upload(c);
    }
    const int cw = (right - m) / (int)AP_PAGE_COLUMNS, step = (foot - unit(10) - y) / (int)AP_PAGE_ROWS, mark = unit(12);
    const size_t all = p.kind == ApPage::Checks ? t.sections[p.section].checks.size() : t.items.size();
    for (size_t i = 0; i < AP_PAGE_ENTRIES && p.from + i < all; i++) {
        const int x = m + cw * int(i / AP_PAGE_ROWS), ey = y + step * int(i % AP_PAGE_ROWS), my = ey + (sh - mark) / 2, room = cw - unit(26) - unit(20);
        if (p.kind == ApPage::Checks) {
            const ApCheck& k = t.sections[p.section].checks[p.from + i]; const uint32_t rgb = k.state == AP_FOUND ? GOLD : k.state == AP_OPEN ? GREEN : GREY;
            /* found: a full square; open: a frame; locked: a bar */
            if (k.state == AP_LOCKED) c.box(x, my + mark / 2 - 1, x + mark, my + mark / 2 + 1, GREY, 255);
            else { const int in = std::max(2, unit(3)); c.box(x, my, x + mark, my + mark, rgb, 255); if (k.state == AP_OPEN) c.box(x + in, my + in, x + mark - in, my + mark - in, BLUE, 255); }
            c.text(x + unit(26), ey, c.fit(wide(k.name), room), k.state == AP_OPEN ? 0xFFFFFF : k.state == AP_FOUND ? 0xD8C48A : GREY);
        } else {
            const ApItem& k = t.items[p.from + i]; c.text(x, ey, c.fit((k.count > 1 ? std::to_wstring(k.count) + L" x " : L"") + wide(k.name), cw - unit(20)), COLOUR[k.colour]);
        }
    }
    return upload(c);
}
}

/* The page where the server and the name are typed. */
Picture login_page(const ApForm& form, const std::string& note, int ww, int wh)
{
    const int m = unit(48), h = unit(form.letters ? 720 : 600); Canvas c(std::min(ww * 92 / 100, unit(1100)), std::min(h, wh * 96 / 100)); const int right = c.w - m, e = unit(3);
    c.box(0, 0, c.w, c.h, BLUE, 245); c.box(0, 0, c.w, e, GOLD, 255); c.box(0, c.h - e, c.w, c.h, GOLD, 255); c.box(0, 0, e, c.h, GOLD, 255); c.box(c.w - e, 0, c.w, c.h, GOLD, 255);
    c.font(s_fonts.title); int y = unit(24); c.text(m, y, L"Archipelago", GOLD); y += c.height() + unit(14);
    c.font(s_fonts.body); const int bh = c.height(), tall = bh + unit(18), left = m + (right - m) * 30 / 100;
    static const wchar_t* const NAME[ApForm::FIELDS] = {L"Server", L"Player Name", L"Password"};
    const auto frame = [&](int x0, int y0, int x1, int y1, bool on) { c.box(x0, y0, x1, y1, on ? GOLD : LINE, 255); c.box(x0 + e, y0 + e, x1 - e, y1 - e, on ? 0x173A86 : 0x06122B, 255); };
    for (int f = 0; f < ApForm::FIELDS; f++) {
        const bool on = form.row == f; c.text(m, y + unit(9), NAME[f], on ? GOLD : 0xFFFFFF); frame(left, y, right, y + tall, on);
        const std::wstring all = wide(ap_utf8(form.shown(f))), before = wide(ap_utf8(form.shown(f).substr(0, on ? form.mark : 0))); const int room = right - left - unit(28);
        size_t from = 0; while (on && from < before.size() && c.width(before.substr(from)) > room) from++;         /* a long address moves along with the mark */
        std::wstring part = all.substr(from); while (!part.empty() && c.width(part) > room) part.pop_back();
        if (all.empty() && !on) c.text(left + unit(14), y + unit(9), f == ApForm::SERVER ? L"archipelago.gg:38281" : f == ApForm::PASSWORD ? L"only if the room has one" : L"as in your options file", GREY);
        else c.text(left + unit(14), y + unit(9), part, form.linked ? GREY : 0xFFFFFF);
        if (on && !form.linked) { const int x = left + unit(14) + c.width(before.substr(from)); c.box(x, y + unit(9), x + std::max(2, unit(2)), y + unit(9) + bh, GOLD, 255); }
        y += tall + unit(12);
    }
    const std::wstring line[3] = {std::wstring(L"Hide the Address: ") + (form.hide ? L"On" : L"Off"), form.linked ? L"Disconnect" : L"Connect", L"Close"};
    if (!form.letters) for (int i = 0; i < 3; i++) { const bool on = form.row == ApForm::HIDE + i; frame(left, y, right, y + tall, on); c.text(left + unit(14), y + unit(9), line[i], on ? GOLD : 0xFFFFFF); y += tall + unit(12); }
    else {
        const int w = right - m, gap = unit(8);
        for (int ly = 0; ly < ApForm::LETTER_ROWS; ly++) {
            const int n = ly == ApForm::LETTER_ROWS - 1 ? 4 : ApForm::LETTER_COLUMNS;
            for (int lx = 0; lx < n; lx++) {
                const int x0 = m + w * lx / n, x1 = m + w * (lx + 1) / n - gap; const bool on = lx == form.at_x && ly == form.at_y; frame(x0, y, x1, y + tall, on);
                const std::wstring s = wide(ap_utf8(form.letter(lx, ly))); c.text((x0 + x1 - c.width(s)) / 2, y + unit(9), s, on ? GOLD : 0xFFFFFF);
            }
            y += tall + unit(10);
        }
    }
    y += unit(6); std::vector<Word> words; const int lines = std::min(lay_out(c, note, right - m, words), 2);
    for (Word& x : words) if (x.line < lines) c.text(m + x.x, y + x.line * bh, x.s, 0xFFE29A);
    c.font(s_fonts.fine);
    c.text(m, c.h - unit(20) - c.height(), c.fit(form.letters ? L"Cross: pick      Square: delete      Triangle: shift      Circle: done" : L"Type, or Cross for the letters      Up and Down: move      Return: next      Circle or Escape: close", right - m), GREY);
    return upload(c);
}

/* At the end of each frame, on the thread that presents. */
void ap_view_draw(const rsx_overlay_frame* f, void*)
{
    if (s_broken || f->api != RSX_OVERLAY_D3D12 || !f->width || !f->height) return;
    static struct Old { uint64_t id; Picture p; float y; } on[ApFeed::AT_ONCE]; static size_t count; static UINT window[2];
    static Picture tracker; static uint64_t version; static int turned;
    s_frame++;
    for (size_t i = 0; i < s_retired.size(); ) if (s_retired[i].first <= s_frame) { s_retired[i].second->Release(); s_retired.erase(s_retired.begin() + i); } else i++;
    const uint64_t now = GetTickCount64(); const bool page = archipelago_page_open(), open = page || archipelago_tracker_open();     /* either covers the messages */
    static bool was_page; static std::string note;
    std::vector<ApToast> shown; ApForm form; std::string line; if (page) { form = ap_page_form(); line = ap_page_note(); }
    {
        std::lock_guard<std::mutex> g(ap_lock()); ApFeed& feed = ap_feed(); static uint64_t held;
        if (open) { if (!held) held = now; }                /* the messages wait behind the tracker, and keep their time */
        else { if (held) for (ApToast& t : feed.shown) t.since += now - held; held = 0; feed.step(now); }
        shown = feed.shown;
        if (!open && shown.empty() && !count && !tracker.res) return;
        if (!ready(f)) return;
        if (window[0] != f->width || window[1] != f->height) {
            for (size_t i = 0; i < count; i++) retire(on[i].p, f->frames_in_flight);
            count = 0; retire(tracker, f->frames_in_flight); window[0] = f->width; window[1] = f->height; fonts((int)f->height);
        }
        if (!open) retire(tracker, f->frames_in_flight);
        else if (!tracker.res || page != was_page || version != (page ? form.version : feed.version) || (page ? note != line : turned != ap_turned())) {
            retire(tracker, f->frames_in_flight); version = page ? form.version : feed.version; turned = ap_turned(); note = line; was_page = page;
            tracker = page ? login_page(form, line, f->width, f->height) : board(feed, turned, f->width, f->height);
        }
    }
    /* keep the pictures of the messages that stay, and make those of the new ones */
    Old next[ApFeed::AT_ONCE]; size_t n = 0;
    for (const ApToast& t : shown) {
        size_t i = 0; while (i < count && on[i].id != t.id) i++;
        if (i < count) { next[n++] = on[i]; on[i].p = {}; } else next[n++] = {t.id, toast(t.text, f->width), -1};
    }
    for (size_t i = 0; i < count; i++) retire(on[i].p, f->frames_in_flight);
    for (size_t i = 0; i < n; i++) on[i] = next[i];
    count = n; if (s_broken || (!count && !tracker.res)) return;

    auto* list = (ID3D12GraphicsCommandList*)f->list; const D3D12_VIEWPORT v{0, 0, (float)f->width, (float)f->height, 0, 1}; const D3D12_RECT all{0, 0, (LONG)f->width, (LONG)f->height};
    list->RSSetViewports(1, &v); list->RSSetScissorRects(1, &all); list->SetGraphicsRootSignature(s_root); list->SetPipelineState(s_pso); list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    if (tracker.res) { lay(f, tracker, float((f->width - tracker.w) / 2), float((f->height - tracker.h) / 2), 1); return; }
    /* on the left, the newest lowest: clear of the health, the radar and the subtitles */
    float y = f->height * .80f;
    for (size_t i = n; i-- > 0; ) {
        Old& o = on[i]; y -= o.p.h; if (o.y < 0) o.y = y; else if (o.y > y) o.y = std::max(y, o.y - f->height * .01f);
        const uint64_t age = now - shown[i].since, left = ApFeed::SHOWN_MS > age ? ApFeed::SHOWN_MS - age : 0;
        lay(f, o.p, float(unit(36)), float(int(o.y)), std::min({1.f, age / (float)ApFeed::FADE_MS, left / (float)ApFeed::FADE_MS})); y -= unit(8);
    }
}
