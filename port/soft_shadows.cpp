/* Softer shadow edges (Graphics/soft_shadows), made in the engine's own translation of the title's shader. soft_shadows.h.
 *
 * The program of the light from above multiplies a smoothed comparison (unit 1) by a fade over the distance to the caster, read
 * from the same map without smoothing (unit 2). Where the nearest texel holds no caster the fade is 0, so the shadow ends in a hard
 * step along the texel. In place of that one lookup goes sly_nearest_caster: of the four texels the comparison uses, the one
 * nearest to the light. Then the comparison alone shapes the edge. Checked: docs/HANDOFF.md, "Softer shadow edges".
 *
 * Only the port's own text is in here: the rest is what the translator wrote from the player's copy of the game. When the
 * translation does not look as expected, it stays as it is. */
#include "soft_shadows.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

bool soft_shadows_rewrite(std::string& hlsl)
{
    static const std::string SAMPLE = "rsx_tex[2].Sample(rsx_samp[2], ", MAIN = "float4 main(";
    const size_t at = hlsl.find(SAMPLE), main = hlsl.find(MAIN);
    if (at == std::string::npos || main == std::string::npos || main > at || hlsl.find("rsx_tex[2]", at + SAMPLE.size()) != std::string::npos ||
        hlsl.rfind("rsx_tex[2]", at - 1) != std::string::npos || hlsl.find(MAIN, main + 1) != std::string::npos) return false;
    /* the next statement turns the texel into a depth: a dot product with one of the program's constants */
    const size_t line = hlsl.find('\n', at), next = line == std::string::npos ? line : hlsl.find('\n', line + 1);
    if (next == std::string::npos) return false;
    const std::string depth = hlsl.substr(line, next - line);
    const size_t c = depth.find("fp_constants["); unsigned k;
    if (depth.find("dot(") == std::string::npos || c == std::string::npos || depth.find("fp_constants[", c + 1) != std::string::npos || sscanf(depth.c_str() + c, "fp_constants[%u]", &k) != 1) return false;

    hlsl.replace(at, SAMPLE.size(), "sly_nearest_caster(");
    hlsl.insert(main,
        "float4 sly_nearest_caster(float2 uv) {\n"
        "    float w, h; rsx_tex[2].GetDimensions(w, h);\n"
        "    int2 i = (int2)floor(uv * float2(w, h) - 0.5), l = int2((int)w - 1, (int)h - 1); float4 best = 0; float m = 1e9;\n"
        "    for (int k = 0; k < 4; k++) {\n"
        "        float4 t = rsx_tex[2].Load(int3(clamp(i + int2(k & 1, k >> 1), int2(0, 0), l), 0));\n"
        "        float d = dot(t.xyz, fp_constants[" + std::to_string(k) + "].xyz); if (d < m) { m = d; best = t; }\n"
        "    }\n"
        "    return best;\n"
        "}\n");
    return true;
}

extern "C" int (*g_rsx_fp_rewrite)(unsigned long long, char*, size_t);
extern "C" int soft_shadows_program(unsigned long long id, char* hlsl, size_t cap)
{
    static const bool on = [] { const char* e = getenv("SLY4_SOFT_SHADOWS"); return e && e[0] == '1'; }();     /* startup.cpp sets it from the setting */
    if (!on || id != 0x884a5d8324e9b107ull) return 0;
    if (!hlsl) return 1;
    std::string s = hlsl; static bool said[2]; const bool ok = soft_shadows_rewrite(s) && s.size() < cap;
    if (ok) memcpy(hlsl, s.c_str(), s.size() + 1);
    if (!said[ok]) fprintf(stderr, "%s", ok ? "[soft shadows] the edges are softened in the translation of 884a5d8324e9b107\n"
                                            : "[soft shadows] program 884a5d8324e9b107 does not look as expected: the game's own shadows stay\n");
    said[ok] = true; return ok;
}

/* Before main, so that the replay tool has it too. */
static const bool s_given = (g_rsx_fp_rewrite = soft_shadows_program, true);
