/* Vulkan backend: the GpuBackend table and its lifetime. */
#include <stdlib.h>
#include <string.h>

#include "vk_internal.h"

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
    r->width = 1024u * (uint32_t)scale;
    r->height = 512u * (uint32_t)scale;
    if (vkr_vram_create(r) != 0 || vkd_create(r) != 0) {
        vkd_destroy(r);
        vkr_vram_destroy(r);
        vkctx_destroy(&r->ctx);
        free(r);
        return NULL;
    }
    r->base.self = r;
    r->base.triangle = vkd_triangle;
    r->base.rect = vkd_rect;
    r->base.line = vkd_line;
    r->base.fill = vkr_fill;
    r->base.copy = vkr_copy;
    r->base.write = vkr_write;
    r->base.sync_read = vkr_sync_read;
    r->base.save_region = vkr_save_region;
    r->base.restore_region = vkr_restore_region;
    return &r->base;
}

void vk_renderer_destroy(GpuBackend* backend) {
    if (!backend) return;
    VkRenderer* r = (VkRenderer*)backend->self;
    vkr_finish(r);
    vkd_destroy(r);
    vkr_vram_destroy(r);
    vkctx_destroy(&r->ctx);
    free(r);
}

const char* vk_renderer_device_name(GpuBackend* backend) {
    return ((VkRenderer*)backend->self)->ctx.props.deviceName;
}

int vk_renderer_lost(GpuBackend* backend) { return ((VkRenderer*)backend->self)->ctx.lost; }

void vk_renderer_lose_after(GpuBackend* backend, int submits) {
    ((VkRenderer*)backend->self)->ctx.lose_after = submits;
}

int vk_renderer_waits(GpuBackend* backend) { return ((VkRenderer*)backend->self)->ctx.waits; }

int vk_renderer_shared_device(GpuBackend* backend, VkSharedDevice* out) {
    const VkCtx* c = &((VkRenderer*)backend->self)->ctx;
    if (!c->can_present) return -1;
    out->instance = c->instance;
    out->physical = c->physical;
    out->device = c->device;
    out->queue_family = c->queue_family;
    return 0;
}
