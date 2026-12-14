/* Where the picture goes in the window. */
#include "window.h"

WindowRect window_fit_aspect(int win_w, int win_h, int aw, int ah) {
    if (win_w < 1) win_w = 1;
    if (win_h < 1) win_h = 1;
    WindowRect r;
    /* Width-limited when the window is taller than the picture's shape. */
    if ((long)win_w * ah <= (long)win_h * aw) {
        r.w = win_w;
        r.h = (int)((long)win_w * ah / aw);
    } else {
        r.h = win_h;
        r.w = (int)((long)win_h * aw / ah);
    }
    if (r.w < 1) r.w = 1;
    if (r.h < 1) r.h = 1;
    r.x = (win_w - r.w) / 2;
    r.y = (win_h - r.h) / 2;
    return r;
}

WindowRect window_fit(int win_w, int win_h) { return window_fit_aspect(win_w, win_h, 4, 3); }
