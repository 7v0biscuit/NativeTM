/* Direct3D 12 device, queue and the one command list the backend records. */
#ifndef NATIVETM_DX_CONTEXT_H
#define NATIVETM_DX_CONTEXT_H

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>

struct DxCtx {
    IDXGIFactory4* factory = nullptr;
    IDXGIAdapter1* adapter = nullptr;
    ID3D12Device* device = nullptr;
    ID3D12CommandQueue* queue = nullptr;
    ID3D12CommandAllocator* alloc = nullptr;
    ID3D12GraphicsCommandList* list = nullptr;
    ID3D12Fence* fence = nullptr;
    UINT64 fence_value = 0;
    HANDLE event = nullptr;
    bool recording = false;
    bool lost = false;   /* the graphics card stopped answering */
    int lose_after = 0;  /* tests: submits until it is lost, 0 for never */
    char name[256] = {0};
};

/* 0 on success. Hardware adapters first; WARP only with NATIVETM_D3D12_WARP=1. */
int dxctx_create(DxCtx* c);
void dxctx_destroy(DxCtx* c);
/* Starts recording if not already. */
void dxctx_begin(DxCtx* c);
/* Executes what was recorded and waits for it. 0, or -1 if the device was lost. */
int dxctx_submit(DxCtx* c);

template <typename T>
inline void dx_release(T*& p) {
    if (p) p->Release();
    p = nullptr;
}

#endif
