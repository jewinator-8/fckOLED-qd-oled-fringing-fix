// HLSL source for the green-Y correction. Kept as plain strings so it can be
// moved into standalone .hlsl files later without touching the renderer.
//
// Three specialized pixel shaders, selected on the CPU. No dynamic branching,
// no uber-shader: the zero-shift path really is a single Load and nothing else.
#pragma once

// Fullscreen triangle synthesized from SV_VertexID. No VB/IB/input layout.
inline constexpr char kVertexShaderHlsl[] = R"(
float4 main(uint id : SV_VertexID) : SV_Position
{
    float2 uv = float2((id << 1) & 2, id & 2);   // (0,0) (2,0) (0,2)
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}
)";

// GreenShiftY == 0: reference path. One integer Load, straight to the output.
// No lerp, no neighbour, no UV, no sampler, no filtering.
inline constexpr char kPixelShaderZeroHlsl[] = R"(
Texture2D<float4> Source : register(t0);

float4 main(float4 pos : SV_Position) : SV_Target
{
    return Source.Load(int3(int2(pos.xy), 0));
}
)";

// Linear (2 taps). GreenShiftY > 0 moves the displayed green image DOWN, so the
// destination row samples green from itself and the row above.
// R and B are passed through bit-exact from the center texel.
inline constexpr char kPixelShaderLinearHlsl[] = R"(
cbuffer Params : register(b0)
{
    float GreenShiftY;
    uint  Width;
    uint  Height;
    uint  Pad;
};

Texture2D<float4> Source : register(t0);

float4 main(float4 pos : SV_Position) : SV_Target
{
    int2 p = int2(pos.xy);

    float4 center = Source.Load(int3(p, 0));

    int neighborY = (GreenShiftY >= 0)
        ? max(p.y - 1, 0)
        : min(p.y + 1, (int)Height - 1);

    float neighborGreen = Source.Load(int3(p.x, neighborY, 0)).g;

    center.g = lerp(center.g, neighborGreen, abs(GreenShiftY));
    return center;
}
)";

// Lanczos-4 (8 green taps, one of which IS the center texel).
//
// All filter math happens on the CPU: GreenShiftY is constant for the whole
// screen, so the shader only ever sees eight integer offsets and eight
// normalized weights. No sinc, no sin, no transcendentals, no dynamic indexing.
//
// Slot 0 always carries offset 0 (guaranteed for |GreenShiftY| <= 1), so its
// Load doubles as the center texel that supplies the untouched R and B.
// No saturate(): the UNORM render target clamps the Lanczos overshoot on write.
inline constexpr char kPixelShaderLanczosHlsl[] = R"(
cbuffer Params : register(b0)
{
    float  GreenShiftY;
    uint   Width;
    uint   Height;
    uint   Pad;
    float4 W0123;
    float4 W4567;
    int4   O0123;
    int4   O4567;
};

Texture2D<float4> Source : register(t0);

float4 main(float4 pos : SV_Position) : SV_Target
{
    int2 p = int2(pos.xy);
    int  maxY = (int)Height - 1;

    float4 center = Source.Load(int3(p, 0));   // == tap 0 (offset 0): R and B, untouched

    float g  = center.g * W0123.x;
    g += Source.Load(int3(p.x, clamp(p.y + O0123.y, 0, maxY), 0)).g * W0123.y;
    g += Source.Load(int3(p.x, clamp(p.y + O0123.z, 0, maxY), 0)).g * W0123.z;
    g += Source.Load(int3(p.x, clamp(p.y + O0123.w, 0, maxY), 0)).g * W0123.w;
    g += Source.Load(int3(p.x, clamp(p.y + O4567.x, 0, maxY), 0)).g * W4567.x;
    g += Source.Load(int3(p.x, clamp(p.y + O4567.y, 0, maxY), 0)).g * W4567.y;
    g += Source.Load(int3(p.x, clamp(p.y + O4567.z, 0, maxY), 0)).g * W4567.z;
    g += Source.Load(int3(p.x, clamp(p.y + O4567.w, 0, maxY), 0)).g * W4567.w;

    center.g = g;
    return center;
}
)";

// Catmull-Rom (4 green taps). Green is reconstructed at source row y-GreenShiftY
// with the standard cubic; R and B still come from the center texel only.
inline constexpr char kPixelShaderCatmullHlsl[] = R"(
cbuffer Params : register(b0)
{
    float GreenShiftY;
    uint  Width;
    uint  Height;
    uint  Pad;
};

Texture2D<float4> Source : register(t0);

float4 main(float4 pos : SV_Position) : SV_Target
{
    int2 p = int2(pos.xy);

    float4 center = Source.Load(int3(p, 0));   // R and B, untouched

    float srcY = (float)p.y - GreenShiftY;
    float base = floor(srcY);
    float t    = srcY - base;
    int   i    = (int)base;
    int   maxY = (int)Height - 1;

    float g0 = Source.Load(int3(p.x, clamp(i - 1, 0, maxY), 0)).g;
    float g1 = Source.Load(int3(p.x, clamp(i,     0, maxY), 0)).g;
    float g2 = Source.Load(int3(p.x, clamp(i + 1, 0, maxY), 0)).g;
    float g3 = Source.Load(int3(p.x, clamp(i + 2, 0, maxY), 0)).g;

    float t2 = t * t;
    float t3 = t2 * t;
    float w0 = -0.5 * t3 +       t2 - 0.5 * t;
    float w1 =  1.5 * t3 - 2.5 * t2           + 1.0;
    float w2 = -1.5 * t3 + 2.0 * t2 + 0.5 * t;
    float w3 =  0.5 * t3 - 0.5 * t2;

    center.g = saturate(g0 * w0 + g1 * w1 + g2 * w2 + g3 * w3);
    return center;
}
)";
