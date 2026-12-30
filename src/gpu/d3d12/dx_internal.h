/* State shared by the Direct3D 12 backend's source files. */
#ifndef NATIVETM_DX_INTERNAL_H
#define NATIVETM_DX_INTERNAL_H

#include "dx_context.h"
#include "dx_renderer.h"
#include "hw_batch.h"

/* A texture and the state it is in now. */
struct DxTex {
    ID3D12Resource* res = nullptr;
    D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_COMMON;
};

/* Descriptor slots in the shader-visible SRV heap. */
enum { DX_SRV_SAMPLE = 0, DX_SRV_NATIVE = 1, DX_SRV_VRAM = 2, DX_SRV_LAYERS = 3, DX_SRV_COUNT = 4 };
/* Slots in the RTV heap. */
enum { DX_RTV_VRAM = 0, DX_RTV_DOWN = 1, DX_RTV_SHOW = 2, DX_RTV_COUNT = 3 };

struct DxRenderer {
    GpuBackend base = {};
    DxCtx ctx;
    uint16_t* vram1x = nullptr;
    int scale = 1, true_colour = 0;
    UINT width = 0, height = 0; /* scaled VRAM size */
    DXGI_FORMAT fmt = DXGI_FORMAT_UNKNOWN; /* B5G5R5A1 (console colour) or R10G10B10A2 */
    int bpp = 0;                           /* bytes per pixel of fmt */

    DxTex vram;   /* scaled VRAM; alpha (or the 1-bit channel) = mask bit */
    DxTex sample; /* copy of vram the shaders read (hazards, copies) */
    DxTex native; /* 1x R16_UINT target of uploads */
    DxTex down;   /* 1x fmt target for read-back */
    DxTex keep;   /* an area of vram kept aside while a predicted frame is drawn */
    ID3D12DescriptorHeap* rtv_heap = nullptr;
    ID3D12DescriptorHeap* srv_heap = nullptr;
    UINT rtv_step = 0, srv_step = 0;
    ID3D12RootSignature* root = nullptr; /* b0: 3 root constants; t0 and t1: one SRV table each; s0 */
    ID3D12PipelineState* upload_pso = nullptr;
    ID3D12PipelineState* downscale_pso = nullptr;
    ID3D12PipelineState* show_pso = nullptr;
    int target = -1; /* RTV slot bound in the current command list, or -1 */

    /* Drawing (dx_draw.cpp). */
    ID3D12PipelineState* draw_pso = nullptr;
    ID3D12Resource* vertices = nullptr; /* upload heap, persistently mapped */
    HwVertex* vertices_map = nullptr;
    HwBatch batch = {};
    int draw_bound = 0; /* draw PSO, table and vertex buffer bound since the last target change */

    DxTex show, show_before; /* the picture for the window, and the one of the last size */
    int show_w = 0, show_h = 0;
    int supersample = 1; /* 2: the shown picture averages each 2x2 block */
    uint32_t show_serial = 0;
    bool show_used = false; /* the window has drawn this one before */

    /* `vertices` and `staging` hold a part for each turn (DXCTX_TURNS). */
    ID3D12Resource* staging = nullptr; /* uploads; starts again at each submit */
    uint8_t* staging_map = nullptr;
    UINT64 staging_size = 0, staging_used = 0;
    ID3D12Resource* readback = nullptr;
    UINT64 readback_size = 0;

    /* Texture pack replacements (hw_layers.h): a 1x1 stand-in until a pack is
       first used, then HW_LAYERS layers of TEXPACK_SIZE square. */
    DxTex layers;
    int layers_full = 0;
    ID3D12Resource* layer_upload = nullptr; /* LAYER_UPLOADS uploads per turn */
    uint8_t* layer_map = nullptr;
    int layer_uploads = 0; /* uploads in this turn's part so far */
};

/* Transitions t to `to` if it is not already there (recording must be on). */
void dx_transition(DxRenderer* r, DxTex* t, D3D12_RESOURCE_STATES to);

int dxr_vram_create(DxRenderer* r);
void dxr_vram_destroy(DxRenderer* r);
/* Sends everything drawn so far. 0, or -1 if the device was lost. */
int dxr_flush(DxRenderer* r);
/* And waits until the card has done it. */
int dxr_finish(DxRenderer* r);
/* Starts recording and binds `rtv` (a DX_RTV_* slot) with a full viewport. */
void dxr_bind_target(DxRenderer* r, int rtv);
/* Binds the root signature, the SRV heap and the table at SRV slot `srv`. */
void dxr_bind_root(DxRenderer* r, int srv);
/* HwBatchOps.upload_layer. */
int dxr_upload_layer(void* self, int layer, const uint8_t* rgba);
void dxr_scissor(DxRenderer* r, int x, int y, int w, int h); /* target pixels */
/* A graphics PSO (no blending) with an optional input layout, drawing into
   `fmt` (UNKNOWN for the format of VRAM). */
ID3D12PipelineState* dxr_make_pso(DxRenderer* r, const void* vs, size_t vs_bytes, const void* ps, size_t ps_bytes,
                                  const D3D12_INPUT_ELEMENT_DESC* layout, UINT layout_n,
                                  DXGI_FORMAT fmt = DXGI_FORMAT_UNKNOWN);

ID3D12Resource* dxr_make_buffer(DxRenderer* r, UINT64 size, D3D12_HEAP_TYPE type, D3D12_RESOURCE_STATES state);
/* Copies w x h native pixels from (sx, sy) of src to (dx, dy) of dst, scaled;
   both must already be in their copy states. */
void dxr_copy_region(DxRenderer* r, DxTex* dst, int dx, int dy, DxTex* src, int sx, int sy, int w, int h);

/* Drawing: pipeline and vertex buffer; primitives go through r->batch. */
int dxd_create(DxRenderer* r);
void dxd_next_turn(DxRenderer* r);
void dxd_destroy(DxRenderer* r);
void dxd_triangle(void* self, const GpuDrawState* st, const GpuVertex v[3]);
void dxd_rect(void* self, const GpuDrawState* st, int x, int y, int w, int h, const GpuVertex* tl);
void dxd_line(void* self, const GpuDrawState* st, const GpuVertex v[2]);

/* GpuBackend VRAM hooks. */
void dxr_fill(void* self, int x, int y, int w, int h, uint16_t colour);
void dxr_copy(void* self, int sx, int sy, int dx, int dy, int w, int h);
void dxr_write(void* self, int x, int y, int w, int h);
void dxr_sync_read(void* self, int x, int y, int w, int h);
void dxr_save_region(void* self, int x, int y, int w, int h);
void dxr_restore_region(void* self, int x, int y, int w, int h);

#endif
