#include "bindings.hlsli"
// Copies the shown part of the scaled VRAM into a picture for the window,
// each pixel the average of a shrink x shrink block (anti-aliasing) or, with
// shrink 1, the pixel as drawn.
PUSH_CONSTANTS {
    uint2 corner;
    uint shrink;
};
TEXTURE_T0 Texture2D<float4> scaled_vram REGISTER_T0;

float4 ps_main(float4 pos : SV_Position) : SV_Target {
    uint n = max(shrink, 1u);
    uint2 at = uint2(pos.xy) * n + corner;
    float3 sum = float3(0.0, 0.0, 0.0);
    for (uint y = 0u; y < n; ++y)
        for (uint x = 0u; x < n; ++x) sum += scaled_vram.Load(int3(at + uint2(x, y), 0)).rgb;
    return float4(sum / float(n * n), 1.0);
}
