// A scroll position with a rubber band, for the windows that scroll (Settings, Tools): at either end the wheel stretches the content a little
// and it eases back by itself. It also tells how visible a scroll thumb should be: shown while the wheel moves, faded out soon after.
#pragma once
#include <algorithm>
#include <chrono>
#include <cmath>

struct Elastic {
    using Clock = std::chrono::steady_clock;
    double pos = 0, over = 0, max = 0;  // over: positive at the bottom end, negative at the top one
    Clock::time_point wheel{}, last = Clock::now();
    static constexpr double kLimit = 26, kPull = 0.25, kEase = 9;
    static constexpr double kThumbHold = 0.6, kThumbFade = 0.3;  // seconds: fully shown after the last wheel step, then fading out
    // Smooth wheel: pos jumps to where a wheel notch goes, and `over` first holds the way back (glide) that eases to nothing, so the
    // content slides there. Small steps (a touchpad's) follow the fingers as they are. over = band + glide; a page that zeroes over
    // drops both.
    static constexpr double kGlideFrom = 24, kGlide = 16;
    double band = 0, glide = 0;

    double off() const { return pos + over; }
    void reset() { pos = over = band = glide = 0; }
    void fit() { pos = std::clamp(pos, 0.0, max); }
    double since() const { return wheel == Clock::time_point{} ? 1e9 : std::chrono::duration<double>(Clock::now() - wheel).count(); }
    double thumbAlpha() const {
        const double s = since();
        return s < kThumbHold ? 1.0 : s < kThumbHold + kThumbFade ? 1.0 - (s - kThumbHold) / kThumbFade : 0.0;
    }
    bool busy() const { return over != 0 || since() < kThumbHold + kThumbFade + 0.05; }  // (needs frames: the band is easing or the thumb fading)

    // The wheel moved the content by d pixels.
    void by(double d) {
        if (max <= 0) return;
        sync();
        if (band == 0 && glide == 0) last = Clock::now();  // at rest the loop slept: the glide starts now, not 50 ms into the past
        wheel = Clock::now();
        if (band != 0 && (band > 0) != (d > 0)) {  // going back: the stretch is given back first
            const double s = band > 0 ? 1 : -1, back = std::min(std::fabs(band), std::fabs(d));
            band -= s * back;
            d += s * back;
        }
        const double from = pos, np = pos + d, edge = std::clamp(np, 0.0, max);
        pos = edge;
        if (np != edge) band = kLimit * std::tanh((band + (np - edge) * kPull) / kLimit);
        if (std::fabs(d) >= kGlideFrom) glide += from - pos;  // (shown where it was, sliding to pos)
        else glide = 0;  // (a touchpad: no lag behind the fingers)
        over = band + glide;
    }
    // Once per loop turn; true when something changed on screen.
    bool step() {
        const auto now = Clock::now();
        const double dt = std::min(0.05, std::chrono::duration<double>(now - last).count());
        last = now;
        sync();
        bool changed = since() < kThumbHold + kThumbFade + 0.05 && since() >= kThumbHold;  // (the thumb is fading)
        if (glide != 0) {
            glide *= std::exp(-dt * kGlide);
            if (std::fabs(glide) < 0.3) glide = 0;
            changed = true;
        }
        if (band != 0 && now - wheel >= std::chrono::milliseconds(90)) {
            band *= std::exp(-dt * kEase);
            if (std::fabs(band) < 0.3) band = 0;
            changed = true;
        }
        over = band + glide;
        return changed;
    }

private:
    void sync() {  // a page set `over` itself (0 when it changes page): start from that
        if (over != band + glide) { band = over; glide = 0; }
    }
};

// The wheel moved a page's own scroll variable v (kept in [0, max]) by d; the rubber band lives in el.
inline void elasticWheel(Elastic& el, double& v, double max, double d) {
    el.pos = v;
    el.max = max;
    el.by(d);
    v = el.pos;
}
