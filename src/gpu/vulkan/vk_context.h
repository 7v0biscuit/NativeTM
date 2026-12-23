/* Vulkan instance, device and command submission shared by the backend. */
#ifndef NATIVETM_VK_CONTEXT_H
#define NATIVETM_VK_CONTEXT_H

#include <volk.h>

typedef struct {
    VkInstance instance;
    VkPhysicalDevice physical;
    VkPhysicalDeviceProperties props;
    VkPhysicalDeviceMemoryProperties mem;
    VkDevice device;
    uint32_t queue_family;
    VkQueue queue;
    VkCommandPool pool;
    VkCommandBuffer cmd;
    VkFence fence;
    int recording;
    int lost; /* the graphics card stopped answering: nothing more is drawn */
    int lose_after; /* tests: submits until it is lost, 0 for never */
} VkCtx;

/* Returns 0 on success; on failure everything created is released. */
int vkctx_create(VkCtx* c);
void vkctx_destroy(VkCtx* c);

/* Command recording: begin() starts the command buffer if needed; submit()
   ends it, submits and waits for completion. */
void vkctx_begin(VkCtx* c);
int vkctx_submit(VkCtx* c);

/* Memory type with all `want` flags among `type_bits`, or UINT32_MAX. */
uint32_t vkctx_memory_type(const VkCtx* c, uint32_t type_bits, VkMemoryPropertyFlags want);

#endif
