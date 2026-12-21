#include "pacer.h"

uint64_t pacer_wait_ns(FramePacer* p, uint64_t now_ns, uint64_t period_ns) {
    if (p->next_ns == 0 || (now_ns > p->next_ns && now_ns - p->next_ns > 4 * period_ns)) {
        p->next_ns = now_ns + period_ns;
        return 0;
    }
    uint64_t wait = now_ns < p->next_ns ? p->next_ns - now_ns : 0;
    p->next_ns += period_ns;
    return wait;
}

uint64_t pacer_late_input_wait_ns(const FramePacer* p, uint64_t now_ns, uint64_t work_ns, uint64_t margin_ns) {
    if (p->next_ns == 0 || now_ns >= p->next_ns) return 0;
    const uint64_t left = p->next_ns - now_ns;
    const uint64_t need = work_ns + margin_ns;
    return left > need ? left - need : 0;
}

void work_add(WorkEstimate* e, uint64_t ns) {
    e->ns[e->next] = ns;
    e->next = (e->next + 1) % WORK_SAMPLES;
    if (e->count < WORK_SAMPLES) ++e->count;
}

uint64_t work_estimate_ns(const WorkEstimate* e) {
    uint64_t most = 0;
    for (int i = 0; i < e->count; ++i)
        if (e->ns[i] > most) most = e->ns[i];
    return most;
}
