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

struct DxRenderer {
    GpuBackend base = {};
    DxCtx ctx;
    uint16_t* vram1x = nullptr;
    int scale = 1, true_colour = 0;
    UINT width = 0, height = 0; /* scaled VRAM size */
    DXGI_FORMAT fmt = DXGI_FORMAT_UNKNOWN; /* B5G5R5A1 (console colour) or R10G10B10A2 */
    int bpp = 0;                           /* bytes per pixel of fmt */
};

/* Transitions t to `to` if it is not already there (recording must be on). */
void dx_transition(DxRenderer* r, DxTex* t, D3D12_RESOURCE_STATES to);

#endif
