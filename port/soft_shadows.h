#pragma once
/* Softer shadow edges: a change to the translation of one of the title's shaders (soft_shadows.cpp says which and why). */
#include <cstddef>
#include <string>
/* False, and the text as it was, when it is not laid out as expected. */
bool soft_shadows_rewrite(std::string& hlsl);
/* For the engine's g_rsx_fp_rewrite: 1 when the program was changed; without a text, whether it is one to change. */
extern "C" int soft_shadows_program(unsigned long long id, char* hlsl, size_t cap);
