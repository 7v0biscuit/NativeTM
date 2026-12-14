/* Where the picture goes in the window. */
#include "window.h"

WindowRect window_fit(int win_w, int win_h) {
    if (win_w < 1) win_w = 1;
    if (win_h < 1) win_h = 1;
    WindowRect r;
    /* Width-limited when the window is taller than 4:3. */
    if ((long)win_w * 3 <= (long)win_h * 4) {
        r.w = win_w;
        r.h = (int)((long)win_w * 3 / 4);
    } else {
        r.h = win_h;
        r.w = (int)((long)win_h * 4 / 3);
    }
    if (r.w < 1) r.w = 1;
    if (r.h < 1) r.h = 1;
    r.x = (win_w - r.w) / 2;
    r.y = (win_h - r.h) / 2;
    return r;
}
