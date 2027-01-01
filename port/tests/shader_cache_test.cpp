/* The folder of compiled shaders: kept for one build of the program, made again for another. And which of its files are used. */
#include "../shader_cache.h"
#include "rsx_dxbc_file.h"
#include <cstdio>
#include <fstream>
#include <vector>
namespace fs = std::filesystem;
static int bad, n;
#define CHECK(x) (n++, (x) ? 0 : (bad++, fprintf(stderr, "line %d: %s\n", __LINE__, #x)))
static void put(const fs::path& p) { std::ofstream(p) << "x"; }

int main()
{
    const fs::path d = fs::absolute("shader_cache_test.tmp"); fs::remove_all(d); fs::create_directories(d);
    const fs::path c = d / "shader_cache";
    CHECK(shader_cache_folder(d, "build 1") == c.string());
    for (const char* f : {"vp_1.dxbc", "fp_2.dxbc.tmp", "pipelines.bin", "guest_programs.bin", "mine.txt"}) put(c / f);
    CHECK(shader_cache_folder(d, "build 1") == c.string());
    CHECK(fs::exists(c / "vp_1.dxbc") && fs::exists(c / "pipelines.bin"));
    CHECK(shader_cache_folder(d, "build 2") == c.string());                 /* another build: made again */
    for (const char* f : {"vp_1.dxbc", "fp_2.dxbc.tmp", "pipelines.bin", "guest_programs.bin"}) CHECK(!fs::exists(c / f));
    CHECK(fs::exists(c / "mine.txt"));
    put(c / "vp_1.dxbc"); fs::remove(c / "program.txt");                    /* of nobody knows which build */
    CHECK(shader_cache_folder(d, "build 2") == c.string() && !fs::exists(c / "vp_1.dxbc"));
    put(d / "file"); CHECK(shader_cache_folder(d / "file", "build 2").empty());     /* no folder can be made there */
    CHECK(program_id().size() > 9 && program_id() == program_id());
    fs::remove_all(d);

    std::vector<uint8_t> f(200); for (size_t i = 0; i < f.size(); i++) f[i] = (uint8_t)(i * 7);
    memcpy(f.data(), "DXBC", 4); const uint32_t size = 200; memcpy(&f[24], &size, 4);
    CHECK(rsx_dxbc_file_code(f.data(), f.size()) == 200);                   /* as written before the checksum */
    uint8_t tail[RSX_DXBC_FILE_TAIL]; rsx_dxbc_file_tail(f.data(), f.size(), tail); f.insert(f.end(), tail, tail + sizeof tail);
    CHECK(rsx_dxbc_file_code(f.data(), f.size()) == 200);
    for (size_t k = 0; k < f.size(); k++) if (k != 200) CHECK(!rsx_dxbc_file_code(f.data(), k));      /* cut off anywhere (200: the container whole) */
    for (size_t k = 0; k < f.size(); k++) { auto g = f; g[k] ^= 0x10; CHECK(!rsx_dxbc_file_code(g.data(), g.size())); }   /* any byte changed */
    f.push_back(0); CHECK(!rsx_dxbc_file_code(f.data(), f.size()));
    printf("%d checks, %d failed\n", n, bad); return bad != 0;
}
