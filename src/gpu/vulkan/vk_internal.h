/* State shared by the Vulkan backend's source files. */
#ifndef NATIVETM_VK_INTERNAL_H
#define NATIVETM_VK_INTERNAL_H

#include "hw_batch.h"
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


typedef struct VkRenderer {
    GpuBackend base;
    VkCtx ctx;
    uint16_t* vram1x;
    int scale, true_colour;
    uint32_t width, height; /* scaled VRAM size */
    VkFormat vram_fmt;      /* A1R5G5B5 (console colour) or A2B10G10R10 */
    int vram_bpp;           /* bytes per pixel of vram_fmt */

    VkImg vram;    /* scaled VRAM, RGBA8, alpha = mask bit; GENERAL layout */
    VkImg sample;  /* copy of vram the shaders read (hazards, copies) */
    VkImg native;  /* 1x R16_UINT staging for uploads */
    VkImg down;    /* 1x RGBA8 target for read-back */
    VkImg keep;    /* an area of vram kept aside while a predicted frame is drawn */
    VkRenderPass pass;
    VkFramebuffer vram_fb, down_fb;
    VkFramebuffer current_fb; /* inside a render pass when non-null */
    VkDescriptorPool dpool;
    VkBlitPass upload, downscale;

    /* Drawing (vk_draw.c). */
    VkDescriptorSetLayout draw_dsl;
    VkDescriptorSet draw_set;
    VkPipelineLayout draw_layout;
    VkPipeline draw_pipe;
    VkHostBuffer vertices;
    HwBatch batch;  /* vertices live in `vertices` */
    int draw_bound; /* pipeline, descriptor set and buffers bound in the current pass */

    /* `vertices` and `staging` hold a part for each turn (VKCTX_TURNS). */
    VkHostBuffer staging; /* uploads; starts again at each submit */
    VkDeviceSize staging_used;
    VkHostBuffer readback;

    VkImg show, show_before; /* the picture for the window, and the one of the last size */
    int show_w, show_h;
    int supersample; /* 2: the shown picture averages each 2x2 block */
    /* Texture pack replacements (hw_layers.h): a 1x1 stand-in until a pack is
       first used, then HW_LAYERS layers of TEXPACK_SIZE square; GENERAL. */
    VkImg layers;
    int layers_full;
    VkSampler layer_sampler;
    VkHostBuffer layer_staging; /* LAYER_UPLOADS uploads per turn */
    int layer_uploads;          /* uploads in this turn's part so far */
    uint32_t show_serial;
} VkRenderer;

int vkr_vram_create(VkRenderer* r);
void vkr_vram_destroy(VkRenderer* r);

/* Command helpers. */
void vkr_barrier(VkRenderer* r);
void vkr_begin_pass(VkRenderer* r, VkFramebuffer fb);
void vkr_end_pass(VkRenderer* r);
int vkr_flush(VkRenderer* r);
/* HwBatchOps.upload_layer. */
int vkr_upload_layer(void* self, int layer, const uint8_t* rgba);  /* sends everything drawn so far */
int vkr_finish(VkRenderer* r); /* and waits until the card has done it */
void vkr_scissor(VkRenderer* r, int x, int y, int w, int h); /* scaled pixels */

/* Drawing: pipeline and vertex buffer; primitives go through r->batch. */
int vkd_create(VkRenderer* r);
void vkd_next_turn(VkRenderer* r);
void vkd_destroy(VkRenderer* r);
void vkd_triangle(void* self, const GpuDrawState* st, const GpuVertex v[3]);
void vkd_rect(void* self, const GpuDrawState* st, int x, int y, int w, int h, const GpuVertex* tl);
void vkd_line(void* self, const GpuDrawState* st, const GpuVertex v[2]);

/* GpuBackend VRAM hooks. */
void vkr_fill(void* self, int x, int y, int w, int h, uint16_t colour);
void vkr_copy(void* self, int sx, int sy, int dx, int dy, int w, int h);
void vkr_write(void* self, int x, int y, int w, int h);
void vkr_sync_read(void* self, int x, int y, int w, int h);
void vkr_save_region(void* self, int x, int y, int w, int h);
void vkr_restore_region(void* self, int x, int y, int w, int h);

#endif
