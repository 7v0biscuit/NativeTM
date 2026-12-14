/* Drawing: primitives become vertices in a batch; a batch is drawn when its
   scissor or pipeline changes, or before any other VRAM operation. */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "vk_internal.h"
#include "shaders/draw_ps.h"
#include "shaders/draw_vs.h"

#define MAX_VERTICES 65535u

/* Extra vertex flags (bits above GpuDrawState flags and semi mode) selecting
   which texels a pass of a textured semi-transparent primitive draws. */
#define F_OPAQUE_PART (1u << 10) /* texels without bit 15 */
#define F_SEMI_PART (1u << 11)   /* texels with bit 15 */

typedef struct {
    float x, y;
    uint8_t r, g, b, a;
    float u, v;
    uint32_t tex;    /* texpage | clut << 16 */
    uint32_t window; /* E2 bits */
    uint32_t flags;  /* GpuDrawState flags */
} VkVertex;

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
    VkVertexInputBindingDescription bind = {0, sizeof(VkVertex), VK_VERTEX_INPUT_RATE_VERTEX};
    VkVertexInputAttributeDescription attr[4] = {
        {0, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(VkVertex, x)},
        {1, 0, VK_FORMAT_R8G8B8A8_UINT, offsetof(VkVertex, r)},
        {2, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(VkVertex, u)},
        {3, 0, VK_FORMAT_R32G32B32_UINT, offsetof(VkVertex, tex)},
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

int vkd_create(VkRenderer* r) {
    VkDevice d = r->ctx.device;
    VkDescriptorSetLayoutBinding b = {0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL};
    VkDescriptorSetLayoutCreateInfo li = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    li.bindingCount = 1;
    li.pBindings = &b;
    if (vkCreateDescriptorSetLayout(d, &li, NULL, &r->draw_dsl) != VK_SUCCESS) return -1;
    VkDescriptorSetAllocateInfo ai = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    ai.descriptorPool = r->dpool;
    ai.descriptorSetCount = 1;
    ai.pSetLayouts = &r->draw_dsl;
    if (vkAllocateDescriptorSets(d, &ai, &r->draw_set) != VK_SUCCESS) return -1;
    VkDescriptorImageInfo ii = {VK_NULL_HANDLE, r->sample.view, VK_IMAGE_LAYOUT_GENERAL};
    VkWriteDescriptorSet w = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    w.dstSet = r->draw_set;
    w.descriptorCount = 1;
    w.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    w.pImageInfo = &ii;
    vkUpdateDescriptorSets(d, 1, &w, 0, NULL);
    VkPushConstantRange pcr = {VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, 8};
    VkPipelineLayoutCreateInfo pli = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pli.setLayoutCount = 1;
    pli.pSetLayouts = &r->draw_dsl;
    pli.pushConstantRangeCount = 1;
    pli.pPushConstantRanges = &pcr;
    if (vkCreatePipelineLayout(d, &pli, NULL, &r->draw_layout) != VK_SUCCESS) return -1;
    if (make_pipeline(r, &r->draw_pipe)) return -1;
    VkHostBuffer* vb = &r->vertices;
    VkBufferCreateInfo bi = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bi.size = (VkDeviceSize)MAX_VERTICES * sizeof(VkVertex);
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
    return 0;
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

/* Draws the pending vertices of the current batch. */
void vkd_emit(VkRenderer* r) {
    if (r->vertex_count == r->batch_start) return;
    vkr_begin_pass(r, r->vram_fb);
    VkCommandBuffer cmd = r->ctx.cmd;
    if (!r->draw_bound) {
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, r->draw_pipe);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, r->draw_layout, 0, 1, &r->draw_set, 0, NULL);
        uint32_t pc[2] = {(uint32_t)r->scale, (uint32_t)r->true_colour};
        vkCmdPushConstants(cmd, r->draw_layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, 8, pc);
        VkDeviceSize off = 0;
        vkCmdBindVertexBuffers(cmd, 0, 1, &r->vertices.buf, &off);
        r->draw_bound = 1;
    }
    const VkRect1x* c = &r->batch_clip;
    int s = r->scale;
    vkr_scissor(r, c->x * s, c->y * s, c->w * s, c->h * s);
    vkCmdDraw(cmd, r->vertex_count - r->batch_start, 1, r->batch_start, 0);
    r->batch_start = r->vertex_count;
}

/* ---- hazards: texture pages drawn to and then sampled ------------------ */

static uint32_t pages_in(int x, int y, int w, int h) {
    if (w <= 0 || h <= 0) return 0;
    if (w > 1024) w = 1024;
    if (h > 512) h = 512;
    VkRect1x p[4];
    int n = vkr_split(x, y, w, h, p);
    uint32_t bits = 0;
    for (int i = 0; i < n; ++i)
        for (int row = p[i].y / 256; row <= (p[i].y + p[i].h - 1) / 256; ++row)
            for (int col = p[i].x / 64; col <= (p[i].x + p[i].w - 1) / 64; ++col) bits |= 1u << (row * 16 + col);
    return bits;
}

void vkd_mark_dirty(VkRenderer* r, int x, int y, int w, int h) { r->dirty_pages |= pages_in(x, y, w, h); }

/* Pages a primitive reads: its texture page and its CLUT. */
static uint32_t pages_read(const GpuDrawState* st) {
    if (!(st->flags & GPU_TEXTURED)) return 0;
    int bx = (st->texpage & 15) * 64, by = ((st->texpage >> 4) & 1) * 256, depth = (st->texpage >> 7) & 3;
    uint32_t bits = pages_in(bx, by, depth == 0 ? 64 : depth == 1 ? 128 : 256, 256);
    if (depth < 2) bits |= pages_in((st->clut & 63) * 16, (st->clut >> 6) & 511, depth == 0 ? 16 : 256, 1);
    return bits;
}

/* Copies native rectangles (inside VRAM) from VRAM into the sample image.
   Pending draws are emitted first so the copy sees them. */
static void copy_to_sample(VkRenderer* r, const VkRect1x* rects, uint32_t n) {
    vkd_emit(r);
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

/* Copies the given pages from VRAM into the sample image. */
static void refresh_pages(VkRenderer* r, uint32_t bits) {
    VkRect1x rects[32];
    uint32_t n = 0;
    for (int i = 0; i < 32; ++i)
        if (bits & (1u << i)) rects[n++] = (VkRect1x){(i % 16) * 64, (i / 16) * 256, 64, 256};
    copy_to_sample(r, rects, n);
    r->dirty_pages &= ~bits;
}

/* Appends one pass of a primitive to the batch. A batch breaks when the
   scissor changes. A pass that reads the pixels under it (mask check, or the
   blended pass of semi-transparency) is drawn alone, after the area it covers
   is copied to the sample image, where the shader reads them. */
static void put(VkRenderer* r, const GpuDrawState* st, int reads_dest, uint32_t extra, const VkVertex* v,
                uint32_t n, const VkRect1x* box) {
    VkRect1x clip = {st->clip_x0, st->clip_y0, st->clip_x1 - st->clip_x0 + 1, st->clip_y1 - st->clip_y0 + 1};
    if (memcmp(&clip, &r->batch_clip, sizeof(clip)) != 0 || reads_dest || r->batch_alone) {
        vkd_emit(r);
        r->batch_clip = clip;
        r->batch_alone = reads_dest;
    }
    if (reads_dest) copy_to_sample(r, box, 1);
    if (r->vertex_count + n > MAX_VERTICES) vkr_flush(r);
    VkVertex* o = (VkVertex*)r->vertices.map + r->vertex_count;
    for (uint32_t i = 0; i < n; ++i) {
        o[i] = v[i];
        o[i].flags |= extra;
    }
    r->vertex_count += n;
}

/* Queues a primitive of n vertices bounded by (x0, y0)-(x1, y1) in native
   pixels: refreshes the texture pages it reads, marks the pages it writes,
   and splits semi-transparent textured primitives into an opaque pass for
   texels without bit 15 and a blended pass for texels with it. */
static void draw_prim(VkRenderer* r, const GpuDrawState* st, const VkVertex* v, uint32_t n, float x0, float y0,
                      float x1, float y1) {
    if (st->clip_x1 < st->clip_x0 || st->clip_y1 < st->clip_y0) return;
    int ax = (int)floorf(x0), ay = (int)floorf(y0), bx = (int)floorf(x1) + 1, by = (int)floorf(y1) + 1;
    if (ax < st->clip_x0) ax = st->clip_x0;
    if (ay < st->clip_y0) ay = st->clip_y0;
    if (bx > st->clip_x1 + 1) bx = st->clip_x1 + 1;
    if (by > st->clip_y1 + 1) by = st->clip_y1 + 1;
    if (bx <= ax || by <= ay) return;
    VkRect1x box = {ax, ay, bx - ax, by - ay};
    uint32_t stale = pages_read(st) & r->dirty_pages;
    if (stale) refresh_pages(r, stale);
    vkd_mark_dirty(r, box.x, box.y, box.w, box.h);
    int check = (st->flags & GPU_CHECK_MASK) != 0;
    if (!(st->flags & GPU_SEMI)) {
        put(r, st, check, 0, v, n, &box);
        return;
    }
    int textured = (st->flags & GPU_TEXTURED) != 0;
    if (textured) put(r, st, check, F_OPAQUE_PART, v, n, &box);
    put(r, st, 1, textured ? F_SEMI_PART : 0, v, n, &box);
}

static VkVertex make(const GpuDrawState* st, float x, float y, int cr, int cg, int cb, float u, float vv) {
    VkVertex v;
    v.x = x;
    v.y = y;
    v.r = (uint8_t)cr;
    v.g = (uint8_t)cg;
    v.b = (uint8_t)cb;
    v.a = 0;
    v.u = u;
    v.v = vv;
    v.tex = (uint32_t)st->texpage | ((uint32_t)st->clut << 16);
    v.window = st->texwindow;
    v.flags = (uint32_t)st->flags | ((uint32_t)st->semi_mode << 8);
    return v;
}

/* Two triangles covering [x, x+w) x [y, y+h) with flat colour. */
static void quad(VkRenderer* r, const GpuDrawState* st, float x, float y, float w, float h, int cr, int cg, int cb,
                 float u, float v) {
    VkVertex o[6];
    o[0] = make(st, x, y, cr, cg, cb, u, v);
    o[1] = make(st, x + w, y, cr, cg, cb, u + w, v);
    o[2] = make(st, x, y + h, cr, cg, cb, u, v + h);
    o[3] = o[1];
    o[4] = make(st, x + w, y + h, cr, cg, cb, u + w, v + h);
    o[5] = o[2];
    draw_prim(r, st, o, 6, x, y, x + w - 1, y + h - 1);
}

void vkd_triangle(void* self, const GpuDrawState* st, const GpuVertex v[3]) {
    VkRenderer* r = (VkRenderer*)self;
    float x0 = (float)v[0].x, x1 = x0, y0 = (float)v[0].y, y1 = y0;
    for (int i = 1; i < 3; ++i) {
        if (v[i].x < x0) x0 = (float)v[i].x;
        if (v[i].x > x1) x1 = (float)v[i].x;
        if (v[i].y < y0) y0 = (float)v[i].y;
        if (v[i].y > y1) y1 = (float)v[i].y;
    }
    VkVertex o[3];
    for (int i = 0; i < 3; ++i)
        o[i] = make(st, (float)v[i].x / 16.0f, (float)v[i].y / 16.0f, v[i].r, v[i].g, v[i].b, v[i].u, v[i].v);
    draw_prim(r, st, o, 3, x0 / 16.0f, y0 / 16.0f, x1 / 16.0f, y1 / 16.0f);
}

void vkd_rect(void* self, const GpuDrawState* st, int x, int y, int w, int h, const GpuVertex* tl) {
    VkRenderer* r = (VkRenderer*)self;
    if (w <= 0 || h <= 0) return;
    quad(r, st, (float)x, (float)y, (float)w, (float)h, tl->r, tl->g, tl->b, tl->u, tl->v);
}

/* Lines are stepped exactly like the software renderer and drawn as 1x1
   squares, so every pixel matches. */
void vkd_line(void* self, const GpuDrawState* st, const GpuVertex v[2]) {
    VkRenderer* r = (VkRenderer*)self;
    int ax = v[0].x >> 4, ay = v[0].y >> 4, bx = v[1].x >> 4, by = v[1].y >> 4;
    int dx = bx - ax, dy = by - ay;
    if (abs(dx) > 1023 || abs(dy) > 511) return;
    int steps = abs(dx) > abs(dy) ? abs(dx) : abs(dy);
    int gouraud = (st->flags & GPU_GOURAUD) != 0;
    for (int i = 0; i <= steps; ++i) {
        int x = ax, y = ay, cr = v[0].r, cg = v[0].g, cb = v[0].b;
        if (steps) {
            x = ax + (2 * dx * i + (dx >= 0 ? steps : -steps)) / (2 * steps);
            y = ay + (2 * dy * i + (dy >= 0 ? steps : -steps)) / (2 * steps);
            if (gouraud) {
                cr = v[0].r + (v[1].r - v[0].r) * i / steps;
                cg = v[0].g + (v[1].g - v[0].g) * i / steps;
                cb = v[0].b + (v[1].b - v[0].b) * i / steps;
            }
        }
        quad(r, st, (float)x, (float)y, 1.0f, 1.0f, cr, cg, cb, 0.0f, 0.0f);
    }
}
