/* port/keys.h and port/bindings.cpp without a keyboard or a controller (build_keys_test.bat). */
#include "../keys.h"
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <set>
static int fails;
static void check(bool ok, const char* what) { printf("[%s] %s\n", ok ? "PASS" : "FAIL", what); fails += !ok; }
typedef std::set<std::string> Names;
static Bindings B; static Latch L; static Where W = Where::Play;
static CellPadHostInput pad(const Names& keys, bool mouse = false, MouseStick look = {}, bool* used = nullptr)
{
    CellPadHostInput o{0, 128, 128, 128, 128, 0, 0};
    const bool u = keys_to_pad(B, [&](int i) { return keys.count(KEY_NAMES[i].name) != 0; }, mouse, look, o, W, L);
    if (used) *used = u;
    return o;
}
static CellPadHostPad raw(unsigned buttons, int lx = 128, int ly = 128, int rx = 128, int ry = 128) { CellPadHostPad p{}; p.buttons = buttons; p.lx = lx; p.ly = ly; p.rx = rx; p.ry = ry; return p; }
static CellPadHostPad through(const CellPadHostPad& r) { static Latch l; CellPadHostPad o; pad_through(B, r, o, W, l); return o; }
static bool bind(Device d, int a, const char* t) { Inputs i; return inputs_parse(d, t, i) && B.set(d, a, i); }

int main()
{
    B.standard(); bool used; CellPadHostInput o = pad({}, true, {}, &used);
    check(!used && !o.buttons && o.lx == 128 && o.ly == 128 && o.rx == 128 && o.ry == 128, "nothing held: a pad at rest");

    /* today's layout, key by key */
    static const struct { const char* key; unsigned button; } T[] = {{"Space", CELL_PAD_CTRL_CROSS}, {"E", CELL_PAD_CTRL_CIRCLE}, {"Mouse Left", CELL_PAD_CTRL_SQUARE}, {"F", CELL_PAD_CTRL_SQUARE},
        {"Mouse Right", CELL_PAD_CTRL_TRIANGLE}, {"T", CELL_PAD_CTRL_TRIANGLE}, {"Q", CELL_PAD_CTRL_L1}, {"R", CELL_PAD_CTRL_R1}, {"Z", CELL_PAD_CTRL_L2}, {"C", CELL_PAD_CTRL_R2}, {"X", CELL_PAD_CTRL_L3},
        {"V", CELL_PAD_CTRL_R3}, {"Return", CELL_PAD_CTRL_START}, {"Escape", CELL_PAD_CTRL_START}, {"Tab", CELL_PAD_CTRL_SELECT}, {"Up", CELL_PAD_CTRL_UP}, {"Down", CELL_PAD_CTRL_DOWN}, {"Left", CELL_PAD_CTRL_LEFT}, {"Right", CELL_PAD_CTRL_RIGHT}};
    unsigned all = 0; bool each = true; for (auto& t : T) { o = pad({t.key}, true, {}, &used); each &= o.buttons == t.button && used; all |= o.buttons; }
    check(each && all == 0xFFFF, "the standard keys are today's, and all sixteen buttons have one");
    each = true; for (Device d : {KEYBOARD, CONTROLLER}) for (int a = 0; a < ACTIONS; a++) if (has(d, a)) for (int i : B.in[d][a]) each &= B.user(d, i, a) < 0;
    check(each, "no key and no button is there twice");
    each = true; for (int i = 0; i < KEYS; i++) each &= input_named(KEYBOARD, KEY_NAMES[i].name) == i && !strchr(KEY_NAMES[i].name, '|');
    for (int i = 0; i < PAD_INPUTS; i++) each &= input_named(CONTROLLER, PAD_NAMES[i]) == i; check(each, "every name is read back as itself");
    check(pad({"W"}).ly == 1 && pad({"S"}).ly == 255 && pad({"A"}).lx == 1 && pad({"D"}).lx == 255, "WASD: full tilt, up is low");
    check(pad({"W", "S"}).ly == 128, "opposite keys cancel");
    o = pad({"W", "D"}); const double r = std::hypot(o.lx - 128, o.ly - 128); check(r > 122 && r < 128, "a diagonal is no longer than a straight tilt");
    check(pad({"W", "Ctrl"}).ly == 38, "the walk key: a push the game walks with");
    check(!pad({"Mouse Left", "Mouse Right"}, false).buttons, "the mouse's buttons do nothing while the cursor is free");
    check(pad({"Z"}).l2 == 255 && pad({"C"}).r2 == 255, "L2 and R2 have their pressure");
    MouseStick m; for (int i = 0; i < 40; i++) m.move(24, 0, 0.016); o = pad({}, true, m); check(o.rx == 255 && o.ry == 128, "a fast mouse to the right: full tilt right");
    MouseStick n; for (int i = 0; i < 40; i++) n.move(0, -3, 0.016); o = pad({}, true, n); check(o.rx == 128 && o.ry < 88 && o.ry > 60, "a slow mouse upwards: a small tilt up, past the dead zone");
    for (int i = 0; i < 20; i++) m.move(0, 0, 0.016); o = pad({}, true, m); check(o.rx == 128, "the mouse stops: the stick is centred within 0.32 s");

    /* other keys */
    check(bind(KEYBOARD, A_CROSS, "G|Wheel Up") && pad({"G"}).buttons == CELL_PAD_CTRL_CROSS && pad({"Wheel Up"}, true).buttons == CELL_PAD_CTRL_CROSS && !pad({"Space"}).buttons, "a button on other keys");
    check(bind(KEYBOARD, A_LS_UP, "Num 8") && pad({"Num 8"}).ly == 1 && pad({"W"}).ly == 128 && bind(KEYBOARD, A_WALK, "B") && pad({"Num 8", "B"}).ly == 38, "a stick and the walk key on other keys");
    check(!bind(KEYBOARD, A_CROSS, "None") && !bind(KEYBOARD, A_CIRCLE, "None") && !bind(KEYBOARD, A_START, "None") && bind(KEYBOARD, A_L3, "None") && !pad({"X"}).buttons, "None: not for cross, circle and start");
    Inputs i; check(!inputs_parse(KEYBOARD, "F9", i) && !inputs_parse(KEYBOARD, "Q|", i) && !inputs_parse(KEYBOARD, "", i) && !inputs_parse(KEYBOARD, "Hyper", i) && !inputs_parse(KEYBOARD, "A|B|C|D|E", i) &&
          inputs_parse(KEYBOARD, " esc | enter |ESC", i) && inputs_text(KEYBOARD, i) == "Escape|Return", "names: F9, empty and unknown ones refused; other spellings and doubles taken");

    /* the menus */
    bind(KEYBOARD, A_START, "P"); bind(KEYBOARD, A_UP, "Return"); W = Where::Menu; L = {};
    check(pad({"Return"}).buttons == CELL_PAD_CTRL_CROSS, "in a menu Return confirms, whatever it is bound to"); pad({});
    check(pad({"Escape"}).buttons == CELL_PAD_CTRL_CIRCLE && pad({"Up"}).buttons == CELL_PAD_CTRL_UP && pad({"Down"}).buttons == CELL_PAD_CTRL_DOWN, "and Escape goes back, the arrows move"); pad({});
    check(pad({"G"}).buttons == CELL_PAD_CTRL_CROSS && pad({"P"}).buttons == CELL_PAD_CTRL_START, "the player's own keys work there too"); pad({});
    pad({"Return"}); W = Where::Play; check(pad({"Return"}).buttons == CELL_PAD_CTRL_CROSS, "held while the menu closes: it stays what it was"); pad({});
    check(pad({"Return"}).buttons == CELL_PAD_CTRL_UP && !pad({"Escape"}).buttons, "in the game the bindings count"); pad({});
    W = Where::StartScreen; check(pad({"Return"}).buttons == CELL_PAD_CTRL_START && (pad({}), pad({"Escape"}).buttons == CELL_PAD_CTRL_START), "at the start screen both are START"); pad({}); W = Where::Play;

    /* the controller */
    each = true; for (int b = 0; b < 16; b++) { CellPadHostPad p = raw(1u << b, 3, 250, 90, 128); if (b == 8) p.l2 = 77; if (b == 9) p.r2 = 60; const CellPadHostPad q = through(p); each &= q.buttons == p.buttons && q.lx == 3 && q.ly == 250 && q.rx == 90 && q.ry == 128 && q.l2 == p.l2 && q.r2 == p.r2; }
    check(each, "the standard buttons, sticks and triggers pass as they are");
    bind(CONTROLLER, A_CROSS, "R2"); bind(CONTROLLER, A_R2, "Cross|PS"); CellPadHostPad p = raw(CELL_PAD_CTRL_R2); p.r2 = 99; CellPadHostPad q = through(p);
    check(q.buttons == CELL_PAD_CTRL_CROSS && !q.r2 && (q = through(raw(CELL_PAD_HOST_BTN_PS))).buttons == CELL_PAD_CTRL_R2 && q.r2 == 255, "swapped buttons, a trigger with a button's pressure, the PS button");
    bind(CONTROLLER, A_LS_UP, "Up|Right Stick Up"); bind(CONTROLLER, A_UP, "Left Stick Up"); bind(CONTROLLER, A_RS_UP, "None");
    check(through(raw(CELL_PAD_CTRL_UP)).ly == 0 && through(raw(0, 128, 128, 128, 40)).ly == 40 && through(raw(0, 128, 0)).buttons == CELL_PAD_CTRL_UP && !through(raw(0, 128, 90)).buttons, "a stick on buttons, a button on a stick from half way");
    W = Where::Menu; through(raw(0)); check(through(raw(CELL_PAD_CTRL_UP | CELL_PAD_CTRL_CROSS | CELL_PAD_CTRL_CIRCLE)).buttons == (CELL_PAD_CTRL_UP | CELL_PAD_CTRL_CROSS | CELL_PAD_CTRL_CIRCLE), "in a menu the D-pad, Cross and Circle are themselves");
    q = through(raw(CELL_PAD_CTRL_CROSS)); W = Where::Play; q = through(raw(CELL_PAD_CTRL_CROSS)); check(q.buttons == CELL_PAD_CTRL_CROSS, "held while the menu closes: it stays what it was"); through(raw(0)); check(through(raw(CELL_PAD_CTRL_CROSS)).buttons == CELL_PAD_CTRL_R2, "then the binding again");

    /* what the Controls page does */
    B = {}; B.standard(); auto is = [&](Device d, int a, const char* t) { return inputs_text(d, B.in[d][a]) == t; }; auto key = [&](const char* n) { return input_named(KEYBOARD, n); };
    check(B.bind(KEYBOARD, A_SQUARE, key("G"), false, false) && is(KEYBOARD, A_SQUARE, "G") && B.bind(KEYBOARD, A_SQUARE, key("H"), true, false) && is(KEYBOARD, A_SQUARE, "G|H") && B.bind(KEYBOARD, A_SQUARE, key("H"), true, false) && is(KEYBOARD, A_SQUARE, "G|H"), "a new key, one more, the same again");
    check(B.user(KEYBOARD, key("Space"), A_SQUARE) == A_CROSS && B.bind(KEYBOARD, A_SQUARE, key("Space"), false, true) && is(KEYBOARD, A_SQUARE, "Space") && is(KEYBOARD, A_CROSS, "G|H"), "swap: the other gets what this one had");
    check(!B.bind(KEYBOARD, A_L1, key("E"), true, true) && is(KEYBOARD, A_L1, "Q") && is(KEYBOARD, A_CIRCLE, "E"), "adding by taking the last key of circle is refused, and nothing changed");
    check(B.bind(KEYBOARD, A_L1, key("G"), true, true) && is(KEYBOARD, A_L1, "Q|G") && is(KEYBOARD, A_CROSS, "H"), "adding by taking one of two");
    check(B.bind(KEYBOARD, A_L2, key("E"), false, false) && is(KEYBOARD, A_L2, "E") && is(KEYBOARD, A_CIRCLE, "E"), "one key for both");
    check(B.drop_last(KEYBOARD, A_L1) && is(KEYBOARD, A_L1, "Q") && B.drop_last(KEYBOARD, A_L1) && is(KEYBOARD, A_L1, "None") && !B.drop_last(KEYBOARD, A_L1) && !B.drop_last(KEYBOARD, A_CIRCLE), "keys taken away, but never the last of circle");
    check(!B.bind(KEYBOARD, A_L1, key("E"), false, true) && is(KEYBOARD, A_L1, "None"), "an action without a key can't take the only one of circle");
    each = true; srand(7); for (int k = 0; k < 20000; k++) { const Device d = (Device)(rand() % 2); const int a = rand() % ACTIONS; if (rand() % 4) B.bind(d, a, rand() % (d == KEYBOARD ? KEYS : PAD_INPUTS), rand() % 2, rand() % 2); else B.drop_last(d, a);
        for (int m : {A_CROSS, A_CIRCLE, A_START}) each &= !B.in[d][m].empty(); for (int x = 0; x < ACTIONS; x++) each &= B.in[d][x].size() <= MOST; }
    check(each, "20000 changes at random: cross, circle and start always have one");
    check(pad_shown(14, CELL_PAD_HOST_PS4) == "Cross" && pad_shown(14, CELL_PAD_HOST_XBOX) == "A" && pad_shown(14, CELL_PAD_HOST_SWITCH) == "B" && pad_shown(4, CELL_PAD_HOST_PS4) == "D-Pad Up" && pad_shown(PAD_LS_UP, CELL_PAD_HOST_XBOX) == "Left Stick Up", "a button's name on each kind of controller");

    /* the file */
    const char* const F = "keys_test.ini"; remove(F); FILE* f = fopen(F, "wb"); fputs("[Graphics]\r\nfps = 60\r\n\r\n[Keyboard]\r\nkey.cross = Q|Mouse 4\r\nkey.circle = Nonsense\r\nkey.start = None\r\nkey.l1 = none\r\n[Mine]\r\nx = 1\r\n", f); fclose(f);
    B = {}; B.path = F; B.load(); auto text = [&] { std::string s; if (FILE* g = fopen(F, "rb")) { char b[9000]; s.assign(b, fread(b, 1, sizeof b, g)); fclose(g); } return s; };
    IniText t; t.text = text(); std::string v; each = true; for (int a = 0; a < ACTIONS; a++) each &= t.get("Keyboard", ("key." + std::string(ACTION[a].name)).c_str(), v) && (a == A_WALK || t.get("Controller", ("pad." + std::string(ACTION[a].name)).c_str(), v));
    check(each && t.get("Mine", "x", v) && v == "1" && t.get("Graphics", "fps", v) && v == "60", "every line is in the file, and what was there stays");
    check(inputs_text(KEYBOARD, B.in[KEYBOARD][A_CROSS]) == "Q|Mouse 4" && inputs_text(KEYBOARD, B.in[KEYBOARD][A_CIRCLE]) == "E" && inputs_text(KEYBOARD, B.in[KEYBOARD][A_START]) == "Return|Escape" && B.in[KEYBOARD][A_L1].empty() && B.notes.size() == 2, "a bad value counts as the default, and is told");
    const std::string was = text(); B = {}; B.path = F; B.load(); check(text() == was, "a second start changes nothing in the file");
    bind(KEYBOARD, A_L1, "G"); bind(CONTROLLER, A_L1, "Touchpad"); B = {}; B.path = F; B.load(); check(inputs_text(KEYBOARD, B.in[KEYBOARD][A_L1]) == "G" && inputs_text(CONTROLLER, B.in[CONTROLLER][A_L1]) == "Touchpad", "a change is there after a new start");
    B.reset(KEYBOARD); check(B.is_standard(KEYBOARD) && !B.is_standard(CONTROLLER), "reset: this device only"); B.reset(CONTROLLER); B = {}; B.path = F; B.load(); check(B.is_standard(KEYBOARD) && B.is_standard(CONTROLLER) && B.notes.empty(), "and in the file");
    bool sound = true; srand(4); for (int k = 0; k < 2000; k++) { std::string s = was; for (int j = 0; j < 8; j++) s[rand() % s.size()] = (char)(rand() % 255 + 1); Bindings x; x.standard(); IniText y; y.text = s; x.read(y); for (Device d : {KEYBOARD, CONTROLLER}) for (int a = 0; a < ACTIONS; a++) sound &= !has(d, a) || !must_have(a) || !x.in[d][a].empty(); }
    check(sound, "a damaged file never leaves cross, circle or start without a key"); remove(F);
    printf("%d failed\n", fails); return fails != 0;
}
