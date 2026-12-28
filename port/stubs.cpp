/*
 * Game-specific hooks for the Thieves in Time port.
 *
 * SPURS and cellSync are not emulated: the game's calls go to the lifted
 * libsre.prx from the owner's own firmware. The game's SPU programs and the
 * SPURS kernels and policy modules are lifted too, and registered here.
 */

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>

#include <windows.h>

#include "libsre_recomp.h"
#include "prx_loader.h"

extern "C" void ppu_register_function(uint64_t addr, void (*fn)(ppu_context*));
#ifdef SLY4_HAVE_SPU
extern "C" void sly4_spu_register_all(void);
#endif

static const uint32_t LIBSRE_BASE = 0x30000000u;   /* ppu_lifter --base */

static const prx_export k_libsre_exports[] = {
#include "libsre_exports.inc"
};

static void register_lifted(uint32_t addr, void (*fn)(void*))
{
    ppu_register_function(addr, reinterpret_cast<void (*)(ppu_context*)>(fn));
}

/* SLY4_LIBSRE_IMAGE, or libsre_image.bin beside the executable. */
static std::string libsre_image_path()
{
    if (const char* e = getenv("SLY4_LIBSRE_IMAGE"))
        if (*e) return e;
    char exe[MAX_PATH] = {0};
    GetModuleFileNameA(nullptr, exe, sizeof exe - 1);
    std::string p(exe);
    size_t cut = p.find_last_of("\\/");
    return (cut == std::string::npos ? std::string() : p.substr(0, cut + 1)) + "libsre_image.bin";
}

extern "C" void ps3_load_prx_modules(void)
{
    static_assert(sizeof(prx_func_entry) == sizeof(libsre_function_table[0]),
                  "prx_loader.h and the lifter disagree on the table entry");

    const std::string path = libsre_image_path();
    prx_module m = {};
    m.name         = "libsre";
    m.base         = LIBSRE_BASE;
    m.image        = prx_image_load_file(path.c_str(), &m.image_size);
    m.funcs        = reinterpret_cast<const prx_func_entry*>(libsre_function_table);
    m.func_count   = libsre_function_table_count;
    m.exports      = k_libsre_exports;
    m.export_count = sizeof k_libsre_exports / sizeof k_libsre_exports[0];

    /* Carrying on would silently give the game the HLE cellSpurs instead, and
     * every later symptom would point at the wrong code. */
    if (!m.image || !prx_load_module(&m, register_lifted).ok) {
        fprintf(stderr, "ERROR: could not load the lifted libsre image: %s\n", path.c_str());
        exit(1);
    }

#ifdef SLY4_HAVE_SPU
    sly4_spu_register_all();
#endif
}
