/* GTE commands: fixed-point arithmetic with the chip's saturation and FLAG
   rules. Notation follows the hardware documentation: MAC0-3 accumulators,
   IR0-3 16-bit results, sf = shift by 12, lm = clamp IR at zero. */
#include <math.h>

#include "gte_internal.h"

/* Widescreen: screen x narrowed by 3/4, so a 4:3 picture shown at 16:9
   keeps its proportions and shows more to the sides. */
static int s_widescreen;
void gte_set_widescreen(int on) { s_widescreen = on != 0; }
static int s_squash;
void gte_set_split_squash(int mode) { s_squash = mode == 1 || mode == 2 ? mode : 0; }

/* ---- register views --------------------------------------------------- */

static int16_t lo16(uint32_t v) { return (int16_t)(uint16_t)v; }
static int16_t hi16(uint32_t v) { return (int16_t)(uint16_t)(v >> 16); }

/* Element (row, col) of the 3x3 matrix whose first control register is base
   (RT = 0, LLM = 8, LCM = 16); five registers, two halves each. */
static int16_t mat(const Gte* g, int base, int row, int col) {
    int k = row * 3 + col;
    uint32_t v = g->ctrl[base + k / 2];
    return (k & 1) ? hi16(v) : lo16(v);
}

static int16_t vx(const Gte* g, int n, int axis) {
    if (axis < 2) return axis ? hi16(g->data[2 * n]) : lo16(g->data[2 * n]);
    return lo16(g->data[2 * n + 1]);
}

static int16_t ir(const Gte* g, int i) { return lo16(g->data[8 + i]); } /* IR0-3 */
static uint8_t rgbc(const Gte* g, int i) { return (uint8_t)(g->data[6] >> (8 * i)); }

/* ---- one command's state ---------------------------------------------- */

typedef struct {
    Gte* g;
    uint32_t flag;
    int shift; /* 12 when sf is set */
    int lm;
} Op;

/* MAC1-3 intermediate results are 44-bit: flag overflow, keep the low 44 bits. */
static int64_t mac_check(Op* o, int i, int64_t v) {
    if (v > 0x7FFFFFFFFFFLL) o->flag |= 1u << (31 - i);
    else if (v < -0x80000000000LL) o->flag |= 1u << (28 - i);
    return (int64_t)((uint64_t)v << 20) >> 20;
}

static void set_mac(Op* o, int i, int64_t v) {
    v = mac_check(o, i, v);
    o->g->data[24 + i] = (uint32_t)(int32_t)(v >> o->shift);
}

static int32_t mac(const Op* o, int i) { return (int32_t)o->g->data[24 + i]; }

static int64_t mac0_check(Op* o, int64_t v) {
    if (v > 0x7FFFFFFFLL) o->flag |= 1u << 16;
    else if (v < -0x80000000LL) o->flag |= 1u << 15;
    return v;
}

static int32_t clamp_ir(Op* o, int i, int64_t v, int lm) {
    int32_t lo = lm ? 0 : -0x8000;
    if (v < lo) {
        o->flag |= 1u << (25 - i);
        return lo;
    }
    if (v > 0x7FFF) {
        o->flag |= 1u << (25 - i);
        return 0x7FFF;
    }
    return (int32_t)v;
}

static void set_ir(Op* o, int i, int64_t v, int lm) { o->g->data[8 + i] = (uint32_t)clamp_ir(o, i, v, lm); }

/* IR1-3 from MAC1-3 with the command's lm. */
static void ir_from_mac(Op* o) {
    for (int i = 1; i <= 3; ++i) set_ir(o, i, mac(o, i), o->lm);
}

static void set_ir0(Op* o, int64_t v) {
    if (v < 0) {
        o->flag |= 1u << 12;
        v = 0;
    } else if (v > 0x1000) {
        o->flag |= 1u << 12;
        v = 0x1000;
    }
    o->g->data[8] = (uint32_t)v;
}

static uint32_t clamp_colour(Op* o, int i, int32_t v) {
    if (v < 0) {
        o->flag |= 1u << (22 - i);
        return 0;
    }
    if (v > 0xFF) {
        o->flag |= 1u << (22 - i);
        return 0xFF;
    }
    return (uint32_t)v;
}

/* Colour FIFO push of MAC1-3 / 16 with RGBC's code byte. */
static void push_colour(Op* o) {
    Gte* g = o->g;
    uint32_t c = clamp_colour(o, 1, mac(o, 1) >> 4) | clamp_colour(o, 2, mac(o, 2) >> 4) << 8 |
                 clamp_colour(o, 3, mac(o, 3) >> 4) << 16 | (g->data[6] & 0xFF000000u);
    g->data[20] = g->data[21];
    g->data[21] = g->data[22];
    g->data[22] = c;
}

static void push_sz(Op* o, int64_t v) {
    Gte* g = o->g;
    if (v < 0) {
        o->flag |= 1u << 18;
        v = 0;
    } else if (v > 0xFFFF) {
        o->flag |= 1u << 18;
        v = 0xFFFF;
    }
    g->data[16] = g->data[17];
    g->data[17] = g->data[18];
    g->data[18] = g->data[19];
    g->data[19] = (uint32_t)v;
}

static int32_t clamp_sxy(Op* o, int bit, int64_t v) {
    if (v < -0x400) {
        o->flag |= 1u << bit;
        return -0x400;
    }
    if (v > 0x3FF) {
        o->flag |= 1u << bit;
        return 0x3FF;
    }
    return (int32_t)v;
}

/* ---- division --------------------------------------------------------- */

static uint8_t unr_table[0x101];
static int unr_ready;

static void build_unr(void) {
    for (int i = 0; i <= 0x100; ++i) {
        int v = ((0x40000 / (i + 0x100)) + 1) / 2 - 0x101;
        unr_table[i] = (uint8_t)(v < 0 ? 0 : v);
    }
    unr_ready = 1;
}

/* What IR1 and IR2 can hold of an unshifted sum. */
static double at_most(int64_t raw) {
    const double most = 32767.0 * 4096.0;
    return (double)raw > most ? most : (double)raw < -most ? -most : (double)raw;
}

/* H / SZ3 as 1.16 fixed point, the way the chip approximates it. */
static uint32_t divide(Op* o, uint32_t h, uint32_t sz3) {
    if (h >= sz3 * 2) {
        o->flag |= 1u << 17;
        return 0x1FFFF;
    }
    if (!unr_ready) build_unr();
    int z = 0;
    while (z < 16 && !(sz3 & (0x8000u >> z))) ++z;
    uint64_t n = (uint64_t)h << z;
    uint32_t d = sz3 << z;
    uint32_t u = unr_table[(d - 0x7FC0) >> 7] + 0x101u;
    d = (uint32_t)((0x2000080u - (uint64_t)d * u) >> 8);
    d = (uint32_t)((0x0000080u + (uint64_t)d * u) >> 8);
    uint64_t q = (n * d + 0x8000u) >> 16;
    return q > 0x1FFFF ? 0x1FFFF : (uint32_t)q;
}

/* ---- shared steps ----------------------------------------------------- */

/* MAC1-3 = (t << 12 + M * v) >> shift, each sum checked as it builds up;
   the unshifted results go to raw[]. */
static void mat_vec(Op* o, int base, const int64_t t[3], const int16_t v[3], int64_t raw[3]) {
    for (int i = 0; i < 3; ++i) {
        int64_t acc = mac_check(o, i + 1, t[i] * 0x1000);
        for (int j = 0; j < 3; ++j) acc = mac_check(o, i + 1, acc + (int64_t)mat(o->g, base, i, j) * v[j]);
        set_mac(o, i + 1, acc);
        if (raw) raw[i] = acc;
    }
}

static void vertex(const Gte* g, int n, int16_t v[3]) {
    for (int a = 0; a < 3; ++a) v[a] = vx(g, n, a);
}

static void ir_vec(const Gte* g, int16_t v[3]) {
    for (int i = 0; i < 3; ++i) v[i] = ir(g, i + 1);
}

static void ctrl_vec(const Gte* g, int first, int64_t t[3]) {
    for (int i = 0; i < 3; ++i) t[i] = (int32_t)g->ctrl[first + i];
}

/* Perspective transform of vertex n: SZ, SXY and IR0 pushes. */
static void rtp(Op* o, int n) {
    Gte* g = o->g;
    int64_t t[3], raw[3];
    int16_t v[3];
    ctrl_vec(g, 5, t);
    vertex(g, n, v);
    mat_vec(o, 0, t, v, raw);
    set_ir(o, 1, mac(o, 1), o->lm);
    set_ir(o, 2, mac(o, 2), o->lm);
    /* IR3's flag is judged on MAC3 >> 12 whatever sf says. */
    int64_t z = raw[2] >> 12;
    if (z < -0x8000 || z > 0x7FFF) o->flag |= 1u << 22;
    int32_t m3 = mac(o, 3), lo = o->lm ? 0 : -0x8000;
    g->data[11] = (uint32_t)(m3 < lo ? lo : m3 > 0x7FFF ? 0x7FFF : m3);
    push_sz(o, z);
    int64_t q = divide(o, g->ctrl[26] & 0xFFFF, g->data[19]);
    int64_t qx = q * ir(g, 1);
    if (s_widescreen) qx = qx * 3 / 4;
    int64_t qy = q * ir(g, 2);
    if (s_squash == 2) qx /= 2;
    if (s_squash == 1) qy /= 2;
    int64_t sx = mac0_check(o, qx + (int32_t)g->ctrl[24]);
    int64_t sy = mac0_check(o, qy + (int32_t)g->ctrl[25]);
    uint32_t flag_before = o->flag;
    int32_t rx = clamp_sxy(o, 14, sx >> 16), ry = clamp_sxy(o, 13, sy >> 16);
    g->data[12] = g->data[13];
    g->data[13] = g->data[14];
    g->data[14] = (uint32_t)(uint16_t)rx | (uint32_t)(uint16_t)ry << 16;
    /* The same projection without rounding: the unshifted sums are view-space
       x, y, z times 0x1000 whatever sf is. Kept only where the rounded result
       is on the screen as it says (no saturation). */
    int ok = flag_before == o->flag && (g->ctrl[26] & 0xFFFF);
    int32_t px = 0, py = 0;
    uint32_t point = 0;
    float depth = 0.0f;
    if (g->ctrl[26] & 0xFFFF) {
        /* Nothing is projected from nearer than half of H, however near or
           behind the eye it is: there the chip's division gives its most. A
           game that has the camera that close is built around how that looks. */
        const double h = (double)(g->ctrl[26] & 0xFFFF), least = h * 4096.0 * 65536.0 / 131071.0;
        const double z = (double)raw[2] < least ? least : (double)raw[2] > 65535.0 * 4096.0 ? 65535.0 * 4096.0 : (double)raw[2];
        depth = (float)(z / 4096.0);
        double fx = (int32_t)g->ctrl[24] / 65536.0 +
                    at_most(raw[0]) * h / z * (s_widescreen ? 0.75 : 1.0) * (s_squash == 2 ? 0.5 : 1.0);
        double fy = (int32_t)g->ctrl[25] / 65536.0 + at_most(raw[1]) * h / z * (s_squash == 1 ? 0.5 : 1.0);
        /* The chip cuts x, y and z to whole numbers first, which close to the
           eye is worth pixels. Anything beyond that isn't this point. */
        const double cut = 1.5 + h * 4096.0 / z, by_z = 4096.0 / z;
        const double off_x = cut + fabs(fx - (int32_t)g->ctrl[24] / 65536.0) * by_z, off_y = cut + fabs(fy - (int32_t)g->ctrl[25] / 65536.0) * by_z;
        const int here = (fabs(fx - rx) < off_x || (rx == -1024 && fx < rx) || (rx == 1023 && fx > rx)) &&
                         (fabs(fy - ry) < off_y || (ry == -1024 && fy < ry) || (ry == 1023 && fy > ry));
        ok = ok && here;
        if (here) {
            px = (int32_t)floor(fx * 16.0 + 0.5);
            py = (int32_t)floor(fy * 16.0 + 0.5);
            /* Never 0, which stands for no point. */
            point = (((uint32_t)(uint16_t)v[0] * 73856093u) ^ ((uint32_t)(uint16_t)v[1] * 19349663u) ^ ((uint32_t)(uint16_t)v[2] * 83492791u)) | 0x80000000u;
        }
    }
    gte_precise_push(g, ok, px, py, point, depth);
    int64_t dq = mac0_check(o, q * lo16(g->ctrl[27]) + (int32_t)g->ctrl[28]);
    g->data[24] = (uint32_t)(int32_t)dq;
    set_ir0(o, dq >> 12);
}

/* Depth cue: MAC = raw + (FC << 12 - raw) * IR0, then shift, IR, colour push. */
static void depth_cue(Op* o, const int64_t raw[3]) {
    Gte* g = o->g;
    int16_t ir0 = ir(g, 0);
    for (int i = 0; i < 3; ++i) {
        int64_t d = mac_check(o, i + 1, (int64_t)(int32_t)g->ctrl[21 + i] * 0x1000 - raw[i]);
        int32_t f = clamp_ir(o, i + 1, d >> o->shift, 0);
        set_mac(o, i + 1, (int64_t)f * ir0 + raw[i]);
    }
    ir_from_mac(o);
    push_colour(o);
}

/* MAC = colour * IR << 4 (unshifted values to raw). */
static void colour_times_ir(Op* o, const uint8_t c[3], int64_t raw[3]) {
    for (int i = 0; i < 3; ++i) {
        raw[i] = mac_check(o, i + 1, ((int64_t)c[i] * ir(o->g, i + 1)) << 4);
        set_mac(o, i + 1, raw[i]);
    }
}

static void rgbc_bytes(const Gte* g, uint8_t c[3]) {
    for (int i = 0; i < 3; ++i) c[i] = rgbc(g, i);
}

/* IR = LLM * v; then IR = BK << 12 + LCM * IR. */
static void light(Op* o, const int16_t v[3]) {
    static const int64_t zero[3] = {0, 0, 0};
    int64_t bk[3];
    int16_t l[3];
    mat_vec(o, 8, zero, v, 0);
    ir_from_mac(o);
    ctrl_vec(o->g, 13, bk);
    ir_vec(o->g, l);
    mat_vec(o, 16, bk, l, 0);
    ir_from_mac(o);
}

enum { NC_PLAIN, NC_COLOUR, NC_DEPTH };

static void normal_colour(Op* o, int n, int kind) {
    int16_t v[3];
    vertex(o->g, n, v);
    light(o, v);
    if (kind == NC_PLAIN) {
        push_colour(o);
        return;
    }
    uint8_t c[3];
    int64_t raw[3];
    rgbc_bytes(o->g, c);
    colour_times_ir(o, c, raw);
    if (kind == NC_DEPTH) {
        depth_cue(o, raw);
        return;
    }
    ir_from_mac(o);
    push_colour(o);
}

/* ---- MVMVA ------------------------------------------------------------ */

static void mvmva(Op* o, uint32_t ins) {
    Gte* g = o->g;
    int mx = (ins >> 17) & 3, vsel = (ins >> 15) & 3, cv = (ins >> 13) & 3;
    int16_t v[3];
    if (vsel == 3) ir_vec(g, v);
    else vertex(g, vsel, v);
    int16_t m[3][3];
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) m[i][j] = mx == 3 ? 0 : mat(g, mx * 8, i, j);
    if (mx == 3) {
        /* Not a real matrix: the documented values the chip produces. */
        int16_t r = (int16_t)(rgbc(g, 0) << 4);
        m[0][0] = (int16_t)-r;
        m[0][1] = r;
        m[0][2] = ir(g, 0);
        for (int j = 0; j < 3; ++j) {
            m[1][j] = mat(g, 0, 0, 2);
            m[2][j] = mat(g, 0, 1, 1);
        }
    }
    int64_t t[3] = {0, 0, 0};
    if (cv == 0) ctrl_vec(g, 5, t);
    if (cv == 1) ctrl_vec(g, 13, t);
    if (cv == 2) ctrl_vec(g, 21, t);
    for (int i = 0; i < 3; ++i) {
        int64_t acc;
        if (cv == 2) {
            /* Far colour as translation is broken in the chip: the first
               column only sets flags, the result is the other two columns. */
            int64_t first = mac_check(o, i + 1, t[i] * 0x1000 + (int64_t)m[i][0] * v[0]);
            clamp_ir(o, i + 1, first >> o->shift, 0);
            acc = mac_check(o, i + 1, (int64_t)m[i][1] * v[1]);
            acc = mac_check(o, i + 1, acc + (int64_t)m[i][2] * v[2]);
        } else {
            acc = mac_check(o, i + 1, t[i] * 0x1000);
            for (int j = 0; j < 3; ++j) acc = mac_check(o, i + 1, acc + (int64_t)m[i][j] * v[j]);
        }
        set_mac(o, i + 1, acc);
    }
    ir_from_mac(o);
}

/* ---- dispatch --------------------------------------------------------- */

void gte_command(Gte* g, uint32_t ins) {
    Op o = {g, 0, (ins & (1u << 19)) ? 12 : 0, (ins >> 10) & 1};
    int64_t raw[3];
    uint8_t c[3];
    int16_t v[3];
    switch (ins & 0x3F) {
    case 0x01: /* RTPS */
        rtp(&o, 0);
        break;
    case 0x30: /* RTPT */
        rtp(&o, 0);
        rtp(&o, 1);
        rtp(&o, 2);
        break;
    case 0x06: { /* NCLIP */
        int64_t x0 = lo16(g->data[12]), y0 = hi16(g->data[12]);
        int64_t x1 = lo16(g->data[13]), y1 = hi16(g->data[13]);
        int64_t x2 = lo16(g->data[14]), y2 = hi16(g->data[14]);
        int64_t m = mac0_check(&o, x0 * y1 + x1 * y2 + x2 * y0 - x0 * y2 - x1 * y0 - x2 * y1);
        g->data[24] = (uint32_t)(int32_t)m;
        break;
    }
    case 0x2D: /* AVSZ3 */
    case 0x2E: { /* AVSZ4 */
        int four = (ins & 0x3F) == 0x2E;
        int64_t sum = (int64_t)(g->data[17] & 0xFFFF) + (g->data[18] & 0xFFFF) + (g->data[19] & 0xFFFF);
        if (four) sum += g->data[16] & 0xFFFF;
        int64_t m = mac0_check(&o, (int64_t)lo16(g->ctrl[four ? 30 : 29]) * sum);
        g->data[24] = (uint32_t)(int32_t)m;
        int64_t otz = m >> 12;
        if (otz < 0) {
            o.flag |= 1u << 18;
            otz = 0;
        } else if (otz > 0xFFFF) {
            o.flag |= 1u << 18;
            otz = 0xFFFF;
        }
        g->data[7] = (uint32_t)otz;
        break;
    }
    case 0x12: /* MVMVA */
        mvmva(&o, ins);
        break;
    case 0x28: /* SQR */
        for (int i = 1; i <= 3; ++i) set_mac(&o, i, (int64_t)ir(g, i) * ir(g, i));
        ir_from_mac(&o);
        break;
    case 0x0C: { /* OP: cross product of the rotation diagonal and IR */
        int64_t d1 = mat(g, 0, 0, 0), d2 = mat(g, 0, 1, 1), d3 = mat(g, 0, 2, 2);
        int64_t i1 = ir(g, 1), i2 = ir(g, 2), i3 = ir(g, 3);
        set_mac(&o, 1, d2 * i3 - d3 * i2);
        set_mac(&o, 2, d3 * i1 - d1 * i3);
        set_mac(&o, 3, d1 * i2 - d2 * i1);
        ir_from_mac(&o);
        break;
    }
    case 0x3D: /* GPF */
        for (int i = 1; i <= 3; ++i) set_mac(&o, i, (int64_t)ir(g, 0) * ir(g, i));
        ir_from_mac(&o);
        push_colour(&o);
        break;
    case 0x3E: /* GPL */
        for (int i = 1; i <= 3; ++i)
            set_mac(&o, i, (int64_t)mac(&o, i) * ((int64_t)1 << o.shift) + (int64_t)ir(g, 0) * ir(g, i));
        ir_from_mac(&o);
        push_colour(&o);
        break;
    case 0x1E: /* NCS */
        normal_colour(&o, 0, NC_PLAIN);
        break;
    case 0x20: /* NCT */
        for (int n = 0; n < 3; ++n) normal_colour(&o, n, NC_PLAIN);
        break;
    case 0x1B: /* NCCS */
        normal_colour(&o, 0, NC_COLOUR);
        break;
    case 0x3F: /* NCCT */
        for (int n = 0; n < 3; ++n) normal_colour(&o, n, NC_COLOUR);
        break;
    case 0x13: /* NCDS */
        normal_colour(&o, 0, NC_DEPTH);
        break;
    case 0x16: /* NCDT */
        for (int n = 0; n < 3; ++n) normal_colour(&o, n, NC_DEPTH);
        break;
    case 0x1C: /* CC */
    case 0x14: { /* CDP */
        int64_t bk[3];
        ctrl_vec(g, 13, bk);
        ir_vec(g, v);
        mat_vec(&o, 16, bk, v, 0);
        ir_from_mac(&o);
        rgbc_bytes(g, c);
        colour_times_ir(&o, c, raw);
        if ((ins & 0x3F) == 0x14) {
            depth_cue(&o, raw);
        } else {
            ir_from_mac(&o);
            push_colour(&o);
        }
        break;
    }
    case 0x29: /* DCPL */
        rgbc_bytes(g, c);
        colour_times_ir(&o, c, raw);
        depth_cue(&o, raw);
        break;
    case 0x10: /* DPCS */
        for (int i = 0; i < 3; ++i) raw[i] = (int64_t)rgbc(g, i) << 16;
        depth_cue(&o, raw);
        break;
    case 0x2A: /* DPCT: three times from the front of the colour FIFO */
        for (int n = 0; n < 3; ++n) {
            for (int i = 0; i < 3; ++i) raw[i] = (int64_t)(uint8_t)(g->data[20] >> (8 * i)) << 16;
            depth_cue(&o, raw);
        }
        break;
    case 0x11: /* INTPL */
        for (int i = 0; i < 3; ++i) raw[i] = (int64_t)ir(g, i + 1) << 12;
        depth_cue(&o, raw);
        break;
    default:
        break; /* unused command numbers do nothing */
    }
    if (o.flag & GTE_FLAG_ERRORS) o.flag |= 0x80000000u;
    g->ctrl[31] = o.flag;
}
