/* VRAM on the graphics card: images, uploads, fills, copies and read-back. */
#include "texpack.h"
#include <stdlib.h>
#include <string.h>

#include "hw_pixels.h"
#include "vk_internal.h"
#include "downscale_ps.h"
#include "fullscreen_vs.h"
#include "upload_ps.h"

#define STAGING_BYTES (4u * 1024u * 1024u)
#define LAYER_BYTES ((VkDeviceSize)TEXPACK_SIZE * TEXPACK_SIZE * 4)
#define LAYER_UPLOADS 2

/* ---- resource helpers ------------------------------------------------- */

static int make_buffer(VkRenderer* r, VkDeviceSize size, VkBufferUsageFlags usage, int read, VkHostBuffer* b) {
    VkDevice d = r->ctx.device;
    VkBufferCreateInfo bi = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bi.size = size;
    bi.usage = usage;
    if (vkCreateBuffer(d, &bi, NULL, &b->buf) != VK_SUCCESS) return -1;
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(d, b->buf, &req);
    VkMemoryAllocateInfo ai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = req.size;
    const VkMemoryPropertyFlags host = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    ai.memoryTypeIndex = UINT32_MAX;
    /* Reading back needs cached memory: on most graphics cards the first kind
       that fits is not, and the CPU reads it dozens of times slower. */
    if (read) ai.memoryTypeIndex = vkctx_memory_type(&r->ctx, req.memoryTypeBits, host | VK_MEMORY_PROPERTY_HOST_CACHED_BIT);
    if (ai.memoryTypeIndex == UINT32_MAX) ai.memoryTypeIndex = vkctx_memory_type(&r->ctx, req.memoryTypeBits, host);
    if (ai.memoryTypeIndex == UINT32_MAX || vkAllocateMemory(d, &ai, NULL, &b->mem) != VK_SUCCESS) return -1;
    if (vkBindBufferMemory(d, b->buf, b->mem, 0) != VK_SUCCESS) return -1;
    if (vkMapMemory(d, b->mem, 0, VK_WHOLE_SIZE, 0, &b->map) != VK_SUCCESS) return -1;
    b->size = size;
    return 0;
}

static void free_buffer(VkRenderer* r, VkHostBuffer* b) {
    if (b->buf) vkDestroyBuffer(r->ctx.device, b->buf, NULL);
    if (b->mem) vkFreeMemory(r->ctx.device, b->mem, NULL);
    memset(b, 0, sizeof(*b));
}

static int make_image(VkRenderer* r, uint32_t w, uint32_t h, VkFormat fmt, VkImageUsageFlags usage, VkImg* im) {
    VkDevice d = r->ctx.device;
    VkImageCreateInfo ii = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ii.imageType = VK_IMAGE_TYPE_2D;
    ii.format = fmt;
    ii.extent.width = w;
    ii.extent.height = h;
    ii.extent.depth = 1;
    ii.mipLevels = 1;
    ii.arrayLayers = 1;
    ii.samples = VK_SAMPLE_COUNT_1_BIT;
    ii.tiling = VK_IMAGE_TILING_OPTIMAL;
    ii.usage = usage;
    ii.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (vkCreateImage(d, &ii, NULL, &im->img) != VK_SUCCESS) return -1;
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(d, im->img, &req);
    VkMemoryAllocateInfo ai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = req.size;
    ai.memoryTypeIndex = vkctx_memory_type(&r->ctx, req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (ai.memoryTypeIndex == UINT32_MAX)
        ai.memoryTypeIndex = vkctx_memory_type(&r->ctx, req.memoryTypeBits, 0);
    if (vkAllocateMemory(d, &ai, NULL, &im->mem) != VK_SUCCESS) return -1;
    if (vkBindImageMemory(d, im->img, im->mem, 0) != VK_SUCCESS) return -1;
    /* One only copied to and from needs no view, and may not have one. */
    if (!(usage & (VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT))) return 0;
    VkImageViewCreateInfo vi = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vi.image = im->img;
    vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vi.format = fmt;
    vi.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    vi.subresourceRange.levelCount = 1;
    vi.subresourceRange.layerCount = 1;
    return vkCreateImageView(d, &vi, NULL, &im->view) == VK_SUCCESS ? 0 : -1;
}

/* A 2D array image of `layers` layers, sampled and copied to, with its view. */
static int make_layer_image(VkRenderer* r, uint32_t size, uint32_t layers, VkImg* im) {
    VkDevice d = r->ctx.device;
    VkImageCreateInfo ii = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ii.imageType = VK_IMAGE_TYPE_2D;
    ii.format = VK_FORMAT_R8G8B8A8_UNORM;
    ii.extent.width = size;
    ii.extent.height = size;
    ii.extent.depth = 1;
    ii.mipLevels = 1;
    ii.arrayLayers = layers;
    ii.samples = VK_SAMPLE_COUNT_1_BIT;
    ii.tiling = VK_IMAGE_TILING_OPTIMAL;
    ii.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    ii.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (vkCreateImage(d, &ii, NULL, &im->img) != VK_SUCCESS) return -1;
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(d, im->img, &req);
    VkMemoryAllocateInfo ai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = req.size;
    ai.memoryTypeIndex = vkctx_memory_type(&r->ctx, req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (ai.memoryTypeIndex == UINT32_MAX) ai.memoryTypeIndex = vkctx_memory_type(&r->ctx, req.memoryTypeBits, 0);
    if (vkAllocateMemory(d, &ai, NULL, &im->mem) != VK_SUCCESS) return -1;
    if (vkBindImageMemory(d, im->img, im->mem, 0) != VK_SUCCESS) return -1;
    VkImageViewCreateInfo vi = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vi.image = im->img;
    vi.viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY;
    vi.format = VK_FORMAT_R8G8B8A8_UNORM;
    vi.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    vi.subresourceRange.levelCount = 1;
    vi.subresourceRange.layerCount = layers;
    if (vkCreateImageView(d, &vi, NULL, &im->view) != VK_SUCCESS) return -1;
    /* Recorded now, done before anything else this turn sends. */
    vkctx_begin(&r->ctx);
    VkImageMemoryBarrier b = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    b.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
    b.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    b.newLayout = VK_IMAGE_LAYOUT_GENERAL;
    b.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = im->img;
    b.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    b.subresourceRange.levelCount = 1;
    b.subresourceRange.layerCount = layers;
    vkCmdPipelineBarrier(r->ctx.cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, NULL, 0,
                         NULL, 1, &b);
    return 0;
}

static void free_image(VkRenderer* r, VkImg* im) {
    VkDevice d = r->ctx.device;
    if (im->view) vkDestroyImageView(d, im->view, NULL);
    if (im->img) vkDestroyImage(d, im->img, NULL);
    if (im->mem) vkFreeMemory(d, im->mem, NULL);
    memset(im, 0, sizeof(*im));
}

static VkShaderModule make_shader(VkRenderer* r, const uint32_t* code, size_t bytes) {
    VkShaderModuleCreateInfo si = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    si.codeSize = bytes;
    si.pCode = code;
    VkShaderModule m = VK_NULL_HANDLE;
    vkCreateShaderModule(r->ctx.device, &si, NULL, &m);
    return m;
}

static VkFramebuffer make_fb(VkRenderer* r, VkImageView view, uint32_t w, uint32_t h) {
    VkFramebufferCreateInfo fi = {VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
    fi.renderPass = r->pass;
    fi.attachmentCount = 1;
    fi.pAttachments = &view;
    fi.width = w;
    fi.height = h;
    fi.layers = 1;
    VkFramebuffer fb = VK_NULL_HANDLE;
    vkCreateFramebuffer(r->ctx.device, &fi, NULL, &fb);
    return fb;
}

/* A full-screen pass: fullscreen VS + `ps`, one sampled image at binding 0,
   a uint push constant (the scale) for the fragment stage. */
static int make_blit_pass(VkRenderer* r, const uint32_t* ps, size_t ps_bytes, VkImageView src, VkBlitPass* bp) {
    VkDevice d = r->ctx.device;
    VkDescriptorSetLayoutBinding b = {0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL};
    VkDescriptorSetLayoutCreateInfo li = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    li.bindingCount = 1;
    li.pBindings = &b;
    if (vkCreateDescriptorSetLayout(d, &li, NULL, &bp->dsl) != VK_SUCCESS) return -1;
    VkDescriptorSetAllocateInfo ai = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    ai.descriptorPool = r->dpool;
    ai.descriptorSetCount = 1;
    ai.pSetLayouts = &bp->dsl;
    if (vkAllocateDescriptorSets(d, &ai, &bp->set) != VK_SUCCESS) return -1;
    VkDescriptorImageInfo ii = {VK_NULL_HANDLE, src, VK_IMAGE_LAYOUT_GENERAL};
    VkWriteDescriptorSet w = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    w.dstSet = bp->set;
    w.descriptorCount = 1;
    w.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    w.pImageInfo = &ii;
    vkUpdateDescriptorSets(d, 1, &w, 0, NULL);

    VkPushConstantRange pcr = {VK_SHADER_STAGE_FRAGMENT_BIT, 0, 4};
    VkPipelineLayoutCreateInfo pli = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pli.setLayoutCount = 1;
    pli.pSetLayouts = &bp->dsl;
    pli.pushConstantRangeCount = 1;
    pli.pPushConstantRanges = &pcr;
    if (vkCreatePipelineLayout(d, &pli, NULL, &bp->layout) != VK_SUCCESS) return -1;

    VkShaderModule vs = make_shader(r, fullscreen_vs, sizeof(fullscreen_vs));
    VkShaderModule fs = make_shader(r, ps, ps_bytes);
    VkPipelineShaderStageCreateInfo st[2] = {{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO},
                                             {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}};
    st[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    st[0].module = vs;
    st[0].pName = "vs_main";
    st[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    st[1].module = fs;
    st[1].pName = "ps_main";
    VkPipelineVertexInputStateCreateInfo vin = {VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo ia = {VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo vp = {VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    vp.viewportCount = 1;
    vp.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo rs = {VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    rs.cullMode = VK_CULL_MODE_NONE;
    rs.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo ms = {VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineColorBlendAttachmentState cba = {0};
    cba.colorWriteMask = 0xF;
    VkPipelineColorBlendStateCreateInfo cb = {VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    cb.attachmentCount = 1;
    cb.pAttachments = &cba;
    VkDynamicState dyn[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo ds = {VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    ds.dynamicStateCount = 2;
    ds.pDynamicStates = dyn;
    VkGraphicsPipelineCreateInfo pi = {VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    pi.stageCount = 2;
    pi.pStages = st;
    pi.pVertexInputState = &vin;
    pi.pInputAssemblyState = &ia;
    pi.pViewportState = &vp;
    pi.pRasterizationState = &rs;
    pi.pMultisampleState = &ms;
    pi.pColorBlendState = &cb;
    pi.pDynamicState = &ds;
    pi.layout = bp->layout;
    pi.renderPass = r->pass;
    VkResult res = vkCreateGraphicsPipelines(d, VK_NULL_HANDLE, 1, &pi, NULL, &bp->pipe);
    vkDestroyShaderModule(d, vs, NULL);
    vkDestroyShaderModule(d, fs, NULL);
    return res == VK_SUCCESS ? 0 : -1;
}

static void free_blit_pass(VkRenderer* r, VkBlitPass* bp) {
    VkDevice d = r->ctx.device;
    if (bp->pipe) vkDestroyPipeline(d, bp->pipe, NULL);
    if (bp->layout) vkDestroyPipelineLayout(d, bp->layout, NULL);
    if (bp->dsl) vkDestroyDescriptorSetLayout(d, bp->dsl, NULL);
    memset(bp, 0, sizeof(*bp));
}

/* ---- creation --------------------------------------------------------- */

int vkr_vram_create(VkRenderer* r) {
    VkDevice d = r->ctx.device;
    /* Console colour draws into the console's own 5-5-5-1 format, so every
       blend result is rounded back to 5 bits as the PlayStation does. True
       colour (or a driver that cannot blend 5-5-5-1) uses 10 bits per
       channel, where 5-bit values are still exact (1023 = 31 * 33). Alpha,
       or the 1-bit channel, holds the mask bit. */
    const VkFormatFeatureFlags need = VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT |
                                      VK_FORMAT_FEATURE_TRANSFER_SRC_BIT | VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
    VkFormatProperties fp;
    vkGetPhysicalDeviceFormatProperties(r->ctx.physical, VK_FORMAT_A1R5G5B5_UNORM_PACK16, &fp);
    int five = !r->true_colour && (fp.optimalTilingFeatures & need) == need;
    r->vram_fmt = five ? VK_FORMAT_A1R5G5B5_UNORM_PACK16 : VK_FORMAT_A2B10G10R10_UNORM_PACK32;
    r->vram_bpp = five ? 2 : 4;
    const VkFormat rgba = r->vram_fmt;
    VkImageUsageFlags all = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                            VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    if (make_image(r, r->width, r->height, rgba, all, &r->vram) ||
        make_image(r, r->width, r->height, rgba, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
                                                     VK_IMAGE_USAGE_TRANSFER_SRC_BIT, &r->sample) ||
        make_image(r, 1024, 512, VK_FORMAT_R16_UINT, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                   &r->native) ||
        make_image(r, 1024, 512, rgba, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                   &r->down) ||
        make_image(r, r->width, r->height, rgba, VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                   &r->keep))
        return -1;

    VkAttachmentDescription at = {0};
    at.format = rgba;
    at.samples = VK_SAMPLE_COUNT_1_BIT;
    at.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    at.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    at.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    at.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    at.initialLayout = VK_IMAGE_LAYOUT_GENERAL;
    at.finalLayout = VK_IMAGE_LAYOUT_GENERAL;
    VkAttachmentReference ref = {0, VK_IMAGE_LAYOUT_GENERAL};
    VkSubpassDescription sp = {0};
    sp.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    sp.colorAttachmentCount = 1;
    sp.pColorAttachments = &ref;
    VkRenderPassCreateInfo rp = {VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    rp.attachmentCount = 1;
    rp.pAttachments = &at;
    rp.subpassCount = 1;
    rp.pSubpasses = &sp;
    if (vkCreateRenderPass(d, &rp, NULL, &r->pass) != VK_SUCCESS) return -1;
    r->vram_fb = make_fb(r, r->vram.view, r->width, r->height);
    r->down_fb = make_fb(r, r->down.view, 1024, 512);
    if (!r->vram_fb || !r->down_fb) return -1;

    VkDescriptorPoolSize ps[2] = {{VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 16}, {VK_DESCRIPTOR_TYPE_SAMPLER, 4}};
    VkDescriptorPoolCreateInfo dp = {VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    dp.maxSets = 8;
    dp.poolSizeCount = 2;
    dp.pPoolSizes = ps;
    if (vkCreateDescriptorPool(d, &dp, NULL, &r->dpool) != VK_SUCCESS) return -1;
    if (make_blit_pass(r, upload_ps, sizeof(upload_ps), r->native.view, &r->upload) ||
        make_blit_pass(r, downscale_ps, sizeof(downscale_ps), r->vram.view, &r->downscale))
        return -1;
    /* Room for all of VRAM at 1x, or the largest picture at this scale. */
    const VkDeviceSize shown = 640ull * 512 * 4 * (VkDeviceSize)(r->scale * r->scale), whole = 1024ull * 512 * 4;
    const VkDeviceSize readback = shown > whole ? shown : whole;
    VkSamplerCreateInfo si = {VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    si.magFilter = si.minFilter = VK_FILTER_LINEAR;
    si.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    if (vkCreateSampler(d, &si, NULL, &r->layer_sampler) != VK_SUCCESS || make_layer_image(r, 1, 1, &r->layers))
        return -1;
    if (make_buffer(r, STAGING_BYTES * VKCTX_TURNS, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, 0, &r->staging) ||
        make_buffer(r, readback, VK_BUFFER_USAGE_TRANSFER_DST_BIT, 1, &r->readback))
        return -1;

    /* Move every image to GENERAL and clear VRAM to zero, like the 1x copy. */
    vkctx_begin(&r->ctx);
    VkImage imgs[] = {r->vram.img, r->sample.img, r->native.img, r->down.img, r->keep.img};
    enum { IMAGES = sizeof imgs / sizeof imgs[0] };
    VkImageMemoryBarrier ib[IMAGES];
    for (int i = 0; i < IMAGES; ++i) {
        VkImageMemoryBarrier b = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        b.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
        b.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        b.newLayout = VK_IMAGE_LAYOUT_GENERAL;
        b.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        b.image = imgs[i];
        b.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        b.subresourceRange.levelCount = 1;
        b.subresourceRange.layerCount = 1;
        ib[i] = b;
    }
    vkCmdPipelineBarrier(r->ctx.cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, NULL,
                         0, NULL, IMAGES, ib);
    VkClearColorValue zero = {{0}};
    VkImageSubresourceRange range = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdClearColorImage(r->ctx.cmd, r->vram.img, VK_IMAGE_LAYOUT_GENERAL, &zero, 1, &range);
    vkCmdClearColorImage(r->ctx.cmd, r->sample.img, VK_IMAGE_LAYOUT_GENERAL, &zero, 1, &range);
    vkr_barrier(r);
    return vkr_finish(r);
}

void vkr_vram_destroy(VkRenderer* r) {
    VkDevice d = r->ctx.device;
    if (!d) return;
    vkDeviceWaitIdle(d);
    free_blit_pass(r, &r->upload);
    free_blit_pass(r, &r->downscale);
    if (r->dpool) vkDestroyDescriptorPool(d, r->dpool, NULL);
    if (r->vram_fb) vkDestroyFramebuffer(d, r->vram_fb, NULL);
    if (r->down_fb) vkDestroyFramebuffer(d, r->down_fb, NULL);
    if (r->pass) vkDestroyRenderPass(d, r->pass, NULL);
    free_image(r, &r->vram);
    free_image(r, &r->sample);
    free_image(r, &r->native);
    free_image(r, &r->down);
    free_image(r, &r->keep);
    free_image(r, &r->show);
    free_image(r, &r->show_before);
    free_buffer(r, &r->staging);
    free_buffer(r, &r->readback);
    free_image(r, &r->layers);
    free_buffer(r, &r->layer_staging);
    if (r->layer_sampler) vkDestroySampler(d, r->layer_sampler, NULL);
    hw_layers_free(&r->batch.layers);
}

/* ---- command helpers -------------------------------------------------- */

void vkr_barrier(VkRenderer* r) {
    VkMemoryBarrier mb = {VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    mb.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
    mb.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
    vkCmdPipelineBarrier(r->ctx.cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &mb,
                         0, NULL, 0, NULL);
}

void vkr_begin_pass(VkRenderer* r, VkFramebuffer fb) {
    if (r->current_fb == fb) return;
    vkr_end_pass(r);
    vkctx_begin(&r->ctx);
    VkRenderPassBeginInfo bi = {VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    bi.renderPass = r->pass;
    bi.framebuffer = fb;
    int full = fb == r->vram_fb;
    bi.renderArea.extent.width = full ? r->width : 1024;
    bi.renderArea.extent.height = full ? r->height : 512;
    vkCmdBeginRenderPass(r->ctx.cmd, &bi, VK_SUBPASS_CONTENTS_INLINE);
    r->draw_bound = 0;
    VkViewport vp = {0, 0, (float)bi.renderArea.extent.width, (float)bi.renderArea.extent.height, 0, 1};
    vkCmdSetViewport(r->ctx.cmd, 0, 1, &vp);
    r->current_fb = fb;
}

void vkr_end_pass(VkRenderer* r) {
    if (!r->current_fb) return;
    vkCmdEndRenderPass(r->ctx.cmd);
    r->current_fb = VK_NULL_HANDLE;
    vkr_barrier(r);
}

int vkr_flush(VkRenderer* r) {
    hw_emit(&r->batch);
    vkr_end_pass(r);
    int rc = vkctx_submit(&r->ctx);
    r->staging_used = 0;
    r->layer_uploads = 0;
    hw_batch_reset(&r->batch);
    vkd_next_turn(r);
    return rc;
}

int vkr_finish(VkRenderer* r) {
    const int rc = vkr_flush(r);
    return vkctx_finish(&r->ctx) != 0 ? -1 : rc;
}

void vkr_scissor(VkRenderer* r, int x, int y, int w, int h) {
    VkRect2D sc = {{x, y}, {(uint32_t)w, (uint32_t)h}};
    vkCmdSetScissor(r->ctx.cmd, 0, 1, &sc);
}

static VkImageCopy scaled_copy(const VkRenderer* r, int sx, int sy, int dx, int dy, int w, int h) {
    int s = r->scale;
    VkImageCopy c = {0};
    c.srcSubresource.aspectMask = c.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    c.srcSubresource.layerCount = c.dstSubresource.layerCount = 1;
    c.srcOffset = (VkOffset3D){sx * s, sy * s, 0};
    c.dstOffset = (VkOffset3D){dx * s, dy * s, 0};
    c.extent = (VkExtent3D){(uint32_t)(w * s), (uint32_t)(h * s), 1};
    return c;
}

/* ---- GpuBackend hooks ------------------------------------------------- */

void vkr_fill(void* self, int x, int y, int w, int h, uint16_t colour) {
    VkRenderer* r = (VkRenderer*)self;
    HwRect pieces[4];
    int n = hw_split(x, y, w, h, pieces);
    hw_emit(&r->batch);
    vkr_begin_pass(r, r->vram_fb);
    VkClearAttachment ca = {VK_IMAGE_ASPECT_COLOR_BIT, 0, {{{0}}}};
    ca.clearValue.color.float32[0] = (float)(colour & 31) / 31.0f;
    ca.clearValue.color.float32[1] = (float)((colour >> 5) & 31) / 31.0f;
    ca.clearValue.color.float32[2] = (float)((colour >> 10) & 31) / 31.0f;
    ca.clearValue.color.float32[3] = (colour & 0x8000) ? 1.0f : 0.0f;
    VkClearRect cr[4];
    for (int i = 0; i < n; ++i) {
        int s = r->scale;
        cr[i].rect.offset = (VkOffset2D){pieces[i].x * s, pieces[i].y * s};
        cr[i].rect.extent = (VkExtent2D){(uint32_t)(pieces[i].w * s), (uint32_t)(pieces[i].h * s)};
        cr[i].baseArrayLayer = 0;
        cr[i].layerCount = 1;
    }
    vkCmdClearAttachments(r->ctx.cmd, 1, &ca, (uint32_t)n, cr);
    hw_mark_dirty(&r->batch, x, y, w, h);
}

/* Copies go through the sample image: every source piece is copied there
   (at its own position, which only makes that copy fresher), then every
   piece goes to its destination, so overlapping copies move intact. */
void vkr_copy(void* self, int sx, int sy, int dx, int dy, int w, int h) {
    VkRenderer* r = (VkRenderer*)self;
    HwCopy pieces[9];
    int n = hw_copy_pieces(sx, sy, dx, dy, w, h, pieces);
    VkImageCopy to_sample[9], to_vram[9];
    for (int i = 0; i < n; ++i) {
        const HwCopy* p = &pieces[i];
        to_sample[i] = scaled_copy(r, p->sx, p->sy, p->sx, p->sy, p->w, p->h);
        to_vram[i] = scaled_copy(r, p->sx, p->sy, p->dx, p->dy, p->w, p->h);
    }
    hw_emit(&r->batch);
    vkr_end_pass(r);
    vkctx_begin(&r->ctx);
    vkCmdCopyImage(r->ctx.cmd, r->vram.img, VK_IMAGE_LAYOUT_GENERAL, r->sample.img, VK_IMAGE_LAYOUT_GENERAL,
                   (uint32_t)n, to_sample);
    vkr_barrier(r);
    vkCmdCopyImage(r->ctx.cmd, r->sample.img, VK_IMAGE_LAYOUT_GENERAL, r->vram.img, VK_IMAGE_LAYOUT_GENERAL,
                   (uint32_t)n, to_vram);
    vkr_barrier(r);
    hw_mark_dirty(&r->batch, dx, dy, w, h);
}

/* Frame smoothing: the shown area goes aside and comes back exactly. */
static void keep_copy(VkRenderer* r, VkImage from, VkImage to, int x, int y, int w, int h) {
    HwRect pieces[4];
    const int n = hw_split(x, y, w, h, pieces);
    VkImageCopy c[4];
    for (int i = 0; i < n; ++i) c[i] = scaled_copy(r, pieces[i].x, pieces[i].y, pieces[i].x, pieces[i].y, pieces[i].w, pieces[i].h);
    hw_emit(&r->batch);
    vkr_end_pass(r);
    vkctx_begin(&r->ctx);
    vkr_barrier(r);
    vkCmdCopyImage(r->ctx.cmd, from, VK_IMAGE_LAYOUT_GENERAL, to, VK_IMAGE_LAYOUT_GENERAL, (uint32_t)n, c);
    vkr_barrier(r);
}

void vkr_save_region(void* self, int x, int y, int w, int h) {
    VkRenderer* r = (VkRenderer*)self;
    keep_copy(r, r->vram.img, r->keep.img, x, y, w, h);
}

void vkr_restore_region(void* self, int x, int y, int w, int h) {
    VkRenderer* r = (VkRenderer*)self;
    keep_copy(r, r->keep.img, r->vram.img, x, y, w, h);
    hw_mark_dirty(&r->batch, x, y, w, h);
}

void vkr_write(void* self, int x, int y, int w, int h) {
    VkRenderer* r = (VkRenderer*)self;
    HwRect pieces[4];
    int n = hw_split(x, y, w, h, pieces);
    VkDeviceSize need = 0;
    for (int i = 0; i < n; ++i) need += (VkDeviceSize)pieces[i].w * (VkDeviceSize)pieces[i].h * 2;
    hw_emit(&r->batch);
    if (r->staging_used + need > STAGING_BYTES) vkr_flush(r);
    const VkDeviceSize turn = (VkDeviceSize)r->ctx.turn * STAGING_BYTES;
    vkr_end_pass(r);
    vkctx_begin(&r->ctx);
    VkBufferImageCopy regions[4];
    for (int i = 0; i < n; ++i) {
        const HwRect* p = &pieces[i];
        uint8_t* dst = (uint8_t*)r->staging.map + turn + r->staging_used;
        for (int row = 0; row < p->h; ++row)
            memcpy(dst + (size_t)row * (size_t)p->w * 2, r->vram1x + (p->y + row) * 1024 + p->x, (size_t)p->w * 2);
        VkBufferImageCopy c = {0};
        c.bufferOffset = turn + r->staging_used;
        c.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        c.imageSubresource.layerCount = 1;
        c.imageOffset = (VkOffset3D){p->x, p->y, 0};
        c.imageExtent = (VkExtent3D){(uint32_t)p->w, (uint32_t)p->h, 1};
        regions[i] = c;
        r->staging_used += (VkDeviceSize)p->w * (VkDeviceSize)p->h * 2;
        r->staging_used = (r->staging_used + 3) & ~(VkDeviceSize)3;
    }
    vkCmdCopyBufferToImage(r->ctx.cmd, r->staging.buf, r->native.img, VK_IMAGE_LAYOUT_GENERAL, (uint32_t)n, regions);
    hw_mark_dirty(&r->batch, x, y, w, h);
    vkr_barrier(r);
    vkr_begin_pass(r, r->vram_fb);
    vkCmdBindPipeline(r->ctx.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, r->upload.pipe);
    vkCmdBindDescriptorSets(r->ctx.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, r->upload.layout, 0, 1, &r->upload.set, 0,
                            NULL);
    uint32_t scale = (uint32_t)r->scale;
    vkCmdPushConstants(r->ctx.cmd, r->upload.layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, 4, &scale);
    for (int i = 0; i < n; ++i) {
        int s = r->scale;
        vkr_scissor(r, pieces[i].x * s, pieces[i].y * s, pieces[i].w * s, pieces[i].h * s);
        vkCmdDraw(r->ctx.cmd, 3, 1, 0, 0);
    }
}

/* A 10-bit channel as 8 bits (rounded to nearest), and as 5 bits the way the
   console quantises 8-bit colour (dropping the low 3 bits). Exact for 5-bit
   values stored as q/31 too. */
static uint8_t to8(uint32_t c) { return (uint8_t)((c * 255 + 511) / 1023); }
static uint32_t to5(uint32_t c) { return (uint32_t)to8(c) >> 3; }

/* One pixel of vram_fmt from `p` as 5-bit channels and a mask flag. */
static void unpack(const VkRenderer* r, const uint8_t* p, uint32_t c5[3], int* mask) {
    if (r->vram_bpp == 2) {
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

static int read_scaled(GpuBackend* backend, int x, int y, int w, int h, uint8_t* out, int bgra) {
    VkRenderer* r = (VkRenderer*)backend->self;
    if (w <= 0 || h <= 0 || x < 0 || y < 0 || x + w > (int)r->width || y + h > (int)r->height) return -1;
    if ((VkDeviceSize)w * (VkDeviceSize)h * 4 > r->readback.size) return -1;
    hw_emit(&r->batch);
    vkr_end_pass(r);
    vkctx_begin(&r->ctx);
    VkBufferImageCopy c = {0};
    c.bufferRowLength = (uint32_t)w;
    c.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    c.imageSubresource.layerCount = 1;
    c.imageOffset = (VkOffset3D){x, y, 0};
    c.imageExtent = (VkExtent3D){(uint32_t)w, (uint32_t)h, 1};
    vkCmdCopyImageToBuffer(r->ctx.cmd, r->vram.img, VK_IMAGE_LAYOUT_GENERAL, r->readback.buf, 1, &c);
    vkr_barrier(r);
    if (vkr_finish(r) != 0) return -1;
    const uint8_t* src = (const uint8_t*)r->readback.map;
    if (r->vram_bpp == 4) {
        hw_pixels_from_10bit(out, src, w * h, bgra);
        return 0;
    }
    for (size_t i = 0; i < (size_t)w * (size_t)h; ++i) {
        uint32_t c5[3];
        int mask;
        unpack(r, src + i * 2, c5, &mask);
        for (int k = 0; k < 3; ++k) out[i * 4 + (bgra ? 2 - k : k)] = (uint8_t)((c5[k] * 255 + 15) / 31);
        out[i * 4 + 3] = mask ? 255 : 0;
    }
    return 0;
}

int vk_renderer_read_scaled(GpuBackend* backend, int x, int y, int w, int h, uint8_t* rgba) {
    return read_scaled(backend, x, y, w, h, rgba, 0);
}

int vk_renderer_read_picture(GpuBackend* backend, int x, int y, int w, int h, uint8_t* bgra) {
    return read_scaled(backend, x, y, w, h, bgra, 1);
}

/* ---- pictures for the window ------------------------------------------ */

static void show_barrier(VkRenderer* r, VkImageLayout from, VkImageLayout to) {
    VkImageMemoryBarrier b = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    b.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
    b.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
    b.oldLayout = from;
    b.newLayout = to;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = r->show.img;
    b.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    b.subresourceRange.levelCount = b.subresourceRange.layerCount = 1;
    vkCmdPipelineBarrier(r->ctx.cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, NULL, 0,
                         NULL, 1, &b);
}

void vk_renderer_set_supersample(GpuBackend* backend, int n) {
    ((VkRenderer*)backend->self)->supersample = n == 2 ? 2 : 1;
}

int vk_renderer_show(GpuBackend* backend, int x, int y, int w, int h, GpuShown* out) {
    VkRenderer* r = (VkRenderer*)backend->self;
    if (w <= 0 || h <= 0 || x < 0 || y < 0 || x + w > (int)r->width || y + h > (int)r->height) return -1;
    const int n = r->supersample == 2 ? 2 : 1;
    const int src_w = w, src_h = h;
    w /= n;
    h /= n;
    if (w <= 0 || h <= 0) return -1;
    VkImageLayout from = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    if (!r->show.img || w != r->show_w || h != r->show_h) {
        /* The window still has the last one; the one before that is free. */
        if (r->show_before.img) {
            if (vkr_finish(r) != 0) return -1;
            vkQueueWaitIdle(r->ctx.queue);
            free_image(r, &r->show_before);
        }
        r->show_before = r->show;
        memset(&r->show, 0, sizeof(r->show));
        if (make_image(r, (uint32_t)w, (uint32_t)h, VK_FORMAT_B8G8R8A8_UNORM,
                       VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                       &r->show)) {
            free_image(r, &r->show);
            return -1;
        }
        r->show_w = w;
        r->show_h = h;
        ++r->show_serial;
        from = VK_IMAGE_LAYOUT_UNDEFINED;
    }
    hw_emit(&r->batch);
    vkr_end_pass(r);
    vkctx_begin(&r->ctx);
    show_barrier(r, from, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkImageBlit c = {0}; /* a blit, because it converts the colours */
    c.srcSubresource.aspectMask = c.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    c.srcSubresource.layerCount = c.dstSubresource.layerCount = 1;
    c.srcOffsets[0] = (VkOffset3D){x, y, 0};
    c.srcOffsets[1] = (VkOffset3D){x + src_w, y + src_h, 1};
    c.dstOffsets[1] = (VkOffset3D){w, h, 1};
    /* At exactly half size a filtered blit samples between four pixels, each
       weighted a quarter: the average of each 2x2 block. */
    vkCmdBlitImage(r->ctx.cmd, r->vram.img, VK_IMAGE_LAYOUT_GENERAL, r->show.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c,
                   n == 2 ? VK_FILTER_LINEAR : VK_FILTER_NEAREST);
    show_barrier(r, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    vkr_barrier(r);
    if (vkr_flush(r) != 0) return -1;
    out->image = (uint64_t)(uintptr_t)r->show.img;
    out->w = w;
    out->h = h;
    out->serial = r->show_serial;
    return 0;
}

int vk_renderer_read_shown(GpuBackend* backend, uint8_t* bgra) {
    VkRenderer* r = (VkRenderer*)backend->self;
    if (!r->show.img) return -1;
    vkctx_begin(&r->ctx);
    show_barrier(r, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    VkBufferImageCopy c = {0};
    c.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    c.imageSubresource.layerCount = 1;
    c.imageExtent = (VkExtent3D){(uint32_t)r->show_w, (uint32_t)r->show_h, 1};
    vkCmdCopyImageToBuffer(r->ctx.cmd, r->show.img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, r->readback.buf, 1, &c);
    show_barrier(r, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    vkr_barrier(r);
    if (vkr_finish(r) != 0) return -1;
    memcpy(bgra, r->readback.map, (size_t)r->show_w * (size_t)r->show_h * 4);
    return 0;
}

void vkr_sync_read(void* self, int x, int y, int w, int h) {
    VkRenderer* r = (VkRenderer*)self;
    HwRect pieces[4];
    int n = hw_split(x, y, w, h, pieces);
    hw_emit(&r->batch);
    vkr_begin_pass(r, r->down_fb);
    vkCmdBindPipeline(r->ctx.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, r->downscale.pipe);
    vkCmdBindDescriptorSets(r->ctx.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, r->downscale.layout, 0, 1,
                            &r->downscale.set, 0, NULL);
    uint32_t scale = (uint32_t)r->scale;
    vkCmdPushConstants(r->ctx.cmd, r->downscale.layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, 4, &scale);
    for (int i = 0; i < n; ++i) {
        vkr_scissor(r, pieces[i].x, pieces[i].y, pieces[i].w, pieces[i].h);
        vkCmdDraw(r->ctx.cmd, 3, 1, 0, 0);
    }
    vkr_end_pass(r);
    VkBufferImageCopy regions[4];
    for (int i = 0; i < n; ++i) {
        VkBufferImageCopy c = {0};
        c.bufferOffset = ((VkDeviceSize)pieces[i].y * 1024 + (VkDeviceSize)pieces[i].x) * (VkDeviceSize)r->vram_bpp;
        c.bufferRowLength = 1024;
        c.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        c.imageSubresource.layerCount = 1;
        c.imageOffset = (VkOffset3D){pieces[i].x, pieces[i].y, 0};
        c.imageExtent = (VkExtent3D){(uint32_t)pieces[i].w, (uint32_t)pieces[i].h, 1};
        regions[i] = c;
    }
    vkCmdCopyImageToBuffer(r->ctx.cmd, r->down.img, VK_IMAGE_LAYOUT_GENERAL, r->readback.buf, (uint32_t)n, regions);
    vkr_barrier(r);
    if (vkr_finish(r) != 0) return;
    const uint8_t* src = (const uint8_t*)r->readback.map;
    for (int i = 0; i < n; ++i) {
        for (int row = 0; row < pieces[i].h; ++row) {
            int py = pieces[i].y + row;
            for (int col = 0; col < pieces[i].w; ++col) {
                int px = pieces[i].x + col;
                uint32_t c5[3];
                int mask;
                unpack(r, src + ((size_t)py * 1024 + (size_t)px) * (size_t)r->vram_bpp, c5, &mask);
                uint16_t v = (uint16_t)(c5[0] | (c5[1] << 5) | (c5[2] << 10) | (mask ? 0x8000 : 0));
                r->vram1x[py * 1024 + px] = v;
            }
        }
    }
}

/* ---- texture pack replacements ----------------------------------------- */

/* The first replacement makes the full array in place of the stand-in. */
static int make_full_layers(VkRenderer* r) {
    VkDevice d = r->ctx.device;
    if (vkr_finish(r) != 0) return -1;
    vkDeviceWaitIdle(d);
    VkImg full = {0};
    if (make_layer_image(r, TEXPACK_SIZE, HW_LAYERS, &full) ||
        make_buffer(r, LAYER_BYTES * LAYER_UPLOADS * VKCTX_TURNS, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, 0,
                    &r->layer_staging)) {
        free_image(r, &full);
        free_buffer(r, &r->layer_staging);
        memset(&r->layer_staging, 0, sizeof r->layer_staging);
        return -1;
    }
    free_image(r, &r->layers);
    r->layers = full;
    VkDescriptorImageInfo ii = {VK_NULL_HANDLE, r->layers.view, VK_IMAGE_LAYOUT_GENERAL};
    VkWriteDescriptorSet w = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    w.dstSet = r->draw_set;
    w.dstBinding = 1;
    w.descriptorCount = 1;
    w.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    w.pImageInfo = &ii;
    vkUpdateDescriptorSets(d, 1, &w, 0, NULL);
    r->draw_bound = 0;
    r->layers_full = 1;
    r->layer_uploads = 0;
    return 0;
}

int vkr_upload_layer(void* self, int layer, const uint8_t* rgba) {
    VkRenderer* r = (VkRenderer*)self;
    if (!r->layers_full && make_full_layers(r) != 0) return -1;
    if (r->layer_uploads >= LAYER_UPLOADS) vkr_flush(r);
    const VkDeviceSize at = ((VkDeviceSize)r->ctx.turn * LAYER_UPLOADS + (VkDeviceSize)r->layer_uploads) * LAYER_BYTES;
    memcpy((uint8_t*)r->layer_staging.map + at, rgba, (size_t)LAYER_BYTES);
    ++r->layer_uploads;
    vkr_end_pass(r);
    vkctx_begin(&r->ctx);
    VkBufferImageCopy c = {0};
    c.bufferOffset = at;
    c.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    c.imageSubresource.baseArrayLayer = (uint32_t)layer;
    c.imageSubresource.layerCount = 1;
    c.imageExtent = (VkExtent3D){TEXPACK_SIZE, TEXPACK_SIZE, 1};
    vkCmdCopyBufferToImage(r->ctx.cmd, r->layer_staging.buf, r->layers.img, VK_IMAGE_LAYOUT_GENERAL, 1, &c);
    vkr_barrier(r);
    return 0;
}
