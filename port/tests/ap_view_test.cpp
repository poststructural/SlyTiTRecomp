/* port/ap_view.cpp and archipelago.cpp without the game: takes what a client writes to the pipe and draws it over a grey picture.
 * ap_view_test <width> <height> <seconds until the picture> <page of the tracker, -1 for the messages, -2 for the login page, -3 with its letters> <out.bmp>. build_ap_view_test.bat */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d12.h>
#include "../archipelago.h"
#include "../overlay.h"
#include "cellPad.h"
#include <cstdio>
#include <cstdlib>
#include <vector>
uint8_t* vm_base;                       /* no game */
#define OK(x) do { const HRESULT hr = (x); if (FAILED(hr)) { printf("FAILED: %s %08lX\n", #x, (unsigned long)hr); return 1; } } while (0)
static rsx_overlay_fn s_fn; void rsx_overlay_set(rsx_overlay_fn fn, void*) { s_fn = fn; }      /* the engine's part */
int main(int argc, char** argv)
{
    if (argc < 6) return 2;
    const UINT W = atoi(argv[1]), H = atoi(argv[2]); const int page = atoi(argv[4]); const ULONGLONG until = GetTickCount64() + ULONGLONG(atof(argv[3]) * 1000);
    archipelago_mode("all"); if (!s_fn) return 1;
    ID3D12Device* dev; OK(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&dev)));
    ID3D12CommandQueue* q; D3D12_COMMAND_QUEUE_DESC qd{}; OK(dev->CreateCommandQueue(&qd, IID_PPV_ARGS(&q)));
    ID3D12CommandAllocator* al; OK(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&al)));
    ID3D12GraphicsCommandList* l; OK(dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, al, nullptr, IID_PPV_ARGS(&l))); OK(l->Close());
    ID3D12Fence* fence; OK(dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence))); UINT64 fv = 0;
    D3D12_HEAP_PROPERTIES hp{}; hp.Type = D3D12_HEAP_TYPE_DEFAULT; D3D12_RESOURCE_DESC rd{}; rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; rd.Width = W; rd.Height = H;
    rd.DepthOrArraySize = rd.MipLevels = 1; rd.Format = DXGI_FORMAT_R8G8B8A8_UNORM; rd.SampleDesc.Count = 1; rd.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    ID3D12Resource *rt, *back; OK(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_RENDER_TARGET, nullptr, IID_PPV_ARGS(&rt)));
    const UINT pitch = (W * 4 + 255) & ~255u; hp.Type = D3D12_HEAP_TYPE_READBACK; rd = {}; rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; rd.Width = UINT64(pitch) * H; rd.Height = rd.DepthOrArraySize = rd.MipLevels = 1; rd.SampleDesc.Count = 1; rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    OK(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&back)));
    ID3D12DescriptorHeap* heap; D3D12_DESCRIPTOR_HEAP_DESC hd{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0}; OK(dev->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&heap)));
    const D3D12_CPU_DESCRIPTOR_HANDLE rtv = heap->GetCPUDescriptorHandleForHeapStart(); dev->CreateRenderTargetView(rt, nullptr, rtv);
    for (bool last = false; !last; ) {
        last = GetTickCount64() >= until;
        if (page < -1 && !archipelago_page_open()) { archipelago_page(true); ap_page_pad(0); if (page == -3) for (int k = 0; k < 2; k++) { ap_page_pad(CELL_PAD_CTRL_CROSS); ap_page_pad(0); } }
        if (page >= 0 && !archipelago_tracker_open()) { archipelago_tracker(true); archipelago_turn(page); }
        OK(al->Reset()); OK(l->Reset(al, nullptr)); const float grey[4] = {.25f, .42f, .40f, 1}; l->ClearRenderTargetView(rtv, grey, 0, nullptr); l->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
        rsx_overlay_frame f{}; f.api = RSX_OVERLAY_D3D12; f.width = W; f.height = H; f.frames_in_flight = 4; f.device = dev; f.queue = q; f.list = l; f.format = DXGI_FORMAT_R8G8B8A8_UNORM; f.target = rtv.ptr; s_fn(&f, nullptr);
        if (last) {
            D3D12_RESOURCE_BARRIER b{}; b.Transition = {rt, 0, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE}; l->ResourceBarrier(1, &b);
            D3D12_TEXTURE_COPY_LOCATION to{}, from{}; to.pResource = back; to.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; to.PlacedFootprint.Footprint = {DXGI_FORMAT_R8G8B8A8_UNORM, W, H, 1, pitch}; from.pResource = rt; from.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            l->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
        }
        OK(l->Close()); ID3D12CommandList* all[] = {l}; q->ExecuteCommandLists(1, all); OK(q->Signal(fence, ++fv)); while (fence->GetCompletedValue() < fv) Sleep(1); Sleep(15);
    }
    uint8_t* px; OK(back->Map(0, nullptr, (void**)&px)); FILE* o = fopen(argv[5], "wb"); if (!o) return 1;
    BITMAPFILEHEADER fh{}; fh.bfType = 0x4D42; fh.bfOffBits = sizeof fh + sizeof(BITMAPINFOHEADER); fh.bfSize = fh.bfOffBits + W * H * 4; BITMAPINFOHEADER ih{}; ih.biSize = sizeof ih; ih.biWidth = W; ih.biHeight = -(LONG)H; ih.biPlanes = 1; ih.biBitCount = 32;
    fwrite(&fh, sizeof fh, 1, o); fwrite(&ih, sizeof ih, 1, o); std::vector<uint8_t> row(W * 4);
    for (UINT y = 0; y < H; y++) { for (UINT x = 0; x < W; x++) { const uint8_t* p = px + y * pitch + x * 4; row[4 * x] = p[2]; row[4 * x + 1] = p[1]; row[4 * x + 2] = p[0]; row[4 * x + 3] = 255; } fwrite(row.data(), 1, W * 4, o); }
    fclose(o); printf("written\n"); fflush(stdout); _exit(0);
}
