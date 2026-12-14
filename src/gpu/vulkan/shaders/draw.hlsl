// PlayStation primitives on the scaled VRAM. Positions arrive in native
// pixels; native point p sits at framebuffer position p * scale + 0.5, so the
// pixel-centre sampling of the graphics card lands on the console's integer
// sample points.
[[vk::push_constant]] cbuffer Push {
    uint scale;
    uint true_colour;
};

// GpuDrawState flags (src/gpu/backend.h).
#define F_TEXTURED 1u
#define F_RAW 2u
#define F_GOURAUD 4u
#define F_SEMI 8u
#define F_DITHER 16u
#define F_SET_MASK 32u
#define F_CHECK_MASK 64u

struct VsIn {
    [[vk::location(0)]] float2 pos : POSITION;
    [[vk::location(1)]] uint4 colour : COLOR;
    [[vk::location(2)]] float2 uv : TEXCOORD0;
    [[vk::location(3)]] uint3 info : TEXCOORD1;  // texpage | clut << 16, texture window, flags
};

struct VsOut {
    float4 pos : SV_Position;
    [[vk::location(0)]] noperspective float3 colour : COLOR;
    [[vk::location(1)]] noperspective float2 uv : TEXCOORD0;
    [[vk::location(2)]] nointerpolation uint3 info : TEXCOORD1;
};

VsOut vs_main(VsIn i) {
    VsOut o;
    float s = float(scale);
    float2 fb = i.pos * s + 0.5;
    o.pos = float4(fb.x / (512.0 * s) - 1.0, fb.y / (256.0 * s) - 1.0, 0.0, 1.0);
    o.colour = float3(i.colour.rgb);
    o.uv = i.uv;
    o.info = i.info;
    return o;
}

static const int kDither[16] = {-4, 0, -3, 1, 2, -2, 3, -1, -3, 1, -4, 0, 3, -1, 2, -2};

float4 ps_main(VsOut i) : SV_Target {
    uint flags = i.info.z;
    int3 c = int3(floor(i.colour + 0.001));
    float mask = (flags & F_SET_MASK) ? 1.0 : 0.0;
    if (true_colour != 0u)
        return float4(float3(clamp(c, 0, 255)) / 255.0, mask);
    uint2 n = uint2(i.pos.xy) / scale;
    int d = (flags & F_DITHER) ? kDither[(n.y & 3u) * 4u + (n.x & 3u)] : 0;
    int3 q = clamp(c + d, 0, 255) >> 3;
    return float4(float3(q) / 31.0, mask);
}
