// One frame of a shell surface drawn through m3e::Canvas: begin() gives the canvas, present() hands the pixels to the compositor.
// The surface code does not see which backend drew them. Today there is the CPU backend (cairo into a shared-memory buffer,
// src/hidpi.h); the GPU backend (EGL/GLES, its context created only while a surface draws through it) comes in behind the same calls.
#pragma once

#include "../cairoutil.h"
#include "../hidpi.h"
#include "canvas.h"

#include <optional>

namespace m3e {

class Target {
public:
    Target() = default;
    Target(const Target&) = delete;
    Target& operator=(const Target&) = delete;
    ~Target() { abandon(); }

    // Starts a frame of `logicalW` x `logicalH` at `scale`; the canvas draws in logical units and starts transparent.
    // nullptr when no buffer could be made (nothing to present then).
    Canvas* begin(int logicalW, int logicalH, double scale, const char* name) {
        abandon();
        if (!hidpi::begin(frame_, logicalW, logicalH, scale, name)) return nullptr;
        cr_ = mkcr(frame_.surface);
        canvas_.emplace(cr_);
        return &*canvas_;
    }

    // Shows the frame on `surface` (attach, damage, viewport, commit). `release` frees the buffer once the compositor is done with it.
    bool present(wl_surface* surface, const hidpi::SurfaceScale& scale, wl_shm* shm, const wl_buffer_listener* release) {
        if (!cr_) return false;
        finishDrawing();
        wl_buffer* buffer = hidpi::buffer(frame_, shm);
        if (!buffer) return false;
        wl_buffer_add_listener(buffer, release, nullptr);
        hidpi::present(surface, buffer, frame_, scale);
        return true;
    }

    // Drops a frame that will not be shown.
    void abandon() {
        finishDrawing();
        hidpi::abandon(frame_);
    }

private:
    void finishDrawing() {
        canvas_.reset();
        if (cr_) cairo_destroy(cr_);
        cr_ = nullptr;
    }

    hidpi::Frame frame_;
    cairo_t* cr_ = nullptr;
    std::optional<CairoCanvas> canvas_;
};

}  // namespace m3e
