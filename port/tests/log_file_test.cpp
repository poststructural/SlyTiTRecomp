/* The game's own log however it is started, the launcher's copy of it, the ten newest kept, and what is said about a controller. */
#include <windows.h>
#include "../log_file.h"
#include "../pad_log.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
namespace fs = std::filesystem;
static int bad, n;
#define CHECK(x) (n++, (x) ? 0 : (bad++, fprintf(stderr, "line %d: %s\n", __LINE__, #x)))
static std::string text(const fs::path& p) { std::ifstream f(p, std::ios::binary); return {std::istreambuf_iterator<char>(f), {}}; }
static std::vector<fs::path> logs(const fs::path& d) { std::vector<fs::path> v; std::error_code e; for (auto& i : fs::directory_iterator(d / "logs", e)) if (i.path().filename().string().rfind("sly4_", 0) == 0) v.push_back(i.path()); return v; }
static size_t count(const std::string& s, const char* w) { size_t k = 0; for (size_t i = 0; (i = s.find(w, i)) != s.npos; i++) k++; return k; }

/* The child: the game's side. */
static int child(const char* data, bool launcher, bool killed)
{
    open_log(data, launcher);
    for (int i = 0; i < 20000; i++) printf("line %d\n", i);
    fflush(stdout); fprintf(stderr, "on stderr\n"); printf("the end\n");
    if (killed) { fflush(stdout); TerminateProcess(GetCurrentProcess(), 7); }
    exit(3);
}
enum Way { NONE, FILE_, PIPE_, PIPE_CLOSED };
static DWORD run(const fs::path& d, Way way, bool launcher, bool killed, std::string* got)
{
    char me[MAX_PATH]; GetModuleFileNameA(nullptr, me, sizeof me);
    std::string c = std::string("\"") + me + "\" child \"" + d.string() + "\" " + (launcher ? "1" : "0") + (killed ? " 1" : " 0");
    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE}; HANDLE r = nullptr, w = nullptr; const fs::path f = d / "given.txt";
    if (way == FILE_) w = CreateFileA(f.string().c_str(), GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_ALWAYS, 0, nullptr);
    if (way >= PIPE_) { CreatePipe(&r, &w, &sa, 0); SetHandleInformation(r, HANDLE_FLAG_INHERIT, 0); }
    STARTUPINFOA si{sizeof si}; PROCESS_INFORMATION pi{};
    if (way != NONE) { si.dwFlags = STARTF_USESTDHANDLES; si.hStdOutput = si.hStdError = w; }
    if (!CreateProcessA(nullptr, c.data(), nullptr, nullptr, way != NONE, DETACHED_PROCESS, nullptr, nullptr, &si, &pi)) return 99;
    if (w) CloseHandle(w);
    if (way == PIPE_CLOSED) CloseHandle(r);
    if (way == PIPE_) { char b[4096]; DWORD k; while (ReadFile(r, b, sizeof b, &k, nullptr) && k) got->append(b, k); CloseHandle(r); }
    DWORD code = 98; if (WaitForSingleObject(pi.hProcess, 20000)) TerminateProcess(pi.hProcess, 97); GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess); CloseHandle(pi.hThread); if (way == FILE_) *got = text(f); return code;
}
static bool whole(const std::string& s) { return count(s, "line ") == 20000 && count(s, "on stderr") == 1 && count(s, "the end") == 1; }

int main(int argc, char** argv)
{
    if (argc > 4 && !strcmp(argv[1], "child")) return child(argv[2], argv[3][0] == '1', argv[4][0] == '1');
    const fs::path top = fs::temp_directory_path() / ("log file test " + std::to_string(GetCurrentProcessId())); int k = 0;
    auto place = [&] { fs::path d = top / std::to_string(k++); fs::create_directories(d); return d; };
    { auto d = place(); std::string g; CHECK(run(d, NONE, false, false, &g) == 3); CHECK(logs(d).size() == 1 && whole(text(logs(d)[0]))); }           /* a double-click */
    { auto d = place(); std::string g; CHECK(run(d, NONE, true, false, &g) == 3); CHECK(logs(d).size() == 1 && whole(text(logs(d)[0]))); }
    for (Way w : {FILE_, PIPE_}) { auto d = place(); std::string g; CHECK(run(d, w, true, false, &g) == 3); CHECK(logs(d).size() == 1 && whole(text(logs(d)[0]))); CHECK(whole(g) && g.rfind("Log: ", 0) == 0); }
    { auto d = place(); std::string g; CHECK(run(d, PIPE_CLOSED, true, false, &g) == 3); CHECK(logs(d).size() == 1 && whole(text(logs(d)[0]))); }     /* nobody reads: the game goes on */
    { auto d = place(); std::string g; CHECK(run(d, FILE_, false, false, &g) == 3); CHECK(logs(d).empty() && whole(g)); }                              /* the play files, the tests */
    { auto d = place(); std::string g; CHECK(run(d, FILE_, true, true, &g) == 7); CHECK(logs(d).size() == 1 && whole(text(logs(d)[0]))); }             /* killed: its own log is whole */
    { auto d = place(); std::string g; fs::create_directories(d / "logs" / "sly4_20200101_000000.log.d");
      for (int i = 0; i < 14; i++) { char b[64]; snprintf(b, sizeof b, "sly4_202001%02d_120000.log", i + 1); std::ofstream(d / "logs" / b) << i; }
      for (const char* o : {"other.log", "sly4_notes.log", "sly4_20200101_120000.txt", "sly4_20200101_120000 copy.log", "sly4_20200101_120000_2x.log"}) std::ofstream(d / "logs" / o) << "keep";
      CHECK(run(d, NONE, false, false, &g) == 3); int old = 0; for (int i = 0; i < 14; i++) { char b[64]; snprintf(b, sizeof b, "sly4_202001%02d_120000.log", i + 1); const bool there = fs::exists(d / "logs" / b); CHECK(there == (i >= 5)); old += there; }
      CHECK(old == 9); for (const char* o : {"other.log", "sly4_notes.log", "sly4_20200101_120000.txt", "sly4_20200101_120000 copy.log", "sly4_20200101_120000_2x.log", "sly4_20200101_000000.log.d"}) CHECK(fs::exists(d / "logs" / o)); }
    { auto d = place(); std::string g; for (int i = 0; i < 3; i++) CHECK(run(d, NONE, true, false, &g) == 3); CHECK(logs(d).size() == 3); }            /* three starts in a second */

    PadFirsts f; CellPadHostPad p{}; p.lx = p.ly = p.rx = p.ry = 128;
    CHECK(f.look(p).empty()); p.buttons = CELL_PAD_CTRL_CROSS | CELL_PAD_CTRL_L2; auto v = f.look(p); CHECK(v.size() == 2 && v[0] == "first press of L2" && v[1] == "first press of Cross");
    CHECK(f.look(p).empty()); p.buttons = 0; f.look(p); p.buttons = CELL_PAD_CTRL_CROSS; CHECK(f.look(p).empty()); p.buttons = 0;
    p.lx = 160; CHECK(f.look(p).empty()); p.lx = 0; v = f.look(p); CHECK(v.size() == 1 && v[0] == "left stick moves (-128 0)"); CHECK(f.look(p).empty());
    p.ry = 255; v = f.look(p); CHECK(v.size() == 1 && v[0] == "right stick moves (0 127)"); CHECK(f.look(p).empty());
    p.has_accel = 1; p.accel[1] = 9.80665f; v = f.look(p); CHECK(v.size() == 1 && v[0] == "motion sensor's first reading 0.00 1.00 0.00 g"); p.accel[0] = 1; CHECK(f.look(p).empty());
    p.accel[0] = 5; v = f.look(p); CHECK(v.size() == 1 && v[0].find("moves 0.51 1.00 0.00") != std::string::npos); CHECK(f.look(p).empty());
    std::error_code e; fs::remove_all(top, e);
    printf("%d of %d checks passed\n", n - bad, n); return bad != 0;
}
