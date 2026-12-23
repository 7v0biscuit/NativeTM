/* Vulkan instance, device and command submission shared by the backend. */
#ifndef NATIVETM_VK_CONTEXT_H
#define NATIVETM_VK_CONTEXT_H

#include <volk.h>

/* Work is sent without waiting for it: this many command buffers take turns,
   and one is only waited for when its turn comes round again. Whatever the
   card reads from ordinary memory needs a copy per turn (see VkCtx.turn). */
enum { VKCTX_TURNS = 3 };

typedef struct {
    VkCommandBuffer cmd;
    VkFence fence;
    int sent; /* and not known to be finished */
} VkTurn;

typedef struct {
    VkInstance instance;
    VkPhysicalDevice physical;
    VkPhysicalDeviceProperties props;
    VkPhysicalDeviceMemoryProperties mem;
    VkDevice device;
    uint32_t queue_family;
    VkQueue queue;
    VkCommandPool pool;
    VkTurn turns[VKCTX_TURNS];
    int turn;
    VkCommandBuffer cmd; /* this turn's */
    int recording;
    int waits;       /* times the game had to wait for everything sent */
    int can_present; /* a window can show images of this device */
    int lost; /* the graphics card stopped answering: nothing more is drawn */
    int lose_after; /* tests: submits until it is lost, 0 for never */
} VkCtx;

/* Returns 0 on success; on failure everything created is released. */
int vkctx_create(VkCtx* c);
void vkctx_destroy(VkCtx* c);

/* Command recording: begin() starts the command buffer if needed; submit()
   ends it, sends it and moves to the next turn; finish() waits until the card
   has done everything sent. */
void vkctx_begin(VkCtx* c);
int vkctx_submit(VkCtx* c);
int vkctx_finish(VkCtx* c);

/* Memory type with all `want` flags among `type_bits`, or UINT32_MAX. */
uint32_t vkctx_memory_type(const VkCtx* c, uint32_t type_bits, VkMemoryPropertyFlags want);

#endif
