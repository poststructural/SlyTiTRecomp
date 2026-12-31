/* See log_file.h. The game writes to one file; a thread of its own copies it to what the launcher gave us, so a slow reader there
 * holds nothing up, and the log is whole even when the process is killed. */
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include "log_file.h"
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <io.h>
#include <string>
#include <vector>
namespace fs = std::filesystem;

namespace {
constexpr size_t KEEP = 10;
HANDLE s_from = INVALID_HANDLE_VALUE, s_to = INVALID_HANDLE_VALUE;
std::atomic<long long> s_copied; std::atomic<bool> s_gone;

/* sly4_20261229_170000.log, or with _2 to _9 behind it: the names made here, and nothing else in the folder */
bool ours(const std::string& n)
{
    const char* p = "sly4_########_######"; size_t i = 0;
    for (; p[i]; i++) if (i >= n.size() || (p[i] == '#' ? n[i] < '0' || n[i] > '9' : n[i] != p[i])) return false;
    const std::string end = n.substr(i); return end == ".log" || (end.size() == 6 && end[0] == '_' && end[1] >= '2' && end[1] <= '9' && end.substr(2) == ".log");
}
void keep_newest(const fs::path& dir)
{
    std::vector<fs::path> all; std::error_code e;
    for (fs::directory_iterator i(dir, e), end; !e && i != end; i.increment(e)) if (std::error_code f; i->is_regular_file(f) && ours(i->path().filename().string())) all.push_back(i->path());
    std::sort(all.begin(), all.end(), [](const fs::path& a, const fs::path& b) { return a.stem() > b.stem(); });     /* by the time in the name */
    for (size_t i = KEEP; i < all.size(); i++) fs::remove(all[i], e);
}
DWORD WINAPI copy(LPVOID)
{
    static char b[16384]; DWORD n, w;
    while (!s_gone) {
        if (!ReadFile(s_from, b, sizeof b, &n, nullptr) || !n) { Sleep(50); continue; }
        for (DWORD at = 0; at < n; at += w) if (!WriteFile(s_to, b + at, n - at, &w, nullptr) || !w) { s_gone = true; return 0; }
        s_copied += n;
    }
    return 0;
}
/* At the end of the program the copy gets half a second for the last lines. */
void last_lines()
{
    fflush(stdout); fflush(stderr); LARGE_INTEGER size;
    for (int i = 0; i < 50 && !s_gone && GetFileSizeEx(s_from, &size) && s_copied < size.QuadPart; i++) Sleep(10);
}
}

void open_log(const fs::path& data, bool launcher)
{
    const int out = _fileno(stdout);
    const bool given = out >= 0 && _isatty(out) == 0 && GetFileType((HANDLE)_get_osfhandle(out)) != FILE_TYPE_UNKNOWN;
    if (given && !launcher) return;
    const fs::path dir = data / "logs"; std::error_code e; fs::create_directories(dir, e);
    char name[64]; const time_t t = time(nullptr); strftime(name, sizeof name, "sly4_%Y%m%d_%H%M%S", localtime(&t));
    fs::path file = dir / (std::string(name) + ".log");
    for (int i = 2; i < 10 && fs::exists(file, e); i++) file = dir / (std::string(name) + "_" + std::to_string(i) + ".log");
    const std::string log = file.string();
    if (FILE* f = fopen(log.c_str(), "wb")) fclose(f); else return;       /* a folder that cannot be written: what was given stays */
    if (out >= 0) { printf("Log: %s\n", log.c_str()); fflush(stdout); }
    if (given) DuplicateHandle(GetCurrentProcess(), (HANDLE)_get_osfhandle(out), GetCurrentProcess(), &s_to, 0, FALSE, DUPLICATE_SAME_ACCESS);
    if (!freopen(log.c_str(), "wb", stdout)) return;
    /* Without a console the three streams have no numbers: both, and what writes to Windows' own handles, share the one open file. */
    if (_fileno(stderr) < 0) (void)freopen("NUL", "w", stderr);
    const int to = _fileno(stdout);
    for (int n : {_fileno(stderr), 1, 2}) if (n != to && n >= 0) _dup2(to, n);
    const HANDLE h = (HANDLE)_get_osfhandle(to); SetStdHandle(STD_OUTPUT_HANDLE, h); SetStdHandle(STD_ERROR_HANDLE, h);
    setvbuf(stderr, nullptr, _IONBF, 0);
    keep_newest(dir);
    if (s_to == INVALID_HANDLE_VALUE) return;
    s_from = CreateFileA(log.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (s_from == INVALID_HANDLE_VALUE || !CreateThread(nullptr, 0, copy, nullptr, 0, nullptr)) return;
    atexit(last_lines);                         /* first in, so after everybody else's last words */
}
