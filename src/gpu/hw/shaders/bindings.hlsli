// Resource bindings written once for both compilers: glslang (Vulkan, built
// with -DNATIVETM_SPIRV) and fxc (Direct3D 12).
#ifdef NATIVETM_SPIRV
#define PUSH_CONSTANTS [[vk::push_constant]] cbuffer Push
#define TEXTURE_T0 [[vk::binding(0, 0)]]
#define REGISTER_T0
#define LOC(n) [[vk::location(n)]]
#define CLIP_Y(y) (y) // Vulkan clip space: y points down
#else
#define PUSH_CONSTANTS cbuffer Push : register(b0)
#define TEXTURE_T0
#define REGISTER_T0 : register(t0)
#define LOC(n)
#define CLIP_Y(y) (-(y)) // Direct3D clip space: y points up
#endif
