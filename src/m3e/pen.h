// A cairo-shaped front of an m3e::Canvas, for drawing code written against cairo (Settings, src/settings.cpp) that should also draw on
// the graphics card without being rewritten: the code takes a `Pen*` where it took a `cairo_t*` and keeps calling cairo_fill(cr),
// cairo_arc(cr, ...), pango_cairo_show_layout(cr, ...). Those calls find the overloads below by argument-dependent lookup.
//
// On the CPU the pen is a plain cairo context (Pen(cairo_t*)): every call goes straight to cairo, the pixels are the old ones exactly.
// On a canvas (Pen(Canvas&, ...)) the pen keeps cairo's state itself (transform, path, source, clip, groups) and turns what is drawn
// into Canvas calls:
//  - a rectangle, a rounded rectangle (four quarter arcs, as rrect draws it) or a circle filled, stroked or clipped -> fill / stroke /
//    pushClip; a lone arc stroked with round caps -> arc;
//  - texts -> layout (a scaled text through a scaled layer); icon masks -> mask; surfaces -> image;
//  - push_group / pop_group_to_source + paint or fill -> pushLayer / popLayer;
//  - a two-stop linear gradient of one color -> gradient;
//  - any other path (curves, lines, dashes, other gradients) is rasterized by cairo into a small picture, cached while it is drawn.
// Supported: what Settings uses. Transforms are translations and uniform scales (no rotation). As in cairo, a source is locked to the
// user space of the moment it is set.
#pragma once

#include "../hidpi.h"
#include "canvas.h"

#include <cairo.h>
#include <pango/pangocairo.h>

#include <cmath>
#include <cstdio>
#include <string>
#include <unordered_map>
#include <vector>

namespace m3e {

class Pen {
public:
    // Straight through to cairo.
    explicit Pen(cairo_t* cr) : cr_(cr) {}
    // Onto a canvas of `w` x `h` logical units at `scale` device pixels per unit; `direct`: the canvas is cairo's (CairoCanvas), the
    // calls go straight to it.
    Pen(Canvas& cv, double w, double h, double scale, bool direct) : w_(w), h_(h), scale_(scale > 0 ? scale : 1) {
        if (direct) {
            cr_ = cv.cairo();
            return;
        }
        cv_ = &cv;
        states_.emplace_back();
        ++frame();
        evict();
    }
    ~Pen() {
        if (!cv_) return;
        dropGroup();
        while (!states_.empty()) {
            for (int i = 0; i < states_.back().clips; i++) popClip();
            if (states_.back().group) cv_->popLayer(0);
            states_.pop_back();
        }
    }
    Pen(const Pen&) = delete;
    Pen& operator=(const Pen&) = delete;

    cairo_t* direct() const { return cr_; }
    Canvas* canvas() const { return cv_; }
    double scale() const { return scale_; }

    // ---- State

    void save() {
        State s = states_.back();
        s.clips = 0;
        s.group = false;
        states_.push_back(s);
    }
    void restore() {
        if (states_.size() <= 1) return;
        for (int i = 0; i < states_.back().clips; i++) popClip();
        if (states_.back().group) {  // (cairo_restore inside a group: a broken push/pop; the layer is dropped)
            dropGroup();
            cv_->popLayer(0);
        }
        states_.pop_back();
    }
    void translate(double x, double y) {
        State& s = top();
        s.tx += s.sx * x, s.ty += s.sy * y;
    }
    void scaleBy(double x, double y) {
        State& s = top();
        s.sx *= x, s.sy *= y;
    }
    void identity() {
        State& s = top();
        s.sx = s.sy = 1, s.tx = s.ty = 0;
    }
    void lineWidth(double w) { top().lineWidth = w; }
    void lineCap(cairo_line_cap_t c) { top().cap = c; }
    void dash(const double* d, int n, double offset) {
        top().dash.assign(d, d + std::max(0, n));
        top().dashOffset = offset;
    }
    void op(cairo_operator_t o) { top().op = o; }

    // ---- Sources

    void solid(double r, double g, double b, double a) {
        dropGroup();
        Source& s = top().src;
        s.release();
        s.kind = Source::kSolid, s.c = {r, g, b}, s.a = a;
    }
    void pattern(cairo_pattern_t* p) {
        dropGroup();
        Source& s = top().src;
        s.release();
        double r = 0, g = 0, b = 0, a = 1;
        if (cairo_pattern_get_rgba(p, &r, &g, &b, &a) == CAIRO_STATUS_SUCCESS) {
            s.kind = Source::kSolid, s.c = {r, g, b}, s.a = a;
            return;
        }
        cairo_surface_t* surface = nullptr;
        if (cairo_pattern_get_surface(p, &surface) == CAIRO_STATUS_SUCCESS) {
            cairo_matrix_t m;
            cairo_pattern_get_matrix(p, &m);
            surfaceSource(surface, -m.x0, -m.y0);
            return;
        }
        s.kind = Source::kPattern;
        s.pattern = cairo_pattern_reference(p);
        s.sx = top().sx, s.sy = top().sy, s.tx = top().tx, s.ty = top().ty;
    }
    void surfaceSource(cairo_surface_t* surface, double x, double y) {
        dropGroup();
        Source& s = top().src;
        s.release();
        s.kind = Source::kSurface;
        s.surface = cairo_surface_reference(surface);
        s.sx = top().sx, s.sy = top().sy;
        s.tx = X(x), s.ty = Y(y);
    }

    // ---- Paths (kept in frame units)

    void newPath() { clearPath(); }
    void newSubPath() { hasPoint_ = false; }
    void moveTo(double x, double y) {
        path_.push_back({Seg::kMove, {X(x), Y(y)}});
        point(X(x), Y(y));
    }
    void lineTo(double x, double y) {
        if (!hasPoint_) return moveTo(x, y);
        path_.push_back({Seg::kLine, {X(x), Y(y)}});
        point(X(x), Y(y));
    }
    void curveTo(double x1, double y1, double x2, double y2, double x3, double y3) {
        if (!hasPoint_) moveTo(x1, y1);
        path_.push_back({Seg::kCurve, {X(x1), Y(y1), X(x2), Y(y2), X(x3), Y(y3)}});
        point(X(x3), Y(y3));
    }
    void arc(double cx, double cy, double r, double a0, double a1, bool negative) {
        if (!negative) while (a1 < a0) a1 += 2 * M_PI;
        else while (a1 > a0) a1 -= 2 * M_PI;
        const double R = r * top().sx;
        path_.push_back({Seg::kArc, {X(cx), Y(cy), R, a0, a1, negative ? 1.0 : 0.0}, hasPoint_});
        point(X(cx) + R * std::cos(a1), Y(cy) + R * std::sin(a1));
    }
    void rectangle(double x, double y, double w, double h) {
        path_.push_back({Seg::kRect, {X(x), Y(y), w * top().sx, h * top().sy}});
        point(X(x), Y(y));
    }
    void closePath() {
        if (!path_.empty()) path_.push_back({Seg::kClose, {}});
        hasPoint_ = false;  // (the next segment starts a new subpath from the start point; drawing code here always moves first)
    }
    // Extents of the path in user units.
    void extents(double& x1, double& y1, double& x2, double& y2) const {
        Box b = bounds(path_);
        const State& s = states_.back();
        x1 = (b.x - s.tx) / s.sx, y1 = (b.y - s.ty) / s.sy;
        x2 = (b.x + b.w - s.tx) / s.sx, y2 = (b.y + b.h - s.ty) / s.sy;
    }
    // cairo_copy_path / cairo_append_path: the path travels under a real (empty) cairo_path_t.
    cairo_path_t* copyPath() {
        static cairo_surface_t* one = cairo_image_surface_create(CAIRO_FORMAT_A8, 1, 1);
        cairo_t* cr = cairo_create(one);
        cairo_path_t* p = cairo_copy_path(cr);
        cairo_destroy(cr);
        copies()[p] = path_;
        return p;
    }
    void appendPath(const cairo_path_t* p) {
        auto it = copies().find(const_cast<cairo_path_t*>(p));
        if (it == copies().end()) return;
        path_.insert(path_.end(), it->second.begin(), it->second.end());
        copies().erase(it);
    }
    double pointX() const { return px_; }
    double pointY() const { return py_; }

    // ---- Drawing

    void fill(bool keep) {
        if (top().op == CAIRO_OPERATOR_OVER) draw(false);
        if (!keep) clearPath();
    }
    void stroke(bool keep) {
        draw(true);
        if (!keep) clearPath();
    }
    void clip() {
        tidy();
        Shape s;
        if (shapes(path_, s)) {
            pushClip(s.box, s.corners);
        } else {
            const Box b = bounds(path_);
            static bool told = false;
            if (!told) std::fprintf(stderr, "m3e::Pen: a clip that is not a rounded rectangle is clipped to its bounds\n"), told = true;
            pushClip(b, 0);
        }
        top().clips++;
        clearPath();
    }
    void resetClip() {
        for (State& s : states_) {
            for (int i = 0; i < s.clips; i++) popClip();
            s.clips = 0;
        }
    }
    void paint(double alpha) {
        const Source& src = top().src;
        if (pendingGroup_) {
            putGroup(alpha, nullptr);
            return;
        }
        if (top().op == CAIRO_OPERATOR_SOURCE && src.kind == Source::kSolid && src.a <= 0 && clipBoxes_.empty()) {
            cv_->clear();
            return;
        }
        if (top().op != CAIRO_OPERATOR_OVER) return;
        const Box area = clipBounds();
        switch (src.kind) {
        case Source::kSolid:
            cv_->fill(area, 0, src.c, src.a * alpha);
            break;
        case Source::kSurface:
            image(src, alpha);
            break;
        case Source::kPattern: {
            std::vector<Seg> rect{{Seg::kRect, {area.x, area.y, area.w, area.h}}};
            Shape s;
            s.box = area;
            if (!gradient(s, alpha)) raster(rect, false, alpha);
            break;
        }
        }
    }
    void mask(cairo_surface_t* m, double x, double y) {
        const Source& src = top().src;
        if (src.kind != Source::kSolid || !m) return;
        const double k = top().sx;
        if (std::abs(k - 1) < 1e-9) {
            cv_->mask(m, X(x), Y(y), src.c, src.a);
            return;
        }
        double dx = 1, dy = 1;  // (scaled: the canvas sizes a mask by its device scale)
        cairo_surface_get_device_scale(m, &dx, &dy);
        cairo_surface_set_device_scale(m, dx / k, dy / k);
        cv_->mask(m, X(x), Y(y), src.c, src.a);
        cairo_surface_set_device_scale(m, dx, dy);
    }
    // Texts share one Pango context per frame scale (a layout of its own context each would cost a context and its font lookups).
    PangoLayout* createLayout() {
        static PangoContext* context = nullptr;
        static double contextScale = 0;
        if (!context || contextScale != scale_) {
            if (context) g_object_unref(context);
            PangoLayout* l = cv_->createLayout();
            context = PANGO_CONTEXT(g_object_ref(pango_layout_get_context(l)));
            g_object_unref(l);
            contextScale = scale_;
        }
        return pango_layout_new(context);
    }
    void showLayout(PangoLayout* l) {
        const Source& src = top().src;
        if (src.kind != Source::kSolid) return;
        const double k = top().sx, x = px_, y = py_;
        if (std::abs(k - 1) < 1e-6) {
            cv_->layout(l, x, y, src.c, src.a);
            return;
        }
        // Scaled (a menu growing): the text is drawn at its own size in a layer, then the layer is put down scaled about its origin.
        PangoRectangle ink{}, logical{};
        pango_layout_get_pixel_extents(l, &ink, &logical);
        const double x0 = std::min(ink.x, logical.x), y0 = std::min(ink.y, logical.y);
        const double x1 = std::max(ink.x + ink.width, logical.x + logical.width), y1 = std::max(ink.y + ink.height, logical.y + logical.height);
        const double big = std::max(1.0, k);
        Box b{x + x0 * big - 2, y + y0 * big - 2, (x1 - x0) * big + 4, (y1 - y0) * big + 4};
        cv_->pushClip(b, 0);
        cv_->pushLayer();
        cv_->layout(l, x, y, src.c, src.a);
        cv_->popLayer(1, Move{k, x, y, 0, 0});
        cv_->popClip();
    }

    // ---- Groups

    void pushGroup() {
        dropGroup();
        save();
        top().group = true;
        cv_->pushLayer();
    }
    void popGroupToSource() {
        if (states_.size() <= 1 || !states_.back().group) return;
        for (int i = 0; i < states_.back().clips; i++) popClip();
        states_.pop_back();
        dropGroup();
        top().src.release();
        top().src.kind = Source::kSolid, top().src.a = 0;
        pendingGroup_ = true;  // (the layer stays open on the canvas until it is put down)
    }

private:
    struct Seg {
        enum Kind { kMove, kLine, kCurve, kArc, kClose, kRect } kind;
        double a[6] = {};
        bool joined = false;  // an arc that continues the subpath (a line from the current point to its start)
    };
    struct Source {
        enum Kind { kSolid, kPattern, kSurface } kind = kSolid;
        Rgb c{};
        double a = 1;
        cairo_pattern_t* pattern = nullptr;
        cairo_surface_t* surface = nullptr;
        double sx = 1, sy = 1, tx = 0, ty = 0;  // the transform when it was set (a surface: its origin in frame units)
        Source() = default;
        Source(const Source& o) { *this = o; }
        Source& operator=(const Source& o) {
            if (this == &o) return *this;
            release();
            kind = o.kind, c = o.c, a = o.a, sx = o.sx, sy = o.sy, tx = o.tx, ty = o.ty;
            pattern = o.pattern ? cairo_pattern_reference(o.pattern) : nullptr;
            surface = o.surface ? cairo_surface_reference(o.surface) : nullptr;
            return *this;
        }
        ~Source() { release(); }
        void release() {
            if (pattern) cairo_pattern_destroy(pattern);
            if (surface) cairo_surface_destroy(surface);
            pattern = nullptr, surface = nullptr;
        }
    };
    struct State {
        double sx = 1, sy = 1, tx = 0, ty = 0;
        Source src;
        double lineWidth = 2;
        cairo_line_cap_t cap = CAIRO_LINE_CAP_BUTT;
        std::vector<double> dash;
        double dashOffset = 0;
        cairo_operator_t op = CAIRO_OPERATOR_OVER;
        int clips = 0;  // clips pushed on the canvas since this state was saved
        bool group = false;  // saved by push_group (a layer is open)
    };
    struct Shape {
        Box box;
        Corners corners;
        bool circle = false;
    };
    struct Cached {
        cairo_surface_t* picture = nullptr;
        uint64_t used = 0;
    };

    static uint64_t& frame() {
        static uint64_t f = 0;
        return f;
    }
    static std::unordered_map<std::string, Cached>& cache() {
        static std::unordered_map<std::string, Cached> c;
        return c;
    }
    static std::unordered_map<cairo_path_t*, std::vector<Seg>>& copies() {
        static std::unordered_map<cairo_path_t*, std::vector<Seg>> c;
        return c;
    }
    // Pictures of paths not drawn for a while go (their textures go with the surfaces).
    static void evict() {
        if (frame() % 60) return;
        auto& c = cache();
        for (auto it = c.begin(); it != c.end();) {
            if (frame() - it->second.used > 300) {
                cairo_surface_destroy(it->second.picture);
                it = c.erase(it);
            } else {
                ++it;
            }
        }
    }

    State& top() { return states_.back(); }
    double X(double x) const { return states_.back().sx * x + states_.back().tx; }
    double Y(double y) const { return states_.back().sy * y + states_.back().ty; }
    void clearPath() {
        path_.clear();
        hasPoint_ = false;
    }
    void point(double x, double y) {
        px_ = x, py_ = y;
        hasPoint_ = true;
    }

    void pushClip(const Box& b, const Corners& k) {
        cv_->pushClip(b, k);
        Box c = b;
        if (!clipBoxes_.empty()) {
            const Box& o = clipBoxes_.back();
            const double x0 = std::max(o.x, c.x), y0 = std::max(o.y, c.y);
            const double x1 = std::min(o.x + o.w, c.x + c.w), y1 = std::min(o.y + o.h, c.y + c.h);
            c = {x0, y0, std::max(0.0, x1 - x0), std::max(0.0, y1 - y0)};
        }
        clipBoxes_.push_back(c);
    }
    void popClip() {
        cv_->popClip();
        if (!clipBoxes_.empty()) clipBoxes_.pop_back();
    }
    Box clipBounds() const { return clipBoxes_.empty() ? Box{0, 0, w_, h_} : clipBoxes_.back(); }

    // A layer from push_group that was never put down goes (a new source replaced it).
    void dropGroup() {
        if (!pendingGroup_) return;
        pendingGroup_ = false;
        cv_->popLayer(0);
    }
    void putGroup(double alpha, const Shape* shape) {
        pendingGroup_ = false;
        if (shape) cv_->pushClip(shape->box, shape->corners);
        cv_->popLayer(alpha);
        if (shape) cv_->popClip();
    }

    static Box bounds(const std::vector<Seg>& path) {
        double x0 = 1e18, y0 = 1e18, x1 = -1e18, y1 = -1e18;
        auto add = [&](double x, double y) { x0 = std::min(x0, x), y0 = std::min(y0, y), x1 = std::max(x1, x), y1 = std::max(y1, y); };
        for (const Seg& s : path) {
            switch (s.kind) {
            case Seg::kMove:
            case Seg::kLine: add(s.a[0], s.a[1]); break;
            case Seg::kCurve: add(s.a[0], s.a[1]), add(s.a[2], s.a[3]), add(s.a[4], s.a[5]); break;
            case Seg::kArc: add(s.a[0] - s.a[2], s.a[1] - s.a[2]), add(s.a[0] + s.a[2], s.a[1] + s.a[2]); break;
            case Seg::kRect: add(s.a[0], s.a[1]), add(s.a[0] + s.a[2], s.a[1] + s.a[3]); break;
            case Seg::kClose: break;
            }
        }
        if (x1 < x0) return {};
        return {x0, y0, x1 - x0, y1 - y0};
    }

    // Drops moves that start nothing (the current point a text was drawn at stays in cairo's path; it draws nothing).
    void tidy() {
        std::vector<Seg> out;
        out.reserve(path_.size());
        for (size_t i = 0; i < path_.size(); i++) {
            if (path_[i].kind == Seg::kMove) {
                const bool last = i + 1 == path_.size();
                const Seg* next = last ? nullptr : &path_[i + 1];
                if (last || next->kind == Seg::kMove || next->kind == Seg::kRect || (next->kind == Seg::kArc && !next->joined)) continue;
            }
            out.push_back(path_[i]);
        }
        path_.swap(out);
    }

    // The path as one rectangle, rounded rectangle or circle (false: anything else).
    static bool shapes(const std::vector<Seg>& p, Shape& out) {
        size_t n = p.size();
        while (n > 0 && p[n - 1].kind == Seg::kClose) n--;
        if (n == 1 && p[0].kind == Seg::kRect) {
            Box b{p[0].a[0], p[0].a[1], p[0].a[2], p[0].a[3]};
            if (b.w < 0) b.x += b.w, b.w = -b.w;
            if (b.h < 0) b.y += b.h, b.h = -b.h;
            out = {b, 0, false};
            return true;
        }
        auto near = [](double a, double b) { return std::abs(a - b) < 1e-6; };
        if (n == 1 && p[0].kind == Seg::kArc && !p[0].joined && p[0].a[5] == 0 && p[0].a[4] - p[0].a[3] >= 2 * M_PI - 1e-9) {
            const double r = p[0].a[2];
            out = {{p[0].a[0] - r, p[0].a[1] - r, 2 * r, 2 * r}, r, true};
            return true;
        }
        if (n == 4 && !p[0].joined) {
            static const double from[4] = {-M_PI / 2, 0, M_PI / 2, M_PI};
            for (int i = 0; i < 4; i++) {
                if (p[i].kind != Seg::kArc || p[i].a[5] != 0) return false;
                if (p[i].a[2] > 0 && (!near(p[i].a[3], from[i]) || !near(p[i].a[4], from[i] + M_PI / 2))) return false;
            }
            const double tr = p[0].a[2], br = p[1].a[2], bl = p[2].a[2], tl = p[3].a[2];
            const double right = p[0].a[0] + tr, top = p[0].a[1] - tr, bottom = p[1].a[1] + br, left = p[2].a[0] - bl;
            if (!near(p[1].a[0] + br, right) || !near(p[2].a[1] + bl, bottom) || !near(p[3].a[0] - tl, left) || !near(p[3].a[1] - tl, top)) return false;
            if (right < left || bottom < top) return false;
            out = {{left, top, right - left, bottom - top}, Corners(tl, tr, br, bl), false};
            return true;
        }
        return false;
    }

    void draw(bool stroke) {
        tidy();
        if (path_.empty()) return;
        const State& st = top();
        const Source& src = st.src;
        Shape s;
        const bool simple = shapes(path_, s);
        if (pendingGroup_) {
            if (stroke) return dropGroup();
            if (!simple) s = {bounds(path_), 0, false};
            putGroup(1, &s);
            return;
        }
        if (stroke) {
            const double w = st.lineWidth * st.sx;
            if (src.kind == Source::kSolid && st.dash.empty()) {
                if (simple && !s.circle) return cv_->stroke(s.box, s.corners, w, src.c, src.a);
                size_t n = path_.size();
                while (n > 0 && path_[n - 1].kind == Seg::kClose) n--;
                if (n == 1 && path_[0].kind == Seg::kArc && !path_[0].joined) {
                    const Seg& a = path_[0];
                    const bool full = std::abs(a.a[4] - a.a[3]) >= 2 * M_PI - 1e-9;
                    if (full || st.cap == CAIRO_LINE_CAP_ROUND) {
                        const double a0 = a.a[5] != 0 ? a.a[4] : a.a[3], a1 = a.a[5] != 0 ? a.a[3] : a.a[4];
                        return cv_->arc(a.a[0], a.a[1], a.a[2], a0, a1, w, src.c, src.a);
                    }
                }
            }
            return raster(path_, true, 1);
        }
        if (!simple) {
            // Several rounded rectangles in one path (rows of a list): each on its own when none of them overlaps another.
            if (src.kind == Source::kSolid && fillApart(src)) return;
            return raster(path_, false, 1);
        }
        switch (src.kind) {
        case Source::kSolid:
            cv_->fill(s.box, s.corners, src.c, src.a);
            break;
        case Source::kSurface:
            cv_->pushClip(s.box, s.corners);
            image(src, 1);
            cv_->popClip();
            break;
        case Source::kPattern:
            if (!gradient(s, 1)) raster(path_, false, 1);
            break;
        }
    }

    bool fillApart(const Source& src) {
        std::vector<Shape> parts;
        std::vector<Seg> one;
        auto flush = [&]() {
            if (one.empty()) return true;
            Shape s;
            if (!shapes(one, s)) return false;
            parts.push_back(s);
            one.clear();
            return true;
        };
        for (const Seg& g : path_) {  // (a subpath starts at a move, a rectangle or an arc not joined to what came before)
            if ((g.kind == Seg::kMove || g.kind == Seg::kRect || (g.kind == Seg::kArc && !g.joined)) && !flush()) return false;
            one.push_back(g);
        }
        if (!flush()) return false;
        if (parts.size() < 2) return false;
        for (size_t i = 0; i < parts.size(); i++)
            for (size_t j = i + 1; j < parts.size(); j++) {
                const Box &a = parts[i].box, &b = parts[j].box;
                if (a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h) return false;
            }
        for (const Shape& s : parts) cv_->fill(s.box, s.corners, src.c, src.a);
        return true;
    }

    void image(const Source& src, double alpha) {
        double dx = 1, dy = 1;
        cairo_surface_get_device_scale(src.surface, &dx, &dy);
        const double w = cairo_image_surface_get_width(src.surface) / dx, h = cairo_image_surface_get_height(src.surface) / dy;
        cv_->image(src.surface, {src.tx, src.ty, w * src.sx, h * src.sy}, src.a * alpha, true);
    }

    // A linear gradient of two stops of one color, from 0 to 1 -> Canvas::gradient over the shape. false: something else.
    bool gradient(const Shape& s, double alpha) {
        const Source& src = top().src;
        if (cairo_pattern_get_type(src.pattern) != CAIRO_PATTERN_TYPE_LINEAR) return false;
        int n = 0;
        cairo_pattern_get_color_stop_count(src.pattern, &n);
        if (n != 2) return false;
        double o0, r0, g0, b0, a0, o1, r1, g1, b1, a1;
        cairo_pattern_get_color_stop_rgba(src.pattern, 0, &o0, &r0, &g0, &b0, &a0);
        cairo_pattern_get_color_stop_rgba(src.pattern, 1, &o1, &r1, &g1, &b1, &a1);
        if (o0 != 0 || o1 != 1 || std::abs(r0 - r1) > 1e-6 || std::abs(g0 - g1) > 1e-6 || std::abs(b0 - b1) > 1e-6) return false;
        cairo_matrix_t m;
        cairo_pattern_get_matrix(src.pattern, &m);
        if (m.xx != 1 || m.yy != 1 || m.xy != 0 || m.yx != 0 || m.x0 != 0 || m.y0 != 0) return false;
        double x0, y0, x1, y1;
        cairo_pattern_get_linear_points(src.pattern, &x0, &y0, &x1, &y1);
        auto fx = [&](double x) { return src.sx * x + src.tx; };
        auto fy = [&](double y) { return src.sy * y + src.ty; };
        const bool rounded = s.circle || s.corners.tl > 0 || s.corners.tr > 0 || s.corners.br > 0 || s.corners.bl > 0;
        if (rounded) cv_->pushClip(s.box, s.corners);
        cv_->gradient(s.box, fx(x0), fy(y0), fx(x1), fy(y1), {r0, g0, b0}, a0 * alpha, a1 * alpha);
        if (rounded) cv_->popClip();
        return true;
    }

    // Any other path: cairo rasterizes it at the frame's pixels into a picture (an A8 mask tinted by the canvas for a solid color, the
    // colors themselves for a gradient or a surface), cached by the path and how it is drawn.
    void raster(const std::vector<Seg>& path, bool stroke, double alpha) {
        const State& st = top();
        const Source& src = st.src;
        Box b = bounds(path);
        const double pad = (stroke ? st.lineWidth * st.sx / 2 + 1 : 0) + 1;
        const int x0 = int(std::floor((b.x - pad) * scale_)), y0 = int(std::floor((b.y - pad) * scale_));
        const int x1 = int(std::ceil((b.x + b.w + pad) * scale_)), y1 = int(std::ceil((b.y + b.h + pad) * scale_));
        const int w = x1 - x0, h = y1 - y0;
        if (w <= 0 || h <= 0 || w > 8192 || h > 8192) return;
        const bool tinted = src.kind == Source::kSolid;
        std::string key;
        key.reserve(64 + path.size() * 40);
        char buf[96];
        auto put = [&](double v) {
            std::snprintf(buf, sizeof buf, "%.3f,", v);
            key += buf;
        };
        key += stroke ? 's' : 'f';
        put(scale_);
        if (stroke) {
            put(st.lineWidth * st.sx), put(double(st.cap)), put(st.dashOffset);
            for (double d : st.dash) put(d * st.sx);
        }
        const double ox = double(x0) / scale_, oy = double(y0) / scale_;
        for (const Seg& s : path) {
            key += char('a' + s.kind);
            const int n = s.kind == Seg::kArc ? 6 : s.kind == Seg::kCurve ? 6 : s.kind == Seg::kRect ? 4 : s.kind == Seg::kClose ? 0 : 2;
            for (int i = 0; i < n; i++) {
                const bool xy = (s.kind != Seg::kArc && s.kind != Seg::kRect) || i < 2;
                put(xy ? s.a[i] - (i % 2 == 0 ? ox : oy) : s.a[i]);
            }
            if (s.joined) key += 'j';
        }
        if (!tinted) {
            if (src.kind == Source::kSurface) return;  // (not used by Settings: a surface fills rectangles only)
            int n = 0;
            cairo_pattern_get_color_stop_count(src.pattern, &n);
            for (int i = 0; i < n; i++) {
                double o, r, g, bb, a;
                cairo_pattern_get_color_stop_rgba(src.pattern, i, &o, &r, &g, &bb, &a);
                put(o), put(r), put(g), put(bb), put(a);
            }
            double px0, py0, px1, py1;
            if (cairo_pattern_get_linear_points(src.pattern, &px0, &py0, &px1, &py1) == CAIRO_STATUS_SUCCESS)
                put(src.sx * px0 + src.tx - ox), put(src.sy * py0 + src.ty - oy), put(src.sx * px1 + src.tx - ox), put(src.sy * py1 + src.ty - oy);
            else return;
        }
        auto& c = cache();
        auto it = c.find(key);
        if (it == c.end()) {
            cairo_surface_t* pic = cairo_image_surface_create(tinted ? CAIRO_FORMAT_A8 : CAIRO_FORMAT_ARGB32, w, h);
            cairo_surface_set_device_scale(pic, scale_, scale_);
            cairo_surface_set_device_offset(pic, -x0, -y0);
            cairo_t* cr = cairo_create(pic);
            replay(cr, path);
            if (tinted) {
                cairo_set_source_rgba(cr, 1, 1, 1, 1);
            } else {
                cairo_save(cr);
                cairo_translate(cr, src.tx, src.ty);
                cairo_scale(cr, src.sx, src.sy);
                cairo_set_source(cr, src.pattern);
                cairo_restore(cr);
            }
            if (stroke) {
                cairo_set_line_width(cr, st.lineWidth * st.sx);
                cairo_set_line_cap(cr, st.cap);
                std::vector<double> d = st.dash;
                for (double& v : d) v *= st.sx;
                cairo_set_dash(cr, d.data(), int(d.size()), st.dashOffset * st.sx);
                cairo_stroke(cr);
            } else {
                cairo_fill(cr);
            }
            cairo_destroy(cr);
            cairo_surface_set_device_offset(pic, 0, 0);
            it = c.emplace(key, Cached{pic, 0}).first;
        }
        it->second.used = frame();
        if (tinted) cv_->mask(it->second.picture, ox, oy, src.c, src.a * alpha);
        else cv_->image(it->second.picture, {ox, oy, w / scale_, h / scale_}, alpha);
    }

    static void replay(cairo_t* cr, const std::vector<Seg>& path) {
        for (const Seg& s : path) {
            switch (s.kind) {
            case Seg::kMove: cairo_move_to(cr, s.a[0], s.a[1]); break;
            case Seg::kLine: cairo_line_to(cr, s.a[0], s.a[1]); break;
            case Seg::kCurve: cairo_curve_to(cr, s.a[0], s.a[1], s.a[2], s.a[3], s.a[4], s.a[5]); break;
            case Seg::kArc:
                if (!s.joined) cairo_new_sub_path(cr);
                if (s.a[5] != 0) cairo_arc_negative(cr, s.a[0], s.a[1], s.a[2], s.a[3], s.a[4]);
                else cairo_arc(cr, s.a[0], s.a[1], s.a[2], s.a[3], s.a[4]);
                break;
            case Seg::kRect: cairo_rectangle(cr, s.a[0], s.a[1], s.a[2], s.a[3]); break;
            case Seg::kClose: cairo_close_path(cr); break;
            }
        }
    }

    cairo_t* cr_ = nullptr;
    Canvas* cv_ = nullptr;
    double w_ = 0, h_ = 0, scale_ = 1;
    std::vector<State> states_;
    std::vector<Seg> path_;
    std::vector<Box> clipBoxes_;  // the bounds of the clips on the canvas, each within the outer ones
    double px_ = 0, py_ = 0;
    bool hasPoint_ = false;
    bool pendingGroup_ = false;  // pop_group_to_source left a layer open, put down by the next paint or fill
};

// ---- The cairo calls on a pen (found by argument-dependent lookup; on the CPU they are cairo's own)

#define M3E_PEN_CALL(straight, emulated) \
    if (cairo_t* c = p->direct()) return straight; \
    emulated;

inline void cairo_save(Pen* p) { M3E_PEN_CALL(::cairo_save(c), p->save()) }
inline void cairo_restore(Pen* p) { M3E_PEN_CALL(::cairo_restore(c), p->restore()) }
inline void cairo_translate(Pen* p, double x, double y) { M3E_PEN_CALL(::cairo_translate(c, x, y), p->translate(x, y)) }
inline void cairo_scale(Pen* p, double x, double y) { M3E_PEN_CALL(::cairo_scale(c, x, y), p->scaleBy(x, y)) }
inline void cairo_identity_matrix(Pen* p) { M3E_PEN_CALL(::cairo_identity_matrix(c), p->identity()) }
inline void cairo_set_line_width(Pen* p, double w) { M3E_PEN_CALL(::cairo_set_line_width(c, w), p->lineWidth(w)) }
inline void cairo_set_line_cap(Pen* p, cairo_line_cap_t cap) { M3E_PEN_CALL(::cairo_set_line_cap(c, cap), p->lineCap(cap)) }
inline void cairo_set_dash(Pen* p, const double* d, int n, double off) { M3E_PEN_CALL(::cairo_set_dash(c, d, n, off), p->dash(d, n, off)) }
inline void cairo_set_operator(Pen* p, cairo_operator_t o) { M3E_PEN_CALL(::cairo_set_operator(c, o), p->op(o)) }
inline void cairo_set_source_rgba(Pen* p, double r, double g, double b, double a) { M3E_PEN_CALL(::cairo_set_source_rgba(c, r, g, b, a), p->solid(r, g, b, a)) }
inline void cairo_set_source_rgb(Pen* p, double r, double g, double b) { M3E_PEN_CALL(::cairo_set_source_rgb(c, r, g, b), p->solid(r, g, b, 1)) }
inline void cairo_set_source(Pen* p, cairo_pattern_t* pat) { M3E_PEN_CALL(::cairo_set_source(c, pat), p->pattern(pat)) }
inline void cairo_set_source_surface(Pen* p, cairo_surface_t* s, double x, double y) { M3E_PEN_CALL(::cairo_set_source_surface(c, s, x, y), p->surfaceSource(s, x, y)) }
// On a canvas the filter of a picture is the canvas's (smooth): the pattern given back is a stand-in.
inline cairo_pattern_t* cairo_get_source(Pen* p) {
    if (cairo_t* c = p->direct()) return ::cairo_get_source(c);
    static cairo_pattern_t* standIn = cairo_pattern_create_rgba(0, 0, 0, 0);
    return standIn;
}
inline void cairo_new_path(Pen* p) { M3E_PEN_CALL(::cairo_new_path(c), p->newPath()) }
inline void cairo_new_sub_path(Pen* p) { M3E_PEN_CALL(::cairo_new_sub_path(c), p->newSubPath()) }
inline void cairo_move_to(Pen* p, double x, double y) { M3E_PEN_CALL(::cairo_move_to(c, x, y), p->moveTo(x, y)) }
inline void cairo_line_to(Pen* p, double x, double y) { M3E_PEN_CALL(::cairo_line_to(c, x, y), p->lineTo(x, y)) }
inline void cairo_curve_to(Pen* p, double x1, double y1, double x2, double y2, double x3, double y3) {
    M3E_PEN_CALL(::cairo_curve_to(c, x1, y1, x2, y2, x3, y3), p->curveTo(x1, y1, x2, y2, x3, y3))
}
inline void cairo_arc(Pen* p, double cx, double cy, double r, double a0, double a1) { M3E_PEN_CALL(::cairo_arc(c, cx, cy, r, a0, a1), p->arc(cx, cy, r, a0, a1, false)) }
inline void cairo_arc_negative(Pen* p, double cx, double cy, double r, double a0, double a1) {
    M3E_PEN_CALL(::cairo_arc_negative(c, cx, cy, r, a0, a1), p->arc(cx, cy, r, a0, a1, true))
}
inline void cairo_rectangle(Pen* p, double x, double y, double w, double h) { M3E_PEN_CALL(::cairo_rectangle(c, x, y, w, h), p->rectangle(x, y, w, h)) }
inline void cairo_close_path(Pen* p) { M3E_PEN_CALL(::cairo_close_path(c), p->closePath()) }
inline void cairo_path_extents(Pen* p, double* x1, double* y1, double* x2, double* y2) {
    M3E_PEN_CALL(::cairo_path_extents(c, x1, y1, x2, y2), p->extents(*x1, *y1, *x2, *y2))
}
inline cairo_path_t* cairo_copy_path(Pen* p) {
    if (cairo_t* c = p->direct()) return ::cairo_copy_path(c);
    return p->copyPath();
}
inline void cairo_append_path(Pen* p, const cairo_path_t* path) { M3E_PEN_CALL(::cairo_append_path(c, path), p->appendPath(path)) }
inline void cairo_fill(Pen* p) { M3E_PEN_CALL(::cairo_fill(c), p->fill(false)) }
inline void cairo_fill_preserve(Pen* p) { M3E_PEN_CALL(::cairo_fill_preserve(c), p->fill(true)) }
inline void cairo_stroke(Pen* p) { M3E_PEN_CALL(::cairo_stroke(c), p->stroke(false)) }
inline void cairo_stroke_preserve(Pen* p) { M3E_PEN_CALL(::cairo_stroke_preserve(c), p->stroke(true)) }
inline void cairo_clip(Pen* p) { M3E_PEN_CALL(::cairo_clip(c), p->clip()) }
inline void cairo_reset_clip(Pen* p) { M3E_PEN_CALL(::cairo_reset_clip(c), p->resetClip()) }
inline void cairo_paint(Pen* p) { M3E_PEN_CALL(::cairo_paint(c), p->paint(1)) }
inline void cairo_paint_with_alpha(Pen* p, double a) { M3E_PEN_CALL(::cairo_paint_with_alpha(c, a), p->paint(a)) }
inline void cairo_mask_surface(Pen* p, cairo_surface_t* m, double x, double y) { M3E_PEN_CALL(::cairo_mask_surface(c, m, x, y), p->mask(m, x, y)) }
inline void cairo_push_group(Pen* p) { M3E_PEN_CALL(::cairo_push_group(c), p->pushGroup()) }
inline void cairo_pop_group_to_source(Pen* p) { M3E_PEN_CALL(::cairo_pop_group_to_source(c), p->popGroupToSource()) }
inline PangoLayout* pango_cairo_create_layout(Pen* p) {
    if (cairo_t* c = p->direct()) return ::pango_cairo_create_layout(c);
    return p->createLayout();
}
inline void pango_cairo_show_layout(Pen* p, PangoLayout* l) { M3E_PEN_CALL(::pango_cairo_show_layout(c, l), p->showLayout(l)) }

#undef M3E_PEN_CALL

}  // namespace m3e

namespace hidpi {
inline double scaleOf(m3e::Pen* p) {
    if (cairo_t* c = p->direct()) return scaleOf(c);
    return std::clamp(p->scale(), 1.0, 8.0);
}
}  // namespace hidpi
