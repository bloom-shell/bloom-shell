// The drawing surface of the M3E primitives, independent of what rasterizes it. A surface draws a frame through a Canvas and does not
// know whether the pixels come from cairo on the CPU or from shaders on the graphics card; both backends aim at the same picture.
//
// CairoCanvas is the CPU backend: every call is exactly the cairo the primitives of m3e.h issue, so a surface moved onto Canvas looks
// the same pixel for pixel. Drawing that has no Canvas call yet goes through cairo(): on the CPU that is the frame itself, on the GPU
// it is a cairo layer at that point of the paint order, rasterized on the CPU and uploaded. That lets a surface move over one call at a
// time.
//
// Pictures (image, mask) are cairo image surfaces; the GPU backend keeps a texture per surface until the surface is destroyed, so a
// surface's pixels must not change while it lives (make a new surface for new pixels).
#pragma once

#include "m3e.h"

#include <vector>

namespace m3e {

// The radii of a rounded rectangle's corners: top-left, top-right, bottom-right, bottom-left (each clamped to fit, as m3e::path does).
// How popLayer puts a layer down: scaled by `scale` about (ox, oy), then moved by (dx, dy), in logical units (a popup's grow, a tooltip's
// spring). The default puts it where it was drawn.
struct Move {
    double scale = 1, ox = 0, oy = 0, dx = 0, dy = 0;
    bool identity() const { return scale == 1 && dx == 0 && dy == 0; }
};

struct Corners {
    double tl = 0, tr = 0, br = 0, bl = 0;
    Corners(double r = 0) : tl(r), tr(r), br(r), bl(r) {}
    Corners(double tl, double tr, double br, double bl) : tl(tl), tr(tr), br(br), bl(bl) {}
};

inline void path(cairo_t* cr, const Box& b, const Corners& k) { path(cr, b, k.tl, k.tr, k.br, k.bl); }

class Canvas {
public:
    virtual ~Canvas() = default;

    // Every pixel transparent.
    virtual void clear() = 0;
    // A rounded rectangle (m3e::fill); a circle is one with radius w/2.
    virtual void fill(const Box& b, const Corners& k, const Rgb& c, double alpha = 1) = 0;
    void fill(const Box& b, double radius, const Rgb& c, double alpha = 1) { fill(b, Corners(radius), c, alpha); }
    // The outline of a rounded rectangle, `width` wide and centred on its edge (cairo_stroke); a ring is one with radius w/2.
    virtual void stroke(const Box& b, const Corners& k, double width, const Rgb& c, double alpha = 1) = 0;
    // An arc of the circle around (cx, cy) of radius r, from angle a0 to a1 (radians, as cairo_arc: clockwise from +x), stroked
    // `width` wide with round ends.
    virtual void arc(double cx, double cy, double r, double a0, double a1, double width, const Rgb& c, double alpha = 1) = 0;
    // `b` filled with `c` whose opacity goes from a0 at (x0, y0) to a1 at (x1, y1) (a linear gradient, padded at its ends).
    virtual void gradient(const Box& b, double x0, double y0, double x1, double y1, const Rgb& c, double a0, double a1) = 0;
    void gradientH(const Box& b, double x0, double x1, const Rgb& c, double a0, double a1) { gradient(b, x0, 0, x1, 0, c, a0, a1); }
    // `picture` scaled into `dest`; `smooth`: a good filter for downscaling (CAIRO_FILTER_GOOD), else cairo's default.
    virtual void image(cairo_surface_t* picture, const Box& dest, double alpha = 1, bool smooth = false) = 0;
    // `c` through the alpha of `mask` (A8 or ARGB32), its top-left at (x, y) in logical units, its size its pixels over its device scale.
    virtual void mask(cairo_surface_t* mask, double x, double y, const Rgb& c, double alpha = 1) = 0;
    // A laid-out text with its top-left at (x, y), as m3e::showLayout places it.
    virtual void layout(PangoLayout* layout, double x, double y, const Rgb& c, double alpha = 1) = 0;
    // What follows is clipped to a rounded rectangle, until the matching popClip.
    virtual void pushClip(const Box& b, const Corners& k) = 0;
    void pushClip(const Box& b, double radius = 0) { pushClip(b, Corners(radius)); }
    virtual void popClip() = 0;
    // What follows is drawn into a layer of its own, which popLayer puts down with `alpha` (a group fade), moved by `move`. A moved
    // layer shows only what was drawn inside the clips in force at pushLayer.
    virtual void pushLayer() = 0;
    virtual void popLayer(double alpha, const Move& move) = 0;
    void popLayer(double alpha) { popLayer(alpha, Move{}); }
    // popLayer putting the layer down several times, each copy moved and cut to its own rectangle (`clip`, logical units).
    struct Copy {
        Box clip;
        Move move;
        double alpha = 1;
    };
    virtual void popLayer(const std::vector<Copy>& copies) = 0;
    // A layout for this canvas's text (measuring and layout()); the caller unrefs it.
    virtual PangoLayout* createLayout() = 0;
    // A cairo context that draws at the current point of the paint order, for what has no Canvas call yet. Valid until the next
    // Canvas call; the caller leaves its state (save/restore) balanced.
    virtual cairo_t* cairo() = 0;
};

// m3e::fill, m3e::container, m3e::text and m3e::textInkCentered on a canvas.
inline void fill(Canvas& cv, const Box& b, double radius, const Rgb& c, double alpha = 1) { cv.fill(b, radius, c, alpha); }
inline void container(Canvas& cv, const Box& b, double radius, const Rgb& fillColor, double fillAlpha, const Rgb& content, double layer) {
    cv.fill(b, radius, fillColor, fillAlpha);
    cv.fill(b, radius, content, layer);
}
inline double text(Canvas& cv, PangoLayout* layout, const std::string& s, const TextStyle& style, double x, double cy, const Rgb& c, double alpha = 1) {
    setText(layout, s, style);
    int w = 0, h = 0;
    pango_layout_get_pixel_size(layout, &w, &h);
    cv.layout(layout, x, cy - h / 2.0, c, alpha);
    pango_layout_set_attributes(layout, nullptr);
    return w;
}
inline void textInkCentered(Canvas& cv, PangoLayout* layout, const std::string& s, const TextStyle& style, double cx, double cy, const Rgb& c, double alpha = 1) {
    setText(layout, s, style);
    PangoRectangle ink{}, logical{};
    pango_layout_get_extents(layout, &ink, &logical);
    const double ix = double(ink.x) / PANGO_SCALE, iy = double(ink.y) / PANGO_SCALE, iw = double(ink.width) / PANGO_SCALE, ih = double(ink.height) / PANGO_SCALE;
    cv.layout(layout, cx - ix - iw / 2, cy - iy - ih / 2, c, alpha);
    pango_layout_set_attributes(layout, nullptr);
}

class CairoCanvas final : public Canvas {
public:
    using Canvas::popLayer;
    using Canvas::pushClip;
    explicit CairoCanvas(cairo_t* cr) : cr_(cr) {}

    void clear() override {
        cairo_save(cr_);
        cairo_set_operator(cr_, CAIRO_OPERATOR_SOURCE);
        cairo_set_source_rgba(cr_, 0, 0, 0, 0);
        cairo_paint(cr_);
        cairo_restore(cr_);
    }
    void fill(const Box& b, const Corners& k, const Rgb& c, double alpha) override {
        if (alpha <= 0 || b.w <= 0 || b.h <= 0) return;
        path(cr_, b, k);
        source(cr_, c, alpha);
        cairo_fill(cr_);
    }
    void stroke(const Box& b, const Corners& k, double width, const Rgb& c, double alpha) override {
        if (alpha <= 0 || width <= 0 || b.w <= 0 || b.h <= 0) return;
        path(cr_, b, k);
        source(cr_, c, alpha);
        cairo_set_line_width(cr_, width);
        cairo_stroke(cr_);
    }
    void arc(double cx, double cy, double r, double a0, double a1, double width, const Rgb& c, double alpha) override {
        if (alpha <= 0 || width <= 0) return;
        cairo_save(cr_);
        cairo_new_sub_path(cr_);
        cairo_arc(cr_, cx, cy, r, a0, a1);
        cairo_set_line_width(cr_, width);
        cairo_set_line_cap(cr_, CAIRO_LINE_CAP_ROUND);
        source(cr_, c, alpha);
        cairo_stroke(cr_);
        cairo_restore(cr_);
    }
    void gradient(const Box& b, double x0, double y0, double x1, double y1, const Rgb& c, double a0, double a1) override {
        cairo_pattern_t* p = cairo_pattern_create_linear(x0, y0, x1, y1);
        cairo_pattern_add_color_stop_rgba(p, 0, c.r, c.g, c.b, a0);
        cairo_pattern_add_color_stop_rgba(p, 1, c.r, c.g, c.b, a1);
        cairo_rectangle(cr_, b.x, b.y, b.w, b.h);
        cairo_set_source(cr_, p);
        cairo_fill(cr_);
        cairo_pattern_destroy(p);
    }
    void image(cairo_surface_t* picture, const Box& dest, double alpha, bool smooth) override {
        double sx = 1, sy = 1;
        cairo_surface_get_device_scale(picture, &sx, &sy);
        const double w = cairo_image_surface_get_width(picture) / sx, h = cairo_image_surface_get_height(picture) / sy;
        if (w <= 0 || h <= 0 || alpha <= 0) return;
        cairo_save(cr_);
        cairo_translate(cr_, dest.x, dest.y);
        cairo_scale(cr_, dest.w / w, dest.h / h);
        cairo_set_source_surface(cr_, picture, 0, 0);
        if (smooth) cairo_pattern_set_filter(cairo_get_source(cr_), CAIRO_FILTER_GOOD);
        if (alpha >= 1) cairo_paint(cr_);
        else cairo_paint_with_alpha(cr_, alpha);
        cairo_restore(cr_);
    }
    void mask(cairo_surface_t* m, double x, double y, const Rgb& c, double alpha) override {
        if (alpha <= 0) return;
        source(cr_, c, alpha);
        cairo_mask_surface(cr_, m, x, y);
    }
    void layout(PangoLayout* l, double x, double y, const Rgb& c, double alpha) override {
        source(cr_, c, alpha);
        showLayout(cr_, l, x, y);
    }
    void pushClip(const Box& b, const Corners& k) override {
        cairo_save(cr_);
        path(cr_, b, k);
        cairo_clip(cr_);
    }
    void popClip() override { cairo_restore(cr_); }
    void pushLayer() override { cairo_push_group(cr_); }
    void popLayer(double alpha, const Move& m) override {
        cairo_pop_group_to_source(cr_);
        if (!m.identity()) {
            if (m.scale <= 0) return;
            moveSource(m);
        }
        cairo_paint_with_alpha(cr_, alpha);
    }
    void popLayer(const std::vector<Copy>& copies) override {
        cairo_pattern_t* layer = cairo_pop_group(cr_);
        for (const Copy& c : copies) {
            if (c.alpha <= 0 || c.move.scale <= 0) continue;
            cairo_save(cr_);
            cairo_rectangle(cr_, c.clip.x, c.clip.y, c.clip.w, c.clip.h);
            cairo_clip(cr_);
            cairo_set_source(cr_, layer);
            moveSource(c.move);
            cairo_paint_with_alpha(cr_, c.alpha);
            cairo_restore(cr_);
        }
        cairo_pattern_destroy(layer);
    }
    PangoLayout* createLayout() override { return pango_cairo_create_layout(cr_); }
    cairo_t* cairo() override { return cr_; }

private:
    // The source (a popped layer) put down moved: the pattern matrix maps the frame back into the layer.
    void moveSource(const Move& m) {
        const double k = 1 / m.scale;
        cairo_matrix_t mx;
        cairo_matrix_init(&mx, k, 0, 0, k, m.ox - (m.ox + m.dx) * k, m.oy - (m.oy + m.dy) * k);
        cairo_pattern_set_matrix(cairo_get_source(cr_), &mx);
    }

    cairo_t* cr_;
};

}  // namespace m3e
