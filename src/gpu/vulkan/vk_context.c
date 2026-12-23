#include <stdio.h>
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

int vkctx_create(VkCtx* c) {
    memset(c, 0, sizeof(*c));
    if (s_volk_ready < 0) s_volk_ready = volkInitialize() == VK_SUCCESS;
    if (!s_volk_ready || volkGetInstanceVersion() < VK_API_VERSION_1_1) return -1;

    VkApplicationInfo app = {VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "NativeTM";
    app.apiVersion = VK_API_VERSION_1_1;
    VkInstanceCreateInfo ici = {VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ici.pApplicationInfo = &app;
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
    if (vkAllocateCommandBuffers(c->device, &cai, &c->cmd) != VK_SUCCESS) goto fail;
    VkFenceCreateInfo fci = {VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    if (vkCreateFence(c->device, &fci, NULL, &c->fence) != VK_SUCCESS) goto fail;
    return 0;
fail:
    vkctx_destroy(c);
    return -1;
}

void vkctx_destroy(VkCtx* c) {
    if (c->device) {
        vkDeviceWaitIdle(c->device);
        if (c->fence) vkDestroyFence(c->device, c->fence, NULL);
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

int vkctx_submit(VkCtx* c) {
    if (!c->recording) return 0;
    c->recording = 0;
    if (c->lose_after > 0 && --c->lose_after == 0) c->lost = 1;
    if (vkEndCommandBuffer(c->cmd) != VK_SUCCESS || c->lost) {
        c->lost = 1;
        return -1;
    }
    VkSubmitInfo si = {VK_STRUCTURE_TYPE_SUBMIT_INFO};
    si.commandBufferCount = 1;
    si.pCommandBuffers = &c->cmd;
    if (vkQueueSubmit(c->queue, 1, &si, c->fence) != VK_SUCCESS) {
        c->lost = 1;
        return -1;
    }
    VkResult r = vkWaitForFences(c->device, 1, &c->fence, VK_TRUE, UINT64_MAX);
    vkResetFences(c->device, 1, &c->fence);
    vkResetCommandBuffer(c->cmd, 0);
    if (r != VK_SUCCESS) {
        c->lost = 1;
        fprintf(stderr, "[nativetm] Vulkan device lost (%d)\n", (int)r);
        return -1;
    }
    return 0;
}

uint32_t vkctx_memory_type(const VkCtx* c, uint32_t type_bits, VkMemoryPropertyFlags want) {
    for (uint32_t i = 0; i < c->mem.memoryTypeCount; ++i)
        if ((type_bits & (1u << i)) && (c->mem.memoryTypes[i].propertyFlags & want) == want) return i;
    return UINT32_MAX;
}
