/* Everything the play files used to set up, so that the exe starts by itself, from any folder. A variable that is set wins over
 * what is found here, so the test runs and the play files stay as they are. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "startup.h"
#include "look_here.h"
#include "log_file.h"
#include "shader_cache.h"
#include "settings.h"
#include "bindings.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <io.h>

namespace {
namespace fs = std::filesystem;
const char* var(const char* n) { const char* e = getenv(n); return e && *e ? e : nullptr; }
void unless_set(const char* n, const std::string& v) { if (!getenv(n)) _putenv_s(n, v.c_str()); }
bool is(const fs::path& p) { std::error_code e; return fs::exists(p, e); }
fs::path full(const std::string& p) { std::error_code e; fs::path f = fs::absolute(p, e); return e ? fs::path(p) : f.lexically_normal(); }

int fault(const std::string& text) { return start_fault(text); }

/* The same folder, however it is written: letter case, slashes, a relative path, a link. */
bool same_folder(const fs::path& a, const fs::path& b)
{
    std::error_code e; if (fs::equivalent(a, b, e)) return true;
    const std::string x = a.lexically_normal().string(), y = b.lexically_normal().string(); return !_stricmp(x.c_str(), y.c_str());
}
/* One name for a folder in all its spellings, for the lock. */
std::string one_name(const std::string& p)
{
    std::error_code e; fs::path c = fs::canonical(p, e); std::string s = (e ? full(p) : c).string();
    while (s.size() > 3 && (s.back() == '\\' || s.back() == '/')) s.pop_back();
    CharLowerBuffA(s.data(), (DWORD)s.size()); for (char& c : s) if (c == '\\' || c == '/') c = '_';
    return s;
}
/* "C:\some folder\" in quotes reaches a program as C:\some folder" */
std::string folder_arg(std::string v) { if (!v.empty() && v.back() == '"') v.back() = '\\'; return v; }

/* General/console: a window that follows the log file. The game writes to the file alone, so nothing done in the window holds it up. */
DWORD WINAPI follow(LPVOID)
{
    const HANDLE in = CreateFileA(log_path().c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    const HANDLE to = CreateFileA("CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (in == INVALID_HANDLE_VALUE || to == INVALID_HANDLE_VALUE) return 0;
    static char b[16384]; DWORD n, w;
    for (;;) { if (ReadFile(in, b, sizeof b, &n, nullptr) && n) WriteFile(to, b, n, &w, nullptr); else Sleep(100); }
}
void open_console()
{
    const HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE), err = GetStdHandle(STD_ERROR_HANDLE);
    if (log_path().empty() || (!GetConsoleWindow() && !AllocConsole())) return;
    SetStdHandle(STD_OUTPUT_HANDLE, out); SetStdHandle(STD_ERROR_HANDLE, err);      /* a new console takes both; crash reports belong in the file */
    SetConsoleTitleA("Sly 4: the log");
    /* Closing it would end the game on the spot, also during a save. */
    if (const HWND w = GetConsoleWindow()) DeleteMenu(GetSystemMenu(w, FALSE), SC_CLOSE, MF_BYCOMMAND);
    SetConsoleCtrlHandler(nullptr, TRUE);
    CreateThread(nullptr, 0, follow, nullptr, 0, nullptr);
}

/* `given` is the program, or a folder with the game in it. */
fs::path find_game(const fs::path& given)
{
    if (!is(given)) return {};
    std::error_code e; if (!fs::is_directory(given, e)) return given;
    for (const char* p : {"EBOOT.elf", "USRDIR/EBOOT.elf", "PS3_GAME/USRDIR/EBOOT.elf", "game/PS3_GAME/USRDIR/EBOOT.elf", "work/game/PS3_GAME/USRDIR/EBOOT.elf"})
        if (is(given / p)) return (given / p).make_preferred();
    return {};
}
}

std::string log_path()
{
    char p[1024]; const DWORD n = GetFinalPathNameByHandleA((HANDLE)_get_osfhandle(_fileno(stdout)), p, sizeof p, 0);
    if (!n || n >= sizeof p) return "";
    return !strncmp(p, "\\\\?\\", 4) ? p + 4 : p;
}
/* The PC, for a report about speed: the graphics card stands in the renderer's own line. */
static void log_pc()
{
    const auto text = [](const char* key, const char* name) {
        char v[256]; DWORD n = sizeof v;
        std::string s = RegGetValueA(HKEY_LOCAL_MACHINE, key, name, RRF_RT_REG_SZ, nullptr, v, &n) == ERROR_SUCCESS ? v : "?";
        while (!s.empty() && s.back() == ' ') s.pop_back();
        return s;
    };
    const char* const windows = "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";
    MEMORYSTATUSEX m{}; m.dwLength = sizeof m; GlobalMemoryStatusEx(&m);
    printf("[start] processor %s, %u threads; %.0f GB of memory; Windows build %s\n",
           text("HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", "ProcessorNameString").c_str(),
           (unsigned)GetActiveProcessorCount(ALL_PROCESSOR_GROUPS), m.ullTotalPhys / 1073741824.0, text(windows, "CurrentBuildNumber").c_str());
}

int start_fault(const std::string& text)
{
    fprintf(stderr, "[start] %s\n", text.c_str()); fflush(stderr);
    const std::string log = log_path();
    if (!var("SLY4_NO_BOX")) MessageBoxA(nullptr, (text + (log.empty() ? "" : "\n\nLog: " + log)).c_str(), "Sly Cooper: Thieves in Time", MB_OK | MB_ICONERROR | MB_SETFOREGROUND);
    return 2;
}

int start_up(int argc, char** argv, std::string& elf)
{
    char exe_name[MAX_PATH * 4] = ""; GetModuleFileNameA(nullptr, exe_name, sizeof exe_name - 1);
    const fs::path here = fs::path(exe_name).parent_path();
    std::string game, data_arg, saves_arg, file_arg, wrong; std::vector<std::pair<std::string, std::string>> set;
    for (int i = 1; i < argc; i++) {
        const std::string a = argv[i];
        std::string* to = a == "--game" ? &game : a == "--data" ? &data_arg : a == "--saves" ? &saves_arg : a == "--settings" ? &file_arg : nullptr;
        if (to || a == "--set") {
            if (i + 1 >= argc) { wrong = a + " needs a value"; break; }
            const std::string v = argv[++i];
            if (to) { *to = folder_arg(v); continue; }
            const size_t eq = v.find('='); if (eq == std::string::npos) { wrong = "--set wants Section/key=value"; break; }
            set.push_back({v.substr(0, eq), v.substr(eq + 1)});
        } else if (a[0] != '-' && game.empty()) game = a;           /* the program alone, as before */
        else { wrong = "unknown option: " + a; break; }
    }

    /* The port's folder: the nearest one above the exe that has the saves or the game in it, else the exe's own. */
    fs::path home = here;
    if (!is(here / "saves") && !is(here / "game"))
        for (fs::path p = here; p != p.parent_path(); p = p.parent_path()) if (is(p / "saves") || is(p / "work" / "game")) { home = p; break; }
    const char* const launcher = var("RECOMPLAUNCHER_DATA");
    fs::path data = !data_arg.empty() ? full(data_arg) : launcher ? full(launcher) : home;
    std::error_code e; fs::create_directories(data, e);
    if (same_folder(data, home)) data = home;                       /* one spelling from here on: the same settings, saves and trophies */
    open_log(data, launcher || var("RECOMPLAUNCHER"));
    if (!wrong.empty()) return fault(wrong + ".\n\nOptions: --game <EBOOT.elf or its folder> --data <folder> --saves <folder> --settings <file> --set Section/key=value");

    /* Saves that are already there stay in use, and are never moved: a new data folder without any looks in the port's own first. */
    fs::path saves = !saves_arg.empty() ? full(saves_arg) : data / "saves";
    if (saves_arg.empty() && !is(saves / "savedata") && is(home / "saves" / "savedata")) saves = home / "saves";
    if (!saves_arg.empty() || !getenv("PS3_SAVEDATA_ROOT")) _putenv_s("PS3_SAVEDATA_ROOT", (saves / "savedata").string().c_str());
    if (!saves_arg.empty() || !getenv("PS3_HDD1_ROOT")) _putenv_s("PS3_HDD1_ROOT", (saves / "hdd1").string().c_str());
    for (const char* n : {"PS3_SAVEDATA_ROOT", "PS3_HDD1_ROOT"}) fs::create_directories(var(n) ? var(n) : ".", e);

    const fs::path found = !game.empty() ? find_game(full(game)) : !find_game(data).empty() ? find_game(data) : find_game(home);
    if (found.empty() || !is(found.parent_path() / "Sly4.psarc.edat"))
        return fault("The game's files were not found.\n\nLooked for EBOOT.elf and Sly4.psarc.edat in:\n" + (!game.empty() ? full(game).string() : (home / "work" / "game" / "PS3_GAME" / "USRDIR").string() + "\nand in the folder \"game\" beside the program.") +
                     "\n\nStart with --game <folder> if they are somewhere else.");
    elf = found.string();

    /* The settings: file, then what was set from outside, which counts for this start alone. */
    Settings& s = g_settings; s.start();
    s.path = !file_arg.empty() ? full(file_arg).string() : var("SLY4_SETTINGS") ? full(var("SLY4_SETTINGS")).string() : (data / "settings.ini").string();
    const bool fresh = !is(s.path);
    for (int i = 0; i < SETTINGS; i++)
        if (const char* v = var(SETTING[i].env)) if (!s.force((SettingId)i, v, From::Environment)) { s.value[i] = v; s.from[i] = From::Environment; }      /* a value the page does not offer still counts */
    if (var("RSX_WINDOW_AT") && !s.fixed(SET_MONITOR)) s.from[SET_MONITOR] = From::Environment;
    for (auto& [name, v] : set) if (!s.force(name.c_str(), v, From::CommandLine)) return fault("--set " + name + "=" + v + ": no such setting or value.");
    s.read_file(); s.complete_file();
    printf("[settings] %s%s\n", s.path.c_str(), fresh ? " (new)" : "");
    g_bindings.path = s.path; g_bindings.load(); s.notes.insert(s.notes.end(), g_bindings.notes.begin(), g_bindings.notes.end());
    for (auto& n : s.notes) printf("[settings] %s\n", n.c_str());
    static const char* const FROM[] = {"default", "file", "environment", "command line"};
    if (s.on(SET_CONSOLE)) open_console();
    for (int i = 0; i < SETTINGS; i++) printf("[settings] %s/%s = %s (%s)\n", SETTING[i].section, SETTING[i].key, s.value[i].c_str(), FROM[(int)s.from[i]]);

    for (Device d : {KEYBOARD, CONTROLLER}) if (!g_bindings.is_standard(d))
        for (int a = 0; a < ACTIONS; a++) if (has(d, a)) printf("[settings] %s: %s = %s\n", d == KEYBOARD ? "key" : "pad", ACTION[a].name, inputs_text(d, g_bindings.in[d][a]).c_str());

    /* The engine reads its own variables; one that is set from outside stays as it is, unless the command line says otherwise. */
    auto give = [&](SettingId id, const std::string& v) { if (s.from[id] == From::CommandLine || !getenv(SETTING[id].env)) _putenv_s(SETTING[id].env, v.c_str()); };
    give(SET_FPS, s.value[SET_FPS]); _putenv_s("RSX_DISPLAY", s.value[SET_MODE].c_str()); give(SET_WINDOW_SIZE, s.value[SET_WINDOW_SIZE]); give(SET_SCALE, s.value[SET_SCALE]);
    unless_set("RSX_SMOOTH", smoothing_for(s.value[SET_ANTIALIASING], s.value[SET_SCALE]));
    give(SET_VSYNC, s.on(SET_VSYNC) ? "1" : "0"); give(SET_SOFT_SHADOWS, s.on(SET_SOFT_SHADOWS) ? "1" : "0");

    unless_set("PS3_TITLE", "Sly Cooper: Thieves in Time"); unless_set("SPU_INTERP_UNLIFTED", "1"); unless_set("PS3_VERBOSE", "0");
    unless_set("SPU_GROUP_ABOVE_NORMAL", "ApeSpurs_1SPU");     /* this one SPU thread makes all the sound; late, it crackles */
    unless_set("PS3_QUIT_GRACE_MS", "500");     /* the game never ends by itself when asked to (seven logged runs): 3 s of waiting for nothing */

    look_here_start(home, data);

    /* The trophies go to a folder relative to the current one. */
    const fs::path run = is(home / "work" / "rundir") && same_folder(data, home) ? home / "work" / "rundir" : data;
    if (!SetCurrentDirectoryA(run.string().c_str())) fprintf(stderr, "[start] could not enter %s\n", run.string().c_str());
    /* Which build wrote this log: the link time also stands at the top of the linker's map (port/tools/install_play_build.py reads it). */
    const char* const image = (const char*)GetModuleHandleA(nullptr);
    const time_t linked = (time_t)((const IMAGE_NT_HEADERS*)(image + ((const IMAGE_DOS_HEADER*)image)->e_lfanew))->FileHeader.TimeDateStamp;
    char day[32] = "?"; if (const tm* t = localtime(&linked)) strftime(day, sizeof day, "%Y-%m-%d %H:%M:%S", t);
    printf("[start] program %s, linked %s (%08x)\n", exe_name, day, (unsigned)linked);
    printf("[start] game %s\n[start] saves %s, %s\n[start] running in %s\n", elf.c_str(), var("PS3_SAVEDATA_ROOT"), var("PS3_HDD1_ROOT"), run.string().c_str());

    log_pc();

    /* Two at once would write the same saves. */
    const std::string lock = one_name(var("PS3_SAVEDATA_ROOT"));
    CreateMutexA(nullptr, FALSE, ("Local\\Sly4Recomp " + lock).substr(0, 250).c_str());
    if (GetLastError() == ERROR_ALREADY_EXISTS) return fault("The game is already running.");

    /* Compiled shaders and the list of pipelines met so far. The next start builds them ahead, on threads of the lowest
     * priority. Without it each start built about 290 again as they were first drawn: 1.6 s of waiting in all on a fast
     * PC, up to 0.5 s of it in one frame. After the lock: only one game at a time may empty the folder. */
    const char* const keep = var("SLY4_SHADER_CACHE");
    if (var("PS3RECOMP_DXBC_CACHE")) printf("[start] shader cache %s (environment)\n", var("PS3RECOMP_DXBC_CACHE"));
    else if (keep && !strcmp(keep, "0")) printf("[start] shader cache off\n");
    else {
        const std::string dir = shader_cache_folder(data, program_id());
        if (!dir.empty()) { _putenv_s("PS3RECOMP_DXBC_CACHE", dir.c_str()); unless_set("PS3RECOMP_GUEST_LIST", "0"); }   /* the list for developers: RSX_GUEST_REBUILD */
        printf("[start] shader cache %s\n", dir.empty() ? "off: its folder cannot be written" : dir.c_str());
    }
    return -1;
}
