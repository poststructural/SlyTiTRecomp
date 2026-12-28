/* soft_shadows.cpp: the one lookup is swapped, nothing else; a text laid out differently stays as it is. The texts are made up. */
#include "../soft_shadows.h"
#include <cstdio>
#include <cstdlib>
extern "C" { int (*g_rsx_fp_rewrite)(unsigned long long, char*, size_t); }
static int bad;
static void check(bool ok, const char* what) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); bad += !ok; }

int main()
{
    const std::string head = "Texture2D rsx_tex[16];\n", open = "float4 main(PSInput input) : SV_TARGET {\n", look = "    a = rsx_tex[2].Sample(rsx_samp[2], (p).xy);\n",
                      depth = "    b = dot(a.xyz, fp_constants[7].xyz);\n", tail = "    return b;\n}\n", good = head + open + look + depth + tail;
    std::string s = good;
    check(soft_shadows_rewrite(s), "the expected text is changed");
    const size_t a = s.find("float4 sly_nearest_caster(float2 uv)"), m = s.find(open);
    check(a == head.size() && m != s.npos && a < m, "the helper stands before main");
    check(s.find("fp_constants[7].xyz); if (d < m)") < m, "the helper measures with the program's own constant");
    check(s.substr(m) == open + "    a = sly_nearest_caster((p).xy);\n" + depth + tail, "in main only the lookup is another");
    auto stays = [&](std::string t, const char* what) { const std::string was = t; check(!soft_shadows_rewrite(t) && t == was, what); };
    stays(head + open + depth + tail, "no lookup: stays");
    stays(head + open + look + depth + look + depth + tail, "two lookups: stays");
    stays(head + open + look + tail, "no depth after it: stays");
    stays(head + open + look + "    b = dot(fp_constants[1].xyz, fp_constants[7].xyz);\n" + tail, "two constants in the depth: stays");
    stays(s, "changed once: stays"); stays("", "no text: stays");

    _putenv_s("SLY4_SOFT_SHADOWS", "1"); char big[4096], small[8 + 256];
    snprintf(big, sizeof big, "%s", good.c_str());
    check(g_rsx_fp_rewrite && !g_rsx_fp_rewrite(1, big, sizeof big) && good == big, "another program is left alone");
    check(g_rsx_fp_rewrite(0x884a5d8324e9b107ull, nullptr, 0) == 1, "the engine can ask first");
    snprintf(small, sizeof small, "%s", good.c_str());
    check(!g_rsx_fp_rewrite(0x884a5d8324e9b107ull, small, sizeof small) && good == small, "too long for the buffer: stays");
    check(g_rsx_fp_rewrite(0x884a5d8324e9b107ull, big, sizeof big) == 1 && s == big, "the program is changed in place");
    puts(bad ? "FAILED" : "all passed"); return bad != 0;
}
