/* State shared by the Vulkan backend's source files. */
#ifndef NATIVETM_VK_INTERNAL_H
#define NATIVETM_VK_INTERNAL_H

#include "vk_context.h"
#include "vk_renderer.h"

typedef struct {
    VkBuffer buf;
    VkDeviceMemory mem;
    void* map;
    VkDeviceSize size;
} VkHostBuffer;

typedef struct {
    VkImage img;
    VkDeviceMemory mem;
    VkImageView view;
} VkImg;

/* A full-screen-triangle pass reading one sampled image. */
typedef struct {
    VkDescriptorSetLayout dsl;
    VkDescriptorSet set;
    VkPipelineLayout layout;
    VkPipeline pipe;
} VkBlitPass;

typedef struct { int x, y, w, h; } VkRect1x; /* native pixels, no wrapping */

typedef struct VkRenderer {
    GpuBackend base;
    VkCtx ctx;
    uint16_t* vram1x;
    int scale, true_colour;
    uint32_t width, height; /* scaled VRAM size */

    VkImg vram;    /* scaled VRAM, RGBA8, alpha = mask bit; GENERAL layout */
    VkImg sample;  /* copy of vram the shaders read (hazards, copies) */
    VkImg native;  /* 1x R16_UINT staging for uploads */
    VkImg down;    /* 1x RGBA8 target for read-back */
    VkRenderPass pass;
    VkFramebuffer vram_fb, down_fb;
    VkFramebuffer current_fb; /* inside a render pass when non-null */
    VkDescriptorPool dpool;
    VkBlitPass upload, downscale;

    VkHostBuffer staging; /* upload ring, reset at each submit */
    VkDeviceSize staging_used;
    VkHostBuffer readback;
} VkRenderer;

int vkr_vram_create(VkRenderer* r);
void vkr_vram_destroy(VkRenderer* r);

/* Command helpers. */
void vkr_barrier(VkRenderer* r);
void vkr_begin_pass(VkRenderer* r, VkFramebuffer fb);
void vkr_end_pass(VkRenderer* r);
int vkr_flush(VkRenderer* r);
void vkr_scissor(VkRenderer* r, int x, int y, int w, int h); /* scaled pixels */

/* Splits a rectangle that may run past the right/bottom edge of 1x VRAM into
   up to four pieces inside it. Returns the count. */
int vkr_split(int x, int y, int w, int h, VkRect1x out[4]);

/* GpuBackend VRAM hooks. */
void vkr_fill(void* self, int x, int y, int w, int h, uint16_t colour);
void vkr_copy(void* self, int sx, int sy, int dx, int dy, int w, int h);
void vkr_write(void* self, int x, int y, int w, int h);
void vkr_sync_read(void* self, int x, int y, int w, int h);

#endif
