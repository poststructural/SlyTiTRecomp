#pragma once
/* Archipelago: what the Sly 4 Client tells the game, line by line (docs/archipelago.md), and what of it is to be shown.
 * No Windows calls, so port/tests/ap_feed_test.cpp can check it. */
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

/* A byte of 1 to 7 inside a text sets the colour of what follows it. */
enum ApColour { AP_PLAIN = 1, AP_ME, AP_OTHER, AP_PROGRESSION, AP_USEFUL, AP_FILLER, AP_TRAP, AP_COLOURS };
enum ApCheckState { AP_LOCKED, AP_OPEN, AP_FOUND };
enum class ApShow { Off, All, Mine, Tracker };          /* Archipelago/mode in settings.ini */

struct ApCheck { int state; std::string name; };
struct ApSection { std::string name, note; std::vector<ApCheck> checks; int count(int state) const { int n = 0; for (auto& c : checks) n += c.state == state; return n; } };
struct ApItem { int count; std::string name; int colour; };
struct ApTracker { std::vector<std::string> notes; std::vector<ApSection> sections; std::vector<ApItem> items; };
struct ApToast { uint64_t id, since; std::string text; };

/* The tracker's pages: the overview, then each section and the items, in as many pages as they need. */
struct ApPage { enum Kind { Overview, Checks, Items } kind; int section; size_t from; };
constexpr size_t AP_PAGE_ROWS = 20, AP_PAGE_COLUMNS = 3, AP_PAGE_ENTRIES = AP_PAGE_ROWS * AP_PAGE_COLUMNS;
std::vector<ApPage> ap_pages(const ApTracker& t);

struct ApFeed {
    static constexpr uint64_t SHOWN_MS = 6000, FADE_MS = 300;
    static constexpr size_t AT_ONCE = 5, WAITING = 15, LINE = 2048;

    ApShow show = ApShow::All;
    bool client = false, refused = false, own = false;  /* a client is connected; it speaks another version; it is the game's own connection */
    std::string status;                             /* its own words on the connection */
    ApTracker tracker; uint64_t version = 1;        /* counts up with every change of what the tracker shows */
    std::vector<ApToast> shown; std::deque<std::string> waiting; size_t skipped = 0;

    void opened(bool is_own = false);               /* a client has come */
    void closed();                                  /* it has gone */
    void bytes(const char* p, size_t n);            /* as they arrive, in any pieces */
    void step(uint64_t now);                        /* which messages are on screen now */
private:
    std::string part; bool too_long = false, greeted = false; ApTracker next; bool building = false; size_t entries = 0; uint64_t ids = 0;
    void line(const std::string& l);
    void say(const std::string& text);
};
