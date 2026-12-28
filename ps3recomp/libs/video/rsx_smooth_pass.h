/* Edge smoothing of a colour target in place, before the title draws its HUD
 * over it (the Direct3D 12 engine's eng_color_target_smooth; HLSL).
 *
 * SMAA 1x by Jorge Jimenez, Jose I. Echevarria, Belen Masia, Fernando Navarro
 * and Diego Gutierrez (MIT, third_party/smaa): kSmaaPrologueHLSL, kSmaaHLSL,
 * kSmaaPassesHLSL. Luma edges with the ultra preset: it counts a step of 0.05
 * as an edge where high wants 0.1, and high left most edges of a dark scene
 * alone. Unlike smaa_passes.hlsl the offsets are worked out per pixel: the root
 * signature shows its constants to the pixel shader only. */
#ifndef RSX_SMOOTH_PASS_H
#define RSX_SMOOTH_PASS_H

#include "../../third_party/smaa/smaa_hlsl.h"   /* kSmaaHLSL */

static const char kSmaaPrologueHLSL[] =
    "cbuffer SmaaParams : register(b0) { float4 rtMetrics; };\n"
    "#define SMAA_RT_METRICS rtMetrics\n"
    "#define SMAA_PRESET_ULTRA 1\n"
    "#define SMAA_CUSTOM_SL 1\n"
    "SamplerState PointSampler : register(s0);\n"
    "SamplerState LinearSampler : register(s1);\n"
    "#define SMAATexture2D(tex) Texture2D tex\n"
    "#define SMAATexturePass2D(tex) tex\n"
    "#define SMAASampleLevelZero(tex, coord) tex.SampleLevel(LinearSampler, coord, 0)\n"
    "#define SMAASampleLevelZeroPoint(tex, coord) tex.SampleLevel(PointSampler, coord, 0)\n"
    "#define SMAASampleLevelZeroOffset(tex, coord, offset) tex.SampleLevel(LinearSampler, coord, 0, offset)\n"
    "#define SMAASample(tex, coord) tex.SampleLevel(LinearSampler, coord, 0)\n"
    "#define SMAASamplePoint(tex, coord) tex.SampleLevel(PointSampler, coord, 0)\n"
    "#define SMAASampleOffset(tex, coord, offset) tex.SampleLevel(LinearSampler, coord, 0, offset)\n"
    "#define SMAA_FLATTEN [flatten]\n"
    "#define SMAA_BRANCH [branch]\n";

static const char kSmaaPassesHLSL[] =
    "Texture2D t0 : register(t0); Texture2D t1 : register(t1); Texture2D t2 : register(t2);\n"
    "struct VSOut { float4 pos : SV_Position; float2 uv : TEXCOORD0; };\n"
    "VSOut vs_main(uint vid : SV_VertexID) {\n"
    "    float2 p = float2((vid << 1) & 2, vid & 2);\n"
    "    VSOut o; o.pos = float4(p * 2.0 - 1.0, 0.0, 1.0); o.uv = float2(p.x, 1.0 - p.y); return o;\n"
    "}\n"
    "float4 ps_edge(VSOut i) : SV_Target {\n"
    "    float4 off[3]; SMAAEdgeDetectionVS(i.uv, off);\n"
    "    return float4(SMAALumaEdgeDetectionPS(i.uv, off, t0), 0.0, 0.0);\n"
    "}\n"
    "float4 ps_weight(VSOut i) : SV_Target {\n"
    "    float2 pix; float4 off[3]; SMAABlendingWeightCalculationVS(i.uv, pix, off);\n"
    "    return SMAABlendingWeightCalculationPS(i.uv, pix, off, t0, t1, t2, float4(0, 0, 0, 0));\n"
    "}\n"
    "float4 ps_blend(VSOut i) : SV_Target {\n"
    "    float4 off; SMAANeighborhoodBlendingVS(i.uv, off);\n"
    "    return SMAANeighborhoodBlendingPS(i.uv, off, t0, t1);\n"
    "}\n";

#endif
