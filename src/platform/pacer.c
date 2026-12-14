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
