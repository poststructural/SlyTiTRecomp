#include "ap_world.h"
#include "ap_feed.h"
#include <algorithm>
#include <bit>
#include <cctype>
#include <cstring>

const char AP_GAME[] = "Sly Cooper: Thieves in Time";
namespace {
#include "ap_catalog.inc"

/* Where things are: the world's save-layout.md. One block of 4,056 bytes is the whole save. Seed, received items and purchases are kept
 * in its unused end, so they always belong to the save that is loaded: an older save gets the later items again. */
constexpr uint32_t GAME = 0xF65CA0, PLAYER = 0x1078, SIZE = 0xFD8;          /* game object, in it the current character (0 in the hideout), save size */
constexpr uint32_t COINS = 0x20, EPISODE = 0x24, HIDEOUT = 0x28, BOTTLES = 0x34, TREASURES = 0x7C, STATES = 0x1A0, JOBS = 0x1D0, SHOP = 0xF6C;
constexpr uint32_t MAX_COINS = 99999, JOB_MANAGER = 0xF64C20, CHAPTER_SIZE = 0x35C, IN_STORY = 0x33C, ABILITIES = 0xAC9AB4, CHARACTER = 0x00B142A8;
constexpr uint8_t OPEN = 1, DONE = 2, NO_STAGE = 0xFF, SALE = 1, OWNED = 2, NEW = 4; constexpr int ABILITY_COUNT = 107, BOTTLES_IN_CHAPTER = 30;
constexpr int TAG_AT = 0xFA8, TAG_SIZE = 43, ITEMS = 0, PURCHASES = 1; constexpr char MAGIC[] = "AP41";

uint32_t be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
uint16_t be16(const uint8_t* p) { return uint16_t(p[0] << 8 | p[1]); }
struct Tag {
    uint8_t magic[4], seed[8]; uint16_t received, shows; uint64_t bought, owned; uint8_t parts[5]; uint64_t finished;       /* finished: 6 bytes */
    void read(const uint8_t* p)
    {
        auto big = [&](int n) { uint64_t v = 0; while (n--) v = v << 8 | *p++; return v; };
        memcpy(magic, p, 4); memcpy(seed, p + 4, 8); p += 12; received = (uint16_t)big(2); shows = (uint16_t)big(2); bought = big(8); owned = big(8); memcpy(parts, p, 5); p += 5; finished = big(6);
    }
    void write(ApMemory& m, uint32_t at) const
    {
        uint8_t b[TAG_SIZE], *p = b; auto big = [&](uint64_t v, int n) { while (n--) *p++ = uint8_t(v >> 8 * n); };
        memcpy(p, magic, 4); memcpy(p + 4, seed, 8); p += 12; big(received, 2); big(shows, 2); big(bought, 8); big(owned, 8); memcpy(p, parts, 5); p += 5; big(finished, 6); m.write(at, b, TAG_SIZE);
    }
};
std::string job_check(const ApChapter& c, const ApJob& j) { return std::string(c.name) + " - " + j.name; }
std::string treasure_check(const ApChapter& c, const char* t) { return std::string(c.name) + " - Treasure: " + t; }
std::string safe_check(const ApChapter& c) { return std::string(c.name) + " - Safe"; }
std::string bottles_check(const ApChapter& c, int n) { return std::string(c.name) + " - " + std::to_string(n) + " Clue Bottles"; }
std::string bottle_check(const ApChapter& c, int n) { return std::string(c.name) + " - Clue Bottle " + std::to_string(n); }
const ApChapter* chapter_of(const std::string& id) { for (auto& c : CHAPTERS) if (id == c.id) return &c; return nullptr; }
}
struct ApWorld::Save { uint32_t at; uint8_t b[SIZE]; Tag tag; };

std::string ap_thiefnet(int i) { return std::string("ThiefNet - ") + UPGRADES[i].name; }
int ap_upgrades() { return (int)UPGRADES.size(); }
uint32_t ap_text_hash(const std::string& s) { uint32_t v = 0; for (unsigned char c : s) v = v * 31 + (uint32_t)toupper(c); return v; }
void ap_sha256(const std::string& s, uint8_t out[32])
{
    static const uint32_t K[64] = {
        0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
        0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
        0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
        0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
    uint32_t h[8] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    std::string t = s; t += '\x80'; while (t.size() % 64 != 56) t += '\0'; for (int i = 7; i >= 0; i--) t += char(uint64_t(s.size()) * 8 >> 8 * i);
    for (size_t at = 0; at < t.size(); at += 64) {
        uint32_t w[64], v[8]; for (int i = 0; i < 16; i++) w[i] = be32((const uint8_t*)t.data() + at + 4 * i);
        for (int i = 16; i < 64; i++) w[i] = w[i - 16] + (std::rotr(w[i - 15], 7) ^ std::rotr(w[i - 15], 18) ^ w[i - 15] >> 3) + w[i - 7] + (std::rotr(w[i - 2], 17) ^ std::rotr(w[i - 2], 19) ^ w[i - 2] >> 10);
        memcpy(v, h, sizeof v);
        for (int i = 0; i < 64; i++) {
            const uint32_t a = v[7] + (std::rotr(v[4], 6) ^ std::rotr(v[4], 11) ^ std::rotr(v[4], 25)) + ((v[4] & v[5]) ^ (~v[4] & v[6])) + K[i] + w[i], b = (std::rotr(v[0], 2) ^ std::rotr(v[0], 13) ^ std::rotr(v[0], 22)) + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
            memmove(v + 1, v, 7 * sizeof *v); v[4] += a; v[0] = a + b;
        }
        for (int i = 0; i < 8; i++) h[i] += v[i];
    }
    for (int i = 0; i < 32; i++) out[i] = uint8_t(h[i / 4] >> (24 - 8 * (i % 4)));
}

bool ApSlot::read(const Json& j, std::string& why)
{
    *this = {}; const int version = j["version"].i32();
    if (version != 1 && version != 2) { why = "This seed was made with another version of the Sly 4 world than this game knows (" + std::string(CATALOG_VERSION) + "). Update the game."; return false; }
    finales_needed = j["finales_needed"].i32(5); bottles_every = j["bottles_every"].i32(); whole = j["chapter_items"].str() == "whole_chapters"; epilogue = j["goal"].str() != "finales";
    starting_chapter = j["starting_chapter"].str();
    for (auto& v : j["thiefnet"].a) if (const int i = v.i32(-1); i >= 0 && i < ap_upgrades()) thiefnet.insert(i);
    for (auto& v : j["skipped_jobs"].a) skipped.insert(v.str());
    if (!chapter_of(starting_chapter)) { why = "This seed can't be read. Update the game."; return false; }
    return true;
}

/* The save in use; false when no game is loaded. */
bool ApWorld::load(Save& s)
{
    const uint32_t game = m.u32(GAME); if (!game) return false;
    s.at = game + 0x50 + m.u8(game + 0x1070) * SIZE; m.read(s.at, s.b, SIZE); s.tag.read(s.b + TAG_AT);
    return be32(s.b + EPISODE) != 0;
}
bool ApWorld::bind(const std::string& seed, int team, int number, const ApSlot& given, std::string& why)
{
    uint8_t h[32]; ap_sha256(seed + "/" + std::to_string(team) + "/" + std::to_string(number), h); memcpy(own, h, 8); slot = given;
    Save s;
    if (!load(s)) { why = "Waiting for a save: start a new game, or load this seed's save."; return false; }
    if (!memcmp(s.tag.magic, MAGIC, 4)) { why = "This save belongs to another seed or player. Load the right one, or start a new game."; return !memcmp(s.tag.seed, own, 8); }
    bool fresh = true;
    for (int i = 0; i < TAG_SIZE; i++) fresh &= !s.b[TAG_AT + i];
    for (int i = 0; i < 42; i++) fresh &= s.b[JOBS + i] != DONE;
    for (uint32_t i = BOTTLES; i < TREASURES + 16; i++) fresh &= !s.b[i];
    for (int i = 0; i < ap_upgrades(); i++) fresh &= !(s.b[SHOP + i] & OWNED);
    if (!fresh) { why = "This save has progress from outside this seed, so it is left alone. Start a new game for the seed."; return false; }
    start(s); return true;
}
/* Turn a new game into the start of this seed: prologue done, first chapter chosen. */
void ApWorld::start(const Save& s)
{
    m.w16(s.at + STATES, uint16_t((be16(s.b + STATES) & ~0x18) | DONE << 3)); m.w8(s.at + STATES + 2, 1); m.w8(s.at + JOBS + PROLOGUE.jobs[0].index, DONE);
    leave_paris(s.at);
    Tag t{}; memcpy(t.magic, MAGIC, 4); memcpy(t.seed, own, 8); t.shows = ITEMS; t.write(m, s.at + TAG_AT);
}
void ApWorld::leave_paris(uint32_t at) { m.w32(at + EPISODE, ap_text_hash(slot.starting_chapter)); m.w32(at + HIDEOUT, ap_text_hash(slot.starting_chapter + " Hideout")); }

int ApWorld::running_job(uint64_t now)
{
    const uint32_t manager = m.u32(JOB_MANAGER), job = manager ? m.u32(manager + 0x28) : 0;
    if (job) { last_job = m.u8(job + 0x1F6); job_seen = now; }
    else if (now - job_seen > 3000) last_job = -1;          /* long enough to see it finish, too short to quit it and start another */
    return job ? last_job : -1;
}
ApProgress ApWorld::poll(uint64_t now)
{
    Save s; if (!load(s) || memcmp(s.tag.magic, MAGIC, 4) || memcmp(s.tag.seed, own, 8)) return {};
    Tag t = s.tag;
    if (be32(s.b + EPISODE) == ap_text_hash(PROLOGUE.id)) leave_paris(s.at);        /* the game writes Paris again while it loads the prologue */
    const uint32_t player = m.u32(m.u32(GAME) + PLAYER);

    /* The shop bytes show purchases in the hideout and items in a level. Which one is kept in the save itself, so a byte that says
     * "bought" without a reason is a purchase, also one made without a connection. */
    for (int i : slot.thiefnet) if ((s.b[SHOP + i] & OWNED) && (t.shows == PURCHASES || !(t.owned >> i & 1))) t.bought |= 1ull << i;
    const int running = running_job(now);
    Changes writes; const auto done = jobs(s, t.parts, t.finished, writes);
    for (int i = 0; i < ap_upgrades(); i++) {
        const bool check = slot.thiefnet.count(i) != 0, for_sale = check && done.count(UPGRADES[i].after_job); bool have = t.owned >> i & 1;
        if (!player && check) have = (t.bought >> i & 1) || server_has.count(ap_thiefnet(i));
        const uint8_t was = s.b[SHOP + i], v = have ? SALE | OWNED : for_sale ? uint8_t(SALE | (was & NEW)) : 0;
        if (v != was) writes.push_back({int(SHOP) + i, v});
    }
    if (player) { t.shows = ITEMS; t.write(m, s.at + TAG_AT); }
    for (auto& c : writes) if (m.u8(s.at + c.offset) == s.b[c.offset]) m.w8(s.at + c.offset, c.value);      /* the game may have changed it since; then the next look decides */
    if (!player) { t.shows = PURCHASES; t.write(m, s.at + TAG_AT); }
    point_story(s, writes, player != 0, running >= 0);
    if (player) set_abilities(player, t.owned);

    ApProgress p;
    for (auto& c : CHAPTERS) {
        for (auto& j : c.jobs) if (done.count(j.id)) p.checked.insert(job_check(c, j));
        const uint16_t treasures = be16(s.b + TREASURES + 2 * c.episode);
        for (size_t i = 0; i < c.treasures.size(); i++) if (treasures >> i & 1) p.checked.insert(treasure_check(c, c.treasures[i]));
        if ((s.b[STATES + 4 * c.episode + 1] & 7) == 3) p.checked.insert(safe_check(c));
        const uint32_t bottles = be32(s.b + BOTTLES + 4 * c.episode); const int every = slot.bottles_every;
        if (every == 1) {       /* a bit for each bottle; one past the thirtieth, never seen, stands for the first that is not found */
            int more = std::popcount(bottles >> BOTTLES_IN_CHAPTER);
            for (int i = 0; i < BOTTLES_IN_CHAPTER; i++) if ((bottles >> i & 1) || more-- > 0) p.checked.insert(bottle_check(c, i + 1));
        } else if (every) for (int n = 5; n <= 30 && n <= std::popcount(bottles); n += 5) p.checked.insert(bottles_check(c, n));
    }
    for (int i = 0; i < ap_upgrades(); i++) if (t.bought >> i & 1) p.checked.insert(ap_thiefnet(i));
    p.goal = enough && (!slot.epilogue || done.count(EPILOGUE.jobs[0].id)); return p;
}
/* Which jobs are done, and the bytes to change so that only the chapters received are open. A job counts as finished only in the chapter
 * being played; one the game marked done elsewhere is put back. */
std::set<std::string> ApWorld::jobs(const Save& s, const uint8_t parts[5], uint64_t& known, Changes& writes)
{
    const uint32_t episode = be32(s.b + EPISODE); std::set<std::string> done; int finales = 0;
    auto write = [&](const ApChapter& c, int part) {
        const bool here = ap_text_hash(c.id) == episode; std::set<std::string> finished;
        for (auto& j : c.jobs) if (s.b[JOBS + j.index] == DONE && (here || j.index == last_job || (known >> j.index & 1))) { finished.insert(j.id); }
        for (auto& j : c.jobs) if (finished.count(j.id)) known |= 1ull << j.index;
        for (auto& j : c.jobs) {                        /* a skipped job counts as done once the game would offer it */
            if (!slot.skipped.count(j.id) || j.part > part) continue;
            bool offered = true; for (auto& k : c.jobs) if (k.stage < j.stage && !finished.count(k.id)) offered = false;
            if (offered) finished.insert(j.id);
        }
        int stage = c.jobs.back().stage + 1; for (auto& j : c.jobs) if (!finished.count(j.id)) stage = std::min(stage, j.stage);
        bool waiting = false;
        for (auto& j : c.jobs) {
            const bool open = j.stage == stage && j.part <= part; waiting |= open;
            const uint8_t v = finished.count(j.id) ? DONE : open ? OPEN : 0;
            if (s.b[JOBS + j.index] != v) writes.push_back({int(JOBS) + j.index, v});
        }
        const int state = STATES + 4 * c.episode; const bool all = finished.size() == c.jobs.size();
        const uint8_t v = uint8_t((s.b[state + 1] & ~0x18) | (all ? DONE : part ? OPEN : 0) << 3); if (s.b[state + 1] != v) writes.push_back({state + 1, v});
        const uint8_t shown = !all && !waiting ? NO_STAGE : (uint8_t)stage;     /* else the hideout announces the next job although it is closed */
        if (s.b[state + 2] != shown) writes.push_back({state + 2, shown});
        done.insert(finished.begin(), finished.end()); return finished.count(c.jobs.back().id) != 0;
    };
    for (size_t i = 0; i < CHAPTERS.size(); i++) finales += write(CHAPTERS[i], slot.whole && parts[i] ? 3 : parts[i]);
    enough = finales >= slot.finales_needed; write(EPILOGUE, enough && slot.epilogue ? 3 : 0); done.insert(PROLOGUE.jobs[0].id); return done;
}
/* The game takes its place in the story from one flag in each chapter.
 * - The hideout shows the characters of the last open chapter with the flag, as its last open job wants them. So flag only the current
 *   chapter, or the prologue (Sly, Bentley and Murray) if no job is waiting here.
 * - A job that starts in a chapter with the flag marks every job of all earlier chapters done. So clear it in a level.
 * - A job with no flag in any later chapter is the end of the story. So set those in a level. */
void ApWorld::point_story(const Save& s, const Changes& writes, bool level, bool running)
{
    std::vector<const ApChapter*> story{&PROLOGUE}; for (auto& c : CHAPTERS) story.push_back(&c); story.push_back(&EPILOGUE);
    const uint32_t manager = m.u32(JOB_MANAGER), table = manager ? m.u32(manager + 0x14) : 0; if (!table || m.u32(manager + 0x18) < story.size()) return;
    const uint32_t episode = be32(s.b + EPISODE); size_t current = 0; while (current < story.size() && ap_text_hash(story[current]->id) != episode) current++; if (current == story.size()) current = 0;
    bool waiting = false;
    for (auto& j : story[current]->jobs) { uint8_t v = s.b[JOBS + j.index]; for (auto& c : writes) if (c.offset == int(JOBS) + j.index) v = c.value; waiting |= v == OPEN; }
    const size_t here = waiting && story[current] != &EPILOGUE ? current : 0;
    for (size_t i = 0; i < story.size(); i++) {
        const uint32_t flag = table + CHAPTER_SIZE * (uint32_t)i + IN_STORY; const uint8_t v = level || running ? i > current : i == here; if (m.u8(flag) != v) m.w8(flag, v);
    }
}
/* The game reads the shop bytes only when it makes a character, so also set them on the current one. */
void ApWorld::set_abilities(uint32_t player, uint64_t owned)
{
    if (m.u32(player) != CHARACTER) return;
    if (abilities.empty()) {
        std::map<uint32_t, int> table; for (int i = 0; i < ABILITY_COUNT; i++) table[m.u32(ABILITIES + 0x1C * i + 8)] = i;
        for (auto& u : UPGRADES) { const auto f = table.find(ap_text_hash(u.ability)); abilities.push_back(f == table.end() ? -1 : f->second); }
    }
    const uint32_t name = m.u32(m.u32(player + 0xD8) + 0xC0); uint8_t bits[ABILITY_COUNT]; m.read(player + 0x290, bits, ABILITY_COUNT);
    for (int i = 0; i < ap_upgrades(); i++) {
        const int at = abilities[i]; if (at < 0 || ap_text_hash(UPGRADES[i].character) != name) continue;
        const uint8_t v = uint8_t((bits[at] & 0x7F) | (owned >> i & 1) << 7); if (v != bits[at]) m.w8(player + 0x290 + at, v);
    }
}

int ApWorld::received() { Save s; return load(s) ? s.tag.received : 0; }
bool ApWorld::deliver(int index, const std::string& item)
{
    Save s; if (!load(s)) return false;
    Tag t = s.tag; if (memcmp(t.magic, MAGIC, 4) || memcmp(t.seed, own, 8) || t.received != index) return false;
    uint32_t coins = 0;
    if (const size_t n = item.find(" Coins"); n != std::string::npos && n + 6 == item.size()) coins = (uint32_t)strtoul(item.c_str(), nullptr, 10);
    for (int i = 0; i < ap_upgrades(); i++) if (item == UPGRADES[i].name) t.owned |= 1ull << i;
    for (size_t i = 0; i < CHAPTERS.size(); i++) if (item == CHAPTERS[i].name || item == std::string("Progressive ") + CHAPTERS[i].name) t.parts[i] = (uint8_t)std::min(t.parts[i] + 1, 3);
    t.received++; t.write(m, s.at + TAG_AT);
    if (coins) m.w32(s.at + COINS, std::min(m.u32(s.at + COINS) + coins, MAX_COINS));
    return true;
}

std::vector<std::string> ap_tracker(const ApSlot& s, const std::set<std::string>& found, const std::set<std::string>& missing, const std::map<std::string, int>& received, const std::map<std::string, std::string>& shelf)
{
    const auto have = [&](const std::string& item) { const auto f = received.find(item); return f == received.end() ? 0 : f->second; };
    std::vector<int> parts; int finales = 0; std::vector<std::string> lines{"TRACKER"}, later, todo; std::vector<std::pair<std::string, int>> now;
    for (auto& c : CHAPTERS) { const int last = c.jobs.back().part, n = have(s.whole ? c.name : std::string("Progressive ") + c.name); parts.push_back(s.whole && n ? last : std::min(n, last)); finales += (int)found.count(job_check(c, c.jobs.back())); }
    lines.push_back("NOTE\tGoal: finish " + std::to_string(s.finales_needed) + (s.finales_needed == 1 ? " chapter" : " chapters") + (s.epilogue ? ", then the Paris epilogue" : "") + ". Finished so far: " + std::to_string(finales) + ".");
    const auto check = [&](const std::string& name, const std::string& label, bool open) {
        const bool is = found.count(name) != 0; if (!is && !missing.count(name)) return;
        if (open && !is) now.back().second++;
        later.push_back("CHECK\t" + std::to_string(is ? AP_FOUND : open ? AP_OPEN : AP_LOCKED) + "\t" + label);
    };
    for (size_t i = 0; i < CHAPTERS.size(); i++) {
        const auto& c = CHAPTERS[i]; const int last = c.jobs.back().part, n = parts[i]; now.push_back({c.name, 0});
        later.push_back("SECTION\t" + std::string(c.name) + "\t" + (!n ? "Locked" : s.whole || n == last ? "Open" : "Part " + std::to_string(n) + " of " + std::to_string(last)));
        for (auto& j : c.jobs) check(job_check(c, j), j.name, n >= j.part);
        check(safe_check(c), "Safe", n == last);
        for (int k = 5; k <= 30; k += 5) check(bottles_check(c, k), std::to_string(k) + " Clue Bottles", n == last);
        for (int k = 1; k <= BOTTLES_IN_CHAPTER; k++) check(bottle_check(c, k), "Clue Bottle " + std::to_string(k), n == last);
        for (auto* t : c.treasures) check(treasure_check(c, t), t, n == last);
    }
    now.push_back({"ThiefNet", 0}); later.push_back("SECTION\tThiefNet\t");
    for (int i = 0; i < ap_upgrades(); i++) {
        bool open = !strcmp(UPGRADES[i].after_job, PROLOGUE.jobs[0].id);
        for (size_t c = 0; c < CHAPTERS.size(); c++) for (auto& j : CHAPTERS[c].jobs) if (!strcmp(UPGRADES[i].after_job, j.id)) open = parts[c] >= j.part;
        const std::string name = ap_thiefnet(i); std::string label = UPGRADES[i].name; const auto on = shelf.find(name);
        if (on != shelf.end() && (open || found.count(name))) label += " - " + on->second;      /* what isn't on sale yet stays a surprise */
        check(name, label, open);
    }
    if (s.epilogue && finales >= s.finales_needed) todo.push_back("the Paris epilogue");
    for (auto& [place, n] : now) if (n) todo.push_back(std::to_string(n) + " in " + place);
    std::string list; for (auto& t : todo) list += (list.empty() ? "" : ", ") + t;
    lines.push_back(todo.empty() ? "NOTE\tNothing to do until someone sends you something." : "NOTE\tYou can do now: " + list + ".");
    lines.insert(lines.end(), later.begin(), later.end());
    const auto item = [&](const std::string& name, ApColour c) { if (const int n = have(name)) lines.push_back("ITEM\t" + std::to_string(n) + "\t" + std::to_string(c) + "\t" + name); };
    for (const char* kind : {"Progressive ", ""}) for (auto& c : CHAPTERS) item(kind + std::string(c.name), AP_PROGRESSION);
    for (auto& u : UPGRADES) item(u.name, AP_USEFUL);
    for (const char* c : {"50 Coins", "100 Coins", "250 Coins", "500 Coins"}) item(c, AP_FILLER);
    lines.push_back("END"); return lines;
}
