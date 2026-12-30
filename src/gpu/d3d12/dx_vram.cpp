/* VRAM on the graphics card: textures, uploads, fills, copies and read-back. */
#include <string.h>

#include "gpu.h"
#include "hw_pixels.h"
#include "texpack.h"
#include "dx_internal.h"
#include "dx_downscale_ps.h"
#include "dx_fullscreen_vs.h"
#include "dx_show_ps.h"
#include "dx_upload_ps.h"

static const UINT64 STAGING_BYTES = 4ull * 1024 * 1024;
static const UINT64 LAYER_BYTES = (UINT64)TEXPACK_SIZE * TEXPACK_SIZE * 4;
static const int LAYER_UPLOADS = 2;

static UINT64 align_up(UINT64 v, UINT64 a) { return (v + a - 1) & ~(a - 1); }

/* ---- resource helpers ------------------------------------------------- */

static int make_texture(DxRenderer* r, UINT w, UINT h, DXGI_FORMAT fmt, D3D12_RESOURCE_FLAGS flags,
                        D3D12_RESOURCE_STATES state, DxTex* t) {
    D3D12_HEAP_PROPERTIES hp = {};
    hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC d = {};
    d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    d.Width = w;
    d.Height = h;
    d.DepthOrArraySize = 1;
    d.MipLevels = 1;
    d.Format = fmt;
    d.SampleDesc.Count = 1;
    d.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    d.Flags = flags;
    if (FAILED(r->ctx.device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, state, nullptr,
                                                      IID_PPV_ARGS(&t->res))))
        return -1;
    t->state = state;
    return 0;
}

ID3D12Resource* dxr_make_buffer(DxRenderer* r, UINT64 size, D3D12_HEAP_TYPE type, D3D12_RESOURCE_STATES state) {
    D3D12_HEAP_PROPERTIES hp = {};
    hp.Type = type;
    D3D12_RESOURCE_DESC d = {};
    d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    d.Width = size;
    d.Height = 1;
    d.DepthOrArraySize = 1;
    d.MipLevels = 1;
    d.Format = DXGI_FORMAT_UNKNOWN;
    d.SampleDesc.Count = 1;
    d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ID3D12Resource* b = nullptr;
    if (FAILED(r->ctx.device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, state, nullptr,
                                                      IID_PPV_ARGS(&b))))
        return nullptr;
    return b;
}

/* The replacement array (or its 1x1 stand-in) and its SRV at DX_SRV_LAYERS. */
static int make_layers(DxRenderer* r, UINT size, UINT16 layers) {
    D3D12_HEAP_PROPERTIES hp = {};
    hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC d = {};
    d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    d.Width = size;
    d.Height = size;
    d.DepthOrArraySize = layers;
    d.MipLevels = 1;
    d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    d.SampleDesc.Count = 1;
    d.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    ID3D12Resource* res = nullptr;
    if (FAILED(r->ctx.device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d,
                                                      D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr,
                                                      IID_PPV_ARGS(&res))))
        return -1;
    dx_release(r->layers.res);
    r->layers.res = res;
    r->layers.state = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    D3D12_SHADER_RESOURCE_VIEW_DESC v = {};
    v.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    v.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
    v.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    v.Texture2DArray.MipLevels = 1;
    v.Texture2DArray.ArraySize = layers;
    D3D12_CPU_DESCRIPTOR_HANDLE h = r->srv_heap->GetCPUDescriptorHandleForHeapStart();
    h.ptr += (SIZE_T)DX_SRV_LAYERS * r->srv_step;
    r->ctx.device->CreateShaderResourceView(res, &v, h);
    return 0;
}

static D3D12_CPU_DESCRIPTOR_HANDLE rtv(DxRenderer* r, int slot) {
    D3D12_CPU_DESCRIPTOR_HANDLE h = r->rtv_heap->GetCPUDescriptorHandleForHeapStart();
    h.ptr += (SIZE_T)slot * r->rtv_step;
    return h;
}

static void make_srv(DxRenderer* r, int slot, ID3D12Resource* res, DXGI_FORMAT fmt) {
    D3D12_SHADER_RESOURCE_VIEW_DESC v = {};
    v.Format = fmt;
    v.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    v.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    v.Texture2D.MipLevels = 1;
    D3D12_CPU_DESCRIPTOR_HANDLE h = r->srv_heap->GetCPUDescriptorHandleForHeapStart();
    h.ptr += (SIZE_T)slot * r->srv_step;
    r->ctx.device->CreateShaderResourceView(res, &v, h);
}

static int make_root(DxRenderer* r) {
    D3D12_DESCRIPTOR_RANGE range = {};
    range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    range.NumDescriptors = 1;
    range.BaseShaderRegister = 0;
    D3D12_DESCRIPTOR_RANGE layers = {};
    layers.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    layers.NumDescriptors = 1;
    layers.BaseShaderRegister = 1;
    D3D12_ROOT_PARAMETER p[3] = {};
    p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    p[0].Constants.ShaderRegister = 0;
    p[0].Constants.Num32BitValues = 3;
    p[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    p[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    p[1].DescriptorTable.NumDescriptorRanges = 1;
    p[1].DescriptorTable.pDescriptorRanges = &range;
    p[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    p[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    p[2].DescriptorTable.NumDescriptorRanges = 1;
    p[2].DescriptorTable.pDescriptorRanges = &layers;
    p[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_STATIC_SAMPLER_DESC smp = {};
    smp.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    smp.AddressU = smp.AddressV = smp.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    smp.MaxLOD = D3D12_FLOAT32_MAX;
    smp.ShaderRegister = 0;
    smp.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_ROOT_SIGNATURE_DESC rd = {};
    rd.NumParameters = 3;
    rd.pParameters = p;
    rd.NumStaticSamplers = 1;
    rd.pStaticSamplers = &smp;
    rd.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
    ID3DBlob* blob = nullptr;
    ID3DBlob* err = nullptr;
    HRESULT hr = D3D12SerializeRootSignature(&rd, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &err);
    dx_release(err);
    if (FAILED(hr)) return -1;
    hr = r->ctx.device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&r->root));
    dx_release(blob);
    return FAILED(hr) ? -1 : 0;
}

ID3D12PipelineState* dxr_make_pso(DxRenderer* r, const void* vs, size_t vs_bytes, const void* ps, size_t ps_bytes,
                                  const D3D12_INPUT_ELEMENT_DESC* layout, UINT layout_n, DXGI_FORMAT fmt) {
    D3D12_GRAPHICS_PIPELINE_STATE_DESC d = {};
    d.pRootSignature = r->root;
    d.VS.pShaderBytecode = vs;
    d.VS.BytecodeLength = vs_bytes;
    d.PS.pShaderBytecode = ps;
    d.PS.BytecodeLength = ps_bytes;
    d.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    d.SampleMask = 0xFFFFFFFFu;
    d.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    d.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    d.RasterizerState.DepthClipEnable = TRUE;
    d.InputLayout.pInputElementDescs = layout;
    d.InputLayout.NumElements = layout_n;
    d.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    d.NumRenderTargets = 1;
    d.RTVFormats[0] = fmt == DXGI_FORMAT_UNKNOWN ? r->fmt : fmt;
    d.SampleDesc.Count = 1;
    ID3D12PipelineState* pso = nullptr;
    if (FAILED(r->ctx.device->CreateGraphicsPipelineState(&d, IID_PPV_ARGS(&pso)))) return nullptr;
    return pso;
}

/* Console colour draws into the console's own 5-5-5-1 format, so every blend
   result is rounded back to 5 bits as the PlayStation does. True colour (or a
   device that cannot render and blend 5-5-5-1) uses 10 bits per channel,
   where 5-bit values are still exact. The bit layouts match the Vulkan
   backend's A1R5G5B5 and A2B10G10R10 formats. */
static DXGI_FORMAT pick_format(DxRenderer* r) {
    if (!r->true_colour) {
        D3D12_FEATURE_DATA_FORMAT_SUPPORT fs = {};
        fs.Format = DXGI_FORMAT_B5G5R5A1_UNORM;
        const UINT need = D3D12_FORMAT_SUPPORT1_RENDER_TARGET | D3D12_FORMAT_SUPPORT1_BLENDABLE |
                          D3D12_FORMAT_SUPPORT1_SHADER_LOAD | D3D12_FORMAT_SUPPORT1_TEXTURE2D;
        if (SUCCEEDED(r->ctx.device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &fs, sizeof(fs))) &&
            (fs.Support1 & need) == need)
            return DXGI_FORMAT_B5G5R5A1_UNORM;
    }
    return DXGI_FORMAT_R10G10B10A2_UNORM;
}

/* ---- creation --------------------------------------------------------- */

int dxr_vram_create(DxRenderer* r) {
    ID3D12Device* dev = r->ctx.device;
    r->fmt = pick_format(r);
    r->bpp = r->fmt == DXGI_FORMAT_B5G5R5A1_UNORM ? 2 : 4;
    const D3D12_RESOURCE_FLAGS rt = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    if (make_texture(r, r->width, r->height, r->fmt, rt, D3D12_RESOURCE_STATE_RENDER_TARGET, &r->vram) ||
        make_texture(r, r->width, r->height, r->fmt, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST,
                     &r->sample) ||
        make_texture(r, 1024, 512, DXGI_FORMAT_R16_UINT, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST,
                     &r->native) ||
        make_texture(r, 1024, 512, r->fmt, rt, D3D12_RESOURCE_STATE_RENDER_TARGET, &r->down) ||
        make_texture(r, r->width, r->height, r->fmt, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST,
                     &r->keep))
        return -1;

    D3D12_DESCRIPTOR_HEAP_DESC hd = {};
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    hd.NumDescriptors = DX_RTV_COUNT;
    if (FAILED(dev->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&r->rtv_heap)))) return -1;
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    hd.NumDescriptors = DX_SRV_COUNT;
    hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    if (FAILED(dev->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&r->srv_heap)))) return -1;
    r->rtv_step = dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    r->srv_step = dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    dev->CreateRenderTargetView(r->vram.res, nullptr, rtv(r, DX_RTV_VRAM));
    dev->CreateRenderTargetView(r->down.res, nullptr, rtv(r, DX_RTV_DOWN));
    make_srv(r, DX_SRV_SAMPLE, r->sample.res, r->fmt);
    make_srv(r, DX_SRV_NATIVE, r->native.res, DXGI_FORMAT_R16_UINT);
    make_srv(r, DX_SRV_VRAM, r->vram.res, r->fmt);
    if (make_layers(r, 1, 1)) return -1;

    if (make_root(r)) return -1;
    r->upload_pso = dxr_make_pso(r, dx_fullscreen_vs, sizeof(dx_fullscreen_vs), dx_upload_ps, sizeof(dx_upload_ps),
                                 nullptr, 0);
    r->downscale_pso = dxr_make_pso(r, dx_fullscreen_vs, sizeof(dx_fullscreen_vs), dx_downscale_ps,
                                    sizeof(dx_downscale_ps), nullptr, 0);
    r->show_pso = dxr_make_pso(r, dx_fullscreen_vs, sizeof(dx_fullscreen_vs), dx_show_ps, sizeof(dx_show_ps), nullptr, 0,
                               DXGI_FORMAT_B8G8R8A8_UNORM);
    if (!r->upload_pso || !r->downscale_pso || !r->show_pso) return -1;

    r->staging_size = STAGING_BYTES;
    r->staging = dxr_make_buffer(r, r->staging_size * DXCTX_TURNS, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
    /* A full 1x read-back, or a scaled one of up to 1024 x 512 pixels with
       its rows padded to the 256-byte pitch. */
    /* Room for all of VRAM at 1x, or the largest picture at this scale. */
    const UINT64 shown = 640ull * 512 * 4 * (UINT64)(r->scale * r->scale), whole = 1024ull * 512 * 4;
    r->readback_size = (shown > whole ? shown : whole) + 512ull * (UINT64)r->scale * D3D12_TEXTURE_DATA_PITCH_ALIGNMENT;
    r->readback = dxr_make_buffer(r, r->readback_size, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);
    if (!r->staging || !r->readback) return -1;
    D3D12_RANGE none = {0, 0};
    if (FAILED(r->staging->Map(0, &none, (void**)&r->staging_map))) return -1;

    /* VRAM starts as zero, like the 1x copy; the sample copy matches it. */
    dxctx_begin(&r->ctx);
    const float zero[4] = {0, 0, 0, 0};
    r->ctx.list->ClearRenderTargetView(rtv(r, DX_RTV_VRAM), zero, 0, nullptr);
    dx_transition(r, &r->vram, D3D12_RESOURCE_STATE_COPY_SOURCE);
    r->ctx.list->CopyResource(r->sample.res, r->vram.res);
    return dxr_finish(r);
}

void dxr_vram_destroy(DxRenderer* r) {
    if (r->staging && r->staging_map) r->staging->Unmap(0, nullptr);
    r->staging_map = nullptr;
    dx_release(r->staging);
    dx_release(r->readback);
    dx_release(r->upload_pso);
    dx_release(r->downscale_pso);
    dx_release(r->show_pso);
    dx_release(r->root);
    dx_release(r->srv_heap);
    dx_release(r->rtv_heap);
    dx_release(r->vram.res);
    dx_release(r->sample.res);
    dx_release(r->native.res);
    dx_release(r->down.res);
    dx_release(r->keep.res);
    dx_release(r->show.res);
    dx_release(r->show_before.res);
    if (r->layer_upload && r->layer_map) r->layer_upload->Unmap(0, nullptr);
    r->layer_map = nullptr;
    dx_release(r->layer_upload);
    dx_release(r->layers.res);
    hw_layers_free(&r->batch.layers);
}

/* ---- command helpers -------------------------------------------------- */

int dxr_flush(DxRenderer* r) {
    hw_emit(&r->batch);
    int rc = dxctx_submit(&r->ctx);
    r->target = -1;
    r->draw_bound = 0;
    r->staging_used = 0;
    r->layer_uploads = 0;
    hw_batch_reset(&r->batch);
    dxd_next_turn(r);
    return rc;
}

int dxr_finish(DxRenderer* r) {
    const int rc = dxr_flush(r);
    return dxctx_finish(&r->ctx) != 0 ? -1 : rc;
}

void dxr_bind_target(DxRenderer* r, int slot) {
    dxctx_begin(&r->ctx);
    DxTex* t = slot == DX_RTV_VRAM ? &r->vram : &r->down;
    dx_transition(r, t, D3D12_RESOURCE_STATE_RENDER_TARGET);
    if (r->target == slot) return;
    D3D12_CPU_DESCRIPTOR_HANDLE h = rtv(r, slot);
    r->ctx.list->OMSetRenderTargets(1, &h, FALSE, nullptr);
    D3D12_VIEWPORT vp = {};
    vp.Width = (float)(slot == DX_RTV_VRAM ? r->width : 1024);
    vp.Height = (float)(slot == DX_RTV_VRAM ? r->height : 512);
    vp.MaxDepth = 1.0f;
    r->ctx.list->RSSetViewports(1, &vp);
    r->target = slot;
    r->draw_bound = 0;
}

void dxr_bind_root(DxRenderer* r, int srv) {
    ID3D12GraphicsCommandList* l = r->ctx.list;
    l->SetGraphicsRootSignature(r->root);
    l->SetDescriptorHeaps(1, &r->srv_heap);
    D3D12_GPU_DESCRIPTOR_HANDLE g = r->srv_heap->GetGPUDescriptorHandleForHeapStart();
    g.ptr += (UINT64)srv * r->srv_step;
    l->SetGraphicsRootDescriptorTable(1, g);
    D3D12_GPU_DESCRIPTOR_HANDLE gl = r->srv_heap->GetGPUDescriptorHandleForHeapStart();
    gl.ptr += (UINT64)DX_SRV_LAYERS * r->srv_step;
    l->SetGraphicsRootDescriptorTable(2, gl);
    UINT pc[3] = {(UINT)r->scale, (UINT)r->true_colour, (UINT)gpu_smooth_textures()};
    l->SetGraphicsRoot32BitConstants(0, 3, pc, 0);
}

void dxr_scissor(DxRenderer* r, int x, int y, int w, int h) {
    D3D12_RECT rc = {x, y, x + w, y + h};
    r->ctx.list->RSSetScissorRects(1, &rc);
}

static void end_target(DxRenderer* r) {
    r->target = -1;
    r->draw_bound = 0;
}

/* ---- GpuBackend hooks ------------------------------------------------- */

void dxr_fill(void* self, int x, int y, int w, int h, uint16_t colour) {
    DxRenderer* r = (DxRenderer*)self;
    HwRect pieces[4];
    int n = hw_split(x, y, w, h, pieces);
    hw_emit(&r->batch);
    dxctx_begin(&r->ctx);
    dx_transition(r, &r->vram, D3D12_RESOURCE_STATE_RENDER_TARGET);
    const float c[4] = {(float)(colour & 31) / 31.0f, (float)((colour >> 5) & 31) / 31.0f,
                        (float)((colour >> 10) & 31) / 31.0f, (colour & 0x8000) ? 1.0f : 0.0f};
    D3D12_RECT rc[4];
    int s = r->scale;
    for (int i = 0; i < n; ++i) {
        rc[i].left = pieces[i].x * s;
        rc[i].top = pieces[i].y * s;
        rc[i].right = (pieces[i].x + pieces[i].w) * s;
        rc[i].bottom = (pieces[i].y + pieces[i].h) * s;
    }
    r->ctx.list->ClearRenderTargetView(rtv(r, DX_RTV_VRAM), c, (UINT)n, rc);
    hw_mark_dirty(&r->batch, x, y, w, h);
}

void dxr_copy_region(DxRenderer* r, DxTex* dst, int dx, int dy, DxTex* src, int sx, int sy, int w, int h) {
    int s = r->scale;
    D3D12_TEXTURE_COPY_LOCATION d = {}, c = {};
    d.pResource = dst->res;
    d.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    c.pResource = src->res;
    c.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    D3D12_BOX box = {(UINT)(sx * s), (UINT)(sy * s), 0, (UINT)((sx + w) * s), (UINT)((sy + h) * s), 1};
    r->ctx.list->CopyTextureRegion(&d, (UINT)(dx * s), (UINT)(dy * s), 0, &c, &box);
}

/* Copies go through the sample texture: every source piece is copied there
   (at its own position, which only makes that copy fresher), then every
   piece goes to its destination, so overlapping copies move intact. */
void dxr_copy(void* self, int sx, int sy, int dx, int dy, int w, int h) {
    DxRenderer* r = (DxRenderer*)self;
    HwCopy pieces[9];
    int n = hw_copy_pieces(sx, sy, dx, dy, w, h, pieces);
    hw_emit(&r->batch);
    dxctx_begin(&r->ctx);
    end_target(r);
    dx_transition(r, &r->vram, D3D12_RESOURCE_STATE_COPY_SOURCE);
    dx_transition(r, &r->sample, D3D12_RESOURCE_STATE_COPY_DEST);
    for (int i = 0; i < n; ++i)
        dxr_copy_region(r, &r->sample, pieces[i].sx, pieces[i].sy, &r->vram, pieces[i].sx, pieces[i].sy, pieces[i].w,
                    pieces[i].h);
    dx_transition(r, &r->sample, D3D12_RESOURCE_STATE_COPY_SOURCE);
    dx_transition(r, &r->vram, D3D12_RESOURCE_STATE_COPY_DEST);
    for (int i = 0; i < n; ++i)
        dxr_copy_region(r, &r->vram, pieces[i].dx, pieces[i].dy, &r->sample, pieces[i].sx, pieces[i].sy, pieces[i].w,
                    pieces[i].h);
    hw_mark_dirty(&r->batch, dx, dy, w, h);
}

/* Frame smoothing: the shown area goes aside and comes back exactly. */
static void keep_copy(DxRenderer* r, DxTex* to, DxTex* from, int x, int y, int w, int h) {
    HwRect pieces[4];
    const int n = hw_split(x, y, w, h, pieces);
    hw_emit(&r->batch);
    dxctx_begin(&r->ctx);
    end_target(r);
    dx_transition(r, from, D3D12_RESOURCE_STATE_COPY_SOURCE);
    dx_transition(r, to, D3D12_RESOURCE_STATE_COPY_DEST);
    for (int i = 0; i < n; ++i)
        dxr_copy_region(r, to, pieces[i].x, pieces[i].y, from, pieces[i].x, pieces[i].y, pieces[i].w, pieces[i].h);
}

void dxr_save_region(void* self, int x, int y, int w, int h) {
    DxRenderer* r = (DxRenderer*)self;
    keep_copy(r, &r->keep, &r->vram, x, y, w, h);
}

void dxr_restore_region(void* self, int x, int y, int w, int h) {
    DxRenderer* r = (DxRenderer*)self;
    keep_copy(r, &r->vram, &r->keep, x, y, w, h);
    hw_mark_dirty(&r->batch, x, y, w, h);
}

void dxr_write(void* self, int x, int y, int w, int h) {
    DxRenderer* r = (DxRenderer*)self;
    HwRect pieces[4];
    int n = hw_split(x, y, w, h, pieces);
    UINT64 need = 0;
    for (int i = 0; i < n; ++i)
        need += align_up((UINT64)pieces[i].w * 2, D3D12_TEXTURE_DATA_PITCH_ALIGNMENT) * (UINT64)pieces[i].h +
                D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT;
    hw_emit(&r->batch);
    if (r->staging_used + need > r->staging_size) dxr_flush(r);
    dxctx_begin(&r->ctx);
    end_target(r);
    dx_transition(r, &r->native, D3D12_RESOURCE_STATE_COPY_DEST);
    for (int i = 0; i < n; ++i) {
        const HwRect* p = &pieces[i];
        const UINT64 used = align_up(r->staging_used, D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT);
        const UINT64 off = (UINT64)r->ctx.turn * r->staging_size + used;
        UINT pitch = (UINT)align_up((UINT64)p->w * 2, D3D12_TEXTURE_DATA_PITCH_ALIGNMENT);
        for (int row = 0; row < p->h; ++row)
            memcpy(r->staging_map + off + (UINT64)row * pitch, r->vram1x + (p->y + row) * 1024 + p->x,
                   (size_t)p->w * 2);
        D3D12_TEXTURE_COPY_LOCATION src = {}, dst = {};
        src.pResource = r->staging;
        src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        src.PlacedFootprint.Offset = off;
        src.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R16_UINT;
        src.PlacedFootprint.Footprint.Width = (UINT)p->w;
        src.PlacedFootprint.Footprint.Height = (UINT)p->h;
        src.PlacedFootprint.Footprint.Depth = 1;
        src.PlacedFootprint.Footprint.RowPitch = pitch;
        dst.pResource = r->native.res;
        dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        r->ctx.list->CopyTextureRegion(&dst, (UINT)p->x, (UINT)p->y, 0, &src, nullptr);
        r->staging_used = used + (UINT64)pitch * (UINT64)p->h;
    }
    hw_mark_dirty(&r->batch, x, y, w, h);
    dx_transition(r, &r->native, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    dxr_bind_target(r, DX_RTV_VRAM);
    r->ctx.list->SetPipelineState(r->upload_pso);
    dxr_bind_root(r, DX_SRV_NATIVE);
    r->ctx.list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    int s = r->scale;
    for (int i = 0; i < n; ++i) {
        dxr_scissor(r, pieces[i].x * s, pieces[i].y * s, pieces[i].w * s, pieces[i].h * s);
        r->ctx.list->DrawInstanced(3, 1, 0, 0);
    }
    r->draw_bound = 0;
}

/* A 10-bit channel as 8 bits (rounded to nearest), and as 5 bits the way the
   console quantises 8-bit colour (dropping the low 3 bits). */
static uint8_t to8(uint32_t c) { return (uint8_t)((c * 255 + 511) / 1023); }
static uint32_t to5(uint32_t c) { return (uint32_t)to8(c) >> 3; }

/* One pixel of fmt as 5-bit channels (console red, green, blue) and a mask flag. */
static void unpack(const DxRenderer* r, const uint8_t* p, uint32_t c5[3], int* mask) {
    if (r->bpp == 2) {
        uint16_t v;
        memcpy(&v, p, 2);
        c5[0] = (v >> 10) & 31;
        c5[1] = (v >> 5) & 31;
        c5[2] = v & 31;
        *mask = v >> 15;
        return;
    }
    uint32_t v;
    memcpy(&v, p, 4);
    c5[0] = to5(v & 1023);
    c5[1] = to5((v >> 10) & 1023);
    c5[2] = to5((v >> 20) & 1023);
    *mask = (v >> 30) >= 2;
}

/* Copies a box of `src` (its own pixel units) into the read-back buffer as a
   footprint of fw x fh pixels with `pitch` bytes per row, at (dx, dy). */
static void copy_to_readback(DxRenderer* r, DxTex* src, DXGI_FORMAT fmt, UINT fw, UINT fh, UINT pitch, UINT dx, UINT dy,
                             const D3D12_BOX* box) {
    D3D12_TEXTURE_COPY_LOCATION d = {}, s = {};
    d.pResource = r->readback;
    d.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    d.PlacedFootprint.Footprint.Format = fmt;
    d.PlacedFootprint.Footprint.Width = fw;
    d.PlacedFootprint.Footprint.Height = fh;
    d.PlacedFootprint.Footprint.Depth = 1;
    d.PlacedFootprint.Footprint.RowPitch = pitch;
    s.pResource = src->res;
    s.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    r->ctx.list->CopyTextureRegion(&d, dx, dy, 0, &s, box);
}

static int read_scaled(GpuBackend* backend, int x, int y, int w, int h, uint8_t* pixels, bool bgra) {
    DxRenderer* r = (DxRenderer*)backend->self;
    if (w <= 0 || h <= 0 || x < 0 || y < 0 || x + w > (int)r->width || y + h > (int)r->height) return -1;
    UINT pitch = (UINT)align_up((UINT64)w * (UINT64)r->bpp, D3D12_TEXTURE_DATA_PITCH_ALIGNMENT);
    if ((UINT64)pitch * (UINT64)h > r->readback_size) return -1;
    hw_emit(&r->batch);
    dxctx_begin(&r->ctx);
    end_target(r);
    dx_transition(r, &r->vram, D3D12_RESOURCE_STATE_COPY_SOURCE);
    D3D12_BOX box = {(UINT)x, (UINT)y, 0, (UINT)(x + w), (UINT)(y + h), 1};
    copy_to_readback(r, &r->vram, r->fmt, (UINT)w, (UINT)h, pitch, 0, 0, &box);
    if (dxr_finish(r) != 0) return -1;
    const uint8_t* map = nullptr;
    D3D12_RANGE range = {0, (SIZE_T)pitch * (SIZE_T)h};
    if (FAILED(r->readback->Map(0, &range, (void**)&map))) return -1;
    for (int row = 0; row < h; ++row) {
        const uint8_t* src = map + (size_t)row * pitch;
        uint8_t* out = pixels + (size_t)row * (size_t)w * 4;
        if (r->bpp == 4) {
            hw_pixels_from_10bit(out, src, w, bgra);
            continue;
        }
        for (int col = 0; col < w; ++col) {
            uint32_t c5[3];
            int mask;
            unpack(r, src + (size_t)col * 2, c5, &mask);
            for (int k = 0; k < 3; ++k) out[col * 4 + (bgra ? 2 - k : k)] = (uint8_t)((c5[k] * 255 + 15) / 31);
            out[col * 4 + 3] = mask ? 255 : 0;
        }
    }
    D3D12_RANGE written = {0, 0};
    r->readback->Unmap(0, &written);
    return 0;
}

extern "C" int dx_renderer_read_scaled(GpuBackend* backend, int x, int y, int w, int h, uint8_t* rgba) {
    return read_scaled(backend, x, y, w, h, rgba, false);
}

extern "C" int dx_renderer_read_picture(GpuBackend* backend, int x, int y, int w, int h, uint8_t* bgra) {
    return read_scaled(backend, x, y, w, h, bgra, true);
}

/* ---- pictures for the window ------------------------------------------ */

/* The window's drawing keeps its own note of the state a picture is in: a new
   one is COPY_DEST to it, and once drawn it stays PIXEL_SHADER_RESOURCE. */
static D3D12_RESOURCE_STATES window_state(const DxRenderer* r) {
    return r->show_used ? D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE : D3D12_RESOURCE_STATE_COPY_DEST;
}

extern "C" void dx_renderer_set_supersample(GpuBackend* backend, int n) {
    ((DxRenderer*)backend->self)->supersample = n == 2 ? 2 : 1;
}

extern "C" int dx_renderer_show(GpuBackend* backend, int x, int y, int w, int h, GpuShown* out) {
    DxRenderer* r = (DxRenderer*)backend->self;
    if (w <= 0 || h <= 0 || x < 0 || y < 0 || x + w > (int)r->width || y + h > (int)r->height) return -1;
    const UINT n = r->supersample == 2 ? 2u : 1u;
    w /= (int)n;
    h /= (int)n;
    if (w <= 0 || h <= 0) return -1;
    if (!r->show.res || w != r->show_w || h != r->show_h) {
        /* The window still has the last one; the one before that is free. */
        if (r->show_before.res) {
            if (dxr_finish(r) != 0) return -1;
            dx_release(r->show_before.res);
        }
        r->show_before = r->show;
        r->show = DxTex();
        if (make_texture(r, (UINT)w, (UINT)h, DXGI_FORMAT_B8G8R8A8_UNORM, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET,
                         D3D12_RESOURCE_STATE_COPY_DEST, &r->show))
            return -1;
        r->ctx.device->CreateRenderTargetView(r->show.res, nullptr, rtv(r, DX_RTV_SHOW));
        r->show_w = w;
        r->show_h = h;
        r->show_used = false;
        ++r->show_serial;
    }
    hw_emit(&r->batch);
    dxctx_begin(&r->ctx);
    ID3D12GraphicsCommandList* l = r->ctx.list;
    dx_transition(r, &r->vram, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    dx_transition(r, &r->show, D3D12_RESOURCE_STATE_RENDER_TARGET);
    D3D12_CPU_DESCRIPTOR_HANDLE target = rtv(r, DX_RTV_SHOW);
    l->OMSetRenderTargets(1, &target, FALSE, nullptr);
    D3D12_VIEWPORT vp = {};
    vp.Width = (float)w;
    vp.Height = (float)h;
    vp.MaxDepth = 1.0f;
    l->RSSetViewports(1, &vp);
    dxr_scissor(r, 0, 0, w, h);
    l->SetPipelineState(r->show_pso);
    dxr_bind_root(r, DX_SRV_VRAM);
    const UINT corner[3] = {(UINT)x, (UINT)y, n};
    l->SetGraphicsRoot32BitConstants(0, 3, corner, 0);
    l->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    l->DrawInstanced(3, 1, 0, 0);
    end_target(r);
    dx_transition(r, &r->show, window_state(r));
    if (dxr_flush(r) != 0) return -1;
    out->image = (uint64_t)(uintptr_t)r->show.res;
    out->w = w;
    out->h = h;
    out->serial = r->show_serial;
    return 0;
}

extern "C" void dx_renderer_window_drew(GpuBackend* backend) {
    DxRenderer* r = (DxRenderer*)backend->self;
    r->show_used = true;
    r->show.state = window_state(r);
}

extern "C" int dx_renderer_read_shown(GpuBackend* backend, uint8_t* bgra) {
    DxRenderer* r = (DxRenderer*)backend->self;
    if (!r->show.res) return -1;
    const UINT pitch = (UINT)align_up((UINT64)r->show_w * 4, D3D12_TEXTURE_DATA_PITCH_ALIGNMENT);
    dxctx_begin(&r->ctx);
    dx_transition(r, &r->show, D3D12_RESOURCE_STATE_COPY_SOURCE);
    const D3D12_BOX box = {0, 0, 0, (UINT)r->show_w, (UINT)r->show_h, 1};
    copy_to_readback(r, &r->show, DXGI_FORMAT_B8G8R8A8_UNORM, (UINT)r->show_w, (UINT)r->show_h, pitch, 0, 0, &box);
    dx_transition(r, &r->show, window_state(r));
    if (dxr_finish(r) != 0) return -1;
    const uint8_t* map = nullptr;
    D3D12_RANGE range = {0, (SIZE_T)pitch * (SIZE_T)r->show_h};
    if (FAILED(r->readback->Map(0, &range, (void**)&map))) return -1;
    for (int row = 0; row < r->show_h; ++row)
        memcpy(bgra + (size_t)row * (size_t)r->show_w * 4, map + (size_t)row * pitch, (size_t)r->show_w * 4);
    D3D12_RANGE written = {0, 0};
    r->readback->Unmap(0, &written);
    return 0;
}

void dxr_sync_read(void* self, int x, int y, int w, int h) {
    DxRenderer* r = (DxRenderer*)self;
    HwRect pieces[4];
    int n = hw_split(x, y, w, h, pieces);
    hw_emit(&r->batch);
    dxctx_begin(&r->ctx);
    dx_transition(r, &r->vram, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    dxr_bind_target(r, DX_RTV_DOWN);
    r->ctx.list->SetPipelineState(r->downscale_pso);
    dxr_bind_root(r, DX_SRV_VRAM);
    r->ctx.list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    for (int i = 0; i < n; ++i) {
        dxr_scissor(r, pieces[i].x, pieces[i].y, pieces[i].w, pieces[i].h);
        r->ctx.list->DrawInstanced(3, 1, 0, 0);
    }
    end_target(r);
    dx_transition(r, &r->down, D3D12_RESOURCE_STATE_COPY_SOURCE);
    const UINT pitch = 1024u * (UINT)r->bpp;
    for (int i = 0; i < n; ++i) {
        const HwRect* p = &pieces[i];
        D3D12_BOX box = {(UINT)p->x, (UINT)p->y, 0, (UINT)(p->x + p->w), (UINT)(p->y + p->h), 1};
        copy_to_readback(r, &r->down, r->fmt, 1024, 512, pitch, (UINT)p->x, (UINT)p->y, &box);
    }
    if (dxr_finish(r) != 0) return;
    const uint8_t* map = nullptr;
    D3D12_RANGE range = {0, (SIZE_T)pitch * 512};
    if (FAILED(r->readback->Map(0, &range, (void**)&map))) return;
    for (int i = 0; i < n; ++i) {
        for (int row = 0; row < pieces[i].h; ++row) {
            int py = pieces[i].y + row;
            for (int col = 0; col < pieces[i].w; ++col) {
                int px = pieces[i].x + col;
                uint32_t c5[3];
                int mask;
                unpack(r, map + (size_t)py * pitch + (size_t)px * (size_t)r->bpp, c5, &mask);
                r->vram1x[py * 1024 + px] = (uint16_t)(c5[0] | (c5[1] << 5) | (c5[2] << 10) | (mask ? 0x8000 : 0));
            }
        }
    }
    D3D12_RANGE written = {0, 0};
    r->readback->Unmap(0, &written);
}

/* ---- texture pack replacements ----------------------------------------- */

/* The first replacement makes the full array in place of the stand-in. */
static int make_full_layers(DxRenderer* r) {
    if (dxr_finish(r) != 0) return -1;
    ID3D12Resource* up = dxr_make_buffer(r, LAYER_BYTES * LAYER_UPLOADS * DXCTX_TURNS, D3D12_HEAP_TYPE_UPLOAD,
                                         D3D12_RESOURCE_STATE_GENERIC_READ);
    void* map = nullptr;
    if (!up || FAILED(up->Map(0, nullptr, &map)) || make_layers(r, TEXPACK_SIZE, HW_LAYERS) != 0) {
        dx_release(up);
        return -1;
    }
    r->layer_upload = up;
    r->layer_map = (uint8_t*)map;
    r->layers_full = 1;
    r->layer_uploads = 0;
    return 0;
}

int dxr_upload_layer(void* self, int layer, const uint8_t* rgba) {
    DxRenderer* r = (DxRenderer*)self;
    if (!r->layers_full && make_full_layers(r) != 0) return -1;
    if (r->layer_uploads >= LAYER_UPLOADS) dxr_flush(r);
    const UINT64 off = ((UINT64)r->ctx.turn * LAYER_UPLOADS + (UINT64)r->layer_uploads) * LAYER_BYTES;
    memcpy(r->layer_map + off, rgba, (size_t)LAYER_BYTES);
    ++r->layer_uploads;
    dxctx_begin(&r->ctx);
    end_target(r);
    dx_transition(r, &r->layers, D3D12_RESOURCE_STATE_COPY_DEST);
    D3D12_TEXTURE_COPY_LOCATION src = {}, dst = {};
    src.pResource = r->layer_upload;
    src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    src.PlacedFootprint.Offset = off;
    src.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    src.PlacedFootprint.Footprint.Width = TEXPACK_SIZE;
    src.PlacedFootprint.Footprint.Height = TEXPACK_SIZE;
    src.PlacedFootprint.Footprint.Depth = 1;
    src.PlacedFootprint.Footprint.RowPitch = TEXPACK_SIZE * 4;
    dst.pResource = r->layers.res;
    dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    dst.SubresourceIndex = (UINT)layer;
    r->ctx.list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    dx_transition(r, &r->layers, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    return 0;
}
