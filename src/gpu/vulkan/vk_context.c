#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "vk_context.h"

static int s_volk_ready = -1;

static int rank(VkPhysicalDeviceType t) {
    switch (t) {
        case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU: return 4;
        case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU: return 3;
        case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU: return 2;
        case VK_PHYSICAL_DEVICE_TYPE_CPU: return 1;
        default: return 0;
    }
}

/* Picks the best device that has a graphics queue. */
static int pick_device(VkCtx* c) {
    uint32_t n = 0;
    if (vkEnumeratePhysicalDevices(c->instance, &n, NULL) != VK_SUCCESS || n == 0) return -1;
    VkPhysicalDevice devs[16];
    if (n > 16) n = 16;
    vkEnumeratePhysicalDevices(c->instance, &n, devs);
    int best = -1, best_rank = -1;
    uint32_t best_family = 0;
    for (uint32_t i = 0; i < n; ++i) {
        VkPhysicalDeviceProperties p;
        vkGetPhysicalDeviceProperties(devs[i], &p);
        if (p.apiVersion < VK_API_VERSION_1_1) continue;
        uint32_t qn = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(devs[i], &qn, NULL);
        VkQueueFamilyProperties q[16];
        if (qn > 16) qn = 16;
        vkGetPhysicalDeviceQueueFamilyProperties(devs[i], &qn, q);
        for (uint32_t f = 0; f < qn; ++f) {
            if (!(q[f].queueFlags & VK_QUEUE_GRAPHICS_BIT)) continue;
            if (rank(p.deviceType) > best_rank) {
                best = (int)i;
                best_rank = rank(p.deviceType);
                best_family = f;
            }
            break;
        }
    }
    if (best < 0) return -1;
    c->physical = devs[best];
    c->queue_family = best_family;
    vkGetPhysicalDeviceProperties(c->physical, &c->props);
    vkGetPhysicalDeviceMemoryProperties(c->physical, &c->mem);
    return 0;
}

/* Keeps those of `want` that are among `have`. */
static uint32_t available(const VkExtensionProperties* have, uint32_t n, const char* const* want, uint32_t m, const char** out) {
    uint32_t k = 0;
    for (uint32_t i = 0; i < m; ++i)
        for (uint32_t j = 0; j < n; ++j)
            if (strcmp(want[i], have[j].extensionName) == 0) {
                out[k++] = want[i];
                break;
            }
    return k;
}

int vkctx_create(VkCtx* c) {
    memset(c, 0, sizeof(*c));
    if (s_volk_ready < 0) s_volk_ready = volkInitialize() == VK_SUCCESS;
    if (!s_volk_ready || volkGetInstanceVersion() < VK_API_VERSION_1_1) return -1;

    VkApplicationInfo app = {VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "NativeTM";
    app.apiVersion = VK_API_VERSION_1_1;
    VkInstanceCreateInfo ici = {VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ici.pApplicationInfo = &app;
    /* What a window needs to show this device's images. Drawing works without. */
    static const char* const window_exts[] = {
        "VK_KHR_surface",      "VK_KHR_win32_surface",     "VK_KHR_xlib_surface", "VK_KHR_xcb_surface",
        "VK_KHR_wayland_surface", "VK_EXT_headless_surface", "VK_KHR_get_physical_device_properties2"};
    enum { WINDOW_EXTS = sizeof(window_exts) / sizeof(window_exts[0]) };
    const char* use[WINDOW_EXTS];
    uint32_t n = 0;
    vkEnumerateInstanceExtensionProperties(NULL, &n, NULL);
    VkExtensionProperties* have = n ? (VkExtensionProperties*)calloc(n, sizeof(*have)) : NULL;
    if (have && vkEnumerateInstanceExtensionProperties(NULL, &n, have) >= 0) {
        ici.enabledExtensionCount = available(have, n, window_exts, WINDOW_EXTS, use);
        ici.ppEnabledExtensionNames = use;
    }
    free(have);
    if (vkCreateInstance(&ici, NULL, &c->instance) != VK_SUCCESS) return -1;
    volkLoadInstanceOnly(c->instance);
    if (pick_device(c) != 0) goto fail;

    float prio = 1.0f;
    VkDeviceQueueCreateInfo qci = {VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qci.queueFamilyIndex = c->queue_family;
    qci.queueCount = 1;
    qci.pQueuePriorities = &prio;
    VkDeviceCreateInfo dci = {VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    dci.queueCreateInfoCount = 1;
    dci.pQueueCreateInfos = &qci;
    /* The last four are part of Vulkan 1.1; SDL asks for them by their old names. */
    static const char* const device_exts[] = {"VK_KHR_swapchain", "VK_KHR_sampler_ycbcr_conversion", "VK_KHR_maintenance1",
                                              "VK_KHR_bind_memory2", "VK_KHR_get_memory_requirements2"};
    enum { DEVICE_EXTS = sizeof(device_exts) / sizeof(device_exts[0]) };
    const char* use_device[DEVICE_EXTS];
    n = 0;
    vkEnumerateDeviceExtensionProperties(c->physical, NULL, &n, NULL);
    have = n && ici.enabledExtensionCount ? (VkExtensionProperties*)calloc(n, sizeof(*have)) : NULL;
    if (have && vkEnumerateDeviceExtensionProperties(c->physical, NULL, &n, have) >= 0) {
        dci.enabledExtensionCount = available(have, n, device_exts, DEVICE_EXTS, use_device);
        dci.ppEnabledExtensionNames = use_device;
        c->can_present = dci.enabledExtensionCount > 0 && strcmp(use_device[0], device_exts[0]) == 0;
    }
    free(have);
    if (vkCreateDevice(c->physical, &dci, NULL, &c->device) != VK_SUCCESS) goto fail;
    volkLoadDevice(c->device);
    vkGetDeviceQueue(c->device, c->queue_family, 0, &c->queue);

    VkCommandPoolCreateInfo pci = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    pci.queueFamilyIndex = c->queue_family;
    if (vkCreateCommandPool(c->device, &pci, NULL, &c->pool) != VK_SUCCESS) goto fail;
    VkCommandBufferAllocateInfo cai = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    cai.commandPool = c->pool;
    cai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    cai.commandBufferCount = 1;
    for (int i = 0; i < VKCTX_TURNS; ++i) {
        VkFenceCreateInfo fci = {VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        if (vkAllocateCommandBuffers(c->device, &cai, &c->turns[i].cmd) != VK_SUCCESS ||
            vkCreateFence(c->device, &fci, NULL, &c->turns[i].fence) != VK_SUCCESS)
            goto fail;
    }
    c->cmd = c->turns[0].cmd;
    return 0;
fail:
    vkctx_destroy(c);
    return -1;
}

void vkctx_destroy(VkCtx* c) {
    if (c->device) {
        vkDeviceWaitIdle(c->device);
        for (int i = 0; i < VKCTX_TURNS; ++i)
            if (c->turns[i].fence) vkDestroyFence(c->device, c->turns[i].fence, NULL);
        if (c->pool) vkDestroyCommandPool(c->device, c->pool, NULL);
        vkDestroyDevice(c->device, NULL);
    }
    if (c->instance) vkDestroyInstance(c->instance, NULL);
    memset(c, 0, sizeof(*c));
}

void vkctx_begin(VkCtx* c) {
    if (c->recording) return;
    VkCommandBufferBeginInfo bi = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(c->cmd, &bi);
    c->recording = 1;
}

static int wait_turn(VkCtx* c, VkTurn* t) {
    if (!t->sent) return 0;
    t->sent = 0;
    const VkResult r = vkWaitForFences(c->device, 1, &t->fence, VK_TRUE, UINT64_MAX);
    vkResetFences(c->device, 1, &t->fence);
    vkResetCommandBuffer(t->cmd, 0);
    if (r != VK_SUCCESS) {
        if (!c->lost) fprintf(stderr, "[nativetm] Vulkan device lost (%d)\n", (int)r);
        c->lost = 1;
        return -1;
    }
    return 0;
}

int vkctx_submit(VkCtx* c) {
    if (!c->recording) return 0;
    c->recording = 0;
    if (c->lose_after > 0 && --c->lose_after == 0) c->lost = 1;
    if (vkEndCommandBuffer(c->cmd) != VK_SUCCESS || c->lost) {
        c->lost = 1;
        return -1;
    }
    VkTurn* t = &c->turns[c->turn];
    VkSubmitInfo si = {VK_STRUCTURE_TYPE_SUBMIT_INFO};
    si.commandBufferCount = 1;
    si.pCommandBuffers = &c->cmd;
    if (vkQueueSubmit(c->queue, 1, &si, t->fence) != VK_SUCCESS) {
        c->lost = 1;
        return -1;
    }
    t->sent = 1;
    c->turn = (c->turn + 1) % VKCTX_TURNS;
    c->cmd = c->turns[c->turn].cmd;
    return wait_turn(c, &c->turns[c->turn]);
}

int vkctx_finish(VkCtx* c) {
    int rc = c->lost ? -1 : 0;
    ++c->waits;
    for (int i = 0; i < VKCTX_TURNS; ++i)
        if (wait_turn(c, &c->turns[(c->turn + i) % VKCTX_TURNS]) != 0) rc = -1;
    return rc;
}

uint32_t vkctx_memory_type(const VkCtx* c, uint32_t type_bits, VkMemoryPropertyFlags want) {
    for (uint32_t i = 0; i < c->mem.memoryTypeCount; ++i)
        if ((type_bits & (1u << i)) && (c->mem.memoryTypes[i].propertyFlags & want) == want) return i;
    return UINT32_MAX;
}
