// The side panel of the desktop menu (14_tray_desktop_menu.inc) on M3E springs.
//
// Going from one panel to the other (Wallpaper & style -> Widgets) is a content swap inside a surface that stays put, not a close followed
// by an open: the container keeps its identity and morphs to the new place and height while the contents fade through (the outgoing one is
// gone before the incoming one appears, which grows in a little). Only appearing from nothing and disappearing entirely scale the panel,
// out of its edge next to the card.

constexpr double kDmSubRevealFrom = 0.8;  // fast spatial from here peaks near 1.02, the overshoot of the QML shell's popup
constexpr double kDmSubContentFrom = 0.92;
constexpr double kDmSubRadius = 26;
constexpr m3e::SpringSpec kDmSubMorph{0.8, 600};  // between default and fast spatial: the panel follows the pointer briskly, without a bounce

struct DmSubMotion {
    const wl_surface* menu = nullptr;  // the menu these belong to: a new menu starts over
    int front = -1, back = -1;         // the panels drawn: the one shown (or leaving) and the one fading out under it (-1: none)
    Rect frontRect, backRect;          // where each one's content was laid out
    bool shown = false, entering = false;
    m3e::Spring reveal{m3e::springs::fastSpatial, kDmSubRevealFrom}, opacity{m3e::springs::fastEffects};
    m3e::Spring y{kDmSubMorph}, h{kDmSubMorph};
    m3e::Spring backFade{m3e::springs::fastEffects}, frontFade{m3e::springs::defaultEffects}, frontScale{m3e::springs::defaultSpatial, 1};
    int layoutKind = -1;  // the panel being laid out right now (the outgoing one is laid out again at its own row)
    m3e::FrameClock clock;
    bool moving = false;
};
DmSubMotion g_dmSub;

// A panel hangs off the row that opens it, so going from one row to the next carries the panel down with the pointer.
double dmSubRowTop(const DesktopMenu& D, int kind) { return D.card.y + 8 + kDmCarH + 4 + std::max(0, kind) * (kDmRowH + 2); }
double bloomDmSubAnchor(const DesktopMenu& D) { return dmSubRowTop(D, g_dmSub.layoutKind >= 0 ? g_dmSub.layoutKind : D.subKind); }
double bloomDmSubLowest(double cardY) { return cardY + 8 + kDmCarH + 4 + (kDmRowH + 2) + std::max(kDmSubH, kDmWSubH); }

double dmSubNow() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

// The panel's container as drawn now (before the reveal scale).
Rect dmSubVisible(const DesktopMenu& D) { return {D.sub.x, g_dmSub.y.value, D.sub.w, std::max(0.0, g_dmSub.h.value)}; }

void dmSubRevealMatrix(cairo_matrix_t& m, const DesktopMenu& D, const Rect& r) {
    const double s = g_dmSub.reveal.value, px = D.subLeft ? r.x + r.w : r.x, py = r.y;
    cairo_matrix_init(&m, s, 0, 0, s, px * (1 - s), py * (1 - s));
}

// Draws one panel's content into a pattern, laid out at `at` (the content places itself by D.sub).
cairo_pattern_t* dmSubContent(cairo_t* cr, DesktopMenu& D, const std::function<void(int)>& content, int kind, const Rect& at, bool live) {
    const Rect keepSub = D.sub;
    const int keepHover = D.hoverSub;
    const size_t keepHits = D.subHits.size();
    if (!live) { D.sub = at; D.hoverSub = -1; }
    cairo_push_group(cr);
    g_dmSub.layoutKind = kind;
    content(kind);
    g_dmSub.layoutKind = -1;
    cairo_pattern_t* p = cairo_pop_group(cr);
    if (!live) { D.sub = keepSub; D.hoverSub = keepHover; D.subHits.resize(keepHits); }
    return p;
}

void dmSubPaintContent(cairo_t* cr, cairo_pattern_t* p, double dy, double scale, double cx, double cy, double alpha) {
    if (!p) return;
    if (alpha > 0.002) {
        cairo_matrix_t m;  // pattern space maps user space back to where the content was laid out
        cairo_matrix_init(&m, 1 / scale, 0, 0, 1 / scale, cx * (1 - 1 / scale), (cy - dy) - cy / scale);
        cairo_pattern_set_matrix(p, &m);
        cairo_set_source(cr, p);
        cairo_paint_with_alpha(cr, std::min(1.0, alpha));
    }
    cairo_pattern_destroy(p);
}

void bloomDmSubDraw(cairo_t* cr, App& app, DesktopMenu& D, double alpha, const std::function<void(int)>& content) {
    DmSubMotion& M = g_dmSub;
    if (M.menu != D.surface) { M = DmSubMotion{}; M.menu = D.surface; }
    const double dt = M.clock.tick(dmSubNow());

    if (D.subOpen) {
        if (!M.shown) {
            if (M.front < 0) {  // nothing on screen yet: a plain entrance
                M.front = D.subKind;
                M.back = -1;
                M.entering = true;
                M.reveal.snap(kDmSubRevealFrom);
                M.opacity.snap(0);
                M.frontFade.snap(1);
                M.frontScale.snap(1);
                M.backFade.snap(0);
            }
            M.shown = true;
            M.reveal.spec = m3e::springs::fastSpatial;
            M.reveal.to(1);
            M.opacity.to(1);
        }
        if (D.subKind != M.front) {
            if (D.subKind == M.back) {  // back to the one still fading out: it turns around
                std::swap(M.front, M.back);
                std::swap(M.frontRect, M.backRect);
                const double f = M.frontFade.value;
                M.frontFade.snap(M.backFade.value);
                M.backFade.snap(f);
            } else {
                M.back = M.front;
                M.backRect = M.frontRect;
                M.backFade.snap(M.frontFade.value);
                M.front = D.subKind;
                M.frontFade.snap(0);
                M.frontScale.snap(kDmSubContentFrom);
            }
        }
    } else if (M.shown) {
        M.shown = false;
        M.reveal.spec = m3e::springs::fastEffects;  // the exit does not bounce
        M.reveal.to(kDmSubRevealFrom);
        M.opacity.to(0);
    }
    if (M.front < 0) { M.moving = false; M.clock.rest(); return; }

    // The incoming content is laid out first: it decides the height the container morphs to.
    const size_t hitsBefore = D.subHits.size();
    cairo_pattern_t* front = dmSubContent(cr, D, content, M.front, D.sub, true);
    M.frontRect = D.sub;
    if (M.entering) { M.y.snap(D.sub.y); M.h.snap(D.sub.h); M.entering = false; }
    M.y.to(D.sub.y);
    M.h.to(D.sub.h);
    cairo_pattern_t* back = M.back >= 0 && M.backFade.value > 0.002 ? dmSubContent(cr, D, content, M.back, M.backRect, false) : nullptr;

    // Fade through: the outgoing content is gone before the incoming one starts to appear.
    M.backFade.to(0);
    const bool clear = M.back < 0 || M.backFade.value < 0.02;
    M.frontFade.to(clear ? 1 : 0);
    if (clear) M.frontScale.to(1);
    bool moving = false;
    for (m3e::Spring* s : {&M.reveal, &M.opacity, &M.y, &M.h, &M.backFade, &M.frontFade, &M.frontScale}) moving = s->step(dt) || moving;
    if (M.back >= 0 && M.backFade.value <= 0.002 && !M.backFade.moving()) M.back = -1;

    const Rect R = dmSubVisible(D);
    const double dy = R.y - M.frontRect.y;
    for (size_t i = hitsBefore; i < D.subHits.size(); i++) D.subHits[i].second.y += dy;  // the controls are where they are drawn

    cairo_save(cr);
    cairo_push_group(cr);
    roundedRect(cr, R.x, R.y, R.w, R.h, kDmSubRadius);
    setSource(cr, app.color("surface"), alpha);
    cairo_fill_preserve(cr);
    cairo_clip(cr);
    dmSubPaintContent(cr, back, R.y - M.backRect.y, 1, R.x + R.w / 2, R.y + R.h / 2, M.backFade.value);
    dmSubPaintContent(cr, front, dy, M.frontScale.value, R.x + R.w / 2, R.y + R.h / 2, M.frontFade.value);
    cairo_pattern_t* panel = cairo_pop_group(cr);
    cairo_matrix_t reveal, inverse;
    dmSubRevealMatrix(reveal, D, R);
    inverse = reveal;
    cairo_matrix_invert(&inverse);
    cairo_pattern_set_matrix(panel, &inverse);
    cairo_set_source(cr, panel);
    cairo_paint_with_alpha(cr, std::clamp(M.opacity.value, 0.0, 1.0));
    cairo_pattern_destroy(panel);
    cairo_restore(cr);

    if (!M.shown && M.opacity.value <= 0.002 && !M.opacity.moving()) {  // gone
        M.front = M.back = -1;
        moving = false;
    }
    M.moving = moving;
    if (!moving) M.clock.rest();
}

bool bloomDmSubMoving() { return g_dmSub.moving; }

void bloomDmSubBlur(cairo_t* m, const DesktopMenu& D) {
    if (g_dmSub.menu != D.surface || g_dmSub.front < 0 || g_dmSub.opacity.value < 0.3) return;
    const Rect R = dmSubVisible(D);
    cairo_matrix_t reveal;
    dmSubRevealMatrix(reveal, D, R);
    cairo_save(m);
    cairo_transform(m, &reveal);
    roundedRect(m, R.x, R.y, R.w, R.h, kDmSubRadius);
    cairo_restore(m);
    cairo_fill(m);
}
