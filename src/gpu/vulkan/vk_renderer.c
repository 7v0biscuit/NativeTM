/* Vulkan backend: the GpuBackend table and its lifetime. */
#include <stdlib.h>
#include <string.h>

#include "vk_context.h"
#include "vk_renderer.h"

typedef struct {
    GpuBackend base;
    VkCtx ctx;
    uint16_t* vram1x;
    int scale, true_colour;
} VkRenderer;

GpuBackend* vk_renderer_create(uint16_t* vram, int scale, int true_colour) {
    if (scale < 1 || scale > 8 || !vram) return NULL;
    VkRenderer* r = (VkRenderer*)calloc(1, sizeof(VkRenderer));
    if (!r) return NULL;
    if (vkctx_create(&r->ctx) != 0) {
        free(r);
        return NULL;
    }
    if ((uint32_t)(1024 * scale) > r->ctx.props.limits.maxImageDimension2D) {
        vkctx_destroy(&r->ctx);
        free(r);
        return NULL;
    }
    r->vram1x = vram;
    r->scale = scale;
    r->true_colour = true_colour;
    r->base.self = r;
    return &r->base;
}

void vk_renderer_destroy(GpuBackend* backend) {
    if (!backend) return;
    VkRenderer* r = (VkRenderer*)backend->self;
    vkctx_destroy(&r->ctx);
    free(r);
}

const char* vk_renderer_device_name(GpuBackend* backend) {
    return ((VkRenderer*)backend->self)->ctx.props.deviceName;
}
