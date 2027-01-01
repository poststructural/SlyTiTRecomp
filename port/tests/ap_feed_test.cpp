/* port/ap_feed.cpp: the lines of the Sly 4 Client, in pieces, damaged, of another version, and too many at once. build_ap_feed_test.bat */
#include "../ap_feed.h"
#include <cstdio>
#include <cstdlib>
static int fails;
static void check(bool ok, const char* what) { printf("[%s] %s\n", ok ? "PASS" : "FAIL", what); fails += !ok; }
static void put(ApFeed& f, const std::string& s) { f.bytes(s.data(), s.size()); }
int main()
{
    const std::string track = "TRACKER\nNOTE\tGoal\nSECTION\tJapan\tPart 1 of 3\nCHECK\t2\tPhoto Op\nCHECK\t1\tBreakout!\nCHECK\t0\tSafe\nITEM\t3\t6\t50 Coins\nEND\n";
    ApFeed f; f.opened(); put(f, "MESSAGE\tmine\ttoo early\n"); check(f.waiting.empty(), "nothing counts before HELLO");
    put(f, "HELLO\t1\t0.2.0\n" + track);
    check(f.tracker.sections.size() == 1 && f.tracker.sections[0].count(AP_FOUND) == 1 && f.tracker.sections[0].count(AP_OPEN) == 1 && f.tracker.items[0].count == 3 && f.tracker.items[0].colour == AP_FILLER, "the tracker");
    ApFeed b; b.opened(); for (char c : "HELLO\t1\n" + track) b.bytes(&c, 1); check(b.tracker.sections.size() == 1 && b.tracker.sections[0].checks.size() == 3, "the same, byte by byte");
    put(f, "TRACKER\nSECTION\tWest\t\n"); check(f.tracker.sections[0].name == "Japan", "half a tracker changes nothing"); f.closed();
    check(!f.client && f.tracker.sections[0].name == "Japan" && f.waiting.size() == 1, "a client that goes leaves the tracker and says so");
    f.opened(); put(f, "HELLO\t1\nCHECK\t1\tstray\nEND\n"); check(f.tracker.sections[0].name == "Japan", "the half one is forgotten");

    f.waiting.clear(); put(f, "STATUS\tConnected\nSTATUS\tConnected\n"); check(f.waiting.size() == 1 && f.status == "Connected", "the same status is said once");
    f.show = ApShow::Mine; put(f, "MESSAGE\tother\tA sent B to C\nMESSAGE\tmine\tYou\n"); check(f.waiting.size() == 2 && f.waiting.back() == "You", "only mine");
    f.show = ApShow::Tracker; put(f, "MESSAGE\tmine\tYou\n"); check(f.waiting.size() == 2, "no messages");
    f.show = ApShow::All; f.waiting.clear(); put(f, "MESSAGE\tmine\tone\x02two\x0b\x1b three\r\n"); check(f.waiting.back() == "one\x02two three", "colours stay, other control bytes go");

    f.waiting.clear(); for (int i = 0; i < 100; i++) put(f, "MESSAGE\tmine\t" + std::to_string(i) + "\n");
    f.step(1000); check(f.shown.size() == ApFeed::AT_ONCE && f.shown[0].text.find("85 earlier") == 0 && f.shown[1].text == "85", "a hundred at once: the newest 15, and how many were left out");
    f.step(1000 + ApFeed::SHOWN_MS - 1); check(f.shown[1].text == "85", "they stay their time"); f.step(1000 + ApFeed::SHOWN_MS); check(f.shown.size() == ApFeed::AT_ONCE && f.shown[0].text == "89", "then the next come");
    f.step(1000 + 4 * ApFeed::SHOWN_MS); f.step(1000 + 9 * ApFeed::SHOWN_MS); f.step(1000 + 20 * ApFeed::SHOWN_MS); f.step(1000 + 30 * ApFeed::SHOWN_MS); check(f.shown.empty() && f.waiting.empty(), "and the screen is clear");

    ApFeed v; v.opened(); put(v, "HELLO\t2\n" + track); check(v.refused && v.tracker.sections.empty(), "another version is refused"); v.opened(); put(v, "HELLO\t1\n"); check(!v.refused, "until a fitting one comes");
    put(v, std::string(100000, 'x') + "\nSTATUS\tok\n"); check(v.status == "ok", "an endless line is left out, the next one counts");
    std::string big = "TRACKER\n"; for (int s = 0; s < 100; s++) { big += "SECTION\ts\t\n"; for (int i = 0; i < 130; i++) big += "CHECK\t1\tc\n"; } put(v, big + "END\n");
    size_t n = 0; for (auto& s : v.tracker.sections) n += s.checks.size(); check(v.tracker.sections.size() == 40 && n == 4000, "a giant tracker is cut");
    ApTracker t; t.sections = {{"a", "", std::vector<ApCheck>(61)}, {"b", "", {}}, {"c", "", std::vector<ApCheck>(60)}}; t.items.resize(1); const auto p = ap_pages(t);
    check(p.size() == 5 && p[2].from == 60 && p[3].section == 2 && p[4].kind == ApPage::Items && ap_pages({}).size() == 1, "pages");
    srand(5); for (int k = 0; k < 20000; k++) { std::string s; for (int i = rand() % 60; i--; ) s += "HELOSTAUMGRCKN\t\t\n\n1\x03"[rand() % 21]; put(v, s); if (k % 7 == 0) v.closed(), v.opened(); if (k % 5 == 0) put(v, "HELLO\t1\n"); v.step(k * 100); } check(true, "noise does no harm");
    printf("%s\n", fails ? "FAILED" : "all passed"); return fails != 0;
}
