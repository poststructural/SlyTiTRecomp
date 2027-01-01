#include "settings.h"
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

Settings g_settings;

/* No comment may read "key = value": a launcher takes such a line for a switched-off setting. */
const SettingInfo SETTING[SETTINGS] = {
    {"Display", "fps", "30", "SLY4_FPS", "Pictures a second: 30 as on the PS3, or 60.", "30|60"},
    {"Display", "mode", "windowed", "RSX_DISPLAY", "One of: windowed, borderless. The value fullscreen counts as borderless.", "windowed|borderless"},
    {"Display", "monitor", "0", "SLY4_MONITOR", "0 is the main display, 1, 2 and so on are the others in Windows' order.", nullptr},
    {"Display", "window_size", "1280x720", "RSX_WINDOW", "Width x height of the window; only for windowed.", nullptr},
    {"Display", "vsync", "true", "RSX_VSYNC", "true or false.", "true|false"},
    {"Graphics", "resolution_scale", "1", "RSX_SCALE", "Internal resolution: 1 is the game's own (720p), 2 or 3 times that.", "1|2|3"},
    {"Graphics", "antialiasing", "auto", "SLY4_ANTIALIASING", "Edge smoothing. auto is the game's own at resolution 1 and smaa above it, where the game's own does not work; smaa or fxaa smooth at every resolution; off smooths nothing.", "auto|smaa|fxaa|off"},
    {"Graphics", "soft_shadows", "true", "SLY4_SOFT_SHADOWS", "Softer shadow edges than the game's own: true or false. Counts from the next start.", "true|false"},
    {"Display", "fps_counter", "false", "SLY4_FPS_COUNTER", "Shows the pictures a second in a corner: true or false.", "true|false"},
    {"General", "skip_logos", "false", "SLY4_SKIP_LOGOS", "Leaves out the two company logos at the start, not the health warning: true or false.", "true|false"},
    {"General", "background", "run", "SLY4_BACKGROUND", "While another program is in front: run goes on, mute goes on without sound, pause stands still.", "run|mute|pause"},
    {"General", "console", "false", "SLY4_CONSOLE", "A text window that shows the log while the game runs, for finding faults: true or false. Counts from the next start.", "true|false"},
    {"Controller", "deadzone", "8", "PAD_DEADZONE", "How far a stick has to move before it counts, in percent: 0 to 40.", nullptr},
    {"Controller", "motion", "auto", "SLY4_MOTION", "For the few scenes played by tilting or shaking the controller. auto takes its motion sensor if it has one, and the right stick; stick takes the right stick alone; off is a controller lying still.", "auto|stick|off"},
    {"Archipelago", "mode", "off", "SLY4_ARCHIPELAGO", "Experimental. What the Sly 4 Client of an Archipelago game may show: all shows every message and the tracker, mine only messages about you, tracker no messages.", "off|all|mine|tracker"},
};

const char* smoothing_for(const std::string& a, const std::string& scale)
{
    if (a == "smaa") return "smaa"; if (a == "fxaa") return "fxaa"; if (a == "off") return "off";
    return scale == "1" ? "title" : "smaa";
}

namespace {
const char BLANK[] = " \t\r";
std::string trim(const std::string& s)
{
    const size_t a = s.find_first_not_of(BLANK);
    return a == std::string::npos ? "" : s.substr(a, s.find_last_not_of(BLANK) - a + 1);
}
bool same(const std::string& a, const char* b)
{
    if (a.size() != strlen(b)) return false;
    for (size_t i = 0; i < a.size(); i++) if (tolower((unsigned char)a[i]) != tolower((unsigned char)b[i])) return false;
    return true;
}
/* one line of the text: [from, end) without its line end */
struct Line { size_t from, end, next; };
bool line_at(const std::string& t, size_t at, Line& l)
{
    if (at >= t.size()) return false;
    l.from = at; const size_t n = t.find('\n', at);
    l.next = n == std::string::npos ? t.size() : n + 1;
    l.end = n == std::string::npos ? t.size() : n;
    if (l.end > l.from && t[l.end - 1] == '\r') l.end--;
    return true;
}
/* the place of the value in the line, if the line sets this key */
bool value_in(const std::string& t, const Line& l, const char* key, size_t& a, size_t& b)
{
    const size_t eq = t.find('=', l.from);
    if (eq == std::string::npos || eq >= l.end || trim(t.substr(l.from, eq - l.from)) != key) return false;
    a = eq + 1; while (a < l.end && strchr(BLANK, t[a])) a++;
    b = a; while (b < l.end && t[b] != ';' && t[b] != '#') b++;
    while (b > a && strchr(BLANK, t[b - 1])) b--;
    return true;
}
bool header(const std::string& t, const Line& l, std::string& name)
{
    const std::string s = trim(t.substr(l.from, l.end - l.from));
    const size_t e = s.find(']');
    if (s.empty() || s[0] != '[' || e == std::string::npos) return false;
    name = trim(s.substr(1, e - 1)); return true;
}
bool read_all(const std::string& path, std::string& out)
{
    FILE* f = fopen(path.c_str(), "rb"); if (!f) return false;
    char b[4096]; size_t n; out.clear();
    while ((n = fread(b, 1, sizeof b, f)) && out.size() < (4u << 20)) out.append(b, n);
    fclose(f); return true;
}
/* beside the old file first, then in its place in one step: a crash or a full disk leaves the old one */
bool write_all(const std::string& path, const std::string& text)
{
    const std::string part = path + ".new";
    FILE* f = fopen(part.c_str(), "wb"); if (!f) return false;
    const bool whole = fwrite(text.data(), 1, text.size(), f) == text.size();
    if (fclose(f) || !whole) { remove(part.c_str()); return false; }
#ifdef _WIN32
    for (int i = 0; i < 10; i++) {          /* a launcher or a virus scanner may hold it for a moment */
        if (MoveFileExA(part.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) return true;
        Sleep(30);
    }
    remove(part.c_str()); return false;
#else
    return rename(part.c_str(), path.c_str()) == 0;
#endif
}
}

bool ini_write(const std::string& path, const std::string& text) { return write_all(path, text); }

bool IniText::usable(const std::string& b)
{
    return b.size() < (1u << 20) && b.find('\0') == std::string::npos && b.compare(0, 2, "\xFF\xFE") && b.compare(0, 2, "\xFE\xFF");
}

bool IniText::get(const char* section, const char* key, std::string& value) const
{
    bool here = false; Line l; std::string name;
    for (size_t at = 0; line_at(text, at, l); at = l.next) {
        size_t a, b;
        if (header(text, l, name)) here = same(name, section);
        else if (here && value_in(text, l, key, a, b)) { value = text.substr(a, b - a); return true; }
    }
    return false;
}

void IniText::set(const char* section, const char* key, const std::string& value, const char* comment)
{
    const char* const nl = text.empty() || text.find("\r\n") != std::string::npos ? "\r\n" : "\n";
    bool here = false, found = false; Line l; std::string name; size_t add = 0;
    for (size_t at = 0; line_at(text, at, l); at = l.next) {
        size_t a, b;
        if (header(text, l, name)) { here = same(name, section) && !found; if (here) { found = true; add = l.next; } continue; }
        if (!here) continue;
        if (value_in(text, l, key, a, b)) {
            const bool tight = b < l.end && (text[b] == ';' || text[b] == '#');
            text.replace(a, b - a, value + (tight ? " " : "")); return;
        }
        if (!trim(text.substr(l.from, l.end - l.from)).empty()) add = l.next;       /* after the section's last line that is not blank */
    }
    if (!found) {
        if (!text.empty()) { if (text.back() != '\n') text += nl; text += nl; }
        text += std::string("[") + section + "]" + nl; add = text.size();
    } else if (add == text.size() && text.back() != '\n') { text += nl; add = text.size(); }
    std::string line = comment ? std::string("; ") + comment + nl : "";
    line += std::string(key) + " = " + value + nl;
    text.insert(add, line);
}

std::string setting_valid(SettingId id, const std::string& given)
{
    const std::string v = trim(given); const char* c = SETTING[id].choices;
    if (id == SET_MONITOR) return v.size() == 1 && isdigit((unsigned char)v[0]) ? v : "";
    if (id == SET_DEADZONE) {
        char* e; const long n = strtol(v.c_str(), &e, 10); return v.empty() || *e || n < 0 || n > 40 ? "" : std::to_string(n);
    }
    if (id == SET_WINDOW_SIZE) {
        unsigned w, h; char end, out[32];
        if (sscanf(v.c_str(), "%u%*1[xX]%u%c", &w, &h, &end) != 2 || w < 320 || h < 240 || w > 16384 || h > 16384) return "";
        snprintf(out, sizeof out, "%ux%u", w, h); return out;
    }
    std::string w = v;
    /* never the exclusive kind, which changes the display's own mode: leaving it once left the desktop at 1024x768 (run 340) */
    if (id == SET_MODE && (same(v, "fullscreen") || same(v, "exclusive"))) w = "borderless";
    if (!strcmp(c, "true|false")) {
        if (same(v, "1") || same(v, "on") || same(v, "yes")) w = "true";
        if (same(v, "0") || same(v, "off") || same(v, "no")) w = "false";
    }
    if (id == SET_SCALE && (v == "1.0" || v == "2.0" || v == "3.0")) w = v.substr(0, 1);
    for (const char* p = c; *p; ) {
        const size_t n = strcspn(p, "|"); const std::string one(p, n);
        if (same(w, one.c_str())) return one;
        p += n + (p[n] == '|');
    }
    return "";
}

void Settings::start()
{
    for (int i = 0; i < SETTINGS; i++) { value[i] = SETTING[i].standard; from[i] = From::Default; }
}

void Settings::read_file()
{
    IniText t; if (path.empty() || !read_all(path, t.text)) return;
    if (!IniText::usable(t.text)) { notes.push_back(path + " is not a text file: the defaults count"); return; }
    if (!t.text.compare(0, 3, "\xEF\xBB\xBF")) t.text.erase(0, 3);
    for (int i = 0; i < SETTINGS; i++) {
        std::string v; if (fixed((SettingId)i) || !t.get(SETTING[i].section, SETTING[i].key, v)) continue;
        const std::string ok = setting_valid((SettingId)i, v);
        if (ok.empty()) { notes.push_back(std::string(SETTING[i].section) + "/" + SETTING[i].key + ": \"" + v.substr(0, 60) + "\" is not possible, " + SETTING[i].standard + " is used"); continue; }
        value[i] = ok; from[i] = From::File;
    }
}

void Settings::complete_file()
{
    if (path.empty()) return;
    IniText t; std::string was;
    const bool there = read_all(path, t.text);
    if (there && !IniText::usable(t.text)) {        /* keep what it was, under another name */
        const std::string aside = path + ".damaged";
#ifdef _WIN32
        CopyFileA(path.c_str(), aside.c_str(), FALSE);
#endif
        notes.push_back("kept as " + aside + "; a new file is written"); t.text.clear();
    }
    if (!t.text.compare(0, 3, "\xEF\xBB\xBF")) t.text.erase(0, 3);
    was = t.text;
    if (t.text.empty()) t.text = "; Settings of the PC build of Sly Cooper: Thieves in Time. The game's menu (Options, PC) writes this file too.\r\n"
                                 "; A missing or impossible value counts as its default. Lines that the game does not know are kept.\r\n";
    std::string v;
    for (int i = 0; i < SETTINGS; i++)
        if (!t.get(SETTING[i].section, SETTING[i].key, v))
            t.set(SETTING[i].section, SETTING[i].key, SETTING[i].standard, SETTING[i].comment);
    if (t.text != was && !write_all(path, t.text)) notes.push_back("could not write " + path);
}

bool Settings::force(SettingId id, const std::string& v, From w)
{
    const std::string ok = setting_valid(id, v); if (ok.empty()) return false;
    if (w >= from[id]) { value[id] = ok; from[id] = w; }
    return true;
}

bool Settings::force(const char* name, const std::string& v, From w)
{
    for (int i = 0; i < SETTINGS; i++) {
        const std::string n = std::string(SETTING[i].section) + "/" + SETTING[i].key;
        if (same(n, name)) return force((SettingId)i, v, w);
    }
    return false;
}

bool Settings::change(SettingId id, const std::string& v)
{
    const std::string ok = setting_valid(id, v); if (ok.empty() || fixed(id)) return false;
    value[id] = ok; from[id] = From::File;
    if (path.empty()) return true;
    IniText t; read_all(path, t.text);
    if (!IniText::usable(t.text)) { complete_file(); read_all(path, t.text); }
    if (!t.text.compare(0, 3, "\xEF\xBB\xBF")) t.text.erase(0, 3);
    t.set(SETTING[id].section, SETTING[id].key, ok, SETTING[id].comment);
    return write_all(path, t.text);
}
