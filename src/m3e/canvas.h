// The drawing surface of the M3E primitives, independent of what rasterizes it. A surface draws a frame through a Canvas and does not
// know whether the pixels come from cairo on the CPU or from shaders on the graphics card; both backends aim at the same picture.
//
// CairoCanvas is the CPU backend: every call is exactly the cairo the primitives of m3e.h issue, so a surface moved onto Canvas looks
// the same pixel for pixel. Drawing that has no Canvas call yet goes through cairo(): on the CPU that is the frame itself, on the GPU
// it will be a cairo layer at that point of the paint order, rasterized on the CPU and uploaded. That lets a surface move over
// one call at a time.
#pragma once

#include "m3e.h"

namespace m3e {

class Canvas {
public:
    virtual ~Canvas() = default;

    // Every pixel transparent.
    virtual void clear() = 0;
    // A rounded rectangle (m3e::fill).
    virtual void fill(const Box& b, double radius, const Rgb& c, double alpha = 1) = 0;
    // What follows is clipped to a rounded rectangle, until the matching popClip.
    virtual void pushClip(const Box& b, double radius) = 0;
    virtual void popClip() = 0;
    // What follows is drawn into a layer of its own, which popLayer puts down with `alpha` (a group fade).
    virtual void pushLayer() = 0;
    virtual void popLayer(double alpha) = 0;
    // A cairo context that draws at the current point of the paint order, for what has no Canvas call yet. Valid until the next
    // Canvas call; the caller leaves its state (save/restore) balanced.
    virtual cairo_t* cairo() = 0;
};

class CairoCanvas final : public Canvas {
public:
    explicit CairoCanvas(cairo_t* cr) : cr_(cr) {}

    void clear() override {
        cairo_save(cr_);
        cairo_set_operator(cr_, CAIRO_OPERATOR_SOURCE);
        cairo_set_source_rgba(cr_, 0, 0, 0, 0);
        cairo_paint(cr_);
        cairo_restore(cr_);
    }
    void fill(const Box& b, double radius, const Rgb& c, double alpha) override { m3e::fill(cr_, b, radius, c, alpha); }
    void pushClip(const Box& b, double radius) override {
        cairo_save(cr_);
        path(cr_, b, radius);
        cairo_clip(cr_);
    }
    void popClip() override { cairo_restore(cr_); }
    void pushLayer() override { cairo_push_group(cr_); }
    void popLayer(double alpha) override {
        cairo_pop_group_to_source(cr_);
        cairo_paint_with_alpha(cr_, alpha);
    }
    cairo_t* cairo() override { return cr_; }

private:
    cairo_t* cr_;
};

}  // namespace m3e
