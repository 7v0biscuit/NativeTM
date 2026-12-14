// Writes 1x VRAM pixels (raw 16-bit values) into the scaled VRAM image.
[[vk::push_constant]] cbuffer Push { uint scale; };
[[vk::binding(0, 0)]] Texture2D<uint> native_vram;

float4 ps_main(float4 pos : SV_Position) : SV_Target {
    uint2 p = uint2(pos.xy) / scale;
    uint v = native_vram.Load(int3(p, 0));
    return float4(float(v & 31u), float((v >> 5) & 31u), float((v >> 10) & 31u), float(v >> 15) * 31.0) / 31.0;
}
