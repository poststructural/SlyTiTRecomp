/* port/settings.cpp: reading, writing, damaged files, and a file changed the way a launcher does it. build_settings_test.bat */
#include "../settings.h"
#include <cstdio>
#include <cstdlib>
static int fails;
static void check(bool ok, const char* what) { printf("[%s] %s\n", ok ? "PASS" : "FAIL", what); fails += !ok; }
static const char* const F = "settings_test.ini";
static void put(const std::string& s) { FILE* f = fopen(F, "wb"); fwrite(s.data(), 1, s.size(), f); fclose(f); }
static std::string got(const char* p = F) { std::string s; if (FILE* f = fopen(p, "rb")) { char b[9000]; s.assign(b, fread(b, 1, sizeof b, f)); fclose(f); } return s; }
static Settings load() { Settings s; s.path = F; s.start(); s.read_file(); s.complete_file(); return s; }
static bool has(const std::string& s, const char* p) { return s.find(p) != std::string::npos; }
static bool standard(const Settings& s) { for (int i = 0; i < SETTINGS; i++) if (s.value[i] != SETTING[i].standard) return false; return true; }
int main()
{
    remove(F);
    Settings s = load(); const std::string fresh = got();
    check(standard(s) && s.notes.empty(), "no file: the defaults");
    bool all = true; std::string v; for (auto& i : SETTING) all &= IniText{fresh}.get(i.section, i.key, v) && v == i.standard;
    check(all, "no file: a new one with every key");
    bool plain = true, comments = true;
    for (size_t a = 0; a < fresh.size(); ) { size_t e = fresh.find('\n', a); const std::string l = fresh.substr(a, e - a); if (l[0] == ';' && has(l, "=")) comments = false; a = e + 1; }
    for (char c : fresh) plain &= c == '\r' || c == '\n' || (c >= 32 && c < 127);
    check(comments, "no comment reads like a setting"); check(plain && (unsigned char)fresh[0] != 0xEF, "plain text without a BOM");
    s = load(); check(got() == fresh, "a second start leaves the file as it is");
    check(s.change(SET_FPS, "60") && load().value[SET_FPS] == "60", "a change is in the file at once");
    check(got().size() == fresh.size(), "and nothing else in it changed");

    put("# mine\n[display]\nfps=60 ; both\nFPS = 30\nfuture_key = 7\n\n[Other]\nfps = 1\n");
    s = load(); std::string t = got();
    check(s.value[SET_FPS] == "60" && s.from[SET_FPS] == From::File, "section in small letters, comment after the value, key in its own case");
    check(has(t, "# mine\n") && has(t, "future_key = 7") && has(t, "[Other]\nfps = 1") && has(t, "FPS = 30"), "comments and unknown lines stay");
    check(!has(t, "\r"), "line ends stay as they were");
    s.change(SET_FPS, "30"); check(has(got(), "fps=30 ; both"), "only the value changes in its line");

    /* a launcher replaces the file while the game runs: the next change must not undo that */
    s = load(); t = got(); IniText l{t}; l.set("Display", "mode", "borderless"); put(l.text); s.change(SET_VSYNC, "false");
    Settings n = load(); check(n.value[SET_MODE] == "borderless" && n.value[SET_VSYNC] == "false", "a change from outside survives the game's own write");
    t = got(); IniText f{t}; f.set("Display", "mode", "fullscreen"); put(f.text); n = load(); n.change(SET_FPS, "60"); t = got();
    check(n.value[SET_MODE] == "borderless" && t.find("mode = fullscreen") != std::string::npos, "fullscreen counts as borderless and stays in the file as written");
    check(n.force(SET_MODE, "fullscreen", From::CommandLine) && n.value[SET_MODE] == "borderless" && setting_valid(SET_MODE, "exclusive") == "borderless", "the same from the command line, and for exclusive");

    put("[Display]\nfps = 45\nmode = \nmonitor = -3\nwindow_size = big\nvsync = maybe\n[Graphics]\nresolution_scale = 9\nsoft_shadows=off\n");
    s = load(); check(s.value[SET_FPS] == "30" && s.value[SET_MODE] == "windowed" && s.value[SET_MONITOR] == "0" && s.value[SET_WINDOW_SIZE] == "1280x720" && s.value[SET_VSYNC] == "true" && s.value[SET_SCALE] == "1", "impossible values: the defaults");
    check(s.notes.size() == 6 && s.value[SET_SOFT_SHADOWS] == "false", "each is named in the log, and a good value beside them counts");
    put("[Display\nfps\n===\n]][[\n= 60\n\xC3\xA9 = 1\nfps = 60"); s = load(); check(standard(s), "nonsense: the defaults");
    std::string junk; srand(7); for (int i = 0; i < 5000; i++) junk += (char)rand(); put(junk); s = load();
    check(standard(s) && IniText::usable(got()) && got((std::string(F) + ".damaged").c_str()) == junk, "not a text file: the defaults, a new file, the old one kept beside it");
    put(""); check(standard(load()) && got() == fresh, "an empty file is filled");
    put(fresh.substr(0, fresh.size() / 2)); s = load(); check(standard(s), "a file cut in the middle");
    put("\xEF\xBB\xBF[Display]\r\nfps = 60\r\n"); s = load(); check(s.value[SET_FPS] == "60" && (unsigned char)got()[0] == '[', "a BOM is read over and not written again");
    bool any = true; for (int k = 0; k < 3000; k++) { std::string m = fresh; for (int j = 0; j < 6; j++) m[rand() % m.size()] = (char)(rand() % 255 + 1); put(m); s = load(); for (int i = 0; i < SETTINGS; i++) any &= !setting_valid((SettingId)i, s.value[i]).empty(); }
    check(any, "3000 files with random damage: always a possible value");

    put("[Display]\nfps = 30\n"); s = Settings{}; s.path = F; s.start(); s.force(SET_FPS, "60", From::Environment); s.read_file(); s.complete_file();
    check(s.value[SET_FPS] == "60" && s.fixed(SET_FPS) && !s.change(SET_FPS, "30") && has(got(), "fps = 30"), "an environment variable wins, is fixed, and does not reach the file");
    s.force("display/fps", "30", From::CommandLine); check(s.value[SET_FPS] == "30" && s.from[SET_FPS] == From::CommandLine, "the command line wins over it");
    check(!s.force("Display/nothing", "1", From::CommandLine) && !s.force("Display/fps", "31", From::CommandLine), "unknown names and values are refused");
    s = Settings{}; s.path = "no_such_folder/settings.ini"; s.start(); s.read_file(); s.complete_file(); check(standard(s) && s.notes.size() == 1, "a folder that cannot be written: the defaults, and a line in the log");
    auto sm = [](const char* v, const char* scale) { return std::string(smoothing_for(v, scale)); };
    check(sm("auto", "1") == "title" && sm("auto", "2") == "smaa" && sm("auto", "3") == "smaa" && sm("off", "1") == "off" && sm("smaa", "1") == "smaa" && sm("fxaa", "3") == "fxaa", "edge smoothing: the game's own at 1, and what the player picked");
    remove(F); remove((std::string(F) + ".damaged").c_str());
    printf("%s\n", fails ? "FAILED" : "all passed"); return fails != 0;
}
