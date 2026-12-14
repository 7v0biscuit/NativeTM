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

// The shaders read VRAM through this copy, which the backend keeps fresh for
// every texture page and CLUT a primitive samples.
[[vk::binding(0, 0)]] Texture2D<float4> sample_vram;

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

// The 16-bit VRAM value at a native position; `sub` picks a sample inside
// the scaled block (used for 15-bit textures drawn at high resolution).
uint load16(int2 native, int2 sub) {
    native &= int2(1023, 511);
    float4 t = sample_vram.Load(int3(native * int(scale) + sub, 0));
    uint3 q = uint3(round(t.rgb * 31.0));
    return q.r | (q.g << 5) | (q.b << 10) | (t.a >= 0.5 ? 0x8000u : 0u);
}

// Texel for texture coordinate uv (native texel units), 0 when transparent.
uint fetch_texel(float2 uv, uint page, uint clut, uint window) {
    float2 uvf = uv + 0.0001;
    uint u = uint(int(floor(uvf.x))) & 255u, v = uint(int(floor(uvf.y))) & 255u;
    uint mx = window & 31u, my = (window >> 5) & 31u, ox = (window >> 10) & 31u, oy = (window >> 15) & 31u;
    u = (u & ~(mx * 8u)) | ((ox & mx) * 8u);
    v = (v & ~(my * 8u)) | ((oy & my) * 8u);
    int2 base = int2((page & 15u) * 64u, ((page >> 4) & 1u) * 256u);
    int2 cl = int2((clut & 63u) * 16u, (clut >> 6) & 511u);
    uint depth = (page >> 7) & 3u;
    if (depth == 0u) {
        uint w = load16(base + int2(u / 4u, v), int2(0, 0));
        return load16(cl + int2((w >> ((u & 3u) * 4u)) & 15u, 0), int2(0, 0));
    }
    if (depth == 1u) {
        uint w = load16(base + int2(u / 2u, v), int2(0, 0));
        return load16(cl + int2((w >> ((u & 1u) * 8u)) & 255u, 0), int2(0, 0));
    }
    int2 sub = clamp(int2(floor(frac(uvf) * float(scale))), 0, int(scale) - 1);
    return load16(base + int2(u, v), sub);
}

float4 ps_main(VsOut i) : SV_Target {
    uint flags = i.info.z;
    int3 c = int3(floor(i.colour + 0.001));
    float mask = (flags & F_SET_MASK) ? 1.0 : 0.0;
    uint2 n = uint2(i.pos.xy) / scale;
    int d = (flags & F_DITHER) && true_colour == 0u ? kDither[(n.y & 3u) * 4u + (n.x & 3u)] : 0;

    if (flags & F_TEXTURED) {
        uint t = fetch_texel(i.uv, i.info.x & 0xFFFFu, i.info.x >> 16, i.info.y);
        if (t == 0u) discard;
        if (t & 0x8000u) mask = 1.0;
        int3 t5 = int3(t & 31u, (t >> 5) & 31u, (t >> 10) & 31u);
        if (flags & F_RAW) return float4(float3(t5) / 31.0, mask);
        int3 m = t5 * c / 16;  // (t5 * 8) * c / 128, in 8-bit units
        if (true_colour != 0u) return float4(float3(clamp(m, 0, 255)) / 255.0, mask);
        return float4(float3(clamp(m + d, 0, 255) >> 3) / 31.0, mask);
    }

    if (true_colour != 0u)
        return float4(float3(clamp(c, 0, 255)) / 255.0, mask);
    int3 q = clamp(c + d, 0, 255) >> 3;
    return float4(float3(q) / 31.0, mask);
}
