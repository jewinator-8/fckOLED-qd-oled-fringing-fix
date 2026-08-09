// HLSL source for the green-Y correction. Kept as plain strings so it can be
// moved into standalone .hlsl files later without touching the renderer.
//
// Four specialized pixel shaders, selected on the CPU. The two options that do
// not change the tap layout - linear-light filtering and the anti-ringing clamp
// - are uniform branches driven by Flags, so A/B switching costs nothing and
// needs no shader permutations.
#pragma once

// Shared prologue: sRGB transfer functions and the Flags bits.
#define FCK_HLSL_COMMON                                                        \
    "#define FLAG_LINEAR_LIGHT 1u\n"                                           \
    "#define FLAG_ANTI_RINGING 2u\n"                                           \
    "cbuffer Params : register(b0)\n"                                          \
    "{\n"                                                                      \
    "    float  GreenShiftY;\n"                                                \
    "    uint   Width;\n"                                                      \
    "    uint   Height;\n"                                                     \
    "    uint   Flags;\n"                                                      \
    "    float4 W0123;\n"                                                      \
    "    float4 W4567;\n"                                                      \
    "    int4   O0123;\n"                                                      \
    "    int4   O4567;\n"                                                      \
    "    int4   Bracket;\n"  /* .x/.y: the two rows bracketing the source position */ \
    "};\n"                                                                     \
    "Texture2D<float4> Source : register(t0);\n"                               \
    "// Exact sRGB piecewise transfer, not a 2.2 power approximation.\n"       \
    "float S2L(float c) { return (c <= 0.04045) ? c / 12.92\n"                 \
    "                            : pow((c + 0.055) / 1.055, 2.4); }\n"         \
    "float L2S(float c) { c = saturate(c);\n"                                  \
    "                     return (c <= 0.0031308) ? c * 12.92\n"               \
    "                            : 1.055 * pow(c, 1.0 / 2.4) - 0.055; }\n"     \
    "float Decode(float c, bool lin) { return lin ? S2L(c) : c; }\n"           \
    "float Encode(float c, bool lin) { return lin ? L2S(c) : c; }\n"

// Fullscreen triangle synthesized from SV_VertexID. No VB/IB/input layout.
inline constexpr char kVertexShaderHlsl[] = R"(
float4 main(uint id : SV_VertexID) : SV_Position
{
    float2 uv = float2((id << 1) & 2, id & 2);   // (0,0) (2,0) (0,2)
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}
)";

// GreenShiftY == 0: reference path. One integer Load, straight to the output.
// No lerp, no neighbour, no UV, no sampler, no filtering, no colour conversion.
inline constexpr char kPixelShaderZeroHlsl[] = R"(
Texture2D<float4> Source : register(t0);

float4 main(float4 pos : SV_Position) : SV_Target
{
    return Source.Load(int3(int2(pos.xy), 0));
}
)";

// Linear (2 taps). GreenShiftY > 0 moves the displayed green image DOWN, so the
// destination row samples green from above itself. Written against floor(srcY)
// so it stays correct for shifts beyond one pixel; for 0 < shift < 1 it reduces
// to exactly the old form, shift*G(y-1) + (1-shift)*G(y).
// R and B are passed through bit-exact from the center texel.
// Two-tap interpolation cannot overshoot, so the anti-ringing clamp is a no-op.
inline constexpr char kPixelShaderLinearHlsl[] = FCK_HLSL_COMMON R"(
float4 main(float4 pos : SV_Position) : SV_Target
{
    int2 p = int2(pos.xy);
    int  maxY = (int)Height - 1;
    bool lin = (Flags & FLAG_LINEAR_LIGHT) != 0;

    float4 center = Source.Load(int3(p, 0));   // R and B, untouched

    float srcY = (float)p.y - GreenShiftY;
    float base = floor(srcY);
    float t    = srcY - base;

    float a = Decode(Source.Load(int3(p.x, clamp((int)base,     0, maxY), 0)).g, lin);
    float b = Decode(Source.Load(int3(p.x, clamp((int)base + 1, 0, maxY), 0)).g, lin);

    center.g = Encode(lerp(a, b, t), lin);
    return center;
}
)";

// Catmull-Rom (4 green taps). Green is reconstructed at source row
// y - GreenShiftY with the standard cubic; R and B come from the center texel.
// The two middle taps bracket the sample position and drive the anti-ringing clamp.
inline constexpr char kPixelShaderCatmullHlsl[] = FCK_HLSL_COMMON R"(
float4 main(float4 pos : SV_Position) : SV_Target
{
    int2 p = int2(pos.xy);
    int  maxY = (int)Height - 1;
    bool lin = (Flags & FLAG_LINEAR_LIGHT) != 0;

    float4 center = Source.Load(int3(p, 0));   // R and B, untouched

    float srcY = (float)p.y - GreenShiftY;
    float base = floor(srcY);
    float t    = srcY - base;
    int   i    = (int)base;

    float g0 = Decode(Source.Load(int3(p.x, clamp(i - 1, 0, maxY), 0)).g, lin);
    float g1 = Decode(Source.Load(int3(p.x, clamp(i,     0, maxY), 0)).g, lin);
    float g2 = Decode(Source.Load(int3(p.x, clamp(i + 1, 0, maxY), 0)).g, lin);
    float g3 = Decode(Source.Load(int3(p.x, clamp(i + 2, 0, maxY), 0)).g, lin);

    float t2 = t * t;
    float t3 = t2 * t;
    float w0 = -0.5 * t3 +       t2 - 0.5 * t;
    float w1 =  1.5 * t3 - 2.5 * t2           + 1.0;
    float w2 = -1.5 * t3 + 2.0 * t2 + 0.5 * t;
    float w3 =  0.5 * t3 - 0.5 * t2;

    float g = g0 * w0 + g1 * w1 + g2 * w2 + g3 * w3;
    if ((Flags & FLAG_ANTI_RINGING) != 0)
        g = clamp(g, min(g1, g2), max(g1, g2));

    center.g = Encode(g, lin);
    return center;
}
)";

// Lanczos-4 (8 green taps, two of which bracket the sample position).
//
// All filter math happens on the CPU: GreenShiftY is constant for the whole
// screen, so the shader only ever sees eight integer offsets and eight
// normalized weights. No sinc, no sin, no dynamic indexing.
//
// Slot 0 always carries offset 0 (guaranteed for |GreenShiftY| <= 1), so its
// Load doubles as the center texel that supplies the untouched R and B, and
// slot 1 always carries the other bracketing row, so the two of them define the
// anti-ringing range.
inline constexpr char kPixelShaderLanczosHlsl[] = FCK_HLSL_COMMON R"(
float4 main(float4 pos : SV_Position) : SV_Target
{
    int2 p = int2(pos.xy);
    int  maxY = (int)Height - 1;
    bool lin = (Flags & FLAG_LINEAR_LIGHT) != 0;

    float4 center = Source.Load(int3(p, 0));   // == tap 0 (offset 0): R and B, untouched

    float t0 = Decode(center.g, lin);
    float t1 = Decode(Source.Load(int3(p.x, clamp(p.y + O0123.y, 0, maxY), 0)).g, lin);
    float t2 = Decode(Source.Load(int3(p.x, clamp(p.y + O0123.z, 0, maxY), 0)).g, lin);
    float t3 = Decode(Source.Load(int3(p.x, clamp(p.y + O0123.w, 0, maxY), 0)).g, lin);
    float t4 = Decode(Source.Load(int3(p.x, clamp(p.y + O4567.x, 0, maxY), 0)).g, lin);
    float t5 = Decode(Source.Load(int3(p.x, clamp(p.y + O4567.y, 0, maxY), 0)).g, lin);
    float t6 = Decode(Source.Load(int3(p.x, clamp(p.y + O4567.z, 0, maxY), 0)).g, lin);
    float t7 = Decode(Source.Load(int3(p.x, clamp(p.y + O4567.w, 0, maxY), 0)).g, lin);

    float g = t0 * W0123.x + t1 * W0123.y + t2 * W0123.z + t3 * W0123.w
            + t4 * W4567.x + t5 * W4567.y + t6 * W4567.z + t7 * W4567.w;

    // Off by default: the negative lobes are what make Lanczos sharp, and
    // clipping them at the source range is a deliberate, separate experiment.
    // The bracketing rows are loaded explicitly so this stays correct for shifts
    // beyond one pixel, where neither bracket is the center row.
    if ((Flags & FLAG_ANTI_RINGING) != 0)
    {
        float ba = Decode(Source.Load(int3(p.x, clamp(p.y + Bracket.x, 0, maxY), 0)).g, lin);
        float bb = Decode(Source.Load(int3(p.x, clamp(p.y + Bracket.y, 0, maxY), 0)).g, lin);
        g = clamp(g, min(ba, bb), max(ba, bb));
    }

    center.g = Encode(g, lin);
    return center;
}
)";
