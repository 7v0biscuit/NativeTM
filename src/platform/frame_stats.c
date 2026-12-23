#include "frame_stats.h"

void frame_stats_shown(FrameStats* s, uint64_t now_ns) {
    if (s->last_ns && now_ns > s->last_ns) {
        const uint64_t took = now_ns - s->last_ns, step = took / (FRAME_STATS_STEP_US * 1000ull);
        ++s->count[step < FRAME_STATS_STEPS ? step : FRAME_STATS_STEPS];
        ++s->total;
        s->sum_ns += took;
    }
    s->last_ns = now_ns;
}

double frame_stats_ms(const FrameStats* s, double percent) {
    if (!s->total) return 0;
    const double want = (double)s->total * percent / 100.0;
    uint64_t seen = 0;
    int i = 0;
    for (; i < FRAME_STATS_STEPS; ++i) {
        seen += s->count[i];
        if ((double)seen >= want) break;
    }
    return (i + 1) * FRAME_STATS_STEP_US / 1000.0;
}

double frame_stats_average_fps(const FrameStats* s) { return s->sum_ns ? (double)s->total * 1e9 / (double)s->sum_ns : 0; }

double frame_stats_low_fps(const FrameStats* s) {
    const uint64_t slowest = (s->total + 99) / 100;
    uint64_t seen = 0;
    double ms = 0;
    for (int i = FRAME_STATS_STEPS; i >= 0 && seen < slowest; --i) {
        const uint64_t n = s->count[i] < slowest - seen ? s->count[i] : slowest - seen;
        seen += n;
        ms += (double)n * (i + 0.5) * FRAME_STATS_STEP_US / 1000.0;
    }
    return ms > 0 ? (double)seen * 1000.0 / ms : 0;
}
