#pragma once
// Animations at the refresh rate of the screen, not at a fixed 60 fps: a window draws its next frame once the compositor says the
// last one was shown (wl_surface.frame), so a 180 Hz screen gets 180 frames a second and a 60 Hz one 60. The callback wakes the loop
// before its usual 16 ms animation timer, which stays as the fallback (60 fps when no callback comes). A hidden window gets no
// callbacks, so it stops drawing until it shows again.

#include <wayland-client.h>

#include <algorithm>
#include <chrono>
#include <cmath>

namespace framepace {

struct Pacer {
    wl_callback* cb = nullptr;

    bool waiting() const { return cb != nullptr; }  // a frame is on its way: drawing again now would be thrown away
    // Asks for the callback of the frame about to be committed. Call it before wl_surface_commit (hidpi::present commits).
    void request(wl_surface* surface) {
        if (cb || !surface) return;
        cb = wl_surface_frame(surface);
        if (cb) wl_callback_add_listener(cb, &kListener, this);
    }
    void reset() {  // (before the surface goes; no destructor: a global one would run after the display is gone)
        if (cb) wl_callback_destroy(cb);
        cb = nullptr;
    }

private:
    static void done(void* data, wl_callback* callback, uint32_t) {
        auto* self = static_cast<Pacer*>(data);
        wl_callback_destroy(callback);
        if (self->cb == callback) self->cb = nullptr;
    }
    static constexpr wl_callback_listener kListener = {done};
};

// Easing written per frame (`x += (to - x) * k`, tuned at 60 fps) made the same speed at any frame rate: dt() is the time since the
// last call, share() the part of the way to go in that time.
struct Ease {
    std::chrono::steady_clock::time_point last{};
    double dt() {
        const auto now = std::chrono::steady_clock::now();
        const double d = last == std::chrono::steady_clock::time_point{} ? 1.0 / 60 : std::chrono::duration<double>(now - last).count();
        last = now;
        return d > 0.05 ? 1.0 / 60 : d;  // (after a rest the first step is one 60 fps frame, not a jump)
    }
    static double share(double k60, double dt) { return 1 - std::pow(1 - k60, dt * 60); }
};

}  // namespace framepace
