/* Drawing: the pipeline and vertex buffer behind the shared batch
   (hw_batch.c), which builds and orders the vertices. */
#include <stddef.h>

#include "dx_internal.h"
#include "dx_draw_ps.h"
#include "dx_draw_vs.h"

static const UINT MAX_VERTICES = 65535u;

/* HwBatchOps.draw: vertices [first, first + count) with a native scissor. */
static void op_draw(void* self, uint32_t first, uint32_t count, const HwRect* c) {
    DxRenderer* r = (DxRenderer*)self;
    dxctx_begin(&r->ctx);
    dx_transition(r, &r->sample, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    dxr_bind_target(r, DX_RTV_VRAM);
    ID3D12GraphicsCommandList* l = r->ctx.list;
    if (!r->draw_bound) {
        l->SetPipelineState(r->draw_pso);
        dxr_bind_root(r, DX_SRV_SAMPLE);
        l->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        D3D12_VERTEX_BUFFER_VIEW vb = {};
        vb.BufferLocation = r->vertices->GetGPUVirtualAddress() + (UINT64)r->ctx.turn * MAX_VERTICES * sizeof(HwVertex);
        vb.SizeInBytes = MAX_VERTICES * (UINT)sizeof(HwVertex);
        vb.StrideInBytes = (UINT)sizeof(HwVertex);
        l->IASetVertexBuffers(0, 1, &vb);
        r->draw_bound = 1;
    }
    int s = r->scale;
    dxr_scissor(r, c->x * s, c->y * s, c->w * s, c->h * s);
    l->DrawInstanced(count, 1, first, 0);
}

/* HwBatchOps.copy_to_sample: native rectangles from VRAM to the sample texture. */
static void op_copy_to_sample(void* self, const HwRect* rects, uint32_t n) {
    DxRenderer* r = (DxRenderer*)self;
    dxctx_begin(&r->ctx);
    r->target = -1;
    r->draw_bound = 0;
    dx_transition(r, &r->vram, D3D12_RESOURCE_STATE_COPY_SOURCE);
    dx_transition(r, &r->sample, D3D12_RESOURCE_STATE_COPY_DEST);
    for (uint32_t i = 0; i < n; ++i)
        dxr_copy_region(r, &r->sample, rects[i].x, rects[i].y, &r->vram, rects[i].x, rects[i].y, rects[i].w,
                        rects[i].h);
}

static void op_flush(void* self) { dxr_flush((DxRenderer*)self); }

int dxd_create(DxRenderer* r) {
    /* Blending is done in the shader (exact console arithmetic), so the
       pipeline only writes. */
    static const D3D12_INPUT_ELEMENT_DESC layout[4] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(HwVertex, x),
         D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_R8G8B8A8_UINT, 0, offsetof(HwVertex, r), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,
         0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(HwVertex, u), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,
         0},
        {"TEXCOORD", 1, DXGI_FORMAT_R32G32B32A32_UINT, 0, offsetof(HwVertex, tex),
         D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
    };
    r->draw_pso = dxr_make_pso(r, dx_draw_vs, sizeof(dx_draw_vs), dx_draw_ps, sizeof(dx_draw_ps), layout, 4);
    if (!r->draw_pso) return -1;
    r->vertices = dxr_make_buffer(r, (UINT64)MAX_VERTICES * sizeof(HwVertex) * DXCTX_TURNS, D3D12_HEAP_TYPE_UPLOAD,
                                  D3D12_RESOURCE_STATE_GENERIC_READ);
    if (!r->vertices) return -1;
    void* map = nullptr;
    D3D12_RANGE none = {0, 0};
    if (FAILED(r->vertices->Map(0, &none, &map))) return -1;
    HwBatchOps ops = {r, op_draw, op_copy_to_sample, op_flush, dxr_upload_layer};
    hw_batch_init(&r->batch, (HwVertex*)map, MAX_VERTICES, ops);
    r->vertices_map = (HwVertex*)map;
    dxd_next_turn(r);
    return 0;
}

void dxd_next_turn(DxRenderer* r) {
    if (r->vertices_map) r->batch.storage = r->vertices_map + (size_t)r->ctx.turn * MAX_VERTICES;
}

void dxd_destroy(DxRenderer* r) {
    if (r->vertices && r->batch.storage) r->vertices->Unmap(0, nullptr);
    dx_release(r->vertices);
    dx_release(r->draw_pso);
}

void dxd_triangle(void* self, const GpuDrawState* st, const GpuVertex v[3]) {
    hw_triangle(&((DxRenderer*)self)->batch, st, v);
}

void dxd_rect(void* self, const GpuDrawState* st, int x, int y, int w, int h, const GpuVertex* tl) {
    hw_rect(&((DxRenderer*)self)->batch, st, x, y, w, h, tl);
}

void dxd_line(void* self, const GpuDrawState* st, const GpuVertex v[2]) {
    hw_line(&((DxRenderer*)self)->batch, st, v);
}
