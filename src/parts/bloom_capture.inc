// The look of the snip overlay (Settings > System > Capture > Snip overlay): upstream's ("standard"), or the one of our QML shell
// ("expressive"). That one fades the screen in under a lighter veil, draws aim lines through the pointer, and follows it with a guide: a
// primary pill that says what the snip does, then shrinks to its icon after a second. The area is outlined by a dashed line with its size
// under its corner, and the windows that can be picked are outlined faintly. Editing the area afterwards is upstream's.
// While the area is chosen, a move of the pointer only repaints what moves (the lines, the guide, the area and its size), in each of the
// two buffers what changed since it was last shown, so a big screen at a high refresh rate does not repaint whole frames.
// Part of main.cpp: included at the end, inside its anonymous namespace.

struct BloomCapture {
    bool active = false;                     // this snip uses our look
    std::chrono::steady_clock::time_point opened{};
    m3e::FrameClock clock;
    m3e::Spring width{m3e::springs::defaultSpatial}, text{m3e::springs::defaultEffects}, guide{m3e::springs::defaultEffects};
    bool described = true;                   // the guide still says what the snip does
    uint64_t cleanScene = 0;                 // the redraws up to this scene only moved what follows the pointer
    cairo_region_t* pending[2] = {nullptr, nullptr};  // per buffer: what changed since it was last shown
    wl_buffer* seen[2] = {nullptr, nullptr};
    cairo_region_t* moving = nullptr;        // what the last frame drew that follows the pointer
    double textW = 0;                        // the guide's width with its description
};
BloomCapture g_bloomCap;

constexpr double kGuideH = 38, kGuidePad = 8, kGuideIcon = 22, kGuideGap = 12, kGuideMargin = 8, kGuideFade = 0.14;

bool bloomCaptureExpressive(const App& app) { return app.cap.open() && g_bloomCap.active; }

double bloomCaptureSince(std::chrono::steady_clock::time_point now) {
    return std::chrono::duration<double>(now - g_bloomCap.opened).count();
}
// The veil over the frozen screen fades in (out cubic, as the QML shell's).
double bloomCaptureVeil() {
    if (m3e::reducedMotion()) return 1;
    const double t = std::clamp(bloomCaptureSince(std::chrono::steady_clock::now()) / kGuideFade, 0.0, 1.0);
    return 1 - std::pow(1 - t, 3);
}

double bloomCaptureDim() { return g_bloomCap.active ? 0.4 : 0.52; }

void bloomCaptureReset() {
    BloomCapture& g = g_bloomCap;
    for (auto*& r : g.pending) if (r) { cairo_region_destroy(r); r = nullptr; }
    if (g.moving) cairo_region_destroy(g.moving);
    g = BloomCapture{};
}

void bloomCaptureOpened(App& app) {
    bloomCaptureReset();
    BloomCapture& g = g_bloomCap;
    g.active = bloomGet("captureStyle") == "expressive";
    g.opened = std::chrono::steady_clock::now();
    g.width.snap(1);
    g.text.snap(1);
    g.guide.snap(1);
    g.cleanScene = app.cap.scene;
}

// ---- colors (as the QML shell's: light lines over the veil in both modes) ----------------------------------------------------------------
bool bloomCaptureDark(const App& app) { return capLuma(app.color("surface")) < 0.5; }
Color bloomCaptureLine(const App& app) {
    const bool dark = bloomCaptureDark(app);
    return mixColor(app.color(dark ? "on_surface" : "surface"), app.color(dark ? "secondary" : "on_secondary"), 0.5);
}
Color bloomCaptureWindowLine(const App& app) { return app.color(bloomCaptureDark(app) ? "secondary" : "on_secondary"); }

// ---- the guide --------------------------------------------------------------------------------------------------------------------------
struct BloomGuide {
    const char* icon;
    const char* text;
};
BloomGuide bloomCaptureGuideOf(const Capture& c) {
    if (c.record) return {"videocamera", "Record region"};
    if (c.autoAct == 1) return {"text-selection", "Recognize text"};
    if (c.autoAct == 2) return {"eye-scan", "Search with Google Lens"};
    if (c.autoAct == 3) return {"qr-code", "Scan QR code"};
    return {"scissors", "Select a region"};
}
PangoFontDescription* bloomCaptureFont(double px) {
    PangoFontDescription* fd = pango_font_description_from_string("Sans");
    pango_font_description_set_absolute_size(fd, px * PANGO_SCALE);
    return fd;
}
// The area is being chosen: the aim lines and the guide show (not while it is edited, or a window is being captured).
bool bloomCaptureChoosing(const App& app) {
    const Capture& c = app.cap;
    return (!c.has || c.mode == kCapCreate) && c.windowFd < 0 && !c.windowMenu;
}
// The guide's corner: the pointer, or the far corner of the area while it is drawn.
void bloomCaptureGuideAt(const App& app, double& x, double& y) {
    const Capture& c = app.cap;
    if (c.mode == kCapCreate) { x = c.sx + c.sw; y = c.sy + c.sh; }
    else { x = app.pointerX; y = app.pointerY; }
}
Rect bloomCaptureGuideRect(const App& app) {
    double x, y;
    bloomCaptureGuideAt(app, x, y);
    const double w = kGuideH + (std::max(kGuideH, g_bloomCap.textW) - kGuideH) * g_bloomCap.width.value;
    return {x + kGuideMargin, y + kGuideMargin, std::max(kGuideH * 0.85, w), kGuideH};
}

// ---- what follows the pointer, and the region each frame repaints ------------------------------------------------------------------------
void bloomRegionAdd(cairo_region_t* r, double x, double y, double w, double h, double sc) {
    const int l = static_cast<int>(std::floor(x * sc)), t = static_cast<int>(std::floor(y * sc));
    const int rr = static_cast<int>(std::ceil((x + w) * sc)), b = static_cast<int>(std::ceil((y + h) * sc));
    if (rr <= l || b <= t) return;
    const cairo_rectangle_int_t box{l, t, rr - l, b - t};
    cairo_region_union_rectangle(r, &box);
}
cairo_region_t* bloomCaptureMoving(const App& app) {
    const Capture& c = app.cap;
    const double sc = c.scale.factor();
    cairo_region_t* r = cairo_region_create();
    if (bloomCaptureChoosing(app) && app.onCap) {
        bloomRegionAdd(r, std::floor(app.pointerX) - 1, 0, 3, c.h, sc);
        bloomRegionAdd(r, 0, std::floor(app.pointerY) - 1, c.w, 3, sc);
    }
    if (g_bloomCap.guide.value > 0.001 || bloomCaptureChoosing(app)) {
        // (the spring may overshoot the width a little, and the guide may be drawn at the pointer or at the area's corner)
        const Rect g = bloomCaptureGuideRect(app);
        bloomRegionAdd(r, g.x - 2, g.y - 2, std::max(kGuideH, g_bloomCap.textW) * 1.15 + 4, g.h + 4, sc);
        if (app.onCap) bloomRegionAdd(r, app.pointerX + kGuideMargin - 2, app.pointerY + kGuideMargin - 2, std::max(kGuideH, g_bloomCap.textW) * 1.15 + 4, kGuideH + 4, sc);
    }
    if (c.has || c.mode == kCapCreate) {
        bloomRegionAdd(r, c.sx - 3, c.sy - 3, c.sw + 6, c.sh + 6, sc);
        bloomRegionAdd(r, c.sx + c.sw - 260, c.sy + c.sh, 260, 40, sc);  // (its size, under the corner, or inside it)
        bloomRegionAdd(r, c.sx + c.sw - 260, c.sy + c.sh - 40, 260, 40, sc);
    }
    const BubbleBounds& b = c.bubbleBounds;
    if (b.right > b.left) bloomRegionAdd(r, b.left, b.top, b.right - b.left, b.bottom - b.top, sc);
    return r;
}

// Clips the frame to what changed since this buffer was shown, and damages that. False: standard look, upstream clips.
bool bloomCaptureClip(App& app, cairo_t* cr, const CapBuf* cb, int& left, int& top, int& right, int& bottom) {
    if (!bloomCaptureExpressive(app)) return false;
    Capture& c = app.cap;
    BloomCapture& g = g_bloomCap;
    const double sc = c.scale.factor();
    const int PW = hidpi::bufferExtent(c.w, sc), PH = hidpi::bufferExtent(c.h, sc);
    const int idx = cb == &c.bufs[0] ? 0 : 1;
    for (auto*& p : g.pending) if (!p) p = cairo_region_create();
    cairo_region_t* now = bloomCaptureMoving(app);
    cairo_region_t* changed = cairo_region_create();
    const cairo_rectangle_int_t full{0, 0, PW, PH};
    if (c.scene != g.cleanScene || !g.moving || bloomCaptureVeil() < 1) cairo_region_union_rectangle(changed, &full);
    else {
        cairo_region_union(changed, g.moving);
        cairo_region_union(changed, now);
    }
    g.cleanScene = c.scene;
    if (g.moving) cairo_region_destroy(g.moving);
    g.moving = now;
    for (cairo_region_t* p : g.pending) cairo_region_union(p, changed);
    cairo_region_destroy(changed);
    if (g.seen[idx] != cb->buf) {  // (a new buffer holds nothing yet)
        g.seen[idx] = cb->buf;
        cairo_region_union_rectangle(g.pending[idx], &full);
    }
    cairo_region_intersect_rectangle(g.pending[idx], &full);
    const int n = cairo_region_num_rectangles(g.pending[idx]);
    for (int i = 0; i < n; i++) {
        cairo_rectangle_int_t r;
        cairo_region_get_rectangle(g.pending[idx], i, &r);
        cairo_rectangle(cr, r.x / sc, r.y / sc, r.width / sc, r.height / sc);
        wl_surface_damage_buffer(c.surface, r.x, r.y, r.width, r.height);
    }
    cairo_clip(cr);
    cairo_region_destroy(g.pending[idx]);
    g.pending[idx] = cairo_region_create();
    left = top = 0;
    right = bottom = 0;  // (damaged above, rectangle by rectangle)
    return true;
}

// The veil fading in: the frozen screen shows through the dimmed one.
void bloomCapturePaintVeil(App& app, cairo_t* cr) {
    if (!bloomCaptureExpressive(app)) return;
    const double p = bloomCaptureVeil();
    if (p >= 1) return;
    const Capture& c = app.cap;
    cairo_save(cr);
    cairo_scale(cr, c.w / double(cairo_image_surface_get_width(c.shot)), c.h / double(cairo_image_surface_get_height(c.shot)));
    cairo_set_source_surface(cr, c.shot, 0, 0);
    cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_BILINEAR);
    cairo_paint_with_alpha(cr, 1 - p);
    cairo_restore(cr);
}

// The hint while nothing is chosen: the guide replaces upstream's pill (only the window picker stays). False: standard look.
bool bloomCaptureHint(App& app, cairo_t* cr, PangoLayout* layout) {
    if (!bloomCaptureExpressive(app)) return false;
    capPaintWindowPicker(cr, app, layout, {-1000, -1000, 0, 0});
    return true;
}

// The pickable windows, outlined faintly, the one under the pointer a bit more. False: standard look.
bool bloomCaptureWindows(cairo_t* cr, const App& app) {
    if (!bloomCaptureExpressive(app)) return false;
    const Capture& c = app.cap;
    if (c.windowMenu) return true;
    const Color line = bloomCaptureWindowLine(app);
    cairo_push_group(cr);
    for (int i = 0; i < static_cast<int>(c.windows.size()); i++) {
        if (!c.windows[i].visible) continue;
        const Rect r = capWindowRect(c, c.windows[i]);
        const bool hot = i == c.windowHover;
        const double bw = hot ? 4 : 2, rad = 18;
        if (r.w <= 2 * bw || r.h <= 2 * bw) continue;
        if (hot) {
            roundedRect(cr, r.x, r.y, r.w, r.h, rad);
            setSource(cr, line, 0.15);
            cairo_fill(cr);
        }
        roundedRect(cr, r.x + bw / 2, r.y + bw / 2, r.w - bw, r.h - bw, rad - bw / 2);
        setSource(cr, line);
        cairo_set_line_width(cr, bw);
        cairo_stroke(cr);
    }
    cairo_pop_group_to_source(cr);
    cairo_paint_with_alpha(cr, 0.3);
    return true;
}

// The area: a dashed line around it, its handles while it is edited, and its size under its corner. False: standard look.
bool bloomCaptureFrame(App& app, cairo_t* cr, PangoLayout* layout) {
    if (!bloomCaptureExpressive(app)) return false;
    const Capture& c = app.cap;
    const Color line = bloomCaptureLine(app);
    const double x = std::round(c.sx), y = std::round(c.sy), w = std::round(c.sw), h = std::round(c.sh);
    const double dash[2] = {8, 4};
    cairo_save(cr);
    cairo_set_dash(cr, dash, 2, 0);
    cairo_set_line_width(cr, 1);
    cairo_rectangle(cr, x - 0.5, y - 0.5, w + 1, h + 1);
    setSource(cr, line, 0.9);
    cairo_stroke(cr);
    cairo_restore(cr);
    if (c.has && c.mode != kCapCreate && c.tool == bSelect && !c.windowShot)
        for (int i = 0; i < 8; i++) {
            double hx, hy;
            capHandlePos(c, i, hx, hy);
            cairo_new_sub_path(cr);
            cairo_arc(cr, hx, hy, kCapHandle, 0, 2 * M_PI);
            setSource(cr, line);
            cairo_fill(cr);
        }
    const Rect area = capImageArea(c);
    const double kx = cairo_image_surface_get_width(capSource(c)) / area.w, ky = cairo_image_surface_get_height(capSource(c)) / area.h;
    const std::string label = std::to_string(std::max(0, static_cast<int>(std::lround(c.sw * kx)))) + " x " + std::to_string(std::max(0, static_cast<int>(std::lround(c.sh * ky))));
    PangoFontDescription* fd = bloomCaptureFont(15);
    pango_layout_set_font_description(layout, fd);
    pango_font_description_free(fd);
    pango_layout_set_width(layout, -1);
    pango_layout_set_text(layout, label.c_str(), -1);
    int tw = 0, th = 0;
    pango_layout_get_pixel_size(layout, &tw, &th);
    const double right = x + w + 1 - 8;
    double ty = y + h + 1 + 8;
    if (ty + th > c.h - 4) ty = y + h - 8 - th;  // (no room under it: inside its corner)
    setSource(cr, line);
    cairo_move_to(cr, std::max(4.0, right - tw), ty);
    pango_cairo_show_layout(cr, layout);
    return true;
}

// Over everything: the aim lines through the pointer and the guide.
void bloomCaptureOverlay(App& app, cairo_t* cr, PangoLayout* layout) {
    if (!bloomCaptureExpressive(app)) return;
    const Capture& c = app.cap;
    BloomCapture& g = g_bloomCap;
    const Color line = bloomCaptureLine(app);
    if (bloomCaptureChoosing(app) && app.onCap) {
        setSource(cr, line, 0.2);
        cairo_rectangle(cr, std::floor(app.pointerX), 0, 1, c.h);
        cairo_rectangle(cr, 0, std::floor(app.pointerY), c.w, 1);
        cairo_fill(cr);
    }
    const BloomGuide what = bloomCaptureGuideOf(c);
    const std::string text = i18n::tr(what.text);
    PangoFontDescription* fd = bloomCaptureFont(15);
    pango_layout_set_font_description(layout, fd);
    pango_font_description_free(fd);
    pango_layout_set_width(layout, -1);
    pango_layout_set_text(layout, text.c_str(), -1);
    int tw = 0, th = 0;
    pango_layout_get_pixel_size(layout, &tw, &th);
    g.textW = kGuidePad + kGuideIcon + kGuideGap + tw + kGuidePad + 6;
    const double alpha = std::clamp(g.guide.value, 0.0, 1.0);
    if (alpha <= 0.001 || !app.onCap) return;
    const Rect r = bloomCaptureGuideRect(app);
    // The corner at the pointer stays sharp, the others are round: it points at what it follows.
    const double big = std::min(r.h / 2, r.w / 2), small = 6;
    cairo_push_group(cr);
    cairo_new_sub_path(cr);
    cairo_arc(cr, r.x + small, r.y + small, small, M_PI, 1.5 * M_PI);
    cairo_arc(cr, r.x + r.w - big, r.y + big, big, 1.5 * M_PI, 2 * M_PI);
    cairo_arc(cr, r.x + r.w - big, r.y + r.h - big, big, 0, 0.5 * M_PI);
    cairo_arc(cr, r.x + big, r.y + r.h - big, big, 0.5 * M_PI, M_PI);
    cairo_close_path(cr);
    setSource(cr, app.color("primary"));
    cairo_fill_preserve(cr);
    cairo_clip(cr);
    const Color on = app.color("on_primary");
    drawIcon(cr, what.icon, r.x + kGuidePad, r.y + (r.h - kGuideIcon) / 2, static_cast<int>(kGuideIcon), on, true);
    const double ta = std::clamp(g.text.value, 0.0, 1.0);
    if (ta > 0.001) {
        setSource(cr, on, ta);
        cairo_move_to(cr, r.x + kGuidePad + kGuideIcon + kGuideGap, r.y + (r.h - th) / 2);
        pango_cairo_show_layout(cr, layout);
    }
    cairo_pop_group_to_source(cr);
    cairo_paint_with_alpha(cr, alpha);
}

// A move of the pointer while the area is chosen: what follows it is repainted. `other`: something else changed too (a full repaint).
bool bloomCaptureFollow(App& app, bool other) {
    if (!bloomCaptureExpressive(app)) return false;
    const Capture& c = app.cap;
    const bool follow = bloomCaptureChoosing(app) || g_bloomCap.guide.moving();
    if (follow && !other && (c.mode == kCapIdle || c.mode == kCapCreate) && g_bloomCap.cleanScene == c.scene) g_bloomCap.cleanScene = c.scene + 1;
    return follow;
}

// Steps the guide's springs; true while something still moves (another frame).
bool bloomCaptureAnimating(App& app) {
    if (!bloomCaptureExpressive(app)) return false;
    BloomCapture& g = g_bloomCap;
    const auto now = std::chrono::steady_clock::now();
    const double dt = g.clock.tick(bloomCaptureSince(now));
    if (g.described && bloomCaptureSince(now) >= 1.0) {
        g.described = false;
        g.width.to(0);
        g.text.to(0);
    }
    g.guide.to(bloomCaptureChoosing(app) ? 1 : 0);
    bool moving = g.width.step(dt);
    moving = g.text.step(dt) || moving;
    moving = g.guide.step(dt) || moving;
    if (!moving) g.clock.rest();
    return moving || bloomCaptureVeil() < 1;
}

// The main loop: wakes for the guide to shrink a second after the overlay opened, and keeps the frames coming while it moves.
void bloomCaptureTick(App& app, std::chrono::steady_clock::time_point now, int& timeoutMs) {
    if (!bloomCaptureExpressive(app)) return;
    BloomCapture& g = g_bloomCap;
    const double since = bloomCaptureSince(now);
    if (g.described) {
        const int ms = std::max(1, static_cast<int>(std::ceil((1.0 - since) * 1000)));
        timeoutMs = timeoutMs < 0 ? ms : std::min(timeoutMs, ms);
        if (since < 1.0) return;
    }
    if ((g.described || g.width.moving() || g.text.moving() || g.guide.moving()) && !app.cap.frame) {
        app.cap.dirty = true;
        drawCapture(app);
    }
}
