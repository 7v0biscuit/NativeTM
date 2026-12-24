/* Matching shapes between two frames, in space where the depth is known.

   A corner at screen (x, y) and depth z is worked with as (x*z, y*z, z). In
   those terms whatever the camera does between two frames is one affine map,
   the same for all scenery, and a steady motion through space is a straight
   line, neither of which holds on the screen itself. */
#include "motion.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* Drawn at the limit of what the GTE can say, though it is further out. */
static int at_limit(const GpuVertex* v) { return abs(v->exact_x - v->x) > 32 || abs(v->exact_y - v->y) > 32; }

static int corner_count(int kind) { return kind == PRED_TRI ? 3 : kind == PRED_LINE ? 2 : 0; }

static int all_points(const PredShape* s) {
    const int n = corner_count(s->kind);
    for (int i = 0; i < n; ++i)
        if (!s->v[i].point) return 0;
    return n > 0;
}

/* ---- telling shapes apart ----------------------------------------------- */

static int same_look(const PredShape* a, const PredShape* b) {
    if (a->kind != b->kind || a->s.flags != b->s.flags) return 0;
    if (a->kind == PRED_FILL) return a->w == b->w && a->h == b->h && a->colour == b->colour;
    if (a->kind == PRED_RECT && (a->w != b->w || a->h != b->h)) return 0;
    if (a->s.flags & GPU_TEXTURED) {
        if (a->s.texpage != b->s.texpage || a->s.clut != b->s.clut || a->s.texwindow != b->s.texwindow) return 0;
        const int n = a->kind == PRED_RECT ? 1 : corner_count(a->kind);
        for (int i = 0; i < n; ++i)
            if (a->v[i].u != b->v[i].u || a->v[i].v != b->v[i].v) return 0;
    }
    return 1;
}

static int same_points(const PredShape* a, const PredShape* b) {
    const int n = corner_count(a->kind);
    for (int i = 0; i < n; ++i)
        if (a->v[i].point != b->v[i].point) return 0;
    return 1;
}

/* Some of its corners are model points and some aren't: a surface split near
   the camera, with corners added on the screen. */
static int partly_points(const PredShape* s) {
    int with = 0;
    const int n = corner_count(s->kind);
    for (int i = 0; i < n; ++i) with += s->v[i].point != 0;
    return with > 0 && with < n;
}

static uint32_t mix(uint32_t h, uint32_t x) { return (h ^ x) * 16777619u; }

/* Equal looks have equal keys; with points, equal points too. */
static uint32_t look_key(const PredShape* a, int points) {
    uint32_t h = mix(mix(2166136261u, a->kind), a->s.flags);
    const int n = a->kind == PRED_RECT ? 1 : corner_count(a->kind);
    if (a->kind == PRED_FILL || a->kind == PRED_RECT) h = mix(mix(h, (uint32_t)a->w), (uint32_t)a->h);
    if (a->kind == PRED_FILL) h = mix(h, a->colour);
    if (a->s.flags & GPU_TEXTURED) {
        h = mix(mix(mix(h, a->s.texpage), a->s.clut), a->s.texwindow);
        for (int i = 0; i < n; ++i) h = mix(h, (uint32_t)a->v[i].u << 8 | a->v[i].v);
    }
    for (int i = 0; points && i < corner_count(a->kind); ++i) h = mix(h, a->v[i].point);
    return h;
}

typedef struct {
    uint32_t key;
    int index;
} Keyed;

static int by_key(const void* pa, const void* pb) {
    const Keyed* a = (const Keyed*)pa;
    const Keyed* b = (const Keyed*)pb;
    if (a->key != b->key) return a->key < b->key ? -1 : 1;
    return a->index - b->index;
}

static int first_of(const Keyed* k, int n, uint32_t key) {
    int lo = 0, hi = n;
    while (lo < hi) {
        const int mid = (lo + hi) / 2;
        if (k[mid].key < key) lo = mid + 1;
        else hi = mid;
    }
    return lo;
}

/* ---- the camera's own movement ------------------------------------------ */

typedef PredCamera Camera;

/* Screen units are pixels here. */
static void space(const GpuVertex* v, double p[4]) {
    p[2] = v->depth;
    p[0] = v->exact_x / 16.0 * p[2];
    p[1] = v->exact_y / 16.0 * p[2];
    p[3] = 1.0;
}

static int earlier(const Camera* c, const GpuVertex* v, double out[3]) {
    double p[4];
    space(v, p);
    for (int r = 0; r < 3; ++r) out[r] = c->m[r][0] * p[0] + c->m[r][1] * p[1] + c->m[r][2] * p[2] + c->m[r][3] * p[3];
    if (out[2] < 1.0) return 0;
    out[0] /= out[2];
    out[1] /= out[2];
    return fabs(out[0]) < 4096 && fabs(out[1]) < 4096;
}

static int solve4(double a[4][4], double b[4][3]) {
    for (int c = 0; c < 4; ++c) {
        int p = c;
        for (int r = c + 1; r < 4; ++r)
            if (fabs(a[r][c]) > fabs(a[p][c])) p = r;
        if (fabs(a[p][c]) < 1e-12) return 0;
        for (int k = 0; k < 4; ++k) {
            const double t = a[c][k];
            a[c][k] = a[p][k];
            a[p][k] = t;
        }
        for (int k = 0; k < 3; ++k) {
            const double t = b[c][k];
            b[c][k] = b[p][k];
            b[p][k] = t;
        }
        for (int r = 0; r < 4; ++r) {
            if (r == c) continue;
            const double f = a[r][c] / a[c][c];
            for (int k = c; k < 4; ++k) a[r][k] -= f * a[c][k];
            for (int k = 0; k < 3; ++k) b[r][k] -= f * b[c][k];
        }
    }
    for (int r = 0; r < 4; ++r)
        for (int k = 0; k < 3; ++k) b[r][k] /= a[r][r];
    return 1;
}

typedef struct {
    double now[4], was[3];
    int cell; /* the patch of the screen it is in, or of what is around it */
} Pair;

/* Plenty to tell the camera's movement by. */
#define MAX_PAIRS 600

/* How far p's earlier place is from where c has it, in pixels; one percent of
   the depth counts as one. */
static double missed_by(const Camera* c, const Pair* p) {
    double e[3];
    for (int r = 0; r < 3; ++r) e[r] = c->m[r][0] * p->now[0] + c->m[r][1] * p->now[1] + c->m[r][2] * p->now[2] + c->m[r][3];
    if (e[2] <= 1.0) return 1e6;
    return fabs(e[0] / e[2] - p->was[0] / p->was[2]) + fabs(e[1] / e[2] - p->was[1] / p->was[2]) + 100.0 * fabs(e[2] / p->was[2] - 1.0);
}

/* The map that takes four pairs across, or 0 when they don't settle one. */
static int through_four(const Pair* const four[4], const double scale[4], Camera* c) {
    double a[4][4], b[4][3];
    for (int i = 0; i < 4; ++i) {
        const double w = 1.0 / four[i]->was[2];
        for (int k = 0; k < 4; ++k) a[i][k] = four[i]->now[k] * scale[k] * w;
        for (int k = 0; k < 3; ++k) b[i][k] = four[i]->was[k] * w;
    }
    if (!solve4(a, b)) return 0;
    for (int r = 0; r < 3; ++r)
        for (int k = 0; k < 4; ++k) c->m[r][k] = b[k][r] * scale[k];
    return 1;
}

#define CELL_PX 32

static int cell_of(const double now[4]) {
    const double x = floor(now[0] / now[2] / CELL_PX) + 8.0, y = floor(now[1] / now[2] / CELL_PX) + 8.0;
    return (int)fmax(0.0, fmin(31.0, y)) * 32 + (int)fmax(0.0, fmin(31.0, x));
}

static int by_cell(const void* a, const void* b) { return ((const Pair*)a)->cell - ((const Pair*)b)->cell; }

/* How right c is about the screen and what is just around it: each patch with
   pairs in it counts for up to 1. The pairs are in the order of their patches. */
static double right_about(const Camera* c, const Pair* pairs, int n, int* close) {
    double sum = 0, in_cell = 0;
    int count = 0, cell = -1;
    *close = 0;
    for (int i = 0; i < n; ++i) {
        if (pairs[i].cell != cell) {
            if (count) sum += in_cell / count;
            cell = pairs[i].cell;
            in_cell = 0;
            count = 0;
        }
        const double off = missed_by(c, &pairs[i]);
        ++count;
        if (off >= 2.0) continue;
        ++*close;
        in_cell += 1.0 - off / 2.0;
    }
    return count ? sum + in_cell / count : sum;
}

/* Settles c by all the pairs it is about right about. */
static void settle(Camera* c, const Pair* pairs, int n, int rounds, const double scale[4]) {
    for (int round = 0; round < rounds; ++round) {
        double a[4][4] = {{0}}, b[4][3] = {{0}};
        for (int i = 0; i < n; ++i) {
            const Pair* p = &pairs[i];
            const double off = missed_by(c, p);
            if (off > 6.0) continue;
            /* Errors count as pixels on the screen, not as distance. */
            const double w = 1.0 / ((1.0 + off * off * off * off) * p->was[2] * p->was[2]);
            double q[4];
            for (int k = 0; k < 4; ++k) q[k] = p->now[k] * scale[k];
            for (int k = 0; k < 4; ++k) {
                for (int j = 0; j < 4; ++j) a[k][j] += w * q[k] * q[j];
                for (int j = 0; j < 3; ++j) b[k][j] += w * q[k] * p->was[j];
            }
        }
        for (int k = 0; k < 4; ++k) a[k][k] += 1e-12 * (a[k][k] + 1e-12);
        if (!solve4(a, b)) return;
        for (int k = 0; k < 3; ++k)
            for (int j = 0; j < 4; ++j) c->m[k][j] = b[j][k] * scale[j];
    }
}

/* The camera's movement is the scenery's. A car in front of the camera can have
   more pieces than the scenery, but the scenery takes up more of the screen. So
   try the movement of a few corners at a time, from anywhere on the screen, and
   take the one that is right about most of it. Four corners alone are coarse,
   so a promising one is settled by the others before it is judged. */
#define CAMERA_TRIES 160
#define CAMERA_SETTLED 24
#define CAMERA_PER_CELL 2

static void find_camera(Pair* pairs, int n, Camera* best) {
    memset(best, 0, sizeof *best);
    if (n < 12) return;
    const int skip = (n + MAX_PAIRS - 1) / MAX_PAIRS;
    n /= skip;
    double size = 0;
    for (int i = 0; i < n; ++i) {
        pairs[i] = pairs[i * skip];
        pairs[i].cell = cell_of(pairs[i].now);
        size += pairs[i].now[2];
    }
    qsort(pairs, (size_t)n, sizeof *pairs, by_cell);
    int first[MAX_PAIRS + 1], cells = 0;
    for (int i = 0; i < n; ++i)
        if (!i || pairs[i].cell != pairs[i - 1].cell) first[cells++] = i;
    first[cells] = n;
    /* Brought to about 1 so that the sums stay well apart from rounding. */
    size = size / n + 1.0;
    const double scale[4] = {1.0 / (160.0 * size), 1.0 / (160.0 * size), 1.0 / size, 1.0};
    /* A few from every patch are enough to judge by. */
    Pair some[MAX_PAIRS];
    int few = 0;
    for (int i = 0; i < cells; ++i) {
        const int has = first[i + 1] - first[i], take_n = has < CAMERA_PER_CELL ? has : CAMERA_PER_CELL;
        for (int k = 0; k < take_n; ++k) some[few++] = pairs[first[i] + k * has / take_n];
    }
    double most = 0, most_raw = 0;
    int settled = 0;
    uint32_t r = 1;
    for (int t = 0; t < CAMERA_TRIES && settled < CAMERA_SETTLED; ++t) {
        const Pair* four[4];
        for (int i = 0; i < 4; ++i) {
            r = r * 1103515245u + 12345u;
            const int in = (int)((r >> 8) % (uint32_t)cells);
            r = r * 1103515245u + 12345u;
            four[i] = &pairs[first[in] + (int)((r >> 8) % (uint32_t)(first[in + 1] - first[in]))];
        }
        Camera c = {0};
        int close;
        if (!through_four(four, scale, &c)) continue;
        const double raw = right_about(&c, some, few, &close);
        if (close < 6 || raw < most_raw * 0.7) continue;
        if (raw > most_raw) most_raw = raw;
        ++settled;
        settle(&c, some, few, 2, scale);
        const double right = right_about(&c, some, few, &close);
        if (right <= most) continue;
        most = right;
        *best = c;
        if (right > 0.95 * cells) break;
    }
    if (most <= 0) return;
    settle(best, pairs, n, 3, scale);
    int close;
    const double right = right_about(best, pairs, n, &close);
    best->ok = close >= 12 && close * 10 >= n && right >= 4.0;
}

/* ---- flat ground -------------------------------------------------------- */

#define PLANE_TRIES 48
#define PLANE_SAMPLES 64

typedef struct {
    double x, y, inv; /* on the screen, and 1 / depth */
} OnScreen;

/* 1 / depth over a flat surface is k[0] + k[1] * x + k[2] * y. */
static int on_plane(const double k[3], const OnScreen* p) { return fabs(k[0] + k[1] * p->x + k[2] * p->y - p->inv) < 0.03 * p->inv; }

static int plane_through(const OnScreen* a, const OnScreen* b, const OnScreen* c, double k[3]) {
    const double d = (b->x - a->x) * (c->y - a->y) - (b->y - a->y) * (c->x - a->x);
    if (fabs(d) < 200.0) return 0; /* too close to a line to tell */
    k[1] = ((b->inv - a->inv) * (c->y - a->y) - (b->y - a->y) * (c->inv - a->inv)) / d;
    k[2] = ((b->x - a->x) * (c->inv - a->inv) - (b->inv - a->inv) * (c->x - a->x)) / d;
    k[0] = a->inv - k[1] * a->x - k[2] * a->y;
    return 1;
}

/* The plane nearly all of the n corners lie on. */
static int find_plane(const OnScreen* all, int n, double best[3]) {
    int most = 0;
    memset(best, 0, 3 * sizeof *best);
    uint32_t r = 7;
    const int step = (n + PLANE_SAMPLES - 1) / PLANE_SAMPLES, samples = (n + step - 1) / step;
    for (int t = 0; t < PLANE_TRIES; ++t) {
        int pick[3];
        for (int i = 0; i < 3; ++i) {
            r = r * 1103515245u + 12345u;
            pick[i] = (int)((r >> 8) % (uint32_t)n);
        }
        double k[3];
        if (!plane_through(&all[pick[0]], &all[pick[1]], &all[pick[2]], k)) continue;
        int fit = 0;
        for (int i = 0; i < n; i += step) fit += on_plane(k, &all[i]);
        if (fit > most) {
            most = fit;
            memcpy(best, k, sizeof k);
        }
    }
    if (most * 10 < samples * 9) return 0;
    /* Settled by all of those on it. The far ones count less: their depth is
       coarse against 1 / depth. */
    double a[3][3] = {{0}}, b[3] = {0};
    for (int i = 0; i < n; ++i) {
        if (!on_plane(best, &all[i])) continue;
        const double v[3] = {1.0, all[i].x / 100.0, all[i].y / 100.0};
        for (int p = 0; p < 3; ++p) {
            for (int q = 0; q < 3; ++q) a[p][q] += v[p] * v[q];
            b[p] += v[p] * all[i].inv;
        }
    }
    const double d = a[0][0] * (a[1][1] * a[2][2] - a[1][2] * a[2][1]) - a[0][1] * (a[1][0] * a[2][2] - a[1][2] * a[2][0]) +
                     a[0][2] * (a[1][0] * a[2][1] - a[1][1] * a[2][0]);
    if (fabs(d) < 1e-6) return 0;
    double k[3];
    for (int c = 0; c < 3; ++c) {
        double m[3][3];
        memcpy(m, a, sizeof m);
        for (int p = 0; p < 3; ++p) m[p][c] = b[p];
        k[c] = (m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
                m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0])) / d;
    }
    best[0] = k[0];
    best[1] = k[1] / 100.0;
    best[2] = k[2] / 100.0;
    return 1;
}

#define GROUNDS 16

/* A corner worked out here. Those of the GTE have the top bit. */
#define GROUND_POINT 0x40000000u
static int is_ground(const GpuVertex* v) { return v->point && !(v->point & 0x80000000u); }

void motion_flat_ground(PredShape* shapes, int n) {
    /* Textures with corners of both kinds. */
    struct {
        uint16_t texpage, clut;
        int known, unknown;
    } g[GROUNDS];
    int count = 0;
    for (int i = 0; i < n; ++i) {
        const PredShape* s = &shapes[i];
        if (s->kind != PRED_TRI || !(s->s.flags & GPU_TEXTURED)) continue;
        int k = 0;
        while (k < count && (g[k].texpage != s->s.texpage || g[k].clut != s->s.clut)) ++k;
        if (k == GROUNDS) continue;
        if (k == count) {
            g[count].texpage = s->s.texpage;
            g[count].clut = s->s.clut;
            g[count].known = g[count].unknown = 0;
            ++count;
        }
        for (int c = 0; c < 3; ++c) ++*(s->v[c].point ? &g[k].known : &g[k].unknown);
    }
    for (int k = 0; k < count; ++k) {
        if (g[k].known < 24 || g[k].unknown < 12) continue;
        OnScreen* all = (OnScreen*)malloc((size_t)g[k].known * sizeof *all);
        if (!all) return;
        int have = 0;
        for (int i = 0; i < n; ++i) {
            const PredShape* s = &shapes[i];
            if (s->kind != PRED_TRI || !(s->s.flags & GPU_TEXTURED) || s->s.texpage != g[k].texpage || s->s.clut != g[k].clut) continue;
            for (int c = 0; c < 3; ++c)
                if (s->v[c].point && s->v[c].depth > 1.0f) {
                    const OnScreen one = {s->v[c].exact_x / 16.0, s->v[c].exact_y / 16.0, 1.0 / s->v[c].depth};
                    all[have++] = one;
                }
        }
        double plane[3];
        if (have >= 24 && find_plane(all, have, plane)) {
            for (int i = 0; i < n; ++i) {
                PredShape* s = &shapes[i];
                if (s->kind != PRED_TRI || !(s->s.flags & GPU_TEXTURED) || s->s.texpage != g[k].texpage || s->s.clut != g[k].clut) continue;
                double inv[3];
                int ok = 1;
                for (int c = 0; c < 3; ++c) {
                    inv[c] = plane[0] + plane[1] * s->v[c].exact_x / 16.0 + plane[2] * s->v[c].exact_y / 16.0;
                    ok &= s->v[c].point != 0 || (inv[c] > 1e-5 && inv[c] < 0.1);
                }
                for (int c = 0; ok && c < 3; ++c)
                    if (!s->v[c].point) {
                        s->v[c].point = GROUND_POINT | (uint32_t)(s->s.texpage & 0xFFF) << 15 | (s->s.clut & 0x7FFF);
                        s->v[c].depth = (float)(1.0 / inv[c]);
                    }
            }
        }
        free(all);
    }
}

/* ---- pairing ------------------------------------------------------------ */

/* What having stayed on the screen counts for, against having moved with the
   scenery. */
#define STILL_PX 3.0

/* How much the squares of a solid thing's edges may seem to change in a step. */
#define MISFIT 1.6

/* The same for one that has gone on the way it was going: of equal tiles, one
   paired with its neighbour once would go on being. */
#define GOING_PX 4.0

/* Shapes without points are often signs on the screen, where a digit can turn
   up two places on from the same digit. One that gets further than this in a
   step has to have been going that way before. */
#define SIGN_PX 6.0

/* The furthest any corner is from its counterpart, in pixels. */
static double apart(const PredShape* was, const PredShape* now) {
    if (now->kind == PRED_RECT || now->kind == PRED_FILL) return hypot(was->x - now->x, was->y - now->y);
    double d = 0;
    for (int i = 0; i < corner_count(now->kind); ++i)
        d = fmax(d, hypot(was->v[i].exact_x - now->v[i].exact_x, was->v[i].exact_y - now->v[i].exact_y) / 16.0);
    return d;
}

static double apart_from(const PredShape* was, double where[3][2], int n) {
    double d = 0;
    for (int i = 0; i < n; ++i)
        if (was->v[i].point) d = fmax(d, hypot(was->v[i].exact_x / 16.0 - where[i][0], was->v[i].exact_y / 16.0 - where[i][1]));
    return d;
}

/* The same if p has gone on the way it was going. */
static double apart_from_expected(const PredShape* p, const PredMotion* pm, const PredShape* now) {
    const int n = corner_count(now->kind);
    if (!n) return hypot(2 * p->x - pm->x[0] / 16.0 - now->x, 2 * p->y - pm->y[0] / 16.0 - now->y);
    double d = 0;
    for (int i = 0; i < n; ++i) {
        const GpuVertex *w = &p->v[i], *v = &now->v[i];
        d = fmax(d, hypot(2.0 * w->exact_x - pm->x[i] - v->exact_x, 2.0 * w->exact_y - pm->y[i] - v->exact_y) / 16.0);
    }
    return d;
}

typedef struct {
    uint64_t place; /* its model point and where it is, folded together */
    int shape;
    uint8_t corner;
} Corner;

typedef struct {
    const PredShape *prev, *cur;
    int np, nc;
    Keyed* keyed;
    uint32_t* key;   /* of each of cur's shapes, as in keyed */
    unsigned char* pointed; /* cur's shapes made of model points only */
    unsigned char* partly;  /* and those with some */
    unsigned char* used;
    Corner* corners;
    Corner* places; /* the same by pixel, for corners without a point */
    int corner_count;
    PredMotion* out;
    Camera camera;
    const PredFrame* before;
    float shown;
} Finder;

static void sort_keys(Finder* f, int points) {
    for (int k = 0; k < f->np; ++k) {
        f->keyed[k].index = k;
        f->keyed[k].key = look_key(&f->prev[k], points && all_points(&f->prev[k]));
    }
    qsort(f->keyed, (size_t)f->np, sizeof *f->keyed, by_key);
    for (int i = 0; i < f->nc; ++i) f->key[i] = look_key(&f->cur[i], points && f->pointed[i]);
}

/* The nearest free counterpart of cur[i], to where it is or to where the
   camera's movement says it was. */
static int nearest(const Finder* f, int i, int points, double limit) {
    const PredShape* s = &f->cur[i];
    const uint32_t key = f->key[i];
    const int first = first_of(f->keyed, f->np, key);
    if (first >= f->np || f->keyed[first].key != key) return -1;
    double where[3][2];
    const int n = corner_count(s->kind), pointed = f->pointed[i];
    int placed = f->camera.ok && (pointed || f->partly[i]);
    for (int c = 0; placed && c < n; ++c) {
        double e[3];
        if (!s->v[c].point) continue;
        placed = earlier(&f->camera, &s->v[c], e);
        where[c][0] = e[0];
        where[c][1] = e[1];
    }
    int best = -1;
    double best_d = limit;
    for (int e = first; e < f->np && f->keyed[e].key == key; ++e) {
        const int k = f->keyed[e].index;
        const PredShape* p = &f->prev[k];
        if (f->used[k] || !same_look(p, s)) continue;
        if (points && pointed && (!all_points(p) || !same_points(p, s))) continue;
        if (f->partly[i]) {
            int alike = 1;
            for (int c = 0; c < n; ++c) alike &= p->v[c].point == s->v[c].point;
            if (!alike) continue;
        }
        double d = apart(p, s);
        /* The scenery comes first: a tile is often where the next one was. */
        if (placed) d = fmin(d + STILL_PX, apart_from(p, where, n));
        if (f->before->motion && f->before->motion[k].match >= 0) d = fmin(d, apart_from_expected(p, &f->before->motion[k], s) + GOING_PX);
        if (d < best_d) {
            best = k;
            best_d = d;
        }
    }
    return best;
}

static void take(Finder* f, int i, int k) {
    f->used[k] = 1;
    f->out[i].match = k;
}

/* A thing that turns by more than this in a step (about 30 degrees) would be
   flung apart, going on in straight lines: each edge would get longer by the
   root of 5 - 4 cos. */
#define TURN_STRETCH 1.55

/* Whether a triangle on the screen turned by that much. */
static int spun(const PredShape* was, const PredShape* now) {
    double as_is = 0, then = 0;
    for (int c = 0; c < 3; ++c) {
        const GpuVertex *a = &now->v[c], *b = &now->v[(c + 1) % 3], *p = &was->v[c], *q = &was->v[(c + 1) % 3];
        const double x = b->exact_x - a->exact_x, y = b->exact_y - a->exact_y;
        const double tx = 2 * x - (q->exact_x - p->exact_x), ty = 2 * y - (q->exact_y - p->exact_y);
        as_is += x * x + y * y;
        then += tx * tx + ty * ty;
    }
    return then > TURN_STRETCH * as_is;
}

/* Whether a shape without points got here in a way it wasn't going before. */
static int strays(const Finder* f, int i) {
    const PredShape* s = &f->cur[i];
    const int k = f->out[i].match;
    const PredShape* p = &f->prev[k];
    if (f->pointed[i] || f->partly[i]) return 0;
    if (s->kind == PRED_TRI && spun(p, s)) return 1;
    if (!f->before->motion || apart(p, s) <= SIGN_PX) return 0;
    const PredMotion* pm = &f->before->motion[k];
    if (pm->match < 0) return 0; /* it had only just turned up */
    double dx, dy, was_dx, was_dy;
    if (s->kind == PRED_RECT) {
        dx = s->x - p->x;
        dy = s->y - p->y;
        was_dx = p->x - pm->x[0] / 16.0;
        was_dy = p->y - pm->y[0] / 16.0;
    } else {
        dx = (s->v[0].exact_x - p->v[0].exact_x) / 16.0;
        dy = (s->v[0].exact_y - p->v[0].exact_y) / 16.0;
        was_dx = (p->v[0].exact_x - pm->x[0]) / 16.0;
        was_dy = (p->v[0].exact_y - pm->y[0]) / 16.0;
    }
    return hypot(dx - was_dx, dy - was_dy) > 0.5 * hypot(dx, dy);
}

/* Matches that need no guessing give the camera's movement. */
static void camera_from_sure_ones(Finder* f) {
    Keyed* now = (Keyed*)malloc((size_t)f->nc * sizeof *now);
    Pair* pairs = (Pair*)malloc((size_t)f->nc * 3 * sizeof *pairs);
    int n = 0, count = 0;
    if (now && pairs) {
        for (int i = 0; i < f->nc; ++i)
            if (f->pointed[i]) {
                now[count].index = i;
                now[count++].key = f->key[i];
            }
        qsort(now, (size_t)count, sizeof *now, by_key);
        for (int i = 0; i < count; ++i) {
            const uint32_t key = now[i].key;
            if ((i && now[i - 1].key == key) || (i + 1 < count && now[i + 1].key == key)) continue;
            const int e = first_of(f->keyed, f->np, key);
            if (e >= f->np || f->keyed[e].key != key || (e + 1 < f->np && f->keyed[e + 1].key == key)) continue;
            const PredShape *p = &f->prev[f->keyed[e].index], *s = &f->cur[now[i].index];
            if (!same_look(p, s) || !all_points(p) || !same_points(p, s)) continue;
            for (int c = 0; c < corner_count(s->kind); ++c) {
                double was[4];
                space(&s->v[c], pairs[n].now);
                space(&p->v[c], was);
                memcpy(pairs[n].was, was, sizeof pairs[n].was);
                if (was[2] > 1.0 && pairs[n].now[2] > 1.0) ++n;
            }
        }
        find_camera(pairs, n, &f->camera);
    }
    free(now);
    free(pairs);
}

/* ---- one answer for each corner ----------------------------------------- */

static int by_place(const void* pa, const void* pb) {
    const Corner* a = (const Corner*)pa;
    const Corner* b = (const Corner*)pb;
    if (a->place != b->place) return a->place < b->place ? -1 : 1;
    return a->shape != b->shape ? a->shape - b->shape : a->corner - b->corner;
}

/* Lists the corners made of model points, those in one place together. */
static void sort_corners(Finder* f) {
    f->corner_count = 0;
    for (int i = 0; i < f->nc; ++i)
        for (int c = 0; c < corner_count(f->cur[i].kind); ++c) {
            const GpuVertex* v = &f->cur[i].v[c];
            if (!v->point) continue;
            const uint64_t place = (uint64_t)v->point * 0x9E3779B97F4A7C15u ^ (uint64_t)(uint32_t)v->exact_x << 32 ^ (uint64_t)(uint32_t)v->exact_y * 0xC2B2AE3Du;
            const Corner one = {place, i, (uint8_t)c};
            f->corners[f->corner_count++] = one;
        }
    qsort(f->corners, (size_t)f->corner_count, sizeof *f->corners, by_place);
}

static void set_space(PredMotion* m, int c, double x, double y, double z, double now) {
    m->z_now[c] = (float)now;
    m->how[c] = MOTION_SPACE;
    m->x[c] = (int32_t)lrint(x * 16.0);
    m->y[c] = (int32_t)lrint(y * 16.0);
    m->z[c] = (float)z;
}

/* Corners of the same point in the same place are one corner: they share what
   any of them knows, or the surface tears between them. */
static void share_corners(Finder* f) {
    const Corner* all = f->corners;
    const int n = f->corner_count;
    for (int i = 0; i < n;) {
        int end = i + 1;
        while (end < n && all[end].place == all[i].place) ++end;
        if (end == i + 1) {
            i = end;
            continue;
        }
        /* The place most of them give. */
        int best = -1, votes = 0;
        for (int k = i; k < end; ++k) {
            const PredMotion* a = &f->out[all[k].shape];
            if (a->how[all[k].corner] != MOTION_SPACE) continue;
            int same = 0;
            for (int o = i; o < end; ++o) {
                const PredMotion* b = &f->out[all[o].shape];
                same += b->how[all[o].corner] == MOTION_SPACE && b->x[all[o].corner] == a->x[all[k].corner] && b->y[all[o].corner] == a->y[all[k].corner] && b->z[all[o].corner] == a->z[all[k].corner];
            }
            if (same > votes) {
                votes = same;
                best = k;
            }
        }
        if (best >= 0) {
            /* Of those, one that knows where it was last shown. */
            for (int k = i; k < end; ++k) {
                const PredMotion *a = &f->out[all[k].shape], *b = &f->out[all[best].shape];
                const int c = all[k].corner, d = all[best].corner;
                if (a->how[c] == MOTION_SPACE && a->x[c] == b->x[d] && a->y[c] == b->y[d] && a->sure[c] > b->sure[d]) best = k;
            }
            const PredMotion from = f->out[all[best].shape];
            const int fc = all[best].corner;
            for (int k = i; k < end; ++k) {
                PredMotion* m = &f->out[all[k].shape];
                const int c = all[k].corner;
                m->how[c] = MOTION_SPACE;
                m->x[c] = from.x[fc];
                m->y[c] = from.y[fc];
                m->z[c] = from.z[fc];
                m->z_now[c] = from.z_now[fc];
                m->off_x[c] = from.off_x[fc];
                m->off_y[c] = from.off_y[fc];
                m->sure[c] = from.sure[fc];
            }
        }
        i = end;
    }
}

/* Shapes not found again that are joined to one that was: their counterparts
   were joined there too. Returns how many it found. */
static int find_joined(Finder* f) {
    int found = 0;
    for (int i = 0; i < f->nc; ++i) {
        PredMotion* m = &f->out[i];
        const PredShape* s = &f->cur[i];
        if (m->match >= 0 || !f->pointed[i] || s->kind != PRED_TRI) continue;
        if (m->how[0] != MOTION_SPACE && m->how[1] != MOTION_SPACE && m->how[2] != MOTION_SPACE) continue;
        for (int e = first_of(f->keyed, f->np, f->key[i]); e < f->np && f->keyed[e].key == f->key[i]; ++e) {
            const int k = f->keyed[e].index;
            const PredShape* p = &f->prev[k];
            if (f->used[k] || !same_look(p, s) || !same_points(p, s)) continue;
            int joined = 1;
            for (int c = 0; c < 3; ++c) joined &= m->how[c] != MOTION_SPACE || (p->v[c].exact_x == m->x[c] && p->v[c].exact_y == m->y[c]);
            if (!joined) continue;
            take(f, i, k);
            for (int c = 0; c < 3; ++c) {
                m->x[c] = p->v[c].exact_x;
                m->y[c] = p->v[c].exact_y;
                m->z[c] = p->v[c].depth;
                m->z_now[c] = s->v[c].depth;
                m->how[c] = MOTION_SPACE;
            }
            ++found;
            break;
        }
    }
    return found;
}

/* Where a corner is in space, in units of depth, from the middle of the screen. */
static void upright(double x16, double y16, double z, double out[3]) {
    out[0] = (x16 / 16.0 - 160.0) * z / 300.0;
    out[1] = (y16 / 16.0 - 120.0) * z / 300.0;
    out[2] = z;
}

/* The edges of a triangle in space, squared and added up, as it is and as its
   counterpart was. */
static void edges(const PredShape* s, const PredMotion* m, double* now, double* was) {
    double a[3][3], b[3][3];
    *now = *was = 0;
    for (int c = 0; c < 3; ++c) {
        upright(s->v[c].exact_x, s->v[c].exact_y, s->v[c].depth, a[c]);
        upright(m->x[c], m->y[c], m->z[c], b[c]);
    }
    for (int c = 0; c < 3; ++c)
        for (int k = 0; k < 3; ++k) {
            const double e = a[(c + 1) % 3][k] - a[c][k], f = b[(c + 1) % 3][k] - b[c][k];
            *now += e * e;
            *was += f * f;
        }
}

static int all_in_space(const Finder* f, int i) {
    const PredMotion* m = &f->out[i];
    return f->pointed[i] && f->cur[i].kind == PRED_TRI && m->how[0] == MOTION_SPACE && m->how[1] == MOTION_SPACE && m->how[2] == MOTION_SPACE;
}

/* What is solid keeps its size. A piece that didn't was paired wrongly. */
static int drop_misfits(Finder* f) {
    int dropped = 0;
    for (int i = 0; i < f->nc; ++i) {
        if (!all_in_space(f, i)) continue;
        double now, was;
        edges(&f->cur[i], &f->out[i], &now, &was);
        if (now < was * MISFIT && was < now * MISFIT) continue;
        PredMotion* m = &f->out[i];
        m->match = -1;
        for (int c = 0; c < 3; ++c) m->how[c] = MOTION_NONE;
        ++dropped;
    }
    return dropped;
}

/* The corner nearest in space to s's first among those of the same texture that
   have a counterpart: most likely of the same thing. */
static int nearest_part(const Finder* f, int i, int* corner) {
    const PredShape* s = &f->cur[i];
    double at[4], best = 1e30;
    int found = -1;
    space(&s->v[0], at);
    for (int k = 0; k < f->nc; ++k) {
        const PredShape* o = &f->cur[k];
        if (o->s.texpage != s->s.texpage || o->s.clut != s->s.clut || f->out[k].match < 0 || !f->pointed[k]) continue;
        for (int c = 0; c < corner_count(o->kind); ++c) {
            if (f->out[k].how[c] != MOTION_SPACE) continue;
            double p[4];
            space(&o->v[c], p);
            /* Across the screen in units of depth too: 300 or so make one. */
            const double d = hypot(hypot(p[0] / p[2] - at[0] / at[2], p[1] / p[2] - at[1] / at[2]) * at[2] / 300.0, p[2] - at[2]);
            if (d < best) {
                best = d;
                found = k;
                *corner = c;
            }
        }
    }
    return found;
}

/* Corners nothing is known of yet: they go with the rest of their shape or of
   the thing it is part of, or with the scenery. */
static void fill_in(Finder* f) {
    for (int i = 0; i < f->nc; ++i) {
        const PredShape* s = &f->cur[i];
        PredMotion* m = &f->out[i];
        const int n = corner_count(s->kind);
        int from = -1, missing = 0, ground = 0;
        const PredShape* of = s;
        const PredMotion* by = m;
        for (int c = 0; c < n; ++c) {
            if (m->how[c] == MOTION_SPACE) from = c;
            if (m->how[c] == MOTION_NONE && s->v[c].point) *(is_ground(&s->v[c]) ? &ground : &missing) = 1;
        }
        if (!missing && !ground) continue;
        if (missing && from < 0) {
            const int k = nearest_part(f, i, &from);
            if (k >= 0) of = &f->cur[k], by = &f->out[k];
        }
        for (int c = 0; c < n; ++c) {
            if (m->how[c] != MOTION_NONE || !s->v[c].point) continue;
            double e[3];
            const int still = f->camera.ok && earlier(&f->camera, &s->v[c], e);
            if (from >= 0 && !is_ground(&s->v[c])) {
                double k[3];
                const int scenery = still && earlier(&f->camera, &of->v[from], k) &&
                                    hypot(k[0] - by->x[from] / 16.0, k[1] - by->y[from] / 16.0) < 2.0;
                if (!scenery) { /* it moves by itself: by as much through space */
                    double a[4], b[4];
                    space(&s->v[c], a);
                    space(&of->v[from], b);
                    const double z = a[2] + by->z[from] - b[2];
                    if (z > 1.0) set_space(m, c, (a[0] + by->x[from] / 16.0 * by->z[from] - b[0]) / z, (a[1] + by->y[from] / 16.0 * by->z[from] - b[1]) / z, z, a[2]);
                    continue;
                }
            }
            if (still) set_space(m, c, e[0], e[1], e[2], s->v[c].depth);
        }
    }
}

static uint64_t pixel_of(const GpuVertex* v) {
    return (uint64_t)(uint32_t)(v->exact_x >> 4) << 32 | (uint32_t)(v->exact_y >> 4);
}

static void sort_places(Finder* f) {
    for (int k = 0; k < f->corner_count; ++k) {
        f->places[k] = f->corners[k];
        f->places[k].place = pixel_of(&f->cur[f->corners[k].shape].v[f->corners[k].corner]);
    }
    qsort(f->places, (size_t)f->corner_count, sizeof *f->places, by_place);
}

/* A corner without a point, in a shape that has some, goes with the point it
   sits on, or else with the rest of its shape. */
static void borrow(Finder* f) {
    for (int i = 0; i < f->nc; ++i) {
        if (!f->partly[i]) continue;
        const PredShape* s = &f->cur[i];
        PredMotion* m = &f->out[i];
        double depth = 0, dx = 0, dy = 0;
        int with = 0, near_by = 0;
        for (int c = 0; c < 3; ++c)
            if (s->v[c].point && m->how[c] == MOTION_SPACE) {
                depth += s->v[c].depth;
                ++with;
                /* Far off the screen a small movement is thousands of pixels. */
                const double mx = s->v[c].exact_x - m->x[c], my = s->v[c].exact_y - m->y[c];
                if (at_limit(&s->v[c]) || hypot(mx, my) > PRED_MAX_STEP_PX * 16.0) continue;
                dx += mx;
                dy += my;
                ++near_by;
            }
        if (!with) continue;
        for (int c = 0; c < corner_count(s->kind); ++c) {
            if (s->v[c].point) continue;
            const uint64_t place = pixel_of(&s->v[c]);
            int lo = 0, hi = f->corner_count, best = -1;
            while (lo < hi) {
                const int mid = (lo + hi) / 2;
                if (f->places[mid].place < place) lo = mid + 1;
                else hi = mid;
            }
            double nearest_z = 1e30;
            for (; lo < f->corner_count && f->places[lo].place == place; ++lo) {
                const Corner* o = &f->places[lo];
                const double away = fabs(f->cur[o->shape].v[o->corner].depth - depth / with);
                if (f->out[o->shape].how[o->corner] == MOTION_SPACE && away < nearest_z) nearest_z = away, best = lo;
            }
            if (best >= 0) {
                const Corner* o = &f->places[best];
                const PredMotion* from = &f->out[o->shape];
                const GpuVertex* v = &f->cur[o->shape].v[o->corner];
                m->how[c] = MOTION_SPACE;
                m->x[c] = from->x[o->corner] + s->v[c].exact_x - v->exact_x;
                m->y[c] = from->y[o->corner] + s->v[c].exact_y - v->exact_y;
                m->z[c] = from->z[o->corner];
                m->z_now[c] = from->z_now[o->corner];
                m->off_x[c] = from->off_x[o->corner];
                m->off_y[c] = from->off_y[o->corner];
            } else if (m->how[c] == MOTION_NONE && near_by) {
                m->how[c] = MOTION_SCREEN;
                m->x[c] = s->v[c].exact_x - (int32_t)lrint(dx / near_by);
                m->y[c] = s->v[c].exact_y - (int32_t)lrint(dy / near_by);
            }
        }
    }
}

/* a + (a - b) * t for a corner now at a, a step earlier at b, both with their
   depth: straight on through space, though not up to the eye itself. */
static void onward(const double a[3], const double b[3], double t, double out[2]) {
    const double closer = b[2] - a[2];
    if (closer * t > a[2] * 0.75) t = a[2] * 0.75 / closer; /* as far as that */
    for (int k = 0; k < 2; ++k) out[k] = a[k] + b[2] * (a[k] - b[k]) * t / (a[2] - closer * t);
}

/* Eases a correction: whole when small, never more than a few pixels. */
static void set_offset(PredMotion* m, int c, double dx, double dy) {
    const double most = 24.0 * 16.0, far = hypot(dx, dy), k = far > most ? most / far : 1.0;
    m->off_x[c] = (float)(dx * k);
    m->off_y[c] = (float)(dy * k);
}

/* Where each corner was last shown, against where it really is now. */
static int root_of(int* parent, int i) {
    while (parent[i] != i) i = parent[i] = parent[parent[i]];
    return i;
}

typedef struct {
    double now, then;     /* its edges, squared, as they are and a step on */
    double here[3], was[3];
    int corners;
} Part;

/* Wheels that spin fast go along with the car without turning. */
static void calm_spinning(Finder* f) {
    int* parent = (int*)malloc((size_t)f->nc * sizeof *parent);
    Part* parts = (Part*)calloc((size_t)f->nc, sizeof *parts);
    if (parent && parts) {
        for (int i = 0; i < f->nc; ++i) parent[i] = i;
        for (int k = 1; k < f->corner_count; ++k)
            if (f->corners[k].place == f->corners[k - 1].place) parent[root_of(parent, f->corners[k].shape)] = root_of(parent, f->corners[k - 1].shape);
        for (int i = 0; i < f->nc; ++i) {
            const PredShape* s = &f->cur[i];
            const PredMotion* m = &f->out[i];
            if (!all_in_space(f, i)) continue;
            double size, size_was;
            edges(s, m, &size, &size_was);
            if (size >= size_was * MISFIT || size_was >= size * MISFIT) continue;
            Part* p = &parts[root_of(parent, i)];
            double a[3][3], b[3][3];
            for (int c = 0; c < 3; ++c) {
                upright(s->v[c].exact_x, s->v[c].exact_y, s->v[c].depth, a[c]);
                upright(m->x[c], m->y[c], m->z[c], b[c]);
                for (int k = 0; k < 3; ++k) {
                    p->here[k] += a[c][k];
                    p->was[k] += b[c][k];
                }
                ++p->corners;
            }
            for (int c = 0; c < 3; ++c)
                for (int k = 0; k < 3; ++k) {
                    const int d = (c + 1) % 3;
                    const double now = a[d][k] - a[c][k], was = b[d][k] - b[c][k];
                    p->now += now * now;
                    p->then += (2 * now - was) * (2 * now - was);
                }
        }
        for (int i = 0; i < f->nc; ++i) {
            const PredShape* s = &f->cur[i];
            const Part* p = &parts[root_of(parent, i)];
            if (!f->pointed[i] || !p->corners || p->then <= TURN_STRETCH * p->now) continue;
            for (int c = 0; c < corner_count(s->kind); ++c) {
                double a[3];
                upright(s->v[c].exact_x, s->v[c].exact_y, s->v[c].depth, a);
                for (int k = 0; k < 3; ++k) a[k] += (p->was[k] - p->here[k]) / p->corners;
                if (a[2] > 1.0) set_space(&f->out[i], c, a[0] * 300.0 / a[2] + 160.0, a[1] * 300.0 / a[2] + 120.0, a[2], s->v[c].depth);
            }
        }
    }
    free(parent);
    free(parts);
}

/* Pieces of something flat, such as a dial, that meet at a pixel go the same
   way: the way most of them do. */
static void join_flat(Finder* f) {
    int n = 0;
    for (int i = 0; i < f->nc; ++i) {
        if (f->pointed[i] || f->partly[i] || f->cur[i].kind != PRED_TRI) continue;
        for (int c = 0; c < 3; ++c) {
            const Corner one = {pixel_of(&f->cur[i].v[c]), i, (uint8_t)c};
            f->places[n++] = one;
        }
    }
    qsort(f->places, (size_t)n, sizeof *f->places, by_place);
    for (int i = 0, end; i < n; i = end) {
        for (end = i + 1; end < n && f->places[end].place == f->places[i].place; ++end) {}
        int best = i, votes = 0;
        for (int k = i; k < end && end > i + 1; ++k) {
            const PredMotion* a = &f->out[f->places[k].shape];
            const int c = f->places[k].corner;
            int same = 0;
            for (int o = i; o < end; ++o) {
                const PredMotion* b = &f->out[f->places[o].shape];
                const int d = f->places[o].corner;
                same += a->how[c] == b->how[d] && (a->how[c] == MOTION_NONE || (a->x[c] == b->x[d] && a->y[c] == b->y[d]));
            }
            if (same > votes) votes = same, best = k;
        }
        const PredMotion from = f->out[f->places[best].shape];
        const int fc = f->places[best].corner;
        for (int k = i; k < end; ++k) {
            PredMotion* m = &f->out[f->places[k].shape];
            const int c = f->places[k].corner;
            m->how[c] = from.how[fc];
            m->x[c] = from.x[fc];
            m->y[c] = from.y[fc];
            m->off_x[c] = from.off_x[fc];
            m->off_y[c] = from.off_y[fc];
        }
    }
}

static void find_offsets(Finder* f) {
    if (f->shown < 0.0f || !f->before->motion) return;
    for (int i = 0; i < f->nc; ++i) {
        const PredShape* s = &f->cur[i];
        PredMotion* m = &f->out[i];
        if (s->kind == PRED_FILL) continue;
        if (m->match >= 0) { /* its counterpart, drawn as it was then */
            const PredShape* p = &f->prev[m->match];
            PredShape seen;
            motion_move(p, &f->before->motion[m->match], f->shown, &seen);
            if (s->kind == PRED_RECT) {
                if (hypot(s->x - p->x, s->y - p->y) <= PRED_MAX_STEP_PX) set_offset(m, 0, (seen.x - s->x) * 16.0, (seen.y - s->y) * 16.0);
                continue;
            }
            for (int c = 0; c < corner_count(s->kind); ++c) {
                const GpuVertex* was = &p->v[c];
                /* Unless the others it is joined to say it was elsewhere. */
                if ((m->how[c] == MOTION_NONE && s->v[c].point) || hypot(was->exact_x - m->x[c], was->exact_y - m->y[c]) > 16.0) continue;
                if (at_limit(was) || at_limit(&s->v[c]))
                    set_offset(m, c, seen.v[c].x - s->v[c].x, seen.v[c].y - s->v[c].y);
                else
                    set_offset(m, c, was->exact_x + seen.v[c].x - was->x - s->v[c].exact_x, was->exact_y + seen.v[c].y - was->y - s->v[c].exact_y);
                m->sure[c] = 2;
            }
            continue;
        }
        for (int c = 0; c < corner_count(s->kind); ++c) {
            /* New, and it moves as the scenery does: so did what it was behind. */
            if (m->how[c] != MOTION_SPACE || !s->v[c].point || !f->camera.ok || !f->before->camera.ok) continue;
            const double a[3] = {m->x[c] / 16.0, m->y[c] / 16.0, m->z[c]};
            double e[3], b[3], where[2];
            if (!earlier(&f->camera, &s->v[c], e) || hypot(e[0] - a[0], e[1] - a[1]) > 1.0) continue;
            GpuVertex v = s->v[c];
            v.exact_x = m->x[c];
            v.exact_y = m->y[c];
            v.depth = m->z[c];
            if (!earlier(&f->before->camera, &v, b)) continue;
            onward(a, b, f->shown, where);
            set_offset(m, c, where[0] * 16.0 - s->v[c].exact_x, where[1] * 16.0 - s->v[c].exact_y);
            m->sure[c] = 1;
        }
    }
}

void motion_find(const PredFrame* before, const PredShape* cur, int nc, float shown, PredMotion* out, PredCamera* camera) {
    const PredShape* prev = before->shapes;
    const int np = before->count;
    memset(camera, 0, sizeof *camera);
    memset(out, 0, (size_t)(nc > 0 ? nc : 0) * sizeof *out);
    for (int i = 0; i < nc; ++i) out[i].match = -1;
    if (np <= 0 || nc <= 0) return;
    Finder f;
    memset(&f, 0, sizeof f);
    f.prev = prev;
    f.cur = cur;
    f.np = np;
    f.nc = nc;
    f.out = out;
    f.before = before;
    f.shown = shown > 1.0f ? 1.0f : shown;
    f.keyed = (Keyed*)malloc((size_t)np * sizeof *f.keyed);
    f.used = (unsigned char*)calloc((size_t)np, 1);
    f.key = (uint32_t*)malloc((size_t)nc * sizeof *f.key);
    f.pointed = (unsigned char*)malloc((size_t)nc);
    f.corners = (Corner*)malloc((size_t)nc * 3 * sizeof *f.corners);
    f.partly = (unsigned char*)malloc((size_t)nc);
    f.places = (Corner*)malloc((size_t)nc * 3 * sizeof *f.places);
    if (f.keyed && f.used && f.key && f.pointed && f.corners && f.partly && f.places) {
        int split = 0;
        for (int i = 0; i < nc; ++i) {
            f.pointed[i] = (unsigned char)all_points(&cur[i]);
            f.partly[i] = (unsigned char)partly_points(&cur[i]);
            split |= f.partly[i];
        }
        sort_keys(&f, 1);
        camera_from_sure_ones(&f);
        /* The clear cases first, so that a doubtful one doesn't take theirs. */
        static const double limits[] = {2.0, 16.0, 40.0};
        for (int pass = 0; pass < 3; ++pass)
            for (int i = 0; i < nc; ++i) {
                if (out[i].match >= 0) continue;
                const int k = nearest(&f, i, 1, f.pointed[i] ? limits[pass] : f.partly[i] ? fmin(limits[pass], 16.0) : fmin(limits[pass], PRED_MAX_STEP_PX));
                if (k >= 0) take(&f, i, k);
            }
        /* A model that bends has new points in every frame: by its look, near by. */
        sort_keys(&f, 0);
        for (int i = 0; i < nc; ++i) {
            if (out[i].match >= 0) continue;
            const int k = nearest(&f, i, 0, 16.0);
            if (k >= 0) take(&f, i, k);
        }
        for (int i = 0; i < nc; ++i) {
            PredMotion* m = &out[i];
            if (m->match < 0) continue;
            const PredShape* p = &prev[m->match];
            const int still = strays(&f, i);
            if (cur[i].kind == PRED_RECT || cur[i].kind == PRED_FILL) {
                m->x[0] = p->x * 16;
                m->y[0] = p->y * 16;
                m->how[0] = still ? MOTION_NONE : MOTION_SCREEN;
                continue;
            }
            for (int c = 0; c < corner_count(cur[i].kind); ++c) {
                if (is_ground(&cur[i].v[c]) && f.camera.ok) continue; /* the camera says it best */
                m->x[c] = p->v[c].exact_x;
                m->y[c] = p->v[c].exact_y;
                m->z[c] = p->v[c].depth;
                m->z_now[c] = cur[i].v[c].depth;
                m->how[c] = still ? MOTION_NONE : p->v[c].point && cur[i].v[c].point ? MOTION_SPACE : MOTION_SCREEN;
                /* Where a corner without a point was drawn may be a stand-in. */
                if (m->how[c] == MOTION_SCREEN && cur[i].v[c].point) m->how[c] = MOTION_NONE;
                if (m->how[c] == MOTION_SCREEN && f.partly[i] && hypot(cur[i].v[c].exact_x - m->x[c], cur[i].v[c].exact_y - m->y[c]) > PRED_MAX_STEP_PX * 16.0) m->how[c] = MOTION_NONE;
            }
        }
        drop_misfits(&f);
        sort_corners(&f);
        share_corners(&f);
        for (int round = 0; round < 4 && find_joined(&f); ++round) share_corners(&f);
        if (drop_misfits(&f)) share_corners(&f);
        fill_in(&f);
        calm_spinning(&f);
        if (split) {
            sort_places(&f);
            borrow(&f);
        }
        find_offsets(&f);
        share_corners(&f); /* the offsets, and what was filled in */
        if (split) borrow(&f);
        join_flat(&f);
        *camera = f.camera;
    }
    free(f.keyed);
    free(f.used);
    free(f.key);
    free(f.pointed);
    free(f.corners);
    free(f.partly);
    free(f.places);
}

/* ---- moving on ---------------------------------------------------------- */

/* Where a coordinate that is really at `exact` and drawn at `shown` is drawn
   once it has got to `to`. */
static int32_t drawn_at(int32_t shown, int32_t exact, double to) {
    if (exact - shown > 32) return (int32_t)lrint(fmin(to, shown));
    if (shown - exact > 32) return (int32_t)lrint(fmax(to, shown));
    return shown + (int32_t)lrint(to - exact);
}

void motion_move(const PredShape* cur, const PredMotion* m, float t, PredShape* out) {
    *out = *cur;
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    const float left = 1.0f - t;
    const int limit = PRED_MAX_STEP_PX * 16;
    if (cur->kind == PRED_RECT) {
        const int dx = cur->x * 16 - m->x[0], dy = cur->y * 16 - m->y[0];
        if (!m->how[0] || abs(dx) > limit || abs(dy) > limit) return;
        out->x = cur->x + (int)lrintf(((float)dx * t + m->off_x[0] * left) / 16.0f);
        out->y = cur->y + (int)lrintf(((float)dy * t + m->off_y[0] * left) / 16.0f);
        return;
    }
    const int n = corner_count(cur->kind);
    /* A shape without depth that got far in one step jumped: it stays. */
    int in_space = 0;
    for (int c = 0; c < n; ++c) in_space |= m->how[c] == MOTION_SPACE;
    for (int c = 0; c < n && !in_space; ++c)
        if (m->how[c] == MOTION_SCREEN && (abs(cur->v[c].exact_x - m->x[c]) > limit || abs(cur->v[c].exact_y - m->y[c]) > limit)) return;
    for (int c = 0; c < n; ++c) {
        const GpuVertex* v = &cur->v[c];
        if (m->how[c] == MOTION_NONE) continue;
        double dx = (double)(v->exact_x - m->x[c]) * t, dy = (double)(v->exact_y - m->y[c]) * t;
        if (m->how[c] == MOTION_SPACE) {
            const double a[3] = {v->exact_x / 16.0, v->exact_y / 16.0, m->z_now[c]}, b[3] = {m->x[c] / 16.0, m->y[c] / 16.0, m->z[c]};
            double to[2];
            onward(a, b, t, to);
            dx = to[0] * 16.0 - v->exact_x;
            dy = to[1] * 16.0 - v->exact_y;
        }
        out->v[c].x = drawn_at(v->x, v->exact_x, v->exact_x + dx + m->off_x[c] * left);
        out->v[c].y = drawn_at(v->y, v->exact_y, v->exact_y + dy + m->off_y[c] * left);
    }
}
