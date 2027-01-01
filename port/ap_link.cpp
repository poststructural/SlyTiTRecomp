/* The game's own connection to an Archipelago server: a thread that looks at the server's messages and, twice a second, at the game
 * (ap_session.cpp, ap_world.cpp). What it shows takes the same way as the separate client's lines, without the pipe. */
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include "ap_form.h"
#include "ap_session.h"
#include "archipelago.h"
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <filesystem>
#include <thread>

extern "C" uint8_t* vm_base;

namespace {
namespace fs = std::filesystem;
/* Through Windows, so that an address that is not there is an answer and not a crash. */
struct GameMemory : ApMemory {
    void read(uint32_t at, void* to, uint32_t n) override { SIZE_T got; if (!vm_base || !ReadProcessMemory(GetCurrentProcess(), vm_base + at, to, n, &got) || got != n) throw ApGameLost{}; }
    void write(uint32_t at, const void* from, uint32_t n) override { SIZE_T put; if (!vm_base || !WriteProcessMemory(GetCurrentProcess(), vm_base + at, from, n, &put) || put != n) throw ApGameLost{}; }
};

std::mutex s_lock; ApLogin s_login; fs::path s_folder; bool s_patient; HANDLE s_wake; std::atomic<unsigned> s_round;      /* counts every Connect and Disconnect */
std::atomic<bool> s_wanted, s_in, s_rival;

bool read_file(const fs::path& p, std::string& to)
{
    FILE* f = _wfopen(p.c_str(), L"rb"); if (!f) return false;
    char b[65536]; size_t n; to.clear(); while ((n = fread(b, 1, sizeof b, f)) && to.size() < (64u << 20)) to.append(b, n); fclose(f); return true;
}
void write_file(const fs::path& p, const std::string& text)
{
    std::error_code e; fs::create_directories(p.parent_path(), e); fs::path part = p; part += L".new";
    FILE* f = _wfopen(part.c_str(), L"wb"); if (!f) return;
    const bool whole = fwrite(text.data(), 1, text.size(), f) == text.size(); if (!fclose(f) && whole) MoveFileExW(part.c_str(), p.c_str(), MOVEFILE_REPLACE_EXISTING);
}
/* The password is not kept: it would lie there for everyone to read. */
void save_login(bool again)
{
    ApLogin l; fs::path folder; { std::lock_guard<std::mutex> g(s_lock); l = s_login; folder = s_folder; } if (folder.empty()) return;
    write_file(folder / "login.json", Json::object({{"server", l.server}, {"name", l.name}, {"hide_address", l.hide}, {"connect_at_start", again && l.password.empty()}}).text());
}
fs::path names_file(const std::string& game, const std::string& sum)
{
    std::string n; for (char c : game.substr(0, 60) + "-" + sum.substr(0, 40)) n += isalnum((unsigned char)c) || c == '-' ? c : '_';
    return s_folder / "names" / (n + ".json");
}
void feed_line(const std::string& l) { std::lock_guard<std::mutex> g(ap_lock()); if (ap_feed().own) ap_feed().bytes((l + "\n").c_str(), l.size() + 1); }

struct Try { std::atomic<bool> done{false}; std::unique_ptr<ApSocket> socket; std::string why; };
DWORD WINAPI run(LPVOID)
{
    GameMemory memory; auto session = std::make_unique<ApSession>(memory); std::shared_ptr<Try> trying; unsigned round = 0; ApLogin login;
    bool been_in = false, patient = false, rival = false, lost_game = false; int failures = 0; ULONGLONG next_try = 0, next_look = 0;
    for (;;) {
        WaitForSingleObject(s_wake, s_wanted ? 50 : INFINITE); const ULONGLONG now = GetTickCount64();
        if (round != s_round) {                                 /* the player has pressed Connect or Disconnect */
            { std::lock_guard<std::mutex> g(s_lock); round = s_round; login = s_login; patient = s_patient; }
            session = std::make_unique<ApSession>(memory); trying.reset(); s_in = been_in = false; failures = 0; next_try = 0;
            session->show = feed_line;
            session->names_kept = [](const std::string& g, const std::string& s, std::string& t) { return !s.empty() && read_file(names_file(g, s), t); };
            session->keep_names = [](const std::string& g, const std::string& s, const std::string& t) { if (!s.empty()) write_file(names_file(g, s), t); };
            std::lock_guard<std::mutex> g(ap_lock()); ApFeed& f = ap_feed(); if (f.own) f.closed();
            if (s_wanted) { f.tracker = {}; f.opened(true); f.bytes("HELLO\t1\n", 8); }
        }
        if (!s_wanted) continue;
        if (s_rival != rival) { rival = s_rival; fprintf(stderr, "[archipelago] the separate client is %s\n", rival ? "connected too: our own connection waits" : "gone"); }
        if (rival) { session->status("The Sly 4 Client window is connected to this game too. Close it, or choose Disconnect here."); continue; }
        try {
            ApAddress a;
            if (session->state() == ApSession::Out) {
                if (!trying && now >= next_try) {
                    if (!been_in) session->status("Connecting ...");
                    if (!ap_address(login.server, a)) { session->status("The address is not right. It looks like this: archipelago.gg:38281"); s_wanted = false; continue; }
                    trying = std::make_shared<Try>(); std::thread([t = trying, a] { t->socket = ap_connect(a, t->why); t->done = true; }).detach();
                } else if (trying && trying->done) {
                    const auto t = trying; trying.reset();
                    if (t->socket) session->begin(std::move(t->socket), login.name, login.password);
                    else if (!been_in && !patient) { session->status(t->why); s_wanted = false; continue; }
                    else { if (!been_in) session->status("No connection yet, trying again. " + t->why); next_try = now + std::min(5000 << std::min(failures++, 4), 60000); }
                }
            } else {
                session->take();
                if (session->state() == ApSession::Refused) { fprintf(stderr, "[archipelago] refused\n"); session->status(session->why()); session->end(); s_in = s_wanted = false; save_login(false); continue; }
                if (session->state() == ApSession::In && !s_in) { s_in = been_in = true; failures = 0; save_login(true); fprintf(stderr, "[archipelago] in the room\n"); }
                if (session->lost()) {
                    fprintf(stderr, "[archipelago] the server has gone\n"); session->end(); s_in = false; next_try = now + 2000;
                    session->status(been_in ? "No connection to the server. Keep playing: what you find is sent later." : "The server has closed the connection.");
                }
            }
            if (now >= next_look) { next_look = now + 500; session->tick(now); lost_game = false; }
        } catch (const ApGameLost&) { if (!lost_game) fprintf(stderr, "[archipelago] the game's memory is not there\n"); lost_game = true; }
    }
}
void press(bool wanted)
{
    static std::once_flag once; std::call_once(once, [] { s_wake = CreateEventA(nullptr, FALSE, FALSE, nullptr); CloseHandle(CreateThread(nullptr, 8 << 20, run, nullptr, 0, nullptr)); });
    s_wanted = wanted; s_round++; SetEvent(s_wake);
}
}

void ap_link_start(const std::string& folder)
{
    { std::lock_guard<std::mutex> g(s_lock); s_folder = fs::path(folder) / "archipelago"; }
    std::string t; Json j; if (!read_file(s_folder / "login.json", t) || !Json::read(t, j)) return;
    { std::lock_guard<std::mutex> g(s_lock); s_login = {j["server"].str(), j["name"].str(), "", j["hide_address"].truth()}; s_patient = true; }
    if (j["connect_at_start"].truth() && archipelago_on()) press(true);
}
void ap_link_connect(const ApLogin& l)
{
    { std::lock_guard<std::mutex> g(ap_lock()); if (ap_feed().client && !ap_feed().own) return; }
    { std::lock_guard<std::mutex> g(s_lock); s_login = l; s_patient = false; } save_login(false); press(true);
}
void ap_link_leave() { if (!s_wanted) return; save_login(false); s_in = false; press(false); }
bool ap_link_wanted() { return s_wanted; }
bool ap_link_in() { return s_in; }
ApLogin ap_link_login() { std::lock_guard<std::mutex> g(s_lock); return s_login; }
void ap_link_rival(bool there) { s_rival = there; }
