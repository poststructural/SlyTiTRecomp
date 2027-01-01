#pragma once
/* The Archipelago world's rules inside the running game: which jobs are open, what the shop shows, which checks the save holds, and the
 * items put into it. The same as connection.py and the tracker of the world's own client (sly4.apworld 0.3.1), so a seed can go from
 * one to the other at any time. No Windows calls: port/tests/ap_world_test.cpp plays it against a made-up memory. */
#include "ap_json.h"
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

struct ApJob { const char *id, *name; int index, stage, part; };
struct ApChapter { const char *id, *name; int episode; std::vector<ApJob> jobs; std::vector<const char*> treasures; };
struct ApUpgrade { const char *name, *character, *after_job, *ability; };

struct ApGameLost {};                                       /* thrown when the game's memory can't be reached */
struct ApMemory {                                           /* the PS3's addresses; numbers are big-endian there */
    virtual ~ApMemory() = default;
    virtual void read(uint32_t at, void* to, uint32_t n) = 0;
    virtual void write(uint32_t at, const void* from, uint32_t n) = 0;
    uint8_t u8(uint32_t at) { uint8_t b; read(at, &b, 1); return b; }
    uint32_t u32(uint32_t at) { uint8_t b[4]; read(at, b, 4); return (uint32_t)b[0] << 24 | b[1] << 16 | b[2] << 8 | b[3]; }
    void w8(uint32_t at, uint8_t v) { write(at, &v, 1); }
    void w16(uint32_t at, uint16_t v) { const uint8_t b[2] = {uint8_t(v >> 8), uint8_t(v)}; write(at, b, 2); }
    void w32(uint32_t at, uint32_t v) { const uint8_t b[4] = {uint8_t(v >> 24), uint8_t(v >> 16), uint8_t(v >> 8), uint8_t(v)}; write(at, b, 4); }
};

/* The seed's own choices, as the server sends them (slot_data). */
struct ApSlot {
    int finales_needed = 5, bottles_every = 0; bool whole = false, epilogue = true; std::string starting_chapter; std::set<int> thiefnet; std::set<std::string> skipped;
    bool read(const Json& j, std::string& why);
};
struct ApProgress { std::set<std::string> checked; bool goal = false; };

class ApWorld {
public:
    explicit ApWorld(ApMemory& memory) : m(memory) {}
    bool bind(const std::string& seed, int team, int slot, const ApSlot& s, std::string& why);      /* each time: does the loaded save belong to the seed? Takes a new game for it */
    ApProgress poll(uint64_t now_ms);
    int received();                                                         /* items the loaded save has had */
    bool deliver(int index, const std::string& item);
    std::set<std::string> server_has;                                       /* checks the server knows of: for the shop */
private:
    ApMemory& m; ApSlot slot; uint8_t own[8]{}; bool enough = false; int last_job = -1; uint64_t job_seen = 0; std::vector<int> abilities;
    struct Save; struct Change { int offset; uint8_t value; }; typedef std::vector<Change> Changes;
    bool load(Save& s);
    void start(const Save& s);
    void leave_paris(uint32_t at);
    int running_job(uint64_t now);
    std::set<std::string> jobs(const Save& s, const uint8_t parts[5], uint64_t& known, Changes& writes);
    void point_story(const Save& s, const Changes& writes, bool level, bool running);
    void set_abilities(uint32_t player, uint64_t owned);
};

enum class ApKind { Progression = 1, Useful = 2, Trap = 4, Filler = 0 };
std::string ap_thiefnet(int i);                                             /* the check's name */
int ap_upgrades();
/* The tracker as the lines of docs/archipelago.md, without line ends. `shelf`: what ThiefNet's checks hold. */
std::vector<std::string> ap_tracker(const ApSlot& s, const std::set<std::string>& found, const std::set<std::string>& missing,
                                    const std::map<std::string, int>& received, const std::map<std::string, std::string>& shelf);
extern const char AP_GAME[];
uint32_t ap_text_hash(const std::string& s);
void ap_sha256(const std::string& s, uint8_t out[32]);
