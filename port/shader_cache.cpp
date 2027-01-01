#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "shader_cache.h"
#include <cstdio>
#include <fstream>
#include <iterator>
#include <vector>
namespace fs = std::filesystem;

std::string program_id()
{
    char name[MAX_PATH] = ""; GetModuleFileNameA(nullptr, name, sizeof name - 1);
    const char* const image = (const char*)GetModuleHandleA(nullptr);
    const auto* nt = (const IMAGE_NT_HEADERS*)(image + ((const IMAGE_DOS_HEADER*)image)->e_lfanew);
    std::error_code e; const auto size = fs::file_size(name, e);
    char id[64]; snprintf(id, sizeof id, "%08lx %llu", nt->FileHeader.TimeDateStamp, e ? 0ull : (unsigned long long)size);
    return id;
}

/* Only what the engine writes there; anything else in the folder is not ours. */
static bool is_ours(const fs::path& p)
{
    const std::string n = p.filename().string(), x = p.extension().string();
    return x == ".dxbc" || n.ends_with(".dxbc.tmp") || n == "pipelines.bin" || n == "pipelines.bin.old" || n == "guest_pipelines.txt" || n == "guest_programs.bin";
}

std::string shader_cache_folder(const fs::path& data, const std::string& program)
{
    const fs::path dir = data / "shader_cache", mark = dir / "program.txt";
    std::error_code e; fs::create_directories(dir, e);
    std::string was; { std::ifstream f(mark, std::ios::binary); was.assign(std::istreambuf_iterator<char>(f), {}); }
    if (was == program) return dir.string();
    std::vector<fs::path> old;
    for (fs::directory_iterator i(dir, e), end; !e && i != end; i.increment(e)) if (is_ours(i->path())) old.push_back(i->path());
    for (auto& p : old) if (!fs::remove(p, e) && e) return "";      /* still in use: this start does without */
    if (!old.empty()) printf("[start] shader cache: %zu files of another build removed\n", old.size());
    { std::ofstream f(mark, std::ios::binary | std::ios::trunc); f << program; if (!f.flush()) return ""; }
    return dir.string();
}
