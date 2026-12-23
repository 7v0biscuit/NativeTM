/* Direct3D 12 device, queue and the one command list the backend records. */
#ifndef NATIVETM_DX_CONTEXT_H
#define NATIVETM_DX_CONTEXT_H

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>

/* Work is sent without waiting for it: this many command allocators take
   turns, and one is only waited for when its turn comes round again. Whatever
   the card reads from ordinary memory needs a copy per turn (see DxCtx::turn). */
enum { DXCTX_TURNS = 3 };

struct DxCtx {
    IDXGIFactory4* factory = nullptr;
    IDXGIAdapter1* adapter = nullptr;
    ID3D12Device* device = nullptr;
    ID3D12CommandQueue* queue = nullptr;
    ID3D12CommandAllocator* alloc[DXCTX_TURNS] = {};
    UINT64 sent[DXCTX_TURNS] = {}; /* the fence value that says a turn is done */
    int turn = 0;
    ID3D12GraphicsCommandList* list = nullptr;
    ID3D12Fence* fence = nullptr;
    UINT64 fence_value = 0;
    HANDLE event = nullptr;
    bool recording = false;
    int waits = 0;       /* times the game had to wait for everything sent */
    bool lost = false;   /* the graphics card stopped answering */
    int lose_after = 0;  /* tests: submits until it is lost, 0 for never */
    char name[256] = {0};
};

/* 0 on success. Hardware adapters first; WARP only with NATIVETM_D3D12_WARP=1. */
int dxctx_create(DxCtx* c);
/* The same on a device and queue made by someone else (the window). */
int dxctx_create_on(DxCtx* c, ID3D12Device* device, ID3D12CommandQueue* queue);
void dxctx_destroy(DxCtx* c);
/* Starts recording if not already. */
void dxctx_begin(DxCtx* c);
/* Sends what was recorded and moves to the next turn. 0, or -1 if the device
   was lost. */
int dxctx_submit(DxCtx* c);
/* Waits until the card has done everything sent. */
int dxctx_finish(DxCtx* c);

template <typename T>
inline void dx_release(T*& p) {
    if (p) p->Release();
    p = nullptr;
}

#endif
