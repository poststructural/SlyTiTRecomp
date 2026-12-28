#include "bindings.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>

Bindings g_bindings;

const ActionInfo ACTION[ACTIONS] = {
    {"cross", "$BUTTON_X", "Space", "Cross", CELL_PAD_CTRL_CROSS}, {"circle", "$BUTTON_CIRCLE", "E", "Circle", CELL_PAD_CTRL_CIRCLE},
    {"square", "$BUTTON_SQUARE", "Mouse Left|F", "Square", CELL_PAD_CTRL_SQUARE}, {"triangle", "$BUTTON_TRIANGLE", "Mouse Right|T", "Triangle", CELL_PAD_CTRL_TRIANGLE},
    {"l1", "$BUTTON_LTRIG1", "Q", "L1", CELL_PAD_CTRL_L1}, {"r1", "$BUTTON_RTRIG1", "R", "R1", CELL_PAD_CTRL_R1},
    {"l2", "$BUTTON_LTRIG2", "Z", "L2", CELL_PAD_CTRL_L2}, {"r2", "$BUTTON_RTRIG2", "C", "R2", CELL_PAD_CTRL_R2},
    {"l3", "$BUTTON_LTRIG3", "X", "L3", CELL_PAD_CTRL_L3}, {"r3", "$BUTTON_RTRIG3", "V", "R3", CELL_PAD_CTRL_R3},
    {"start", "$BUTTON_START Start", "Return|Escape", "Start", CELL_PAD_CTRL_START}, {"select", "$BUTTON_SELECT Select", "Tab", "Select", CELL_PAD_CTRL_SELECT},
    {"up", "D-Pad Up", "Up", "Up", CELL_PAD_CTRL_UP}, {"down", "D-Pad Down", "Down", "Down", CELL_PAD_CTRL_DOWN},
    {"left", "D-Pad Left", "Left", "Left", CELL_PAD_CTRL_LEFT}, {"right", "D-Pad Right", "Right", "Right", CELL_PAD_CTRL_RIGHT},
    {"left_stick_up", "Left Stick Up", "W", "Left Stick Up", 0}, {"left_stick_down", "Left Stick Down", "S", "Left Stick Down", 0},
    {"left_stick_left", "Left Stick Left", "A", "Left Stick Left", 0}, {"left_stick_right", "Left Stick Right", "D", "Left Stick Right", 0},
    {"right_stick_up", "Right Stick Up", "I", "Right Stick Up", 0}, {"right_stick_down", "Right Stick Down", "K", "Right Stick Down", 0},
    {"right_stick_left", "Right Stick Left", "J", "Right Stick Left", 0}, {"right_stick_right", "Right Stick Right", "L", "Right Stick Right", 0},
    {"walk", "Walk Slowly", "Ctrl", "", 0},
};

const KeyName KEY_NAMES[] = {
    {"Space", 0, 0x20}, {"Return", 0, 0x0D}, {"Escape", 0, 0x1B}, {"Tab", 0, 0x09}, {"Backspace", 0, 0x08},
    {"Up", 0, 0x26}, {"Down", 0, 0x28}, {"Left", 0, 0x25}, {"Right", 0, 0x27},
    {"Shift", 0, 0x10}, {"Ctrl", 0, 0x11}, {"Alt", 0, 0x12},
    {"Mouse Left", 0, 0x01}, {"Mouse Right", 0, 0x02}, {"Mouse Middle", 0, 0x04}, {"Mouse 4", 0, 0x05}, {"Mouse 5", 0, 0x06},
    {"Wheel Up", 0, VK_WHEEL_UP}, {"Wheel Down", 0, VK_WHEEL_DOWN},
    {"1", 0x02, '1'}, {"2", 0x03, '2'}, {"3", 0x04, '3'}, {"4", 0x05, '4'}, {"5", 0x06, '5'}, {"6", 0x07, '6'}, {"7", 0x08, '7'}, {"8", 0x09, '8'}, {"9", 0x0A, '9'}, {"0", 0x0B, '0'},
    {"Q", 0x10, 'Q'}, {"W", 0x11, 'W'}, {"E", 0x12, 'E'}, {"R", 0x13, 'R'}, {"T", 0x14, 'T'}, {"Y", 0x15, 'Y'}, {"U", 0x16, 'U'}, {"I", 0x17, 'I'}, {"O", 0x18, 'O'}, {"P", 0x19, 'P'},
    {"A", 0x1E, 'A'}, {"S", 0x1F, 'S'}, {"D", 0x20, 'D'}, {"F", 0x21, 'F'}, {"G", 0x22, 'G'}, {"H", 0x23, 'H'}, {"J", 0x24, 'J'}, {"K", 0x25, 'K'}, {"L", 0x26, 'L'},
    {"Z", 0x2C, 'Z'}, {"X", 0x2D, 'X'}, {"C", 0x2E, 'C'}, {"V", 0x2F, 'V'}, {"B", 0x30, 'B'}, {"N", 0x31, 'N'}, {"M", 0x32, 'M'},
    {"Minus", 0x0C, 0xBD}, {"Equals", 0x0D, 0xBB}, {"Left Bracket", 0x1A, 0xDB}, {"Right Bracket", 0x1B, 0xDD}, {"Semicolon", 0x27, 0xBA}, {"Quote", 0x28, 0xDE},
    {"Backquote", 0x29, 0xC0}, {"Backslash", 0x2B, 0xDC}, {"Comma", 0x33, 0xBC}, {"Period", 0x34, 0xBE}, {"Slash", 0x35, 0xBF}, {"Extra Key", 0x56, 0xE2},
    {"F1", 0, 0x70}, {"F2", 0, 0x71}, {"F3", 0, 0x72}, {"F4", 0, 0x73}, {"F5", 0, 0x74}, {"F6", 0, 0x75}, {"F7", 0, 0x76}, {"F8", 0, 0x77}, {"F10", 0, 0x79}, {"F11", 0, 0x7A}, {"F12", 0, 0x7B},
    {"Insert", 0, 0x2D}, {"Delete", 0, 0x2E}, {"Home", 0, 0x24}, {"End", 0, 0x23}, {"Page Up", 0, 0x21}, {"Page Down", 0, 0x22}, {"Caps Lock", 0, 0x14},
    {"Num 0", 0, 0x60}, {"Num 1", 0, 0x61}, {"Num 2", 0, 0x62}, {"Num 3", 0, 0x63}, {"Num 4", 0, 0x64}, {"Num 5", 0, 0x65}, {"Num 6", 0, 0x66}, {"Num 7", 0, 0x67}, {"Num 8", 0, 0x68}, {"Num 9", 0, 0x69},
    {"Num Multiply", 0, 0x6A}, {"Num Plus", 0, 0x6B}, {"Num Minus", 0, 0x6D}, {"Num Decimal", 0, 0x6E}, {"Num Divide", 0, 0x6F},
};
const int KEYS = sizeof KEY_NAMES / sizeof *KEY_NAMES;

/* by the numbers of the CELL_PAD_CTRL_* bits: SELECT 0 to LEFT 7, L2 8 to SQUARE 15 */
const char* const PAD_NAMES[PAD_INPUTS] = {"Select", "L3", "R3", "Start", "Up", "Right", "Down", "Left", "L2", "R2", "L1", "R1", "Triangle", "Circle", "Cross", "Square",
    "PS", "Touchpad", "Share", "Left Stick Up", "Left Stick Down", "Left Stick Left", "Left Stick Right", "Right Stick Up", "Right Stick Down", "Right Stick Left", "Right Stick Right"};

namespace {
struct Alias { const char *other, *name; };
const Alias KEY_ALIAS[] = {{"Enter", "Return"}, {"Esc", "Escape"}, {"Control", "Ctrl"}, {"Mouse Button 4", "Mouse 4"}, {"Mouse Button 5", "Mouse 5"}};
const Alias PAD_ALIAS[] = {{"A", "Cross"}, {"B", "Circle"}, {"X", "Square"}, {"Y", "Triangle"}, {"LB", "L1"}, {"RB", "R1"}, {"LT", "L2"}, {"RT", "R2"}, {"LS", "L3"}, {"RS", "R3"},
    {"Back", "Select"}, {"View", "Select"}, {"Create", "Select"}, {"Menu", "Start"}, {"Options", "Start"}, {"Guide", "PS"}, {"Home", "PS"},
    {"D-Pad Up", "Up"}, {"D-Pad Down", "Down"}, {"D-Pad Left", "Left"}, {"D-Pad Right", "Right"}};
bool alike(const std::string& a, const char* b)
{
    if (a.size() != strlen(b)) return false;
    for (size_t i = 0; i < a.size(); i++) { char x = a[i], y = b[i]; if (x >= 'A' && x <= 'Z') x += 32; if (y >= 'A' && y <= 'Z') y += 32; if (x != y) return false; }
    return true;
}
std::string bare(const std::string& s) { const size_t a = s.find_first_not_of(" \t"); return a == std::string::npos ? "" : s.substr(a, s.find_last_not_of(" \t") - a + 1); }
const char* section(Device d) { return d == KEYBOARD ? "Keyboard" : "Controller"; }
std::string line_key(Device d, int a) { return std::string(d == KEYBOARD ? "key." : "pad.") + ACTION[a].name; }
const char* standard_of(Device d, int a) { return d == KEYBOARD ? ACTION[a].keys : ACTION[a].pad; }
bool read_file(const std::string& path, std::string& out)
{
    FILE* f = fopen(path.c_str(), "rb"); if (!f) return false;
    char b[4096]; size_t n; out.clear(); while ((n = fread(b, 1, sizeof b, f)) && out.size() < (4u << 20)) out.append(b, n);
    fclose(f); if (!out.compare(0, 3, "\xEF\xBB\xBF")) out.erase(0, 3); return true;
}
}

int input_named(Device d, const std::string& name)
{
    std::string n = bare(name);
    if (d == KEYBOARD) {
        if (alike(n, "F9")) return -2;                      /* it marks a place in the log */
        for (const Alias& a : KEY_ALIAS) if (alike(n, a.other)) n = a.name;
        for (int i = 0; i < KEYS; i++) if (alike(n, KEY_NAMES[i].name)) return i;
    } else {
        for (const Alias& a : PAD_ALIAS) if (alike(n, a.other)) n = a.name;
        for (int i = 0; i < PAD_INPUTS; i++) if (alike(n, PAD_NAMES[i])) return i;
    }
    return -1;
}
std::string input_name(Device d, int i) { return d == KEYBOARD ? (i >= 0 && i < KEYS ? KEY_NAMES[i].name : "") : (i >= 0 && i < PAD_INPUTS ? PAD_NAMES[i] : ""); }
std::string pad_shown(int i, int kind)
{
    /* by place, not by letter: an Xbox controller's A and a Switch one's B are where Cross is */
    static const char* const XBOX[16] = {"View", "LS", "RS", "Menu", nullptr, nullptr, nullptr, nullptr, "LT", "RT", "LB", "RB", "Y", "B", "A", "X"};
    static const char* const NINTENDO[16] = {"Minus", "Left Stick Press", "Right Stick Press", "Plus", nullptr, nullptr, nullptr, nullptr, "ZL", "ZR", "L", "R", "X", "A", "B", "Y"};
    static const char* const PAD_DIR[4] = {"D-Pad Up", "D-Pad Right", "D-Pad Down", "D-Pad Left"};
    if (i < 0 || i >= PAD_INPUTS) return "";
    if (i >= 4 && i < 8) return PAD_DIR[i - 4];
    if (i == PAD_PS && kind != CELL_PAD_HOST_PS3 && kind != CELL_PAD_HOST_PS4 && kind != CELL_PAD_HOST_PS5) return "Home";
    if (i < 16 && kind == CELL_PAD_HOST_SWITCH) return NINTENDO[i];
    if (i < 16 && (kind == CELL_PAD_HOST_XBOX || kind == CELL_PAD_HOST_OTHER)) return XBOX[i];
    if (i == 0 && kind == CELL_PAD_HOST_PS4) return "Share";
    if (i == 0 && kind == CELL_PAD_HOST_PS5) return "Create";
    if (i == 3 && (kind == CELL_PAD_HOST_PS4 || kind == CELL_PAD_HOST_PS5)) return "Options";
    return i == PAD_SHARE ? "Extra Button" : PAD_NAMES[i];
}
std::string inputs_text(Device d, const Inputs& in)
{
    std::string s; for (int i : in) s += (s.empty() ? "" : "|") + input_name(d, i); return s.empty() ? "None" : s;
}
bool inputs_parse(Device d, const std::string& text, Inputs& out)
{
    out.clear(); const std::string t = bare(text);
    if (alike(t, "None")) return true;
    for (size_t a = 0; a <= t.size();) {
        size_t e = t.find('|', a); if (e == std::string::npos) e = t.size();
        const int i = input_named(d, t.substr(a, e - a)); if (i < 0) return false;
        bool there = false; for (int k : out) there |= k == i;
        if (!there) { if (out.size() == MOST) return false; out.push_back(i); }
        a = e + 1;
    }
    return !out.empty();
}

void Bindings::standard() { for (Device d : {KEYBOARD, CONTROLLER}) for (int a = 0; a < ACTIONS; a++) if (has(d, a)) inputs_parse(d, standard_of(d, a), in[d][a]); }
void Bindings::read(const IniText& t)
{
    for (Device d : {KEYBOARD, CONTROLLER}) for (int a = 0; a < ACTIONS; a++) {
        std::string v; if (!has(d, a) || !t.get(section(d), line_key(d, a).c_str(), v)) continue;
        Inputs i; if (inputs_parse(d, v, i) && !(i.empty() && must_have(a))) { in[d][a] = i; continue; }
        inputs_parse(d, standard_of(d, a), in[d][a]);
        notes.push_back(std::string(section(d)) + "/" + line_key(d, a) + ": \"" + v.substr(0, 60) + "\" is not possible, " + standard_of(d, a) + " is used");
    }
}
void Bindings::complete(IniText& t) const
{
    std::string v; bool first[2] = {true, true};
    static const char* const ABOUT[2] = {
        "Keys and mouse buttons for the PS3 controller's buttons, with | between two for the same one, or None. Names: A to Z, 0 to 9, F1 to F12 (not F9), Space, Return, Escape, Tab, Backspace, Shift, Ctrl, Alt, Up, Down, Left, Right, Mouse Left, Mouse Right, Mouse Middle, Mouse 4, Mouse 5, Wheel Up, Wheel Down; more in docs/settings.md.",
        "The controller's buttons in the same way. Names: Cross, Circle, Square, Triangle, L1, R1, L2, R2, L3, R3, Start, Select, PS, Touchpad, Up, Down, Left, Right, Left Stick Up and so on. An Xbox controller's names (A, LB, Back) are taken too."};
    for (Device d : {KEYBOARD, CONTROLLER}) for (int a = 0; a < ACTIONS; a++) {
        if (!has(d, a)) continue;
        if (!t.get(section(d), line_key(d, a).c_str(), v)) t.set(section(d), line_key(d, a).c_str(), standard_of(d, a), first[d] ? ABOUT[d] : nullptr);
        first[d] = false;
    }
}
void Bindings::load()
{
    standard(); if (path.empty()) return;
    IniText t; if (!read_file(path, t.text) || !IniText::usable(t.text)) return;
    read(t); const std::string was = t.text; complete(t);
    if (t.text != was && !ini_write(path, t.text)) notes.push_back("could not write " + path);
}
bool Bindings::set(Device d, int a, const Inputs& v)
{
    if (!has(d, a) || v.size() > MOST || (v.empty() && must_have(a))) return false;
    in[d][a] = v; if (path.empty()) return true;
    IniText t; if (!read_file(path, t.text) || !IniText::usable(t.text)) return true;       /* counts for this session */
    t.set(section(d), line_key(d, a).c_str(), inputs_text(d, v)); ini_write(path, t.text); return true;
}
int Bindings::user(Device d, int input, int not_this) const
{
    for (int a = 0; a < ACTIONS; a++) if (a != not_this && has(d, a)) for (int i : in[d][a]) if (i == input) return a;
    return -1;
}
bool Bindings::bind(Device d, int a, int input, bool add, bool swap)
{
    if (!has(d, a) || input < 0 || input >= (d == KEYBOARD ? KEYS : (int)PAD_INPUTS)) return false;
    auto in_it = [](const Inputs& v, int i) { for (int k : v) if (k == i) return true; return false; };
    const Inputs old = in[d][a]; Inputs mine = add ? old : Inputs{};
    if (!in_it(mine, input)) mine.push_back(input);
    if (mine.size() > MOST) return false;
    Inputs theirs[ACTIONS]; bool changed[ACTIONS] = {};
    if (swap) for (int o = 0; o < ACTIONS; o++) {
        if (o == a || !has(d, o) || !in_it(in[d][o], input)) continue;
        for (int k : in[d][o]) if (k != input) theirs[o].push_back(k);
        if (!add) for (int k : old) if (k != input && !in_it(theirs[o], k) && theirs[o].size() < MOST) theirs[o].push_back(k);
        if (theirs[o].empty() && must_have(o)) return false;
        changed[o] = true;
    }
    if (!set(d, a, mine)) return false;
    for (int o = 0; o < ACTIONS; o++) if (changed[o]) set(d, o, theirs[o]);
    return true;
}
bool Bindings::drop_last(Device d, int a)
{
    if (!has(d, a) || in[d][a].empty()) return false;
    Inputs v = in[d][a]; v.pop_back(); return set(d, a, v);
}
bool Bindings::is_standard(Device d) const
{
    Inputs s; for (int a = 0; a < ACTIONS; a++) if (has(d, a)) { inputs_parse(d, standard_of(d, a), s); if (s != in[d][a]) return false; }
    return true;
}
bool Bindings::reset(Device d)
{
    for (int a = 0; a < ACTIONS; a++) if (has(d, a)) inputs_parse(d, standard_of(d, a), in[d][a]);
    IniText t; if (path.empty() || !read_file(path, t.text) || !IniText::usable(t.text)) return true;
    for (int a = 0; a < ACTIONS; a++) if (has(d, a)) t.set(section(d), line_key(d, a).c_str(), standard_of(d, a));
    return ini_write(path, t.text);
}

uint16_t fixed_key(int vk, Where w)
{
    if (w == Where::Play) return 0;
    switch (vk) {
        case 0x26: return CELL_PAD_CTRL_UP; case 0x28: return CELL_PAD_CTRL_DOWN; case 0x25: return CELL_PAD_CTRL_LEFT; case 0x27: return CELL_PAD_CTRL_RIGHT;
        case 0x0D: return w == Where::Menu ? CELL_PAD_CTRL_CROSS : CELL_PAD_CTRL_START;
        case 0x1B: return w == Where::Menu ? CELL_PAD_CTRL_CIRCLE : CELL_PAD_CTRL_START;
        default: return 0;
    }
}
uint16_t fixed_pad(int i, Where w)
{
    if (w == Where::Play || i >= 16) return 0;
    const uint16_t b = (uint16_t)(1u << i);
    if (b & (CELL_PAD_CTRL_UP | CELL_PAD_CTRL_DOWN | CELL_PAD_CTRL_LEFT | CELL_PAD_CTRL_RIGHT | CELL_PAD_CTRL_CROSS | CELL_PAD_CTRL_CIRCLE)) return b;
    return w == Where::StartScreen && b == CELL_PAD_CTRL_START ? b : 0;
}

namespace {
/* how far an input is pressed: 0 to 128 for the sticks, 0 or 128 for a button */
int amount(const CellPadHostPad& p, int i)
{
    auto less = [](int v) { return v < 128 ? 128 - v : 0; }; auto more = [](int v) { return v > 128 ? v - 128 : 0; };
    switch (i) {
        case PAD_LS_UP: return less(p.ly); case PAD_LS_DOWN: return more(p.ly); case PAD_LS_LEFT: return less(p.lx); case PAD_LS_RIGHT: return more(p.lx);
        case PAD_RS_UP: return less(p.ry); case PAD_RS_DOWN: return more(p.ry); case PAD_RS_LEFT: return less(p.rx); case PAD_RS_RIGHT: return more(p.rx);
        default: return p.buttons >> i & 1 ? 128 : 0;
    }
}
}
bool pad_input_held(const CellPadHostPad& p, int i) { return amount(p, i) >= 90; }

void pad_through(const Bindings& b, const CellPadHostPad& raw, CellPadHostPad& out, Where w, Latch& latch)
{
    out = raw; out.buttons = 0; out.l2 = out.r2 = 0;
    int v[PAD_INPUTS];
    for (int i = 0; i < PAD_INPUTS; i++) {
        v[i] = amount(raw, i); if (i >= 16) continue;
        if (v[i] && !latch.down[i]) latch.as[i] = fixed_pad(i, w);
        latch.down[i] = v[i] != 0; if (!v[i]) latch.as[i] = 0;
        if (latch.as[i]) { out.buttons |= latch.as[i]; v[i] = 0; }
    }
    int to[ACTIONS] = {};
    for (int a = 0; a < A_WALK; a++) for (int i : b.in[CONTROLLER][a]) {
        if (v[i] > to[a]) to[a] = v[i];
        if (!ACTION[a].button || v[i] < (i >= PAD_LS_UP ? 64 : 1)) continue;
        out.buttons |= ACTION[a].button;
        const uint8_t press = i == 8 ? raw.l2 : i == 9 ? raw.r2 : 255;      /* L2 and R2 have a pressure of their own */
        if (a == A_L2 && press > out.l2) out.l2 = press;
        if (a == A_R2 && press > out.r2) out.r2 = press;
    }
    auto axis = [&](int less, int more) { const int x = 128 + to[more] - to[less]; return (uint8_t)(x < 0 ? 0 : x > 255 ? 255 : x); };
    out.lx = axis(A_LS_LEFT, A_LS_RIGHT); out.ly = axis(A_LS_UP, A_LS_DOWN); out.rx = axis(A_RS_LEFT, A_RS_RIGHT); out.ry = axis(A_RS_UP, A_RS_DOWN);
}
