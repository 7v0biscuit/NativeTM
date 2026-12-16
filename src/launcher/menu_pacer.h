// Frame pacing for the menu.
//
// With vsync on, a plain loop reads input right after the screen refreshes,
// draws, then sits in present until the next refresh. A key pressed just
// after the read waits almost two refreshes to show. The pacer instead waits
// after each present until just before the next refresh is due, less the time
// a frame takes to draw and a small margin, so input is read as late as it
// can be and still make that refresh.
//
// It keeps itself honest: if present stops waiting for the refresh (vsync off,
// or a driver that queues frames freely) it switches itself off, and each
// missed refresh widens the margin.
#pragma once

#include <algorithm>
#include <cstdint>

namespace nativetm::launcher {

class MenuPacer {
public:
    explicit MenuPacer(double refresh_hz = 60.0) { set_refresh(refresh_hz); }

    void set_refresh(double hz) {
        if (!(hz >= 24.0 && hz <= 500.0)) hz = 60.0;
        period_ = 1e9 / hz;
    }

    // Forgets the last present, as after the window was hidden.
    void reset() { have_last_ = false; }

    // How long the last frame took to draw, from reading input to present.
    void drew(uint64_t ns) {
        const double d = double(ns);
        draw_ = d > draw_ ? d : draw_ + (d - draw_) * 0.05;  // rise at once, fall slowly
    }

    // Call right after present returns. took_ns is the time spent inside it.
    void presented(uint64_t now_ns, uint64_t took_ns) {
        // Present that waits for the refresh takes a good part of a frame;
        // one that returns at once means nothing is waiting for it.
        if (double(took_ns) >= period_ * 0.2) {
            short_presents_ = 0;
            active_ = true;
        } else if (++short_presents_ >= 30) {
            active_ = false;
        }
        if (have_last_) {
            const double gap = double(now_ns - last_);
            if (waited_ && gap > period_ * 1.5) {
                margin_ = std::min(margin_ + 1.0e6, 8.0e6);  // missed one: leave more room
            } else {
                margin_ = std::max(margin_ - 0.02e6, 1.5e6);
            }
            if (gap > period_ * 0.8 && gap < period_ * 1.25) period_ += (gap - period_) * 0.02;
        }
        last_ = now_ns;
        have_last_ = true;
    }

    // How long to wait from now before reading input for the next frame.
    uint64_t wait_ns(uint64_t now_ns) {
        waited_ = false;
        if (!active_ || !have_last_) return 0;
        const double due = double(last_) + period_ - draw_ - margin_;
        const double wait = due - double(now_ns);
        if (wait <= 0.25e6) return 0;
        waited_ = true;
        return uint64_t(std::min(wait, period_));
    }

    bool active() const { return active_; }
    double period_ms() const { return period_ / 1e6; }
    double margin_ms() const { return margin_ / 1e6; }
    double draw_ms() const { return draw_ / 1e6; }

private:
    double period_ = 1e9 / 60.0;
    double draw_ = 8.0e6;
    double margin_ = 2.5e6;
    uint64_t last_ = 0;
    bool have_last_ = false;
    bool active_ = true;
    bool waited_ = false;
    int short_presents_ = 0;
};

}  // namespace nativetm::launcher
