/* The game's own Archipelago connection against a real server, with a made-up game memory: the login, checks, items, the shop, a lost
 * server and a wrong name. ap_link_test <server> <player> <folder for its files> <seconds>; lines on the way in: "job <index>",
 * "buy <index>", "level 0|1", "say" prints the state, "leave", "join <name>". build_ap_link_test.bat */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "../ap_form.h"
#include "../ap_world.h"
#include "../archipelago.h"
#include "../overlay.h"
#include <cstdio>
#include <iostream>
uint8_t* vm_base; void rsx_overlay_set(rsx_overlay_fn, void*) {}
namespace {
constexpr uint32_t GAME = 0xF65CA0, OBJECT = 0x1000000, SAVE = OBJECT + 0x50, PLAYER = 0x1010000;
void w32(uint32_t at, uint32_t v) { for (int i = 0; i < 4; i++) vm_base[at + i] = uint8_t(v >> (24 - 8 * i)); }
void say()
{
    std::lock_guard<std::mutex> g(ap_lock()); ApFeed& f = ap_feed(); int found = 0, open = 0; for (auto& s : f.tracker.sections) found += s.count(AP_FOUND), open += s.count(AP_OPEN);
    printf("status \"%s\" in %d wanted %d found %d open %d received %d coins %d\n", f.status.c_str(), ap_link_in(), ap_link_wanted(), found, open, vm_base[SAVE + 0xFA8 + 12] << 8 | vm_base[SAVE + 0xFA8 + 13], vm_base[SAVE + 0x22] << 8 | vm_base[SAVE + 0x23]);
    for (auto& n : f.tracker.notes) printf("  note %s\n", n.c_str());
    for (auto& w : f.waiting) { std::string t; for (char c : w) if (c >= ' ' || c < 0) t += c; printf("  message %s\n", t.c_str()); }
    f.waiting.clear(); fflush(stdout);
}
}
int main(int argc, char** argv)
{
    if (argc < 4) return 2;
    vm_base = (uint8_t*)VirtualAlloc(nullptr, 0x1100000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE); w32(GAME, OBJECT); w32(SAVE + 0x24, ap_text_hash("Paris Prologue"));
    archipelago_mode("all"); ap_link_start(argv[3]); ApLogin l; l.server = argv[1]; l.name = argv[2]; if (!ap_link_wanted()) ap_link_connect(l); else puts("connects by itself");
    for (std::string c; std::cin >> c; ) {
        int n = 0;
        if (c == "wait") { std::cin >> n; Sleep(n); }
        if (c == "job") { std::cin >> n; vm_base[SAVE + 0x1D0 + n] = 2; }
        if (c == "buy") { std::cin >> n; vm_base[SAVE + 0xF6C + n] = 3; }
        if (c == "level") { std::cin >> n; w32(OBJECT + 0x1078, n ? PLAYER : 0); }
        if (c == "jobs") { for (int i = 0; i < 42; i++) printf("%d", vm_base[SAVE + 0x1D0 + i]); puts(""); }
        if (c == "say") say();
        if (c == "leave") ap_link_leave();
        if (c == "join") { std::cin >> l.name; ap_link_connect(l); }
    }
    fflush(stdout); _exit(0);
}
