/* port/menu_pages.cpp on the player's own menu files, taken out of the archive before (none in the repository).
 * menu_pages_test <folder with Scripts_UI_Common.xmb, ..FrontEnd.xmb, ..InGame.xmb>: writes <name>.new beside each result */
#include "../menu_pages.h"
#include "../menu_xmb.h"
#include <cstdio>
#include <cstdlib>
static int fails;
static void check(bool ok, const char* what) { printf("[%s] %s\n", ok ? "PASS" : "FAIL", what); fails += !ok; }
static std::vector<uint8_t> file(const std::string& p) { std::vector<uint8_t> v; if (FILE* f = fopen(p.c_str(), "rb")) { uint8_t b[65536]; size_t n; while ((n = fread(b, 1, sizeof b, f))) v.insert(v.end(), b, b + n); fclose(f); } return v; }
/* what the game does with the file (0x4FAC34): every offset once turned into an address; an offset met twice would break */
static void walk(Xmb& x, uint32_t node, uint32_t parent, std::vector<uint8_t>& seen, bool& good, int& nodes)
{
    auto once = [&](uint32_t at) { if (at + 4 > x.n || seen[at]++) good = false; };
    nodes++; if (x.u32(node + 8) != parent) good = false;
    once(node + 8); once(node + 16); once(node + 20);
    uint32_t last = 0; for (uint32_t i = 0; i < x.u16(node + 14); i++) { const uint32_t a = x.u32(node + 20) + 8 * i; once(a + 4); if (i && x.u32(a) <= last) good = false; last = x.u32(a); if (x.u32(a + 4) >= x.n) good = false; }
    for (uint32_t i = 0; i < x.u16(node + 12); i++) { const uint32_t a = x.u32(node + 16) + 4 * i; once(a); walk(x, x.u32(a), node, seen, good, nodes); }
}
int main(int argc, char** argv)
{
    if (argc < 2) return 2;
    bool fixed[SETTINGS] = {}; fixed[SET_FPS] = true;
    for (const char* n : {"Common", "FrontEnd", "InGame"}) {
        const std::string on_disk = std::string(argv[1]) + "/Scripts_UI_" + n + ".xmb", path = std::string("Scripts/UI/") + n + ".xmb"; auto d = file(on_disk);
        if (d.empty()) { printf("no %s\n", on_disk.c_str()); return 2; }
        const uint32_t size = (uint32_t)d.size(); const auto was = d; d.resize(size + MENU_ROOM);
        int before = 0, after = 0; bool good = true, good0 = true; { std::vector<uint8_t> seen(size); auto c = was; Xmb x(c.data(), size, size); walk(x, x.u32(0x14), 0, seen, good0, before); }
        check(menu_file(path.c_str()) && menu_add(path.c_str(), d.data(), size, fixed, true), n);
        Xmb x(d.data(), size, size); x.n = x.u32(0xC); std::vector<uint8_t> seen(x.n); walk(x, x.u32(0x14), 0, seen, good, after);
        printf("       %d nodes, now %d; %u bytes more\n", before, after, x.n - size); check(good0 && good && x.ok, "every offset is met once, every parent is right, attributes in order");
        for (const char* p : {"Common.3DElements.Options_PC.Menu.PcFps", "Common.3DElements.Options_PC.Data.PcControls", "Common.3DElements.Options_PC.Menu.PcArchipelago", "Common.3DElements.Options_PCKeys.Data.PcKey6", "Common.3DElements.Options_PCKeys.Menu.PcKeysDevice", "Common.3DElements.Options_PCTaken.Menu.Menu.Both", "Common.3DElements.Options_PCKeysReset.Menu.Menu.Yes", "Common.3DElements.Options_Quit.Menu.Menu.Msg", "Common.3DElements.Options.Menu.Menu.PC"}) if (*n == 'C') check(x.find(p) != 0, p);
        if (*n != 'C') check(x.find(*n == 'F' ? "FrontEnd.3DElements.MainPauseMenu.Menu.Menu.QuitGame" : "InGame.3DElements.Pause.Menu.QuitGame") != 0, "QuitGame");
        if (*n == 'I') check(x.find("InGame.3DElements.Pause.Menu.PcTracker") != 0, "PcTracker");
        if (FILE* f = fopen((on_disk + ".new").c_str(), "wb")) { fwrite(d.data(), 1, x.n, f); fclose(f); }
        /* a changed or cut file must be refused or handled, never read or written outside */
        srand(3); int refused = 0; bool kept = true;
        for (int k = 0; k < 2000; k++) { auto b = was; for (int j = 0; j < 8; j++) b[rand() % (k % 2 ? size : 4096 < size ? 4096 : size)] = (uint8_t)rand(); const uint32_t s = k % 3 ? size : rand() % size; b.resize(s); const auto c = b; b.resize(s + MENU_ROOM);
            if (!menu_add(path.c_str(), b.data(), s, fixed, true)) { refused++; kept &= !memcmp(b.data(), c.data(), s); } }
        printf("       2000 damaged files: %d refused\n", refused); check(kept, "a refused file is left as it was");
    }
    check(!menu_file("Scripts/UI/MiniGames.xmb") && menu_file("SCRIPTS\\UI\\InGame.XMB"), "other files are not touched");
    printf("%s\n", fails ? "FAILED" : "all passed"); return fails != 0;
}
