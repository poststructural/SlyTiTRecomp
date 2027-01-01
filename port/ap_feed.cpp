#include "ap_feed.h"
#include <cstdlib>

namespace {
/* fields are parted by tabs; of the other bytes below the space only the colours stay */
std::vector<std::string> fields(const std::string& l)
{
    std::vector<std::string> f(1);
    for (char c : l) { if (c == '\t') f.emplace_back(); else if ((unsigned char)c >= ' ' || (c >= AP_PLAIN && c < AP_COLOURS)) f.back() += c; }
    return f;
}
int number(const std::string& s, int lowest, int highest) { const long n = strtol(s.c_str(), nullptr, 10); return n < lowest ? lowest : n > highest ? highest : (int)n; }
constexpr size_t MOST_SECTIONS = 40, MOST_ENTRIES = 4000, MOST_NOTES = 4;
}

std::vector<ApPage> ap_pages(const ApTracker& t)
{
    std::vector<ApPage> p{{ApPage::Overview, 0, 0}};
    for (size_t s = 0; s < t.sections.size(); s++) for (size_t i = 0; i < t.sections[s].checks.size(); i += AP_PAGE_ENTRIES) p.push_back({ApPage::Checks, (int)s, i});
    for (size_t i = 0; i < t.items.size(); i += AP_PAGE_ENTRIES) p.push_back({ApPage::Items, 0, i});
    return p;
}

void ApFeed::opened(bool is_own) { client = true; own = is_own; refused = greeted = building = too_long = false; part.clear(); status.clear(); version++; }
void ApFeed::closed()
{
    if (!client) return;
    if (greeted && !own) say(std::string(1, AP_TRAP) + "The Sly 4 Client has closed." + (char)AP_PLAIN + " Open and connect it again before you play on.");
    client = own = false; part.clear(); status.clear(); version++;
}
void ApFeed::say(const std::string& text)
{
    if (show == ApShow::Off || show == ApShow::Tracker || text.empty()) return;
    if (waiting.size() >= WAITING) { waiting.pop_front(); skipped++; }      /* the newest count; the tracker lists every item */
    waiting.push_back(text);
}
void ApFeed::bytes(const char* p, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        if (p[i] == '\n') { if (!too_long) line(part); part.clear(); too_long = false; }
        else if (part.size() >= LINE) too_long = true;
        else part += p[i];
    }
}
void ApFeed::line(const std::string& l)
{
    const auto f = fields(l); const std::string& what = f[0];
    if (what == "HELLO" && f.size() > 1) { greeted = f[1] == "1"; refused = !greeted; version++; if (refused) say("This Sly 4 Client does not fit this version of the game."); return; }
    if (!greeted) return;
    if (what == "STATUS" && f.size() > 1) { if (f[1] != status) { status = f[1]; version++; say(status); } }
    else if (what == "MESSAGE" && f.size() > 2) { if (show != ApShow::Mine || f[1] != "other") say(f[2]); }
    else if (what == "TRACKER") { next = {}; entries = 0; building = true; }
    else if (!building) return;                         /* a word of a later version */
    else if (what == "NOTE" && f.size() > 1) { if (next.notes.size() < MOST_NOTES) next.notes.push_back(f[1]); }
    else if (what == "SECTION" && f.size() > 2) { if (next.sections.size() < MOST_SECTIONS) next.sections.push_back({f[1], f[2], {}}); }
    else if (what == "CHECK" && f.size() > 2) { if (!next.sections.empty() && entries++ < MOST_ENTRIES) next.sections.back().checks.push_back({number(f[1], AP_LOCKED, AP_FOUND), f[2]}); }
    else if (what == "ITEM" && f.size() > 3) { if (entries++ < MOST_ENTRIES) next.items.push_back({number(f[1], 1, 99999), f[3], number(f[2], AP_PLAIN, AP_TRAP)}); }
    else if (what == "END") { tracker = std::move(next); next = {}; building = false; version++; }
}
void ApFeed::step(uint64_t now)
{
    while (!shown.empty() && now - shown.front().since >= SHOWN_MS) shown.erase(shown.begin());
    while (shown.size() < AT_ONCE && (skipped || !waiting.empty())) {
        std::string t;
        if (skipped) { t = std::to_string(skipped) + (skipped == 1 ? " earlier message was" : " earlier messages were") + " left out. Your items are in the tracker."; skipped = 0; }
        else { t = waiting.front(); waiting.pop_front(); }
        shown.push_back({++ids, now, t});
    }
}
