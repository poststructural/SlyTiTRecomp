#include "ap_session.h"
#include "ap_feed.h"
#include <cstdio>

namespace {
std::string clean(const std::string& s) { std::string o = s; for (char& c : o) if ((unsigned char)c < ' ') c = ' '; return o; }
std::string colour(int c) { return std::string(1, (char)c); }
std::string item_colour(int flags) { return colour(flags & 1 ? AP_PROGRESSION : flags & 2 ? AP_USEFUL : flags & 4 ? AP_TRAP : AP_FILLER); }
const std::string PLAIN = colour(AP_PLAIN), YOU = colour(AP_ME) + "You" + PLAIN;
std::string number_name(const char* what, int64_t id) { return std::string(what) + " " + std::to_string(id); }
}

bool ap_address(std::string t, ApAddress& to)
{
    to = {}; while (!t.empty() && t.back() == ' ') t.pop_back(); while (!t.empty() && t[0] == ' ') t.erase(0, 1);
    if (const size_t n = t.find("://"); n != std::string::npos) {
        const std::string how = t.substr(0, n); t.erase(0, n + 3);
        if (how == "ws") to.how = ApAddress::Plain; else if (how == "wss") to.how = ApAddress::Secure; else if (how != "archipelago") return false;
    }
    if (const size_t n = t.find('/'); n != std::string::npos) { to.path = t.substr(n); t.erase(n); }
    if (const size_t n = t.rfind('@'); n != std::string::npos) { to.name = t.substr(0, n); t.erase(0, n + 1); if (const size_t c = to.name.find(':'); c != std::string::npos) { to.password = to.name.substr(c + 1); to.name.erase(c); } }
    if (const size_t n = t.rfind(':'); n != std::string::npos) {
        const std::string p = t.substr(n + 1); if (p.empty() || p.size() > 5 || p.find_first_not_of("0123456789") != std::string::npos) return false;
        to.port = atoi(p.c_str()); t.erase(n);
    }
    to.host = t; return !t.empty() && to.port > 0 && to.port < 65536 && t.find_first_of(" :?#\\\"") == std::string::npos;
}
void ApSession::send(Json message) { if (socket) socket->send(Json::list().add(std::move(message)).text()); }
void ApSession::status(const std::string& s) { if (s == said) return; said = s; show("STATUS\t" + clean(s)); }

void ApSession::begin(std::unique_ptr<ApSocket> s, const std::string& name, const std::string& pass)
{
    socket = std::move(s); me = name; password = pass; now = Joining; reason.clear();
}
void ApSession::end() { socket.reset(); if (now != Refused) now = Out; }
void ApSession::take() { std::string t; while (socket && socket->take(t)) { Json j; if (!Json::read(t, j)) { fprintf(stderr, "[archipelago] a message that can't be read\n"); continue; } for (auto& m : j.a) one(m); } }

void ApSession::learn(const std::string& game, const Json& data)
{
    Names n; const Json &i = data["item_name_to_id"], &l = data["location_name_to_id"];
    for (size_t k = 0; k < i.keys.size(); k++) n.items[i.a[k].i64()] = i.keys[k];
    for (size_t k = 0; k < l.keys.size(); k++) { n.places[l.a[k].i64()] = l.keys[k]; if (game == AP_GAME) n.place_ids[l.keys[k]] = l.a[k].i64(); }
    names[game] = std::move(n);
}
void ApSession::people(const Json& list) { for (auto& p : list.a) if (p["team"].i32() == team) players[p["slot"].i32()].alias = p["alias"].str(); }

void ApSession::one(const Json& m)
{
    const std::string& cmd = m["cmd"].str();
    if (cmd == "RoomInfo") {
        seed = m["seed_name"].str(); const Json& s = m["datapackage_checksums"]; sums.clear();
        for (size_t i = 0; i < s.keys.size(); i++) sums[s.keys[i]] = s.a[i].str();
        for (auto& [game, sum] : sums) {
            std::string text; Json kept;
            if (names_kept && names_kept(game, sum, text) && Json::read(text, kept)) { learn(game, kept); continue; }
            send(Json::object({{"cmd", "GetDataPackage"}, {"games", Json::list().add(game)}}));
        }
        send(Json::object({{"cmd", "Connect"}, {"password", password}, {"name", me}, {"game", AP_GAME}, {"uuid", "sly4recomp"}, {"tags", Json::list().add("AP")}, {"items_handling", 7}, {"slot_data", true},
                           {"version", Json::object({{"major", 0}, {"minor", 6}, {"build", 8}, {"class", "Version"}})}}));
    } else if (cmd == "DataPackage") {
        const Json& g = m["data"]["games"];
        for (size_t i = 0; i < g.keys.size(); i++) { learn(g.keys[i], g.a[i]); if (keep_names && sums.count(g.keys[i])) keep_names(g.keys[i], sums[g.keys[i]], g.a[i].text()); }
    } else if (cmd == "ConnectionRefused") {
        const auto& e = m["errors"]; const std::string first = e.a.empty() ? "" : e.a[0].str(); now = Refused;
        reason = first == "InvalidSlot" ? "This room has no player called \"" + me + "\". Check the name in your options file."
               : first == "InvalidGame" ? "\"" + me + "\" plays another game in this room."
               : first == "InvalidPassword" ? password.empty() ? "This room needs a password." : "The password is not right."
               : first == "IncompatibleVersion" ? "The server is too new or too old for this version of the game." : "The server said no: " + clean(first);
    } else if (cmd == "Connected") {
        ApSlot s; if (!s.read(m["slot_data"], reason)) { now = Refused; return; }
        slot = s; known = true; now = In; team = m["team"].i32(); number = m["slot"].i32(); sent.clear(); missing.clear(); checked.clear(); goal_sent = looked = false; items.clear(); held.clear(); tracker.clear(); refusal.clear(); players.clear();
        const Json& info = m["slot_info"]; for (size_t i = 0; i < info.keys.size(); i++) players[atoi(info.keys[i].c_str())] = {info.a[i]["name"].str(), info.a[i]["game"].str()};
        people(m["players"]);
        for (auto& v : m["missing_locations"].a) missing.insert(v.i64());
        for (auto& v : m["checked_locations"].a) checked.insert(v.i64());
    } else if (cmd == "ReceivedItems") {
        const size_t index = (size_t)m["index"].i32(); if (!index) items.clear();
        if (index != items.size()) { send(Json::object({{"cmd", "Sync"}})); return; }       /* some are missing: all of them once more */
        for (auto& i : m["items"].a) items.push_back({i["item"].i64(), i["player"].i32(), i["flags"].i32()});
    } else if (cmd == "RoomUpdate") {
        if (m.has("players")) people(m["players"]);
        for (auto& v : m["checked_locations"].a) { checked.insert(v.i64()); missing.erase(v.i64()); }
    } else if (cmd == "LocationInfo") { for (auto& i : m["locations"].a) held[i["location"].i64()] = {i["item"].i64(), i["player"].i32(), i["flags"].i32()}; }
    else if (cmd == "PrintJSON") print(m);
}
std::string ApSession::player(int n) { const auto p = players.find(n); return clean(n == 0 ? "the server" : p == players.end() ? number_name("Player", n) : p->second.alias); }
std::string ApSession::item_name(int64_t id, int whose) { const auto& n = names[players[whose].game].items; const auto f = n.find(id); return clean(f == n.end() ? number_name("item", id) : f->second); }
std::string ApSession::place_name(int64_t id, int whose) { const auto& n = names[players[whose].game].places; const auto f = n.find(id); return clean(f == n.end() ? number_name("place", id) : f->second); }

void ApSession::print(const Json& m)
{
    const std::string& type = m["type"].str();
    if (type == "ItemSend") {
        const Json& i = m["item"]; const int to = m["receiving"].i32(), from = i["player"].i32(); if (to == number) return;     /* said when the item is in the game: see tick() */
        const std::string name = item_colour(i["flags"].i32()) + item_name(i["item"].i64(), to) + PLAIN, whom = colour(AP_OTHER) + player(to) + PLAIN, who = colour(AP_OTHER) + player(from) + PLAIN;
        if (from == number) message("mine", YOU + " sent " + name + " to " + whom);
        else message("other", from == to ? who + " found their " + name : who + " sent " + name + " to " + whom);
    } else if (type == "Hint" || type == "Goal" || type == "Release" || type == "Collect") {
        std::string t;
        for (auto& p : m["data"].a) {
            const std::string &kind = p["type"].str(), &text = p["text"].str(); const int64_t id = strtoll(text.c_str(), nullptr, 10);
            t += kind == "player_id" ? player((int)id) : kind == "item_id" ? item_name(id, p["player"].i32()) : kind == "location_id" ? place_name(id, p["player"].i32()) : clean(text);
        }
        message(type == "Hint" && (m["receiving"].i32() == number || m["item"]["player"].i32() == number) ? "mine" : "other", t);
    }
}

void ApSession::tick(uint64_t ms)
{
    if (!known) return;
    /* While the server is away the game must still follow the seed, not its own story. What is found meanwhile is in the save, so it is sent afterwards. */
    if (now != In) { world.poll(ms); return; }
    const auto own = names.find(AP_GAME); if (own == names.end()) return;
    std::string why;
    if (!world.bind(seed, team, number, slot, why)) { refusal = why; status(why); show_tracker(); return; }
    refusal.clear(); status("Connected as " + player(number) + ".");

    world.server_has.clear(); for (int64_t id : checked) if (const auto f = own->second.places.find(id); f != own->second.places.end()) world.server_has.insert(f->second);
    const ApProgress p = world.poll(ms); Json fresh = Json::list();
    for (auto& name : p.checked) if (const auto f = own->second.place_ids.find(name); f != own->second.place_ids.end() && missing.count(f->second) && sent.insert(f->second).second) fresh.add(f->second);
    if (!fresh.a.empty()) send(Json::object({{"cmd", "LocationChecks"}, {"locations", fresh}}));
    if (p.goal && !goal_sent) { send(Json::object({{"cmd", "StatusUpdate"}, {"status", 30}})); goal_sent = true; }

    for (size_t i = (size_t)world.received(); i < items.size(); i++) {
        const auto f = own->second.items.find(items[i].id); if (f == own->second.items.end() || !world.deliver((int)i, f->second)) break;
        const int from = items[i].from; const std::string name = item_colour(items[i].flags) + clean(f->second) + PLAIN;
        fprintf(stderr, "[archipelago] received %s\n", f->second.c_str());
        message("mine", from == number ? YOU + " found your " + name : from == 0 ? YOU + " received " + name : YOU + " received " + name + " from " + colour(AP_OTHER) + player(from));
    }
    if (!looked) {              /* once: what ThiefNet's checks hold. This makes no hints and tells nobody else */
        Json ask = Json::list();
        for (int i = 0; i < ap_upgrades(); i++) if (const auto f = own->second.place_ids.find(ap_thiefnet(i)); f != own->second.place_ids.end() && (missing.count(f->second) || checked.count(f->second))) ask.add(f->second);
        if (!ask.a.empty()) send(Json::object({{"cmd", "LocationScouts"}, {"locations", ask}, {"create_as_hint", 0}}));
        looked = true;
    }
    show_tracker();
}
void ApSession::show_tracker()
{
    const Names& own = names[AP_GAME]; std::set<std::string> found, left; std::map<std::string, int> have; std::map<std::string, std::string> shelf;
    for (int64_t id : checked) if (const auto f = own.places.find(id); f != own.places.end()) found.insert(f->second);
    for (int64_t id : missing) if (const auto f = own.places.find(id); f != own.places.end()) left.insert(f->second);
    for (auto& i : items) if (const auto f = own.items.find(i.id); f != own.items.end()) have[f->second]++;
    for (auto& [place, i] : held) shelf[place_name(place, number)] = item_name(i.id, i.from) + " for " + (i.from == number ? "you" : player(i.from));
    auto lines = ap_tracker(slot, found, left, have, shelf); if (lines == tracker) return;
    tracker = std::move(lines); for (auto& l : tracker) show(l);
}
