/* Drawing: the pipeline and vertex buffer behind the shared batch
   (hw_batch.c), which builds and orders the vertices. */
#include <stddef.h>

#include "gpu.h"
#include "vk_internal.h"
#include "draw_ps.h"
#include "draw_vs.h"

#define MAX_VERTICES 65535u

/* Blending is done in the shader (exact console arithmetic), so the
   pipeline only writes. */
static int make_pipeline(VkRenderer* r, VkPipeline* out) {
    VkDevice d = r->ctx.device;
    VkShaderModuleCreateInfo si = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    VkShaderModule vs = VK_NULL_HANDLE, fs = VK_NULL_HANDLE;
    si.codeSize = sizeof(draw_vs);
    si.pCode = draw_vs;
    vkCreateShaderModule(d, &si, NULL, &vs);
    si.codeSize = sizeof(draw_ps);
    si.pCode = draw_ps;
    vkCreateShaderModule(d, &si, NULL, &fs);
    VkPipelineShaderStageCreateInfo st[2] = {{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO},
                                             {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}};
    st[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    st[0].module = vs;
    st[0].pName = "vs_main";
    st[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    st[1].module = fs;
    st[1].pName = "ps_main";
    VkVertexInputBindingDescription bind = {0, sizeof(HwVertex), VK_VERTEX_INPUT_RATE_VERTEX};
    VkVertexInputAttributeDescription attr[4] = {
        {0, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(HwVertex, x)},
        {1, 0, VK_FORMAT_R8G8B8A8_UINT, offsetof(HwVertex, r)},
        {2, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(HwVertex, u)},
        {3, 0, VK_FORMAT_R32G32B32A32_UINT, offsetof(HwVertex, tex)},
    };
    VkPipelineVertexInputStateCreateInfo vin = {VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    vin.vertexBindingDescriptionCount = 1;
    vin.pVertexBindingDescriptions = &bind;
    vin.vertexAttributeDescriptionCount = 4;
    vin.pVertexAttributeDescriptions = attr;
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
    pi.layout = r->draw_layout;
    pi.renderPass = r->pass;
    VkResult res = vkCreateGraphicsPipelines(d, VK_NULL_HANDLE, 1, &pi, NULL, out);
    vkDestroyShaderModule(d, vs, NULL);
    vkDestroyShaderModule(d, fs, NULL);
    return res == VK_SUCCESS ? 0 : -1;
}

static void op_draw(void* self, uint32_t first, uint32_t count, const HwRect* c);
static void op_copy_to_sample(void* self, const HwRect* rects, uint32_t n);
static void op_flush(void* self);

int vkd_create(VkRenderer* r) {
    VkDevice d = r->ctx.device;
    VkDescriptorSetLayoutBinding b[3] = {
        {0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL},
        {1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL},
        {2, VK_DESCRIPTOR_TYPE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL},
    };
    VkDescriptorSetLayoutCreateInfo li = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    li.bindingCount = 3;
    li.pBindings = b;
    if (vkCreateDescriptorSetLayout(d, &li, NULL, &r->draw_dsl) != VK_SUCCESS) return -1;
    VkDescriptorSetAllocateInfo ai = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    ai.descriptorPool = r->dpool;
    ai.descriptorSetCount = 1;
    ai.pSetLayouts = &r->draw_dsl;
    if (vkAllocateDescriptorSets(d, &ai, &r->draw_set) != VK_SUCCESS) return -1;
    VkDescriptorImageInfo ii[3] = {{VK_NULL_HANDLE, r->sample.view, VK_IMAGE_LAYOUT_GENERAL},
                                   {VK_NULL_HANDLE, r->layers.view, VK_IMAGE_LAYOUT_GENERAL},
                                   {r->layer_sampler, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED}};
    VkWriteDescriptorSet w[3];
    for (int i = 0; i < 3; ++i) {
        VkWriteDescriptorSet x = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        x.dstSet = r->draw_set;
        x.dstBinding = (uint32_t)i;
        x.descriptorCount = 1;
        x.descriptorType = i == 2 ? VK_DESCRIPTOR_TYPE_SAMPLER : VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        x.pImageInfo = &ii[i];
        w[i] = x;
    }
    vkUpdateDescriptorSets(d, 3, w, 0, NULL);
    VkPushConstantRange pcr = {VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, 12};
    VkPipelineLayoutCreateInfo pli = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pli.setLayoutCount = 1;
    pli.pSetLayouts = &r->draw_dsl;
    pli.pushConstantRangeCount = 1;
    pli.pPushConstantRanges = &pcr;
    if (vkCreatePipelineLayout(d, &pli, NULL, &r->draw_layout) != VK_SUCCESS) return -1;
    if (make_pipeline(r, &r->draw_pipe)) return -1;
    VkHostBuffer* vb = &r->vertices;
    VkBufferCreateInfo bi = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bi.size = (VkDeviceSize)MAX_VERTICES * sizeof(HwVertex) * VKCTX_TURNS;
    bi.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
    if (vkCreateBuffer(d, &bi, NULL, &vb->buf) != VK_SUCCESS) return -1;
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(d, vb->buf, &req);
    VkMemoryAllocateInfo mi = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    mi.allocationSize = req.size;
    mi.memoryTypeIndex = vkctx_memory_type(&r->ctx, req.memoryTypeBits,
                                           VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if (mi.memoryTypeIndex == UINT32_MAX || vkAllocateMemory(d, &mi, NULL, &vb->mem) != VK_SUCCESS) return -1;
    if (vkBindBufferMemory(d, vb->buf, vb->mem, 0) != VK_SUCCESS) return -1;
    if (vkMapMemory(d, vb->mem, 0, VK_WHOLE_SIZE, 0, &vb->map) != VK_SUCCESS) return -1;
    vb->size = bi.size;
    HwBatchOps ops = {r, op_draw, op_copy_to_sample, op_flush, vkr_upload_layer};
    hw_batch_init(&r->batch, (HwVertex*)vb->map, MAX_VERTICES, ops);
    vkd_next_turn(r);
    return 0;
}

void vkd_next_turn(VkRenderer* r) {
    if (r->vertices.map) r->batch.storage = (HwVertex*)r->vertices.map + (size_t)r->ctx.turn * MAX_VERTICES;
}

void vkd_destroy(VkRenderer* r) {
    VkDevice d = r->ctx.device;
    if (!d) return;
    vkDeviceWaitIdle(d);
    if (r->draw_pipe) vkDestroyPipeline(d, r->draw_pipe, NULL);
    if (r->draw_layout) vkDestroyPipelineLayout(d, r->draw_layout, NULL);
    if (r->draw_dsl) vkDestroyDescriptorSetLayout(d, r->draw_dsl, NULL);
    if (r->vertices.buf) vkDestroyBuffer(d, r->vertices.buf, NULL);
    if (r->vertices.mem) vkFreeMemory(d, r->vertices.mem, NULL);
}

/* HwBatchOps.draw: vertices [first, first + count) with a native scissor. */
static void op_draw(void* self, uint32_t first, uint32_t count, const HwRect* c) {
    VkRenderer* r = (VkRenderer*)self;
    vkr_begin_pass(r, r->vram_fb);
    VkCommandBuffer cmd = r->ctx.cmd;
    if (!r->draw_bound) {
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, r->draw_pipe);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, r->draw_layout, 0, 1, &r->draw_set, 0, NULL);
        uint32_t pc[3] = {(uint32_t)r->scale, (uint32_t)r->true_colour, (uint32_t)gpu_smooth_textures()};
        vkCmdPushConstants(cmd, r->draw_layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, 12, pc);
        VkDeviceSize off = (VkDeviceSize)r->ctx.turn * MAX_VERTICES * sizeof(HwVertex);
        vkCmdBindVertexBuffers(cmd, 0, 1, &r->vertices.buf, &off);
        r->draw_bound = 1;
    }
    int s = r->scale;
    vkr_scissor(r, c->x * s, c->y * s, c->w * s, c->h * s);
    vkCmdDraw(cmd, count, 1, first, 0);
}

/* HwBatchOps.copy_to_sample: native rectangles from VRAM to the sample image. */
static void op_copy_to_sample(void* self, const HwRect* rects, uint32_t n) {
    VkRenderer* r = (VkRenderer*)self;
    vkr_end_pass(r);
    vkctx_begin(&r->ctx);
    VkImageCopy c[32];
    int s = r->scale;
    for (uint32_t i = 0; i < n; ++i) {
        VkImageCopy cp = {0};
        cp.srcSubresource.aspectMask = cp.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        cp.srcSubresource.layerCount = cp.dstSubresource.layerCount = 1;
        cp.srcOffset = cp.dstOffset = (VkOffset3D){rects[i].x * s, rects[i].y * s, 0};
        cp.extent = (VkExtent3D){(uint32_t)(rects[i].w * s), (uint32_t)(rects[i].h * s), 1};
        c[i] = cp;
    }
    vkCmdCopyImage(r->ctx.cmd, r->vram.img, VK_IMAGE_LAYOUT_GENERAL, r->sample.img, VK_IMAGE_LAYOUT_GENERAL, n, c);
    vkr_barrier(r);
}

static void op_flush(void* self) { vkr_flush((VkRenderer*)self); }

void vkd_triangle(void* self, const GpuDrawState* st, const GpuVertex v[3]) {
    hw_triangle(&((VkRenderer*)self)->batch, st, v);
}

void vkd_rect(void* self, const GpuDrawState* st, int x, int y, int w, int h, const GpuVertex* tl) {
    hw_rect(&((VkRenderer*)self)->batch, st, x, y, w, h, tl);
}

void vkd_line(void* self, const GpuDrawState* st, const GpuVertex v[2]) {
    hw_line(&((VkRenderer*)self)->batch, st, v);
}
