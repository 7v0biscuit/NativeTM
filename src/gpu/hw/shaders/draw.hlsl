#include "bindings.hlsli"
// PlayStation primitives on the scaled VRAM. Positions arrive in native
// pixels; native point p sits at framebuffer position p * scale + 0.5, so the
// pixel-centre sampling of the graphics card lands on the console's integer
// sample points.
PUSH_CONSTANTS {
    uint scale;
    uint true_colour;
    uint smooth_tex;  // blend the four nearest texels
};

// GpuDrawState flags (src/gpu/backend.h).
#define F_TEXTURED 1u
#define F_RAW 2u
#define F_GOURAUD 4u
#define F_SEMI 8u
#define F_DITHER 16u
#define F_SET_MASK 32u
#define F_CHECK_MASK 64u
#define F_PERSPECTIVE 128u
#define F_OPAQUE_PART 1024u  // textured semi pass 1: texels without bit 15
#define F_SEMI_PART 2048u    // textured semi pass 2: texels with bit 15

// The shaders read VRAM through this copy, which the backend keeps fresh for
// every texture page and CLUT a primitive samples.
TEXTURE_T0 Texture2D<float4> sample_vram REGISTER_T0;

// Texture pack replacements, one page and palette per layer (hw_layers.h);
// a vertex's info.w is its layer + 1, or 0 for none.
TEXTURE_T1 Texture2DArray<float4> replacements REGISTER_T1;
SAMPLER_S0 SamplerState replacement_sampler REGISTER_S0;

struct VsIn {
    LOC(0) float2 pos : POSITION;
    LOC(1) uint4 colour : COLOR;
    LOC(2) float3 uv : TEXCOORD0;   // and how near this corner is: 1 for the nearest
    LOC(3) uint4 info : TEXCOORD1;  // texpage | clut << 16, texture window, flags, layer
};

struct VsOut {
    float4 pos : SV_Position;
    LOC(0) noperspective float3 colour : COLOR;
    LOC(1) noperspective float3 uv : TEXCOORD0;
    LOC(2) nointerpolation uint4 info : TEXCOORD1;
};

VsOut vs_main(VsIn i) {
    VsOut o;
    float s = float(scale);
    float2 fb = i.pos * s + 0.5;
    o.pos = float4(fb.x / (512.0 * s) - 1.0, CLIP_Y(fb.y / (256.0 * s) - 1.0), 0.0, 1.0);
    o.colour = float3(i.colour.rgb);
    // What spreads evenly over the screen, in perspective, is this.
    o.uv = float3(i.uv.xy * i.uv.z, i.uv.z);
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

// The texel of the page that texture coordinate uv (native texel units)
// reads, with the texture window applied.
uint2 window_texel(float2 uvf, uint window) {
    uint u = uint(int(floor(uvf.x))) & 255u, v = uint(int(floor(uvf.y))) & 255u;
    uint mx = window & 31u, my = (window >> 5) & 31u, ox = (window >> 10) & 31u, oy = (window >> 15) & 31u;
    u = (u & ~(mx * 8u)) | ((ox & mx) * 8u);
    v = (v & ~(my * 8u)) | ((oy & my) * 8u);
    return uint2(u, v);
}

// Texel for texture coordinate uv (native texel units), 0 when transparent.
uint fetch_texel(float2 uv, uint page, uint clut, uint window) {
    float2 uvf = uv + 0.0001;
    uint2 t = window_texel(uvf, window);
    uint u = t.x, v = t.y;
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

// The PlayStation's semi-transparency on channels of `bits` bits: B is the
// pixel already there, F the new one.
int3 blend(int3 b, int3 f, uint mode, int top) {
    int3 o;
    if (mode == 0u) o = (b + f) / 2;
    else if (mode == 1u) o = b + f;
    else if (mode == 2u) o = b - f;
    else o = b + f / 4;
    return clamp(o, 0, top);
}

// Final colour. In the blended pass of a semi-transparent primitive the pixel
// under it is read from sample_vram (the backend copied it there) and blended
// exactly as the console does. q holds 5-bit channels, or 8-bit ones in true
// colour.
float4 finish(int3 q, float mask, uint flags, int2 fb) {
    bool blended = (flags & F_SEMI) && !(flags & F_OPAQUE_PART);
    int top = true_colour != 0u ? 255 : 31;
    if (blended) {
        float4 d = sample_vram.Load(int3(fb, 0));
        int3 b = int3(round(d.rgb * float(top)));
        q = blend(b, q, (flags >> 8) & 3u, top);
    }
    return float4(float3(q) / float(top), mask);
}

float4 ps_main(VsOut i) : SV_Target {
    uint flags = i.info.z;
    // Mask check: the backend copied this primitive's area to sample_vram.
    if ((flags & F_CHECK_MASK) && sample_vram.Load(int3(int2(i.pos.xy), 0)).a >= 0.5) discard;
    int3 c = int3(floor(i.colour + 0.001));
    float mask = (flags & F_SET_MASK) ? 1.0 : 0.0;
    uint2 n = uint2(i.pos.xy) / scale;
    int d = (flags & F_DITHER) && true_colour == 0u ? kDither[(n.y & 3u) * 4u + (n.x & 3u)] : 0;

    if (flags & F_TEXTURED) {
        float2 uv = (flags & F_PERSPECTIVE) ? i.uv.xy / i.uv.z : i.uv.xy;
        uint page = i.info.x & 0xFFFFu, clut = i.info.x >> 16;
        float3 c5;    // the texel's 5-bit channels
        uint bit15;   // its mask / semi-transparency bit
        uint layer = i.info.w;
        if (layer != 0u) {
            // The pack's picture of the page (4 pixels to a texel): with sharp
            // textures the pixel at the console's own sample point, so a pack
            // of the pages as they are draws exactly as the game; with smooth
            // ones, filtered at the middle of what this pixel covers. Its alpha
            // decides what is drawn; the page's own texel still gives the bit,
            // so blending is kept.
            float2 uvf = uv + 0.0001;
            uint2 wt = window_texel(uvf, i.info.y);
            float4 rp;
            if (smooth_tex != 0u) {
                float2 pos = (float2(wt) + frac(uvf) + 0.5 / float(scale)) / 256.0;
                rp = replacements.SampleLevel(replacement_sampler, float3(pos, float(layer - 1u)), 0.0);
            } else {
                int2 at = int2(wt) * 4 + clamp(int2(floor(frac(uvf) * 4.0)), 0, 3);
                rp = replacements.Load(int4(at, int(layer - 1u), 0));
            }
            if (rp.a < 0.5) discard;
            c5 = rp.rgb * 31.0;
            bit15 = fetch_texel(uv, page, clut, i.info.y) & 0x8000u;
        } else if (smooth_tex != 0u) {
            // The four nearest texels, weighted by nearness. Transparent ones
            // are left out; when they are most of it, so is the pixel. The bit
            // comes from the nearest opaque one.
            float2 p = uv - 0.5;
            float2 cell = floor(p), f = p - cell;
            float3 sum = float3(0.0, 0.0, 0.0);
            float weights = 0.0, best = -1.0;
            bit15 = 0u;
            [unroll] for (int k = 0; k < 4; ++k) {
                float2 o = float2(float(k & 1), float(k >> 1));
                float w = (o.x > 0.5 ? f.x : 1.0 - f.x) * (o.y > 0.5 ? f.y : 1.0 - f.y);
                uint t = fetch_texel(cell + o + 0.5, page, clut, i.info.y);
                if (t == 0u) continue;
                sum += w * float3(float(t & 31u), float((t >> 5) & 31u), float((t >> 10) & 31u));
                weights += w;
                if (w > best) {
                    best = w;
                    bit15 = t & 0x8000u;
                }
            }
            if (weights < 0.5) discard;
            c5 = sum / weights;
        } else {
            uint t = fetch_texel(uv, page, clut, i.info.y);
            if (t == 0u) discard;
            c5 = float3(float(t & 31u), float((t >> 5) & 31u), float((t >> 10) & 31u));
            bit15 = t & 0x8000u;
        }
        if ((flags & F_OPAQUE_PART) && bit15 != 0u) discard;
        if ((flags & F_SEMI_PART) && bit15 == 0u) discard;
        if (bit15 != 0u) mask = 1.0;
        int3 t5 = int3(round(c5));
        if (true_colour != 0u) {
            // Expand the texel to 8 bits the way the console's display does
            // (31 -> 255), so full-bright texels stay full white.
            int3 t8 = smooth_tex != 0u || layer != 0u ? int3(round(c5 * (255.0 / 31.0))) : (t5 << 3) | (t5 >> 2);
            int3 tc = (flags & F_RAW) ? t8 : t8 * c / 128;
            return finish(clamp(tc, 0, 255), mask, flags, int2(i.pos.xy));
        }
        if (flags & F_RAW) return finish(t5, mask, flags, int2(i.pos.xy));
        int3 m = t5 * c / 16;  // (t5 * 8) * c / 128, in 8-bit units
        return finish(clamp(m + d, 0, 255) >> 3, mask, flags, int2(i.pos.xy));
    }

    if (true_colour != 0u) return finish(clamp(c, 0, 255), mask, flags, int2(i.pos.xy));
    return finish(clamp(c + d, 0, 255) >> 3, mask, flags, int2(i.pos.xy));
}
