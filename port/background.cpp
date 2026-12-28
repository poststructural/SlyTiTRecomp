/* What the game does while another program is in front (General/background): run on, run without sound, or stand still.
 * Standing still: the guest's clocks stop (sys_timer.c, ps3_guest_clock_pause), the sound is neither mixed nor asked for (cellAudio.c,
 * g_audio_hold), and main.cpp's frame clock hands out no vblank and reads no RSX commands, so the game waits in its own frame loop.
 * It never begins before the game has been in front once: started from a launcher it would else stop on a black picture.
 * SLY4_FAKE_FOCUS=<file>, for tests: the first letter in the file, 1 or 0, stands for "in front". */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "background.h"
#include "diag.h"
#include <atomic>
#include <cstdio>
#include <cstdlib>

extern "C" void ps3_guest_clock_pause(int paused);
extern "C" volatile int g_audio_hold;                   /* 1: silent, 2: standing still */

static std::atomic<int> s_mode;                         /* as g_audio_hold */
void background_mode(const std::string& v) { s_mode = v == "pause" ? 2 : v == "mute" ? 1 : 0; }

static bool in_front()
{
    static const char* const fake = getenv("SLY4_FAKE_FOCUS");
    if (fake) { int c = '1'; if (FILE* f = fopen(fake, "rb")) { c = fgetc(f); fclose(f); } return c != '0'; }
    DWORD pid = 0; GetWindowThreadProcessId(GetForegroundWindow(), &pid); return pid == GetCurrentProcessId();
}
bool background_poll(bool leave_running)
{
    static bool been; static ULONGLONG looked, away; static int hold;
    const ULONGLONG now = GetTickCount64();
    if (now - looked >= 50) {
        looked = now;
        if (in_front()) { been = true; away = 0; } else if (!away) away = now;
    }
    /* A third of a second first: Windows has no window in front for a moment at each change. */
    const int want = been && away && now - away >= 300 && !leave_running ? s_mode.load() : 0;
    if (want != hold) {
        static const char* const WHAT[] = {"goes on", "goes on without sound", "stands still"};
        fprintf(stderr, "[background] %s: the game %s\n", want ? "another program is in front" : "back", WHAT[want]);
        if ((want == 2) != (hold == 2)) { ps3_guest_clock_pause(want == 2); sly4_diag_standing(want == 2); }
        hold = want; g_audio_hold = want;
    }
    return hold == 2;
}
