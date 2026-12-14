// The frames of one shell surface drawn through m3e::Canvas: begin() gives the canvas, present() hands the pixels to the compositor.
// The surface code does not see which backend drew them:
//  - Cpu: cairo into a shared-memory buffer (src/hidpi.h);
//  - Gpu: OpenGL ES into dmabufs the compositor shows (src/m3e/gpu.h), when the shell is built with EGL. A frame the GPU cannot take
//    (no free buffer yet, no device) is drawn on the CPU instead; a surface may mix both kinds of buffer.
// Frames are paced by the compositor: present() asks for a frame callback and ready() says whether the compositor wants the next
// frame yet, so a moving surface draws once per refresh of its screen, in step with it.
// A Target lives as long as its surface: release() before wl_surface_destroy gives back its GPU buffers and layers. The shared
// context stays warm while the GPU renderer is selected.
#pragma once

#include "../cairoutil.h"
#include "../hidpi.h"
#include "canvas.h"
#ifdef BLOOM_HAVE_WALLPAPER_EGL  // (the EGL and GLES dependencies of the wallpaper transitions)
#define M3E_HAVE_GPU 1
#include "gpu.h"
#endif

#include <chrono>
#include <functional>
#include <optional>

namespace m3e {

enum class Backend { Cpu, Gpu };
enum class GpuPreparation { Pending, Ready, Unavailable };

// The shell's idle hook: keeps the GPU device ready while the GPU renderer is chosen (src/m3e/gpu.h, keepWarm).
inline void idle(Backend renderer) {
#ifdef M3E_HAVE_GPU
    gpu::keepWarm(renderer == Backend::Gpu);
#else
    (void)renderer;
#endif
}

// The registry hook's part: the GPU backend needs the compositor's dmabuf global.
inline void registryGlobal(wl_registry* registry, uint32_t name, const char* interface, uint32_t version) {
#ifdef M3E_HAVE_GPU
    gpu::registryGlobal(registry, name, interface, version);
#else
    (void)registry, (void)name, (void)interface, (void)version;
#endif
}

class Target {
public:
    Target() = default;
    Target(const Target&) = delete;
    Target& operator=(const Target&) = delete;
    ~Target() { release(); }

    // Wait for the opening's first two GPU buffers without drawing temporary CPU frames.
    GpuPreparation prepareGpu(int logicalW, int logicalH, double scale) {
#ifdef M3E_HAVE_GPU
        if (gpu::dmabuf() && !gpu::device().failed) {
            const double s = scale > 0 ? scale : 1;
            if (gl_.prepareFrames(hidpi::bufferExtent(logicalW, s), hidpi::bufferExtent(logicalH, s))) return GpuPreparation::Ready;
            if (!gpu::device().failed) return GpuPreparation::Pending;
        }
#else
        (void)logicalW, (void)logicalH, (void)scale;
#endif
        return GpuPreparation::Unavailable;
    }

    // Starts a frame of `logicalW` x `logicalH` at `scale` on `surface`, drawn by `want` when it can be (the GPU falls back to the
    // CPU). The canvas draws in logical units and starts transparent. nullptr when no frame could be made.
    Canvas* begin(Backend want, int logicalW, int logicalH, double scale, const char* name) {
        abandon();
        lw_ = logicalW, lh_ = logicalH;
#ifdef M3E_HAVE_GPU
        if (want == Backend::Gpu) {
            const double s = scale > 0 ? scale : 1;
            if (gl_.beginFrame(hidpi::bufferExtent(logicalW, s), hidpi::bufferExtent(logicalH, s), s)) {
                gpuFrame_ = true;
                return &gl_;
            }
            if (gpu::device().failed) gl_.detach();
        } else {
            gl_.detach();  // (the CPU draws this surface now: the GPU state goes)
        }
#else
        (void)want;
#endif
        if (!hidpi::begin(frame_, logicalW, logicalH, scale, name)) return nullptr;
        cr_ = mkcr(frame_.surface);
        canvas_.emplace(cr_);
        return &*canvas_;
    }

    // Whether to draw the next frame now: the compositor asked for it (the frame callback of the last one came), or it has been
    // quiet for 100 ms (a hidden surface gets no callbacks; it still has to reach the end of its animation).
    bool ready() const {
        return !callback_ || std::chrono::steady_clock::now() - presentedAt_ > std::chrono::milliseconds(100);
    }

    // For a surface drawn on events (hover, typing) rather than every refresh: while the compositor has not asked for the next frame
    // yet, keeps `paint` (the latest one wins) to run when it does and returns true; false: paint now.
    bool defer(std::function<void()> paint) {
        if (ready()) return false;
        pending_ = std::move(paint);
        return true;
    }

    // Whether the frame being drawn is on the GPU.
    bool onGpu() const {
#ifdef M3E_HAVE_GPU
        return gpuFrame_;
#else
        return false;
#endif
    }
    // The pixels of a CPU frame being drawn (nullptr on the GPU): for a copy of the picture.
    cairo_surface_t* cpuPixels() {
        if (!cr_) return nullptr;
        cairo_surface_flush(frame_.surface);
        return frame_.surface;
    }

    // Shows the frame on `surface` (attach, damage, viewport, commit). `release` frees a CPU buffer once the compositor is done with it.
    bool present(wl_surface* surface, const hidpi::SurfaceScale& scale, wl_shm* shm, const wl_buffer_listener* release) {
#ifdef M3E_HAVE_GPU
        if (gpuFrame_) {
            gpuFrame_ = false;
            requestFrame(surface);
            return gl_.present(surface, scale.viewport, lw_, lh_);
        }
#endif
        if (!cr_) return false;
        finishDrawing();
        wl_buffer* buffer = hidpi::buffer(frame_, shm);
        if (!buffer) return false;
        wl_buffer_add_listener(buffer, release, nullptr);
        requestFrame(surface);
        hidpi::present(surface, buffer, frame_, scale);
        return true;
    }

    // Drops a CPU frame that will not be shown.
    void abandon() {
        finishDrawing();
        hidpi::abandon(frame_);
    }

    // Before the surface is destroyed: gives the GPU state back.
    void release() {
        abandon();
        if (callback_) wl_callback_destroy(callback_);
        callback_ = nullptr;
        pending_ = {};
#ifdef M3E_HAVE_GPU
        gpuFrame_ = false;
        gl_.detach();
#endif
    }

private:
    // Asks for the callback that says when the compositor wants the next frame (before the commit that shows this one).
    void requestFrame(wl_surface* surface) {
        static const wl_callback_listener listener = {[](void* data, wl_callback* cb, uint32_t) {
            auto* t = static_cast<Target*>(data);
            wl_callback_destroy(cb);
            if (t->callback_ != cb) return;
            t->callback_ = nullptr;
            auto paint = std::move(t->pending_);
            t->pending_ = {};
            if (paint) paint();
        }};
        if (callback_) wl_callback_destroy(callback_);
        callback_ = wl_surface_frame(surface);
        if (callback_) wl_callback_add_listener(callback_, &listener, this);
        presentedAt_ = std::chrono::steady_clock::now();
    }

    void finishDrawing() {
        canvas_.reset();
        if (cr_) cairo_destroy(cr_);
        cr_ = nullptr;
    }

    hidpi::Frame frame_;
    cairo_t* cr_ = nullptr;
    std::optional<CairoCanvas> canvas_;
    int lw_ = 0, lh_ = 0;
    wl_callback* callback_ = nullptr;
    std::function<void()> pending_;

    std::chrono::steady_clock::time_point presentedAt_{};
#ifdef M3E_HAVE_GPU
    gpu::GlCanvas gl_;
    bool gpuFrame_ = false;
#endif
};

}  // namespace m3e
