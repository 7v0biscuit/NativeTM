/* See dx_context.h. */
#include "dx_context.h"

#include <stdlib.h>
#include <string.h>

static bool warp_allowed() {
    const char* v = getenv("NATIVETM_D3D12_WARP");
    return v && v[0] == '1';
}

static bool try_adapter(DxCtx* c, IDXGIAdapter1* a) {
    if (FAILED(D3D12CreateDevice(a, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&c->device)))) return false;
    DXGI_ADAPTER_DESC1 d;
    if (SUCCEEDED(a->GetDesc1(&d)))
        WideCharToMultiByte(CP_UTF8, 0, d.Description, -1, c->name, (int)sizeof(c->name) - 1, nullptr, nullptr);
    c->adapter = a;
    return true;
}

static int create_rest(DxCtx* c);

int dxctx_create(DxCtx* c) {
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&c->factory)))) return -1;
    IDXGIAdapter1* a = nullptr;
    for (UINT i = 0; !c->device && c->factory->EnumAdapters1(i, &a) != DXGI_ERROR_NOT_FOUND; ++i) {
        DXGI_ADAPTER_DESC1 d;
        if (SUCCEEDED(a->GetDesc1(&d)) && !(d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) && try_adapter(c, a)) break;
        dx_release(a);
    }
    if (!c->device && warp_allowed()) {
        if (SUCCEEDED(c->factory->EnumWarpAdapter(IID_PPV_ARGS(&a))) && !try_adapter(c, a)) dx_release(a);
    }
    if (!c->device) return -1;

    D3D12_COMMAND_QUEUE_DESC qd = {};
    qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    if (FAILED(c->device->CreateCommandQueue(&qd, IID_PPV_ARGS(&c->queue)))) return -1;
    return create_rest(c);
}

int dxctx_create_on(DxCtx* c, ID3D12Device* device, ID3D12CommandQueue* queue) {
    if (!device || !queue) return -1;
    c->device = device;
    c->queue = queue;
    device->AddRef();
    queue->AddRef();
    DXGI_ADAPTER_DESC1 d;
    if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&c->factory))) &&
        SUCCEEDED(c->factory->EnumAdapterByLuid(device->GetAdapterLuid(), IID_PPV_ARGS(&c->adapter))) &&
        SUCCEEDED(c->adapter->GetDesc1(&d)))
        WideCharToMultiByte(CP_UTF8, 0, d.Description, -1, c->name, (int)sizeof(c->name) - 1, nullptr, nullptr);
    return create_rest(c);
}

static int create_rest(DxCtx* c) {
    for (int i = 0; i < DXCTX_TURNS; ++i)
        if (FAILED(c->device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&c->alloc[i])))) return -1;
    if (FAILED(c->device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, c->alloc[0], nullptr,
                                            IID_PPV_ARGS(&c->list))))
        return -1;
    c->list->Close();
    if (FAILED(c->device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&c->fence)))) return -1;
    c->event = CreateEventA(nullptr, FALSE, FALSE, nullptr);
    return c->event ? 0 : -1;
}

void dxctx_begin(DxCtx* c) {
    if (c->recording) return;
    c->alloc[c->turn]->Reset();
    c->list->Reset(c->alloc[c->turn], nullptr);
    c->recording = true;
}

static void wait_for(DxCtx* c, UINT64 value) {
    if (c->fence->GetCompletedValue() >= value) return;
    c->fence->SetEventOnCompletion(value, c->event);
    WaitForSingleObject(c->event, INFINITE);
}

int dxctx_submit(DxCtx* c) {
    if (!c->recording) return 0;
    c->recording = false;
    if (c->lose_after > 0 && --c->lose_after == 0) c->lost = true;
    if (FAILED(c->list->Close())) c->lost = true;
    if (c->lost) return -1;
    ID3D12CommandList* lists[1] = {c->list};
    c->queue->ExecuteCommandLists(1, lists);
    UINT64 v = ++c->fence_value;
    if (FAILED(c->queue->Signal(c->fence, v))) {
        c->lost = true;
        return -1;
    }
    c->sent[c->turn] = v;
    c->turn = (c->turn + 1) % DXCTX_TURNS;
    wait_for(c, c->sent[c->turn]);
    c->lost = c->device->GetDeviceRemovedReason() != S_OK;
    return c->lost ? -1 : 0;
}

int dxctx_finish(DxCtx* c) {
    ++c->waits;
    if (!c->fence || !c->event) return -1;
    wait_for(c, c->fence_value);
    if (c->device->GetDeviceRemovedReason() != S_OK) c->lost = true;
    return c->lost ? -1 : 0;
}

void dxctx_destroy(DxCtx* c) {
    if (c->queue && c->fence && c->event) {
        UINT64 v = ++c->fence_value;
        if (SUCCEEDED(c->queue->Signal(c->fence, v))) wait_for(c, v);
    }
    if (c->event) CloseHandle(c->event);
    c->event = nullptr;
    dx_release(c->fence);
    dx_release(c->list);
    for (int i = 0; i < DXCTX_TURNS; ++i) dx_release(c->alloc[i]);
    dx_release(c->queue);
    dx_release(c->device);
    dx_release(c->adapter);
    dx_release(c->factory);
}
