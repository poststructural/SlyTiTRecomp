/* The way in for the separate Sly 4 Client: a named pipe of this PC alone, which the client writes lines to (docs/archipelago.md).
 * The game's own state is not touched here: the client does that, as it does without these messages. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "archipelago.h"
#include "overlay.h"
#include <atomic>
#include <cstdio>

namespace {
constexpr char PIPE[] = "\\\\.\\pipe\\Sly4Recomp.Archipelago";
std::mutex s_lock; ApFeed s_feed;
std::atomic<bool> s_on, s_open; std::atomic<int> s_turned;
HANDLE s_thread, s_wake;

/* One wait for the pipe or for being switched on or off: everything overlapped, so neither holds the other up. True: `got` bytes are there. */
bool finish(HANDLE pipe, OVERLAPPED& o, BOOL done, DWORD& got)
{
    if (!done) {
        const DWORD e = GetLastError();
        if (e == ERROR_PIPE_CONNECTED) { got = 0; return true; }
        if (e != ERROR_IO_PENDING) return false;
        const HANDLE both[2] = {o.hEvent, s_wake};
        while (WaitForMultipleObjects(2, both, FALSE, INFINITE) == WAIT_OBJECT_0 + 1 && s_on) {}
        if (!s_on) CancelIoEx(pipe, &o);
    }
    return GetOverlappedResult(pipe, &o, &got, TRUE) != 0;
}
DWORD WINAPI listen(LPVOID)
{
    OVERLAPPED o{}; o.hEvent = CreateEventA(nullptr, TRUE, FALSE, nullptr); bool said = false;
    for (;;) {
        while (!s_on) WaitForSingleObject(s_wake, INFINITE);
        const HANDLE pipe = CreateNamedPipeA(PIPE, PIPE_ACCESS_INBOUND | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
                                             PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, 0, 65536, 0, nullptr);
        if (pipe == INVALID_HANDLE_VALUE) {             /* a second copy of the game has it */
            if (!said) fprintf(stderr, "[archipelago] no way in for the client (error %lu): is the game open twice?\n", GetLastError());
            said = true; WaitForSingleObject(s_wake, 3000); continue;
        }
        said = false; fprintf(stderr, "[archipelago] waiting for the Sly 4 Client\n");
        DWORD got; ResetEvent(o.hEvent);
        while (s_on && finish(pipe, o, ConnectNamedPipe(pipe, &o), got)) {
            fprintf(stderr, "[archipelago] the client has connected\n");
            bool rival; { std::lock_guard<std::mutex> g(s_lock); rival = ap_link_wanted(); if (!rival) s_feed.opened(); }
            if (rival) ap_link_rival(true);         /* both would change the same save: the game's own connection waits */
            static char b[4096];
            while (s_on && (ResetEvent(o.hEvent), finish(pipe, o, ReadFile(pipe, b, sizeof b, nullptr, &o), got))) { std::lock_guard<std::mutex> g(s_lock); if (!rival) s_feed.bytes(b, got); }
            if (rival) ap_link_rival(false);
            else { std::lock_guard<std::mutex> g(s_lock); if (s_feed.refused) fprintf(stderr, "[archipelago] the client speaks another version\n"); s_feed.closed(); }
            fprintf(stderr, "[archipelago] the client has gone\n");
            DisconnectNamedPipe(pipe); ResetEvent(o.hEvent);
        }
        CloseHandle(pipe);
    }
}
}

std::mutex& ap_lock() { return s_lock; }
ApFeed& ap_feed() { return s_feed; }
int ap_turned() { return s_turned; }

void archipelago_mode(const std::string& mode)
{
    const ApShow show = mode == "all" ? ApShow::All : mode == "mine" ? ApShow::Mine : mode == "tracker" ? ApShow::Tracker : ApShow::Off;
    const bool on = show != ApShow::Off;
    { std::lock_guard<std::mutex> g(s_lock); s_feed.show = show; if (show == ApShow::Off || show == ApShow::Tracker) { s_feed.waiting.clear(); s_feed.shown.clear(); s_feed.skipped = 0; } }
    if (!on && !s_thread) return;
    if (!on) { s_open = false; archipelago_page(false); ap_link_leave(); }
    if (!s_wake) s_wake = CreateEventA(nullptr, FALSE, FALSE, nullptr);
    s_on = on; overlay_layer(OVERLAY_ARCHIPELAGO, on ? ap_view_draw : nullptr);
    if (!s_thread) s_thread = CreateThread(nullptr, 1 << 20, listen, nullptr, 0, nullptr); else SetEvent(s_wake);
}
bool archipelago_on() { return s_on; }
bool archipelago_connected() { std::lock_guard<std::mutex> g(s_lock); return s_feed.client; }
void archipelago_tracker(bool open) { if (open) s_turned = 0; s_open = open; }
bool archipelago_tracker_open() { return s_open; }
void archipelago_turn(int pages) { s_turned += pages; }
