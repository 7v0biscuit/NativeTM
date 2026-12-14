#include "bindings.hlsli"
// Reads the scaled VRAM back at 1x: each native pixel takes the top-left
// sample of its block, which is the console's own sample point.
PUSH_CONSTANTS { uint scale; };
TEXTURE_T0 Texture2D<float4> scaled_vram REGISTER_T0;

float4 ps_main(float4 pos : SV_Position) : SV_Target {
    uint2 p = uint2(pos.xy) * scale;
    return scaled_vram.Load(int3(p, 0));
}
