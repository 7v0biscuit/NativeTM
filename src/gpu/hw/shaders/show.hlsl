#include "bindings.hlsli"
// Copies the shown part of the scaled VRAM into a picture for the window.
PUSH_CONSTANTS { uint2 corner; };
TEXTURE_T0 Texture2D<float4> scaled_vram REGISTER_T0;

float4 ps_main(float4 pos : SV_Position) : SV_Target {
    return float4(scaled_vram.Load(int3(uint2(pos.xy) + corner, 0)).rgb, 1.0);
}
