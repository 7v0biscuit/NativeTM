#include "hw_layers.h"

#include <stdlib.h>
#include <string.h>

#include "hw_batch.h"
#include "texpack.h"

void hw_layers_free(HwLayers* l) {
    free(l->pixels);
    memset(l, 0, sizeof(*l));
}

static int same(const TexKey* a, const TexKey* b) {
    return a->page == b->page && a->palette == b->palette && a->depth == b->depth;
}

uint32_t hw_layer_for(HwBatch* b, const GpuDrawState* st) {
    if (!(st->flags & GPU_TEXTURED) || !b->ops.upload_layer || !texpack_active()) return 0;
    TexKey k;
    texkey_of(st->texpage, st->clut, &k);
    if (!texpack_has(&k)) return 0;
    HwLayers* l = &b->layers;
    const uint32_t now = ++l->clock;
    int oldest = 0;
    for (int i = 0; i < HW_LAYERS; ++i) {
        if (l->slot[i].valid && same(&l->slot[i].key, &k)) {
            l->slot[i].used = now;
            return (uint32_t)i + 1;
        }
        const HwLayer* o = &l->slot[oldest];
        if (o->valid && (!l->slot[i].valid || l->slot[i].used < o->used)) oldest = i;
    }
    if (!l->pixels && !(l->pixels = (uint8_t*)malloc((size_t)TEXPACK_SIZE * TEXPACK_SIZE * 4))) return 0;
    if (texpack_load(&k, l->pixels) != 0) return 0;
    /* What is waiting to be drawn still uses this layer's old picture. */
    hw_emit(b);
    HwLayer* s = &l->slot[oldest];
    s->valid = 0;
    if (b->ops.upload_layer(b->ops.self, oldest, l->pixels) != 0) return 0;
    s->key = k;
    s->used = now;
    s->valid = 1;
    return (uint32_t)oldest + 1;
}
