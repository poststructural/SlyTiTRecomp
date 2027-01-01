#pragma once
/* One player's place in an Archipelago room: the server's messages on one side, the world's rules (ap_world.h) on the other. What the
 * player is to see comes out as the lines of docs/archipelago.md, the same that the separate client sends. No Windows calls. */
#include "ap_socket.h"
#include "ap_world.h"
#include <functional>
#include <map>
#include <memory>

struct ApSession {
    enum State { Out, Joining, In, Refused };
    explicit ApSession(ApMemory& m) : world(m) {}
    std::function<void(const std::string&)> show;       /* a line for the game's messages and tracker */
    std::function<bool(const std::string& game, const std::string& sum, std::string& text)> names_kept;     /* lists of names from an earlier time */
    std::function<void(const std::string& game, const std::string& sum, const std::string& text)> keep_names;

    void begin(std::unique_ptr<ApSocket> s, const std::string& name, const std::string& password);
    void take();                                        /* what has come from the server */
    void tick(uint64_t now_ms);                         /* twice a second: the game's side */
    void end();                                         /* the connection has gone or is given up; the seed stays known, so play goes on by its rules */
    State state() const { return now; }
    const std::string& why() const { return reason; }   /* why the server said no */
    bool lost() { return socket && !socket->alive(); }
    bool playing() const { return known; }              /* a seed's rules are in force */
    void status(const std::string& s);
private:
    struct Names { std::map<int64_t, std::string> items, places; std::map<std::string, int64_t> place_ids; };
    struct Player { std::string alias, game; };
    struct Item { int64_t id; int from, flags; };
    ApWorld world; ApSlot slot; bool known = false; State now = Out; std::unique_ptr<ApSocket> socket;
    std::string me, password, reason, seed, said, refusal; int team = 0, number = 0;
    std::map<std::string, Names> names; std::map<std::string, std::string> sums; std::map<int, Player> players;
    std::set<int64_t> missing, checked, sent; std::vector<Item> items; std::map<int64_t, Item> held; bool goal_sent = false, looked = false; std::vector<std::string> tracker;

    void one(const Json& m);
    void print(const Json& m);
    void learn(const std::string& game, const Json& data);
    void people(const Json& list);
    void send(Json message);
    void message(const char* kind, const std::string& text) { show("MESSAGE\t" + std::string(kind) + "\t" + text); }
    std::string item_name(int64_t id, int whose), place_name(int64_t id, int whose), player(int n);
    void show_tracker();
};
