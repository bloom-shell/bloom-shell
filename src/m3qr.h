#pragma once
// A QR code drawn in the Material 3 Expressive style of the Android 16 share sheet. The finder patterns become rings with an M3 shape
// turning inside; the data is laid out as rounded dashes (along a row or a column, some in two colours), dots, rounded squares and, for
// a 2 x 2 block, a larger M3 shape (a circle, a cookie, a clover...), in two tones with a rare third; the light modules and the margin
// show a faint texture of the same marks, some of the margin's floating about; the whole code sits on a four-lobed M3 shape. Only the
// finders' shapes turn.
// It stays readable: the finders keep their 1:1:3:1:1 proportions on every line through their centre, every mark covers the centre of
// each of its modules, the texture is faint, and the code is made with the highest error correction (H), which absorbs the rest.
// The modules come from the caller (a square grid, true for dark); this header lays them out and draws them with cairo. The layout is
// fixed for a grid (each choice is a hash of the module's place), so a code looks the same every time it is shown.

#include <cairo.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace m3qr {

struct Grid {
    int n = 0;
    std::vector<unsigned char> dark;  // n * n, row by row (no quiet zone)
    bool at(int x, int y) const { return x >= 0 && y >= 0 && x < n && y < n && dark[y * n + x]; }
};

enum class Kind { Dot, Square, Dash, Block };

// One mark of the data: a dot or a rounded square (one module), a dash of `len` modules along a row or a column (`split`: the module
// where its second colour starts, 0: one colour), or a shape over a 2 x 2 block.
struct Piece {
    Kind kind = Kind::Dot;
    int x = 0, y = 0, len = 1;
    bool vertical = false;
    int tone = 0, tone2 = 0;  // 0: the main tone, 1: the second, 2: the rare accent
    int split = 0;
    int shape = 0;            // a Block's shape (an index into Style::blockShapes)
};

// A faint mark of the texture: on a light module, or in the margin around the code (outside the grid).
struct Faint {
    double x = 0, y = 0;  // in modules, from the grid's top left corner
    bool square = false;
    double alpha = 1;
    double drift = 0;          // how far it floats about its place (modules; 0: it stays), only in the margin
    double phase = 0;
    int loopsX = 1, loopsY = 1;  // its swings across and down in one loop of the animation (whole numbers: it comes back where it began)
};

// The animation repeats exactly: the finders' shapes turn half a turn in a loop (every scallop count used is a divisor of two), and the
// floating squares swing a whole number of times in it.
constexpr double kTurn = 0.3;               // radians a second
constexpr double kLoop = M_PI / kTurn;      // seconds

inline uint32_t hash(int x, int y, uint32_t salt = 0) {
    uint32_t h = static_cast<uint32_t>(x) * 0x9E3779B1u ^ static_cast<uint32_t>(y) * 0x85EBCA77u ^ salt * 0xC2B2AE3Du;
    h ^= h >> 15;
    h *= 0x2C1B3C6Du;
    h ^= h >> 12;
    h *= 0x297A2D39u;
    h ^= h >> 15;
    return h;
}
inline double unit(int x, int y, uint32_t salt) { return (hash(x, y, salt) & 0xFFFFFF) / double(0x1000000); }

inline std::vector<int> alignmentCentres(int n) {
    const int version = (n - 17) / 4;
    if (version < 2) return {};
    const int count = version / 7 + 2;
    const int step = (version * 8 + count * 3 + 5) / (count * 4 - 4) * 2;
    std::vector<int> out = {6};
    for (int pos = n - 7; static_cast<int>(out.size()) < count; pos -= step) out.insert(out.begin() + 1, pos);
    return out;
}
inline std::vector<std::pair<int, int>> alignmentPatterns(int n) {
    std::vector<std::pair<int, int>> out;
    const auto c = alignmentCentres(n);
    for (int ay : c)
        for (int ax : c)
            if (!((ax < 9 && ay < 9) || (ax > n - 10 && ay < 9) || (ax < 9 && ay > n - 10))) out.push_back({ax, ay});
    return out;
}
// The modules the patterns cover: the finders with their separators, and the alignment patterns.
inline std::vector<unsigned char> patternMask(int n) {
    std::vector<unsigned char> mask(n * n, 0);
    auto box = [&](int x0, int y0, int size) {
        for (int y = std::max(0, y0); y < std::min(n, y0 + size); y++)
            for (int x = std::max(0, x0); x < std::min(n, x0 + size); x++) mask[y * n + x] = 1;
    };
    box(0, 0, 8);
    box(n - 8, 0, 8);
    box(0, n - 8, 8);
    for (const auto& [ax, ay] : alignmentPatterns(n)) box(ax - 2, ay - 2, 5);
    return mask;
}

struct Layout {
    std::vector<Piece> data;
    std::vector<Faint> faint;
};

inline int toneAt(int x, int y) {
    const double u = unit(x, y, 7);
    return u < 0.05 ? 2 : u < 0.55 ? 0 : 1;
}

// Lays the code out. `blockShapes`: how many shapes a 2 x 2 block may take (Style::blockShapes).
inline Layout layout(const Grid& g, int blockShapes, int maxLen = 4) {
    const int n = g.n;
    Layout out;
    std::vector<unsigned char> used = patternMask(n);
    const std::vector<unsigned char> pattern = used;
    auto free = [&](int x, int y) { return g.at(x, y) && !used[y * n + x]; };
    auto take = [&](int x, int y) { used[y * n + x] = 1; };
    // A few 2 x 2 blocks become shapes (not every one: the dashes carry the look).
    for (int y = 0; y + 1 < n; y++)
        for (int x = 0; x + 1 < n; x++)
            if (free(x, y) && free(x + 1, y) && free(x, y + 1) && free(x + 1, y + 1) && unit(x, y, 1) < 0.45) {
                Piece p;
                p.kind = Kind::Block;
                p.x = x;
                p.y = y;
                const double u = unit(x, y, 2);
                p.shape = static_cast<int>(u * blockShapes) % std::max(1, blockShapes);
                p.tone = toneAt(x, y) == 2 ? 0 : toneAt(x, y);
                out.data.push_back(p);
                take(x, y), take(x + 1, y), take(x, y + 1), take(x + 1, y + 1);
            }
    auto runs = [&](bool vertical, int minLen) {
        for (int a = 0; a < n; a++)
            for (int b = 0; b < n;) {
                const int x = vertical ? a : b, y = vertical ? b : a;
                if (!free(x, y)) { b++; continue; }
                int len = 0;
                while (b + len < n && len < maxLen && free(vertical ? a : b + len, vertical ? b + len : a)) len++;
                if (len >= minLen) {
                    Piece p;
                    p.kind = Kind::Dash;
                    p.x = x;
                    p.y = y;
                    p.len = len;
                    p.vertical = vertical;
                    p.tone = toneAt(x, y) == 2 ? 1 : toneAt(x, y);
                    if (len >= 2 && unit(x, y, 4) < 0.35) {  // (cut in two at a module's edge)
                        p.split = 1 + static_cast<int>(unit(x, y, 5) * (len - 1));
                        p.tone2 = unit(x, y, 10) < 0.5 ? p.tone : p.tone == 0 ? 1 : 0;  // (cut, in one colour or in two)
                    }
                    out.data.push_back(p);
                    for (int i = 0; i < len; i++) take(vertical ? x : x + i, vertical ? y + i : y);
                }
                b += std::max(1, len);
            }
    };
    runs(true, 3);
    runs(false, 2);
    runs(true, 2);
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++)
            if (free(x, y)) {
                Piece p;
                p.x = x;
                p.y = y;
                p.tone = toneAt(x, y);
                p.kind = p.tone == 2 || unit(x, y, 6) < 0.35 ? Kind::Square : Kind::Dot;
                out.data.push_back(p);
            }
    // The texture: most light modules, and the margin, thinning out away from the code.
    for (int y = -4; y < n + 4; y++)
        for (int x = -4; x < n + 4; x++) {
            const bool inside = x >= 0 && y >= 0 && x < n && y < n;
            if (inside && (g.at(x, y) || pattern[y * n + x])) continue;
            const double away = inside ? 0 : std::max({-x, -y, x - n + 1, y - n + 1, 0});
            const double keep = inside ? 0.7 : 0.45 - 0.1 * away;
            if (unit(x, y, 8) >= keep) continue;
            Faint f{x + 0.5, y + 0.5, unit(x, y, 9) < 0.6, inside ? 1.0 : 0.8 - 0.15 * away};
            if (!inside && unit(x, y, 11) < 0.3) {  // (some of the margin's squares float about, slowly, each its own way)
                f.square = true;
                f.drift = 0.25 + 0.35 * unit(x, y, 12);
                f.phase = 2 * M_PI * unit(x, y, 13);
                f.loopsX = 1 + static_cast<int>(unit(x, y, 14) * 2);
                f.loopsY = f.loopsX == 1 ? 2 : 1;
            }
            out.faint.push_back(f);
        }
    return out;
}

using Rgb = std::array<double, 3>;
struct Style {
    Rgb container{0.90, 0.88, 0.95};             // the shape the code sits on
    Rgb tones[3] = {{0.38, 0.35, 0.58}, {0.36, 0.35, 0.40}, {0.49, 0.29, 0.39}};  // main, second, rare accent
    Rgb faint{0.80, 0.78, 0.86};                 // the texture
    Rgb finder{0.38, 0.35, 0.58};                // the finders' rings and shapes
    int finderLobes[3] = {8, 6, 10};             // the scallops of the finders' shapes: top left, top right, bottom left (as the share sheet's)
    double gap = 0.25;                           // the break where a dash is cut in two (of a module)
    std::vector<std::string> blockShapes = {"Circle", "Cookie7Sided", "Cookie4Sided", "Sunny", "Clover4Leaf"};
    double inset = 0.1;  // how far a mark keeps from its modules' edges (of a module)
    double t = 0;        // seconds: the finders' shapes turn and the margin's squares float with it
};

// A cookie of `lobes` round scallops around (0, 0), `r` to the tips of its scallops (the M3 cookie shapes, for any count of them).
inline void cookiePath(cairo_t* cr, double r, int lobes) {
    constexpr int kSteps = 240;
    const double depth = std::clamp(0.7 / lobes, 0.06, 0.11);  // (fewer scallops dip a little deeper, as the M3 cookies do)
    cairo_new_sub_path(cr);
    for (int i = 0; i <= kSteps; i++) {
        const double a = 2 * M_PI * i / kSteps;
        // (a raised cosine: the tips and the notches between them are both round)
        const double wave = 0.5 + 0.5 * std::cos(lobes * a);
        const double rr = r * (1 - depth + depth * wave);
        cairo_line_to(cr, rr * std::cos(a), rr * std::sin(a));
    }
    cairo_close_path(cr);
}

using ShapeFn = std::function<void(cairo_t*, const std::string&, double, double, double)>;

inline void source(cairo_t* cr, const Rgb& c, double a = 1) { cairo_set_source_rgba(cr, c[0], c[1], c[2], a); }

// A dash's outline from module a to module b (inclusive) of its run, round where the run ends, square where its colours meet.
inline void dashPath(cairo_t* cr, double x, double y, double m, const Piece& p, int a, int b, double inset, double gap) {
    const double r = m / 2 - inset * m;
    const bool roundStart = a == 0, roundEnd = b == p.len - 1;
    const double c0 = (p.vertical ? p.y : p.x) + a + 0.5, c1 = (p.vertical ? p.y : p.x) + b + 0.5, across = (p.vertical ? p.x : p.y) + 0.5;
    auto pt = [&](double along, double side) {
        return p.vertical ? std::pair<double, double>{x + (across + side) * m, y + along * m} : std::pair<double, double>{x + along * m, y + (across + side) * m};
    };
    cairo_new_sub_path(cr);
    const double s = (r / m);
    const double start = roundStart ? c0 : c0 - 0.5 + gap / 2, end = roundEnd ? c1 : c1 + 0.5 - gap / 2;
    // (drawn in "along / across" terms, then turned to x / y)
    if (!p.vertical) {
        if (roundEnd) cairo_arc(cr, x + end * m, y + across * m, r, -M_PI / 2, M_PI / 2);
        else { auto [ex, ey] = pt(end, -s); cairo_line_to(cr, ex, ey); auto [fx, fy] = pt(end, s); cairo_line_to(cr, fx, fy); }
        if (roundStart) cairo_arc(cr, x + start * m, y + across * m, r, M_PI / 2, 3 * M_PI / 2);
        else { auto [sx, sy] = pt(start, s); cairo_line_to(cr, sx, sy); auto [tx, ty] = pt(start, -s); cairo_line_to(cr, tx, ty); }
    } else {
        if (roundStart) cairo_arc(cr, x + across * m, y + start * m, r, M_PI, 2 * M_PI);
        else { auto [sx, sy] = pt(start, -s); cairo_line_to(cr, sx, sy); auto [tx, ty] = pt(start, s); cairo_line_to(cr, tx, ty); }
        if (roundEnd) cairo_arc(cr, x + across * m, y + end * m, r, 0, M_PI);
        else { auto [ex, ey] = pt(end, s); cairo_line_to(cr, ex, ey); auto [fx, fy] = pt(end, -s); cairo_line_to(cr, fx, fy); }
    }
    cairo_close_path(cr);
}

// The margin the container adds around the code, in modules: the light quiet zone the readers need, with the texture in it.
constexpr double kMargin = 3;

// The container: a square whose round corners swell into lobes and whose sides dip in a little between them (as the share sheet's).
inline void containerPath(cairo_t* cr, double x, double y, double size) {
    const double r = size * 0.24, dip = size * 0.035;
    const double l = x, t = y, rr = x + size, b = y + size, mx = x + size / 2, my = y + size / 2;
    cairo_new_sub_path(cr);
    cairo_move_to(cr, l + r, t);
    cairo_curve_to(cr, l + r + (mx - l - r) * 0.5, t, mx - size * 0.12, t + dip, mx, t + dip);
    cairo_curve_to(cr, mx + size * 0.12, t + dip, rr - r - (rr - r - mx) * 0.5, t, rr - r, t);
    cairo_arc(cr, rr - r, t + r, r, -M_PI / 2, 0);
    cairo_curve_to(cr, rr, t + r + (my - t - r) * 0.5, rr - dip, my - size * 0.12, rr - dip, my);
    cairo_curve_to(cr, rr - dip, my + size * 0.12, rr, b - r - (b - r - my) * 0.5, rr, b - r);
    cairo_arc(cr, rr - r, b - r, r, 0, M_PI / 2);
    cairo_curve_to(cr, rr - r - (rr - r - mx) * 0.5, b, mx + size * 0.12, b - dip, mx, b - dip);
    cairo_curve_to(cr, mx - size * 0.12, b - dip, l + r + (mx - l - r) * 0.5, b, l + r, b);
    cairo_arc(cr, l + r, b - r, r, M_PI / 2, M_PI);
    cairo_curve_to(cr, l, b - r - (b - r - my) * 0.5, l + dip, my + size * 0.12, l + dip, my);
    cairo_curve_to(cr, l + dip, my - size * 0.12, l, t + r + (my - t - r) * 0.5, l, t + r);
    cairo_arc(cr, l + r, t + r, r, M_PI, 3 * M_PI / 2);
    cairo_close_path(cr);
}

// Draws the code with its container in the square (x, y, size): the grid's modules span the middle n / (n + 2 * kMargin) of it.
// What a call draws: what never moves (it can be drawn once and kept), what moves (the finders' cookies, the floating squares), or both.
enum Layers { kStill = 1, kMoving = 2, kAll = 3 };

inline void draw(cairo_t* cr, const Grid& g, const Layout& lay, double x, double y, double size, const Style& st, const ShapeFn& shape, int layers = kAll) {
    const double total = g.n + 2 * kMargin, m = size / total;
    const double ox = x + kMargin * m, oy = y + kMargin * m;
    const bool still = layers & kStill, moving = layers & kMoving;
    cairo_save(cr);
    // The container: a four-lobed shape, its lobes at the corners.
    containerPath(cr, x, y, size);
    if (still) {
        source(cr, st.container);
        cairo_fill_preserve(cr);
    }
    cairo_save(cr);
    cairo_clip(cr);  // (the texture stays on it)
    // The texture.
    source(cr, st.faint);
    for (const Faint& f : lay.faint) {
        if (!(f.drift > 0 ? moving : still)) continue;
        double fx = f.x, fy = f.y;
        if (f.drift > 0) {
            const double w = 2 * M_PI / kLoop;
            fx += f.drift * std::sin(f.loopsX * w * st.t + f.phase);
            fy += f.drift * std::sin(f.loopsY * w * st.t + f.phase * 1.7);
        }
        const double cx = ox + fx * m, cy = oy + fy * m, r = m * 0.36;
        cairo_new_sub_path(cr);
        if (f.square) {
            const double h = r, k = r * 0.45;
            cairo_arc(cr, cx + h - k, cy - h + k, k, -M_PI / 2, 0);
            cairo_arc(cr, cx + h - k, cy + h - k, k, 0, M_PI / 2);
            cairo_arc(cr, cx - h + k, cy + h - k, k, M_PI / 2, M_PI);
            cairo_arc(cr, cx - h + k, cy - h + k, k, M_PI, 3 * M_PI / 2);
        } else cairo_arc(cr, cx, cy, r, 0, 2 * M_PI);
        cairo_close_path(cr);
        cairo_save(cr);
        source(cr, st.faint, std::clamp(f.alpha, 0.0, 1.0));
        cairo_fill(cr);
        cairo_restore(cr);
    }
    cairo_restore(cr);
    // The data.
    if (still) for (const Piece& p : lay.data) {
        const double cx = ox + (p.x + 0.5) * m, cy = oy + (p.y + 0.5) * m;
        switch (p.kind) {
        case Kind::Dot:
            cairo_new_sub_path(cr);
            cairo_arc(cr, cx, cy, m / 2 - st.inset * m, 0, 2 * M_PI);
            source(cr, st.tones[p.tone]);
            cairo_fill(cr);
            break;
        case Kind::Square: {
            const double h = m / 2 - st.inset * m, k = h * 0.4;
            cairo_new_sub_path(cr);
            cairo_arc(cr, cx + h - k, cy - h + k, k, -M_PI / 2, 0);
            cairo_arc(cr, cx + h - k, cy + h - k, k, 0, M_PI / 2);
            cairo_arc(cr, cx - h + k, cy + h - k, k, M_PI / 2, M_PI);
            cairo_arc(cr, cx - h + k, cy - h + k, k, M_PI, 3 * M_PI / 2);
            cairo_close_path(cr);
            source(cr, st.tones[p.tone]);
            cairo_fill(cr);
            break;
        }
        case Kind::Dash:
            if (p.split > 0) {
                dashPath(cr, ox, oy, m, p, 0, p.split - 1, st.inset, st.gap);
                source(cr, st.tones[p.tone]);
                cairo_fill(cr);
                dashPath(cr, ox, oy, m, p, p.split, p.len - 1, st.inset, st.gap);
                source(cr, st.tones[p.tone2]);
                cairo_fill(cr);
            } else {
                dashPath(cr, ox, oy, m, p, 0, p.len - 1, st.inset, 0);
                source(cr, st.tones[p.tone]);
                cairo_fill(cr);
            }
            break;
        case Kind::Block: {
            const double bx = ox + (p.x + 1) * m, by = oy + (p.y + 1) * m, s = 2 * m * (1 - st.inset * 0.6);
            cairo_save(cr);
            cairo_translate(cr, bx, by);
            shape(cr, st.blockShapes[p.shape], -s / 2, -s / 2, s);
            source(cr, st.tones[p.tone]);
            cairo_fill(cr);
            cairo_restore(cr);
            break;
        }
        }
    }
    // The finders: a ring as wide as a module around a turning shape a little over three modules across.
    const int corners[3][2] = {{0, 0}, {g.n - 7, 0}, {0, g.n - 7}};
    source(cr, st.finder);
    for (int i = 0; i < 3; i++) {
        const double cx = ox + (corners[i][0] + 3.5) * m, cy = oy + (corners[i][1] + 3.5) * m;
        if (still) {
            cairo_new_sub_path(cr);
            cairo_arc(cr, cx, cy, 3.5 * m, 0, 2 * M_PI);
            cairo_new_sub_path(cr);
            cairo_arc_negative(cr, cx, cy, 2.5 * m, 2 * M_PI, 0);
            cairo_fill(cr);
        }
        if (!moving) continue;
        cairo_save(cr);
        cairo_translate(cr, cx, cy);
        cairo_rotate(cr, st.t * kTurn + i * 0.7);
        cookiePath(cr, 1.65 * m, st.finderLobes[i]);
        cairo_fill(cr);
        cairo_restore(cr);
    }
    // The alignment patterns: a ring five modules across and a dot.
    source(cr, st.tones[1]);
    if (still) for (const auto& [ax, ay] : alignmentPatterns(g.n)) {
        const double cx = ox + (ax + 0.5) * m, cy = oy + (ay + 0.5) * m;
        cairo_new_sub_path(cr);
        cairo_arc(cr, cx, cy, 2.5 * m, 0, 2 * M_PI);
        cairo_new_sub_path(cr);
        cairo_arc_negative(cr, cx, cy, 1.5 * m, 2 * M_PI, 0);
        cairo_new_sub_path(cr);
        cairo_arc(cr, cx, cy, 0.5 * m, 0, 2 * M_PI);
        cairo_fill(cr);
    }
    cairo_restore(cr);
}

}  // namespace m3qr
