#pragma once
/* The port's settings: settings.ini, plain text, beside the saves (docs/settings.md).
 * Order: command line, environment variable, file, default. A launcher may edit the file too, so writing changes only the
 * values asked for and keeps every comment and unknown key, and the file is read again just before it is written.
 * No Windows calls in the text part (IniText), so port/tests/settings_test.cpp can check it. */
#include <string>
#include <vector>

struct IniText {
    std::string text;
    /* the value without its comment and outer blanks; section names match in any case, keys exactly */
    bool get(const char* section, const char* key, std::string& value) const;
    /* changes the value in its line, or adds the line (and the section) where it is missing */
    void set(const char* section, const char* key, const std::string& value, const char* comment = nullptr);
    static bool usable(const std::string& bytes);       /* text at all? (no NUL, no UTF-16, not huge) */
};

/* The whole text in its place in one step: a crash or a full disk leaves the old file. */
bool ini_write(const std::string& path, const std::string& text);

enum SettingId { SET_FPS, SET_MODE, SET_MONITOR, SET_WINDOW_SIZE, SET_VSYNC, SET_SCALE, SET_ANTIALIASING, SET_SOFT_SHADOWS, SET_FPS_COUNTER, SET_SKIP_LOGOS, SET_BACKGROUND, SET_CONSOLE, SET_DEADZONE, SET_MOTION, SET_ARCHIPELAGO, SETTINGS };
enum class From { Default, File, Environment, CommandLine };

struct SettingInfo {
    const char *section, *key, *standard, *env, *comment;
    const char* choices;            /* "a|b|c"; nullptr: checked by its own rule */
};
extern const SettingInfo SETTING[SETTINGS];

/* The value as it is written in the file, or "" when it is not one the setting takes. */
std::string setting_valid(SettingId id, const std::string& value);

struct Settings {
    std::string path;                       /* empty: no file, values only */
    std::string value[SETTINGS]; From from[SETTINGS]{};
    std::vector<std::string> notes;         /* what was wrong with the file, for the log */

    void start();                                               /* the defaults */
    void read_file();                                           /* a missing or damaged file leaves the defaults */
    void complete_file();                                       /* every key in the file, made new if need be */
    bool force(const char* name, const std::string& v, From w); /* "Section/key" */
    bool force(SettingId id, const std::string& v, From w);
    bool fixed(SettingId id) const { return from[id] >= From::Environment; }
    bool change(SettingId id, const std::string& v);            /* by the player: at once in the file too */
    bool on(SettingId id) const { return value[id] == "true"; }
};
extern Settings g_settings;

/* What the engine is told (RSX_SMOOTH) for Graphics/antialiasing at this internal resolution. The game's own smoothing works
 * at 720p only, so auto is "title" at 1 and the port's above that. */
const char* smoothing_for(const std::string& antialiasing, const std::string& scale);
