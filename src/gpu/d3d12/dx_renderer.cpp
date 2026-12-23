/* Direct3D 12 backend: the GpuBackend table and its lifetime. */
#include <stdlib.h>

#include "dx_internal.h"

void dx_transition(DxRenderer* r, DxTex* t, D3D12_RESOURCE_STATES to) {
    if (t->state == to) return;
    D3D12_RESOURCE_BARRIER b = {};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = t->res;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = t->state;
    b.Transition.StateAfter = to;
    r->ctx.list->ResourceBarrier(1, &b);
    t->state = to;
}

static void destroy(DxRenderer* r) {
    if (r->ctx.device) dxr_flush(r);
    dxd_destroy(r);
    dxr_vram_destroy(r);
    dxctx_destroy(&r->ctx);
    delete r;
}

extern "C" GpuBackend* dx_renderer_create(uint16_t* vram, int scale, int true_colour) {
    if (scale < 1 || scale > 8 || !vram) return nullptr;
    DxRenderer* r = new DxRenderer();
    if (dxctx_create(&r->ctx) != 0) {
        destroy(r);
        return nullptr;
    }
    r->vram1x = vram;
    r->scale = scale;
    r->true_colour = true_colour;
    r->width = 1024u * (UINT)scale;
    r->height = 512u * (UINT)scale;
    if (dxr_vram_create(r) != 0 || dxd_create(r) != 0) {
        destroy(r);
        return nullptr;
    }
    r->base.self = r;
    r->base.triangle = dxd_triangle;
    r->base.rect = dxd_rect;
    r->base.line = dxd_line;
    r->base.fill = dxr_fill;
    r->base.copy = dxr_copy;
    r->base.save_region = dxr_save_region;
    r->base.restore_region = dxr_restore_region;
    r->base.write = dxr_write;
    r->base.sync_read = dxr_sync_read;
    return &r->base;
}

extern "C" void dx_renderer_destroy(GpuBackend* backend) {
    if (!backend) return;
    destroy((DxRenderer*)backend->self);
}

extern "C" int dx_renderer_lost(GpuBackend* backend) { return ((DxRenderer*)backend->self)->ctx.lost; }

extern "C" void dx_renderer_lose_after(GpuBackend* backend, int submits) {
    ((DxRenderer*)backend->self)->ctx.lose_after = submits;
}

extern "C" const char* dx_renderer_device_name(GpuBackend* backend) {
    return ((DxRenderer*)backend->self)->ctx.name;
}
