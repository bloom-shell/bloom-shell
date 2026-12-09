// Material 3 Expressive, the foundation every new surface of the shell and its programs is drawn with: the tokens (corners, spacing,
// state layers, type roles, springs), a real spring, the animated interaction state of a control (hover, press, selection), and the
// cairo/pango primitives that use them. It knows nothing of the shell: colors come in as m3e::Rgb, so the shell and every program can
// include it. docs/design.md says how to use it; the numbers are the ones of the M3 Expressive specification.
#pragma once

#include <cairo.h>
#include <pango/pangocairo.h>

#include <algorithm>
#include <cmath>
#include <string>

namespace m3e {

// ---------------------------------------------------------------------------------------------------------------------------------------
// Color

struct Rgb {
    double r = 0, g = 0, b = 0;
};

template <class C>
Rgb rgb(const C& c) {
    return {c.r, c.g, c.b};
}

namespace detail {
inline double toLinear(double c) { return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4); }
inline double toGamma(double c) { return c <= 0.0031308 ? 12.92 * c : 1.055 * std::pow(c, 1 / 2.4) - 0.055; }
struct Lab {
    double l, a, b;
};
inline Lab toOklab(const Rgb& c) {
    const double r = toLinear(c.r), g = toLinear(c.g), b = toLinear(c.b);
    const double l = std::cbrt(0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b);
    const double m = std::cbrt(0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b);
    const double s = std::cbrt(0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b);
    return {0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s, 1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s,
            0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s};
}
inline Rgb fromOklab(const Lab& c) {
    const double l = std::pow(c.l + 0.3963377774 * c.a + 0.2158037573 * c.b, 3);
    const double m = std::pow(c.l - 0.1055613458 * c.a - 0.0638541728 * c.b, 3);
    const double s = std::pow(c.l - 0.0894841775 * c.a - 1.2914855480 * c.b, 3);
    auto out = [](double v) { return std::clamp(toGamma(v), 0.0, 1.0); };
    return {out(4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s), out(-1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s),
            out(-0.0041960863 * l - 0.7034186147 * m + 1.7076147010 * s)};
}
}  // namespace detail

// A perceptually even blend (OKLab): what color transitions and tonal mixes use, never a plain RGB lerp.
inline Rgb mix(const Rgb& a, const Rgb& b, double t) {
    t = std::clamp(t, 0.0, 1.0);
    if (t <= 0) return a;
    if (t >= 1) return b;
    const detail::Lab x = detail::toOklab(a), y = detail::toOklab(b);
    return detail::fromOklab({x.l + (y.l - x.l) * t, x.a + (y.a - x.a) * t, x.b + (y.b - x.b) * t});
}

inline void source(cairo_t* cr, const Rgb& c, double alpha = 1) { cairo_set_source_rgba(cr, c.r, c.g, c.b, alpha); }

// ---------------------------------------------------------------------------------------------------------------------------------------
// Tokens

// The corner scale. Nothing else: a radius that is not one of these is a bug. "Full" is half the height of the box, never a big number.
namespace corner {
constexpr double none = 0, xs = 4, s = 8, m = 12, l = 16, lplus = 20, xl = 28, xlplus = 32, xxl = 48;
inline double full(double height) { return height / 2; }
}  // namespace corner

// The 4 px grid.
namespace space {
constexpr double x1 = 4, x2 = 8, x3 = 12, x4 = 16, x6 = 24, x8 = 32;
}

// State layers: the content color of the control laid over its container at these opacities.
namespace state {
constexpr double hover = 0.08, focus = 0.10, pressed = 0.10, dragged = 0.16;
constexpr double disabledContent = 0.38, disabledContainer = 0.12;
}  // namespace state

// Sizes of the controls (M3 Expressive buttons and icon buttons).
namespace size {
constexpr double buttonXs = 32, buttonS = 40, buttonM = 56;
constexpr double iconXs = 20, iconS = 20, iconM = 24;
constexpr double pressedCornerXs = 8, selectedCornerXs = 12;  // (XS and S share them)
constexpr double badgeDot = 6, badgeLarge = 16;
}  // namespace size

// ---------------------------------------------------------------------------------------------------------------------------------------
// Motion

// A spring as M3 gives it: the damping ratio and the stiffness (mass 1).
struct SpringSpec {
    double ratio, stiffness;
};

// Spatial springs move things (position, size, corners, shape) and may overshoot; effects springs change color and opacity and never do.
// Fast for small controls, default for panels and cards, slow for what covers the screen.
namespace springs {
constexpr SpringSpec fastSpatial{0.6, 800}, defaultSpatial{0.8, 380}, slowSpatial{0.8, 200};
constexpr SpringSpec fastEffects{1.0, 3800}, defaultEffects{1.0, 1600}, slowEffects{1.0, 800};
}  // namespace springs

// Set by the program from its settings (the shell: animations off). Springs then jump to their target, so everything still ends right.
inline bool& reducedMotion() {
    static bool on = false;
    return on;
}

// A value that follows its target on a spring. It keeps its velocity when the target changes, so an interrupted motion turns around
// smoothly instead of starting over.
struct Spring {
    double value = 0, velocity = 0, target = 0;
    SpringSpec spec = springs::defaultSpatial;

    Spring() = default;
    explicit Spring(SpringSpec s, double v = 0) : value(v), target(v), spec(s) {}

    void to(double t) {
        target = t;
        if (reducedMotion()) snap(t);
    }
    void snap(double v) {
        value = target = v;
        velocity = 0;
    }
    bool moving() const { return value != target || velocity != 0; }

    // Advances `dt` seconds; returns whether it still moves (then the caller asks for another frame).
    bool step(double dt) {
        if (!moving()) return false;
        if (reducedMotion()) { snap(target); return false; }
        const double k = spec.stiffness, c = 2 * spec.ratio * std::sqrt(k);
        dt = std::clamp(dt, 0.0, 0.1);
        constexpr double h = 1.0 / 480;
        for (double left = dt; left > 0; left -= h) {
            const double s = std::min(h, left);
            velocity += (-k * (value - target) - c * velocity) * s;
            value += velocity * s;
        }
        if (std::abs(value - target) < 1e-3 && std::abs(velocity) < 1e-2) snap(target);
        return moving();
    }
};

// Seconds since the last call for this clock, for stepping springs once per frame (the first call gives one 60 Hz frame).
struct FrameClock {
    double last = -1;
    double tick(double now) {
        const double dt = last < 0 ? 1.0 / 60 : std::clamp(now - last, 0.0, 0.1);
        last = now;
        return dt;
    }
    void rest() { last = -1; }
};

// The animated state of one control: hover and press fade on fast effects springs, the press morph and the selection change of shape run on
// fast spatial springs (they may overshoot a little, which is the expressive part).
struct Interaction {
    Spring hover{springs::fastEffects}, press{springs::fastEffects}, morph{springs::fastSpatial}, select{springs::fastSpatial};

    void update(bool hovered, bool pressed, bool selected = false) {
        hover.to(hovered ? 1 : 0);
        press.to(pressed ? 1 : 0);
        morph.to(pressed ? 1 : 0);
        select.to(selected ? 1 : 0);
    }
    void snap(bool hovered, bool pressed, bool selected = false) {
        hover.snap(hovered ? 1 : 0);
        press.snap(pressed ? 1 : 0);
        morph.snap(pressed ? 1 : 0);
        select.snap(selected ? 1 : 0);
    }
    bool step(double dt) {
        bool m = hover.step(dt);
        m = press.step(dt) || m;
        m = morph.step(dt) || m;
        return select.step(dt) || m;
    }
    bool moving() const { return hover.moving() || press.moving() || morph.moving() || select.moving(); }

    // The opacity of the state layer: pressed replaces hover, it does not add to it.
    double layer() const { return std::max(std::clamp(hover.value, 0.0, 1.0) * state::hover, std::clamp(press.value, 0.0, 1.0) * state::pressed); }

    // The corner radius of a control of `height`: full at rest, `selectedCorner` when selected, `pressedCorner` while pressed.
    double corner(double height, double pressedCorner = size::pressedCornerXs, double selectedCorner = size::selectedCornerXs) const {
        const double rest = corner::full(height) + (selectedCorner - corner::full(height)) * select.value;
        return std::clamp(rest + (pressedCorner - rest) * morph.value, 0.0, height / 2);
    }
};

// ---------------------------------------------------------------------------------------------------------------------------------------
// Shapes

struct Box {
    double x = 0, y = 0, w = 0, h = 0;
    bool contains(double px, double py) const { return px >= x && px < x + w && py >= y && py < y + h; }
    Box inset(double d) const { return {x + d, y + d, w - 2 * d, h - 2 * d}; }
};

// A rounded rectangle with its own radius per corner (top-left, top-right, bottom-right, bottom-left), each clamped to fit.
inline void path(cairo_t* cr, const Box& b, double tl, double tr, double br, double bl) {
    const double most = std::min(b.w, b.h) / 2;
    tl = std::clamp(tl, 0.0, most), tr = std::clamp(tr, 0.0, most), br = std::clamp(br, 0.0, most), bl = std::clamp(bl, 0.0, most);
    cairo_new_sub_path(cr);
    cairo_arc(cr, b.x + b.w - tr, b.y + tr, tr, -M_PI / 2, 0);
    cairo_arc(cr, b.x + b.w - br, b.y + b.h - br, br, 0, M_PI / 2);
    cairo_arc(cr, b.x + bl, b.y + b.h - bl, bl, M_PI / 2, M_PI);
    cairo_arc(cr, b.x + tl, b.y + tl, tl, M_PI, 3 * M_PI / 2);
    cairo_close_path(cr);
}
inline void path(cairo_t* cr, const Box& b, double radius) { path(cr, b, radius, radius, radius, radius); }

inline void fill(cairo_t* cr, const Box& b, double radius, const Rgb& c, double alpha = 1) {
    if (alpha <= 0 || b.w <= 0 || b.h <= 0) return;
    path(cr, b, radius);
    source(cr, c, alpha);
    cairo_fill(cr);
}

// A container with its state layer on top (`content` is the color of what sits on the container).
inline void container(cairo_t* cr, const Box& b, double radius, const Rgb& fillColor, double fillAlpha, const Rgb& content, double layer) {
    fill(cr, b, radius, fillColor, fillAlpha);
    fill(cr, b, radius, content, layer);
}

// The linear progress indicator: active part, a 4 px gap, the track, and the stop dot at the end of the track.
inline void linearProgress(cairo_t* cr, const Box& b, double fraction, const Rgb& active, const Rgb& track) {
    fraction = std::clamp(fraction, 0.0, 1.0);
    const double h = b.h, gap = space::x1, r = h / 2;
    const double aw = fraction <= 0 ? 0 : std::max(h, b.w * fraction);
    if (aw > 0) fill(cr, {b.x, b.y, std::min(aw, b.w), h}, r, active);
    const double tx = aw > 0 ? b.x + aw + gap : b.x, tw = b.x + b.w - tx;
    if (fraction < 1 && tw >= h) {
        fill(cr, {tx, b.y, tw, h}, r, track);
        const double dot = std::min(h, 4.0);
        cairo_new_sub_path(cr);
        cairo_arc(cr, b.x + b.w - h / 2, b.y + h / 2, dot / 2, 0, 2 * M_PI);
        source(cr, active);
        cairo_fill(cr);
    }
}

// ---------------------------------------------------------------------------------------------------------------------------------------
// Type

struct TypeRole {
    double size, line, tracking;
    int weight, emphasizedWeight;
};

namespace type {
constexpr TypeRole displayLarge{57, 64, -0.25, 400, 500}, displayMedium{45, 52, 0, 400, 500}, displaySmall{36, 44, 0, 400, 500};
constexpr TypeRole headlineLarge{32, 40, 0, 400, 500}, headlineMedium{28, 36, 0, 400, 500}, headlineSmall{24, 32, 0, 400, 500};
constexpr TypeRole titleLarge{22, 28, 0, 400, 500}, titleMedium{16, 24, 0.15, 500, 700}, titleSmall{14, 20, 0.1, 500, 700};
constexpr TypeRole bodyLarge{16, 24, 0.5, 400, 500}, bodyMedium{14, 20, 0.25, 400, 500}, bodySmall{12, 16, 0.4, 400, 500};
constexpr TypeRole labelLarge{14, 20, 0.1, 500, 700}, labelMedium{12, 16, 0.5, 500, 700}, labelSmall{11, 16, 0.5, 500, 700};
}  // namespace type

struct TextStyle {
    TypeRole role = type::bodyMedium;
    bool emphasized = false;
    bool tabular = false;  // tabular figures: numbers that change keep their width
};

// Sets `layout` up for `text` in `style`, with the shell's font ("Sans"). The weight goes in as a font variation and as a pango weight
// below "bold", so the shell's own weight rules (they rewrite regular and bold text) leave the role's weight alone. The optical size stays at
// the font's default (18), as in the QML shell: Pango would follow the pixel size, which draws small text wider and flatter.
inline void setText(PangoLayout* layout, const std::string& text, const TextStyle& style) {
    // Rendered as Qt 6 renders the QML shell's text (compared pixel by pixel against Quickshell): FreeType's light hinting, which snaps
    // the outlines to the pixel grid vertically only (the x-height, the bars), and the glyphs placed at fractional x (unrounded advances,
    // subpixel positions), which keeps them soft across. Whole-pixel advances make the spacing uneven by a pixel here and there and the text
    // look hard; full hinting snaps the stems too and looks coarse. The baselines go on whole pixels where the layout is drawn (showLayout).
    PangoContext* context = pango_layout_get_context(layout);
    const cairo_font_options_t* current = pango_cairo_context_get_font_options(context);
    if (!current || cairo_font_options_get_hint_metrics(current) != CAIRO_HINT_METRICS_OFF || cairo_font_options_get_hint_style(current) != CAIRO_HINT_STYLE_SLIGHT) {
        cairo_font_options_t* fo = current ? cairo_font_options_copy(current) : cairo_font_options_create();
        cairo_font_options_set_antialias(fo, CAIRO_ANTIALIAS_GRAY);
        cairo_font_options_set_hint_style(fo, CAIRO_HINT_STYLE_SLIGHT);
        cairo_font_options_set_hint_metrics(fo, CAIRO_HINT_METRICS_OFF);
        pango_cairo_context_set_font_options(context, fo);
        cairo_font_options_destroy(fo);
        pango_context_set_round_glyph_positions(context, FALSE);
        pango_layout_context_changed(layout);
    }
    const int weight = style.emphasized ? style.role.emphasizedWeight : style.role.weight;
    PangoFontDescription* fd = pango_font_description_from_string("Sans");
    pango_font_description_set_absolute_size(fd, style.role.size * PANGO_SCALE);
    pango_font_description_set_weight(fd, weight <= 400 ? PANGO_WEIGHT_NORMAL : weight < 600 ? PANGO_WEIGHT_MEDIUM : PANGO_WEIGHT_SEMIBOLD);
    pango_font_description_set_variations(fd, ("wght=" + std::to_string(weight) + ",opsz=18").c_str());
    pango_layout_set_font_description(layout, fd);
    pango_font_description_free(fd);
    PangoAttrList* attrs = pango_attr_list_new();
    if (style.role.tracking != 0) pango_attr_list_insert(attrs, pango_attr_letter_spacing_new(static_cast<int>(style.role.tracking * PANGO_SCALE)));
    if (style.tabular) pango_attr_list_insert(attrs, pango_attr_font_features_new("tnum"));
    pango_layout_set_attributes(layout, attrs);
    pango_attr_list_unref(attrs);
    pango_layout_set_text(layout, text.c_str(), static_cast<int>(text.size()));
}

// Draws `layout` with its top-left at (x, y), as Qt places text: x on a whole device pixel, and each line's baseline on a whole device
// pixel (unhinted metrics leave them between two, which would smear the vertically hinted glyphs over both).
inline void showLayout(cairo_t* cr, PangoLayout* layout, double x, double y) {
    double dx = x, dy = y;
    cairo_user_to_device(cr, &dx, &dy);
    dx = std::round(dx);
    PangoLayoutIter* it = pango_layout_get_iter(layout);
    do {
        PangoLayoutLine* line = pango_layout_iter_get_line_readonly(it);
        PangoRectangle logical{};
        pango_layout_iter_get_line_extents(it, nullptr, &logical);
        double bx = dx + double(logical.x) / PANGO_SCALE, by = std::round(dy + double(pango_layout_iter_get_baseline(it)) / PANGO_SCALE);
        cairo_device_to_user(cr, &bx, &by);
        cairo_move_to(cr, bx, by);
        pango_cairo_show_layout_line(cr, line);
    } while (pango_layout_iter_next_line(it));
    pango_layout_iter_free(it);
}

inline double textWidth(PangoLayout* layout, const std::string& text, const TextStyle& style) {
    setText(layout, text, style);
    int w = 0, h = 0;
    pango_layout_get_pixel_size(layout, &w, &h);
    return w;
}

// Draws `text` with its line box centred on `cy` (the role's line height, not the ink, so rows of mixed roles line up). Returns the width.
inline double text(cairo_t* cr, PangoLayout* layout, const std::string& s, const TextStyle& style, double x, double cy, const Rgb& c, double alpha = 1) {
    setText(layout, s, style);
    int w = 0, h = 0;
    pango_layout_get_pixel_size(layout, &w, &h);
    source(cr, c, alpha);
    showLayout(cr, layout, x, cy - h / 2.0);
    pango_layout_set_attributes(layout, nullptr);
    return w;
}

// Draws `text` with its ink (the drawn glyphs, not the line box) centred on (cx, cy): for a lone glyph in a shape, a number in a
// circle, whose side bearings and place in the line box are not symmetric (CJK numerals sit low and right in theirs).
inline void textInkCentered(cairo_t* cr, PangoLayout* layout, const std::string& s, const TextStyle& style, double cx, double cy, const Rgb& c, double alpha = 1) {
    setText(layout, s, style);
    PangoRectangle ink{}, logical{};
    pango_layout_get_extents(layout, &ink, &logical);
    const double ix = double(ink.x) / PANGO_SCALE, iy = double(ink.y) / PANGO_SCALE, iw = double(ink.width) / PANGO_SCALE, ih = double(ink.height) / PANGO_SCALE;
    source(cr, c, alpha);
    showLayout(cr, layout, cx - ix - iw / 2, cy - iy - ih / 2);
    pango_layout_set_attributes(layout, nullptr);
}

}  // namespace m3e
