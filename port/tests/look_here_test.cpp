/* F9's saving (look_here.cpp) without a game: this plays the engine's part. Its own folder in %TEMP%, limit 1 MB. Build: build_look_here_test.bat. */
#define LOOK_HERE_LIMIT (1ull << 20)
#include "../look_here.cpp"
static int bad; static void check(bool ok, const char* what) { printf("%s %s\n", ok ? "pass" : "FAIL", what); bad += !ok; }
int main()
{
    std::error_code e; const fs::path home = fs::temp_directory_path() / ("look_here_test_" + std::to_string(GetCurrentProcessId())), data = home / "data";
    fs::create_directories(home, e);
    look_here_start(home, data);
    check(s_all == data / "logs" / "play", "no play sessions folder: the data folder's");
    check(!fs::exists(s_all, e), "nothing is made before the first F9");
    check(getenv("RSX_CAPTURE") && getenv("RSX_CAPTURE_TRIGGER") && getenv("PS3RECOMP_FRAME_GRAB"), "the engine is told where");
    const fs::path grab = getenv("PS3RECOMP_FRAME_GRAB"); const std::string req = grab.string() + ".req", ppm = grab.string() + ".ppm", tmp = ppm + ".tmp";
    look_here_mark(1);
    for (int i = 0; i < 200 && !fs::exists(req, e); i++) Sleep(5);
    check(fs::exists(req, e), "the picture is asked for");
    if (FILE* f = fopen(tmp.c_str(), "wb")) { fprintf(f, "P6\n64 32\n255\n"); for (int i = 0; i < 64 * 32; i++) { fputc(200, f); fputc(100, f); fputc(10, f); } fclose(f); fs::rename(tmp, ppm, e); fs::remove(req, e); }
    for (int i = 0; i < 600 && s_busy; i++) Sleep(5);
    check(fs::exists(s_mine / "capture", e), "the frame is asked for");
    check(fs::file_size(s_mine / "look_1.png", e) > 60 && !fs::exists(ppm, e), "a PNG, and the raw picture is gone");
    fs::remove(s_mine / "capture", e);
    if (FILE* f = fopen((s_mine / "frame_1.rsxcap").string().c_str(), "wb")) { std::vector<char> b(1 << 20); fwrite(b.data(), 1, b.size(), f); fclose(f); }
    look_here_mark(2); for (int i = 0; i < 600 && s_busy; i++) Sleep(5);
    check(!fs::exists(req, e) && !fs::exists(s_mine / "capture", e) && fs::exists(s_mine / "frame_1.rsxcap", e), "at the limit: nothing asked for, nothing deleted");
    fs::create_directories(home / "work" / "logs" / "play", e); _putenv_s("RSX_CAPTURE", ""); _putenv_s("PS3RECOMP_FRAME_GRAB", "");
    look_here_start(home, data); check(s_all == home / "work" / "logs" / "play", "with a play sessions folder: that one");
    _putenv_s("RSX_CAPTURE", "x"); s_mine.clear(); look_here_start(home, data); check(s_mine.empty(), "started by the play file: left to the watcher");
    fs::remove_all(home, e); printf("%d failed\n", bad); return bad != 0;
}
