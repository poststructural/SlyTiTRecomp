/* The page with the server's address and the player's name: letters from the window, buttons from the controller, and what comes of them.
 * While it is open the game gets no input (keys.cpp). What is on it: ap_form.cpp; what it looks like: ap_view.cpp. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "archipelago.h"
#include "ap_form.h"
#include "cellPad.h"
#include <atomic>

namespace {
std::mutex s_lock; ApForm s_form; std::atomic<bool> s_open; uint32_t s_held; bool s_fresh; WNDPROC s_old; HWND s_window;

void ask(ApAsk a, const ApLogin& l)
{
    if (a == ApAsk::Connect) ap_link_connect(l);
    if (a == ApAsk::Disconnect) { ap_link_leave(); std::lock_guard<std::mutex> g(s_lock); s_form.linked = false; s_form.version++; }
    if (a == ApAsk::Close) archipelago_page(false);
}
void key(ApKey k, bool controller) { ApAsk a; ApLogin l; { std::lock_guard<std::mutex> g(s_lock); a = s_form.key(k, controller); l = s_form.login(); } ask(a, l); }
void type(char32_t c) { std::lock_guard<std::mutex> g(s_lock); s_form.type(c); }
void paste(HWND w)
{
    if (!OpenClipboard(w)) return;
    if (const HANDLE h = GetClipboardData(CF_UNICODETEXT)) if (const auto* t = (const wchar_t*)GlobalLock(h)) { for (int i = 0; i < 120 && t[i] >= ' '; i++) type(t[i]); GlobalUnlock(h); }
    CloseClipboard();
}
LRESULT CALLBACK letters(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
    if (s_open) {
        if (m == WM_CHAR) { if (wp == 22) paste(w); else type((char32_t)wp); return 0; }
        if (m == WM_KEYDOWN) {
            const bool again = lp >> 30 & 1;            /* held down: not for the keys that choose */
            switch (wp) {
                case VK_UP: key(ApKey::Up, false); return 0;
                case VK_DOWN: key(ApKey::Down, false); return 0;
                case VK_TAB: if (!again) key(GetKeyState(VK_SHIFT) < 0 ? ApKey::Up : ApKey::Down, false); return 0;
                case VK_LEFT: key(ApKey::Left, false); return 0;
                case VK_RIGHT: key(ApKey::Right, false); return 0;
                case VK_HOME: key(ApKey::Home, false); return 0;
                case VK_END: key(ApKey::End, false); return 0;
                case VK_BACK: key(ApKey::Delete, false); return 0;
                case VK_DELETE: key(ApKey::DeleteAfter, false); return 0;
                case VK_RETURN: if (!again) key(ApKey::Accept, false); return 0;
                case VK_ESCAPE: if (!again) key(ApKey::Back, false); return 0;
                default: break;
            }
        }
    }
    return CallWindowProcW(s_old, w, m, wp, lp);
}
}

void ap_page_window(void* window)
{
    const HWND w = (HWND)window; if (s_open && w && w != s_window) { s_old = (WNDPROC)SetWindowLongPtrW(w, GWLP_WNDPROC, (LONG_PTR)letters); s_window = w; }
    if (s_open && !ap_link_wanted()) { std::lock_guard<std::mutex> g(s_lock); if (s_form.linked) { s_form.linked = false; s_form.version++; } }
    if (s_open && ap_link_in()) { bool now; { std::lock_guard<std::mutex> g(s_lock); now = !s_form.linked; } if (now) archipelago_page(false); }      /* it has worked */
}
void ap_page_pad(uint32_t buttons)
{
    if (!s_open) return;
    static ULONGLONG next; const ULONGLONG t = GetTickCount64(); const uint32_t moves = CELL_PAD_CTRL_UP | CELL_PAD_CTRL_DOWN | CELL_PAD_CTRL_LEFT | CELL_PAD_CTRL_RIGHT;
    uint32_t down;
    {
        std::lock_guard<std::mutex> g(s_lock); if (s_fresh) { s_held = buttons; if (buttons) return; s_fresh = false; }       /* what opened the page does not count on it */
        down = buttons & ~s_held; s_held = buttons;
        if (down & moves) next = t + 400; else if ((buttons & moves) && t >= next) { down |= buttons & moves; next = t + 90; }
    }
    static const struct { uint32_t button; ApKey k; } WHAT[] = {{CELL_PAD_CTRL_UP, ApKey::Up}, {CELL_PAD_CTRL_DOWN, ApKey::Down}, {CELL_PAD_CTRL_LEFT, ApKey::Left}, {CELL_PAD_CTRL_RIGHT, ApKey::Right},
        {CELL_PAD_CTRL_CROSS, ApKey::Accept}, {CELL_PAD_CTRL_CIRCLE, ApKey::Back}, {CELL_PAD_CTRL_SQUARE, ApKey::Delete}, {CELL_PAD_CTRL_TRIANGLE, ApKey::Shift}};
    for (auto& x : WHAT) if ((down & x.button) && s_open) key(x.k, true);
}
void archipelago_page(bool open)
{
    if (!open) { s_open = false; return; }
    const ApLogin l = ap_link_login(); std::lock_guard<std::mutex> g(s_lock); s_form.open(l, ap_link_wanted()); s_fresh = true; s_open = true;
}
bool archipelago_page_open() { return s_open; }
ApForm ap_page_form() { std::lock_guard<std::mutex> g(s_lock); return s_form; }
std::string ap_page_note()
{
    std::lock_guard<std::mutex> g(ap_lock()); const ApFeed& f = ap_feed();
    if (f.client && !f.own) return "The Sly 4 Client window is connected. Close it to connect from here.";
    return f.status;
}
