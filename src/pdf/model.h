// View3r: where the pages go. No window and no drawing in here (so it can be tested alone): the pages of a document stacked in one column,
// at a zoom and a turn, and the zoom that makes them fit the window.
#pragma once
#include <algorithm>
#include <cmath>
#include <vector>

namespace pv {

struct Size { double w = 0, h = 0; };  // in points (1/72 inch), as the document gives them, before any turn

// The size of a page once it is turned (0..3 quarter turns clockwise).
inline Size turned(Size s, int rot) { return (rot & 1) ? Size{s.h, s.w} : s; }

struct Layout {
    std::vector<double> top, w, h;  // of each page, in pixels at this zoom (top: from the top of the column)
    double total = 0;               // the height of the column
    double widest = 0;              // the width of the widest page
};

inline Layout layoutPages(const std::vector<Size>& pages, double zoom, int rot, double gap) {
    Layout l;
    double y = 0;
    for (const Size& p : pages) {
        const Size t = turned(p, rot);
        l.top.push_back(y);
        l.w.push_back(t.w * zoom);
        l.h.push_back(t.h * zoom);
        l.widest = std::max(l.widest, t.w * zoom);
        y += t.h * zoom + gap;
    }
    l.total = pages.empty() ? 0 : y - gap;
    return l;
}

// The page that is at `y` in the column (the one before the gap, when y is in a gap).
inline int pageAt(const Layout& l, double y) {
    if (l.top.empty()) return -1;
    const auto it = std::upper_bound(l.top.begin(), l.top.end(), y);
    return it == l.top.begin() ? 0 : static_cast<int>(it - l.top.begin()) - 1;
}

// The zoom that puts the widest page across `viewW` (with a margin on each side).
inline double fitWidth(const std::vector<Size>& pages, int rot, double viewW, double margin) {
    double widest = 0;
    for (const Size& p : pages) widest = std::max(widest, turned(p, rot).w);
    return widest > 0 ? std::max(0.05, (viewW - 2 * margin) / widest) : 1;
}
// The zoom that puts a whole page in the window.
inline double fitPage(Size page, int rot, double viewW, double viewH, double margin) {
    const Size t = turned(page, rot);
    if (t.w <= 0 || t.h <= 0) return 1;
    return std::max(0.05, std::min((viewW - 2 * margin) / t.w, (viewH - 2 * margin) / t.h));
}

struct Pt { double x = 0, y = 0; };
struct Box { double x = 0, y = 0, w = 0, h = 0; };

// A point of a page (in points, from its top left corner, as the document has it) to the point on the screen, in pixels from the corner of the turned page.
inline Pt toView(Pt p, Size page, int rot, double zoom) {
    switch (rot & 3) {
        case 1: return {(page.h - p.y) * zoom, p.x * zoom};
        case 2: return {(page.w - p.x) * zoom, (page.h - p.y) * zoom};
        case 3: return {p.y * zoom, (page.w - p.x) * zoom};
        default: return {p.x * zoom, p.y * zoom};
    }
}
inline Pt fromView(Pt v, Size page, int rot, double zoom) {
    const double x = v.x / zoom, y = v.y / zoom;
    switch (rot & 3) {
        case 1: return {y, page.h - x};
        case 2: return {page.w - x, page.h - y};
        case 3: return {page.w - y, x};
        default: return {x, y};
    }
}
// A box of the page on the screen (its corners go through toView, then the box is straightened).
inline Box boxToView(Box b, Size page, int rot, double zoom) {
    const Pt p = toView({b.x, b.y}, page, rot, zoom), q = toView({b.x + b.w, b.y + b.h}, page, rot, zoom);
    return {std::min(p.x, q.x), std::min(p.y, q.y), std::fabs(q.x - p.x), std::fabs(q.y - p.y)};
}

inline double clampZoom(double z) { return std::clamp(z, 0.1, 8.0); }

}  // namespace pv
