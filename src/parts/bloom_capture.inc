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
    std::vector<m3e::Spring> hover;          // per window: under the pointer (its thicker line and its fill fade in)
    bool picked = false;                     // the area is a window picked by a click (pickedRect, as it was picked)
    Rect pickedRect{};
    double rounding = 0, power = 2;          // its corners, as Hyprland rounds them (logical pixels; superellipse power)
    bool frameNext = false;                  // the next write is a copy or a save, which gets the frame
};
BloomCapture g_bloomCap;
bool g_bloomInstantHeld = false;    // at the last button of the snip, what was picked would be copied at once (the window command has no App)
bool g_bloomInstantWindow = false;  // the window grim is capturing is copied when it comes

// The QR codes found on the frozen screen (bloom_capture_qr.inc).
void bloomQrReset();
void bloomQrStart(App& app);
void bloomQrDraw(App& app, cairo_t* cr, PangoLayout* layout);
void bloomQrDamage(const App& app, cairo_region_t* region, double sc);
bool bloomQrAnimating(App& app, double dt);
void bloomRegionAdd(cairo_region_t* r, double x, double y, double w, double h, double sc);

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
    bloomQrReset();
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
    if (g.active) bloomQrStart(app);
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
    for (int i = 0; i < static_cast<int>(g_bloomCap.hover.size()) && i < static_cast<int>(c.windows.size()); i++)
        if (g_bloomCap.hover[i].moving()) {
            const Rect w = capWindowRect(c, c.windows[i]);
            bloomRegionAdd(r, w.x, w.y, w.w, w.h, sc);
        }
    bloomQrDamage(app, r, sc);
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
    constexpr double kAlpha = 0.3;  // (as a whole: drawn straight with it, not through a group, which would take the frame's whole clip)
    for (int i = 0; i < static_cast<int>(c.windows.size()); i++) {
        if (!c.windows[i].visible) continue;
        const Rect r = capWindowRect(c, c.windows[i]);
        const double hot = i < static_cast<int>(g_bloomCap.hover.size()) ? std::clamp(g_bloomCap.hover[i].value, 0.0, 1.0) : (i == c.windowHover);
        const double bw = 2 + 2 * hot, rad = 18;
        if (r.w <= 2 * bw || r.h <= 2 * bw) continue;
        if (hot > 0.001) {
            roundedRect(cr, r.x, r.y, r.w, r.h, rad);
            setSource(cr, line, 0.15 * hot * kAlpha);
            cairo_fill(cr);
        }
        roundedRect(cr, r.x + bw / 2, r.y + bw / 2, r.w - bw, r.h - bw, rad - bw / 2);
        setSource(cr, line, kAlpha);
        cairo_set_line_width(cr, bw);
        cairo_stroke(cr);
    }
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
    bloomQrDraw(app, cr, layout);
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
    cairo_save(cr);
    cairo_rectangle(cr, r.x - 2, r.y - 2, r.w + 4, r.h + 4);
    cairo_clip(cr);  // (a group takes the size of the clip: the guide's own, not the frame's, which spans the screen with the aim lines)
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
    const double sc = c.scale.factor();  // (the icon on whole pixels: the guide follows the pointer, at fractional positions)
    drawIcon(cr, what.icon, hidpi::snap(r.x + kGuidePad, sc), hidpi::snap(r.y + (r.h - kGuideIcon) / 2, sc), static_cast<int>(kGuideIcon), on, true);
    const double ta = std::clamp(g.text.value, 0.0, 1.0);
    if (ta > 0.001) {
        setSource(cr, on, ta);
        cairo_move_to(cr, r.x + kGuidePad + kGuideIcon + kGuideGap, r.y + (r.h - th) / 2);
        pango_cairo_show_layout(cr, layout);
    }
    cairo_pop_group_to_source(cr);
    cairo_paint_with_alpha(cr, alpha);
    cairo_restore(cr);
}

// A move of the pointer while the area is chosen: what follows it is repainted. `other`: something else changed too (a full repaint).
// `otherWindow`: the pointer went onto another window, which is not one: its highlight fades, and a fading window is repainted as moving.
bool bloomCaptureFollow(App& app, bool other, bool otherWindow) {
    if (!bloomCaptureExpressive(app)) return false;
    const Capture& c = app.cap;
    const bool follow = bloomCaptureChoosing(app) || g_bloomCap.guide.moving();
    (void)otherWindow;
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
    const Capture& c = app.cap;
    g.hover.resize(c.windows.size(), m3e::Spring(m3e::springs::defaultEffects));
    bool moving = false;
    for (int i = 0; i < static_cast<int>(g.hover.size()); i++) {
        g.hover[i].to(i == c.windowHover && !c.windowMenu && capWindowTargets(c) && c.mode == kCapIdle ? 1 : 0);
        moving = g.hover[i].step(dt) || moving;
    }
    moving = g.width.step(dt) || moving;
    moving = g.text.step(dt) || moving;
    moving = g.guide.step(dt) || moving;
    moving = bloomQrAnimating(app, dt) || moving;
    if (!app.cap.open()) return false;  // (a copied code closed the overlay)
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

// ---- a window clicked in the snip ---------------------------------------------------------------------------------------------------------
// Hyprland's grim captures one window by its address (`-w`); the grim of other systems cannot, and then the window is cut from the frozen
// screen, exactly along its edges. (Asked once: grim does not change under a running shell often.)
bool bloomGrimWindows() {
    static int has = -1;
    if (has < 0) has = captureArgv({"grim", "-h"}).find("-w <address>") != std::string::npos;
    return has == 1;
}

// What Hyprland knows of a window: its address, and how it rounds its corners (none in true fullscreen).
struct BloomWindowInfo {
    std::string address;
    double rounding = 0, power = 2;
};
BloomWindowInfo bloomCaptureWindowInfo(const CapWindow& window) {
    BloomWindowInfo info;
    if (window.id.empty()) return info;
    const std::string row = captureArgv({"sh", "-c", R"sh(
        c=$(hyprctl -j clients | jq -r --arg id "$1" 'first(.[] | select((.stableId // "" | tostring) == $id) | [.address, (.fullscreen // 0)] | @tsv) // empty')
        [ -n "$c" ] || exit 0
        a=${c%%	*}
        printf '%s	%s	%s
' "$c" "$(hyprctl getprop "address:$a" rounding)" "$(hyprctl getprop "address:$a" rounding_power)"
    )sh", "sh", window.id});
    std::istringstream in(row);
    std::string fullscreen, rounding, power;
    if (!std::getline(in, info.address, '\t') || !std::getline(in, fullscreen, '\t') || !std::getline(in, rounding, '\t')) return info;
    std::getline(in, power);
    info.rounding = fullscreen == "2" ? 0 : std::max(0.0, std::strtod(rounding.c_str(), nullptr));
    const double p = std::strtod(power.c_str(), nullptr);
    info.power = p >= 1 ? p : 2;
    return info;
}
void bloomCapturePicked(const Rect& r, const BloomWindowInfo& info) {
    BloomCapture& g = g_bloomCap;
    g.picked = true;
    g.pickedRect = r;
    g.rounding = info.rounding;
    g.power = info.power;
}

bool bloomCaptureCropWindow(App& app, int index) {
    Capture& c = app.cap;
    const CapWindow& window = c.windows[index];
    if (bloomGrimWindows() || !window.visible) return false;  // (a window on another workspace: upstream tries its own capture)
    capSetSelection(c, capWindowRect(c, window));
    bloomCapturePicked(capSel(c), bloomCaptureWindowInfo(window));
    captureRedraw(app);
    bloomCaptureInstant(app);
    return true;
}

void bloomCaptureWindowCommand(const Capture& c, int index, std::string& id, std::string& script) {
    const BloomWindowInfo info = bloomCaptureWindowInfo(c.windows[index]);
    bloomCapturePicked({}, info);
    g_bloomCap.picked = false;  // (until the image comes)
    g_bloomInstantWindow = g_bloomInstantHeld;
    if (!bloomGrimWindows() || info.address.empty()) return;
    id = info.address;
    script = R"sh(timeout -k 1s 2s grim -l 1 -w "$1" - >&2 2>/dev/null && printf y)sh";
}

// The expressive look keeps the window where it is on the screen (upstream's shows its image in the middle).
void bloomCaptureWindowPlace(Capture& c, const CapWindow& window) {
    if (g_bloomCap.active && window.visible) c.windowImage = window.bounds;
    g_bloomCap.picked = true;
    g_bloomCap.pickedRect = c.windowImage;
}

// ---- the frame of a window shot (as the QML shell's window_frame.py, done here: no process, no second encode) ----------------------------
// The shadow layers, in logical pixels: (blur sigma, fall, opacity). A wide soft one carries the depth, a tight one draws the window's
// edge on light grounds, like the hairline under macOS windows.
constexpr double kKeySigma = 20, kKeyFall = 18, kKeyAlpha = 0.42, kContactSigma = 1.5, kContactFall = 1, kContactAlpha = 0.28;

// A rectangle with Hyprland's corners: superellipses |x|^p + |y|^p = 1 (p = 2: circular arcs).
void bloomWindowPath(cairo_t* cr, double x, double y, double w, double h, double r, double p) {
    r = std::clamp(r, 0.0, std::min(w, h) / 2);
    cairo_new_path(cr);
    if (r <= 0) { cairo_rectangle(cr, x, y, w, h); return; }
    const double cx[4] = {x + w - r, x + w - r, x + r, x + r}, cy[4] = {y + r, y + h - r, y + h - r, y + r};
    constexpr int kSteps = 24;
    auto curve = [&](double c) { return std::copysign(std::pow(std::abs(c), 2 / p), c); };
    for (int k = 0; k < 4; k++)  // (clockwise from the top right corner; angles as cairo's, y down)
        for (int i = 0; i <= kSteps; i++) {
            const double t = -M_PI / 2 + k * M_PI / 2 + i * (M_PI / 2) / kSteps;
            cairo_line_to(cr, cx[k] + r * curve(std::cos(t)), cy[k] + r * curve(std::sin(t)));
        }
    cairo_close_path(cr);
}

// A gaussian blur of an A8 image, as three box blurs (each pass a running sum: the cost does not grow with the radius).
void bloomBlurA8(cairo_surface_t* s, double sigma) {
    if (sigma < 0.3) return;
    cairo_surface_flush(s);
    unsigned char* px = cairo_image_surface_get_data(s);
    const int w = cairo_image_surface_get_width(s), h = cairo_image_surface_get_height(s), stride = cairo_image_surface_get_stride(s);
    const int r = std::max(1, static_cast<int>(std::lround((std::sqrt(12 * sigma * sigma / 3 + 1) - 1) / 2)));
    std::vector<unsigned char> line(std::max(w, h));
    auto pass = [&](unsigned char* base, int n, int step) {
        for (int i = 0; i < n; i++) line[i] = base[i * step];
        const int span = 2 * r + 1;
        int sum = 0;
        for (int i = -r; i <= r; i++) sum += line[std::clamp(i, 0, n - 1)] * (i >= 0 && i < n);
        for (int i = 0; i < n; i++) {
            base[i * step] = static_cast<unsigned char>(sum / span);
            const int out = i - r, in = i + r + 1;
            if (out >= 0) sum -= line[out];
            if (in < n) sum += line[in];
        }
    };
    for (int round = 0; round < 3; round++) {
        for (int y = 0; y < h; y++) pass(px + y * stride, w, 1);
        for (int x = 0; x < w; x++) pass(px + x, h, stride);
    }
    cairo_surface_mark_dirty(s);
}

// The window's silhouette, fallen and blurred, at 1/k of the canvas (k > 1 for the wide shadow: it is smooth, so nothing is lost).
cairo_surface_t* bloomShadowMask(int cw, int ch, double ox, double oy, double w, double h, double r, double p, double sigma, int k) {
    cairo_surface_t* m = cairo_image_surface_create(CAIRO_FORMAT_A8, (cw + k - 1) / k, (ch + k - 1) / k);
    cairo_t* cr = cairo_create(m);
    cairo_scale(cr, 1.0 / k, 1.0 / k);
    bloomWindowPath(cr, ox, oy, w, h, r, p);
    cairo_set_source_rgba(cr, 0, 0, 0, 1);
    cairo_fill(cr);
    cairo_destroy(cr);
    bloomBlurA8(m, sigma / k);
    return m;
}

// Whether what is picked now is copied at once (the keys held are read when it is picked: grim's window comes a moment later).
bool bloomCaptureInstantWanted(const App& app) {
    const Capture& c = app.cap;
    if (bloomGet("captureInstant") != "1" || c.record || c.autoAct) return false;
    if (bloomGet("captureInstantEdit") != "1" || !app.xkbState) return true;
    const bool ctrl = xkb_state_mod_name_is_active(app.xkbState, XKB_MOD_NAME_CTRL, XKB_STATE_MODS_EFFECTIVE) > 0;
    const bool shift = xkb_state_mod_name_is_active(app.xkbState, XKB_MOD_NAME_SHIFT, XKB_STATE_MODS_EFFECTIVE) > 0;
    return !ctrl && !shift;
}

bool bloomCaptureInstant(App& app) {
    if (!app.cap.has || !bloomCaptureInstantWanted(app)) return false;
    captureFinish(app, false);
    return true;
}

void bloomCaptureWindowShown(App& app) {
    if (!g_bloomInstantWindow) return;
    g_bloomInstantWindow = false;
    if (app.cap.has) captureFinish(app, false);
}

void bloomCaptureSnap(const Capture& c, Rect& lead, Rect* rest, int count) {
    const double sc = c.scale.factor();
    const double dx = hidpi::snap(lead.x, sc) - lead.x, dy = hidpi::snap(lead.y, sc) - lead.y;
    lead.x += dx; lead.y += dy;
    for (int i = 0; i < count; i++) { rest[i].x += dx; rest[i].y += dy; }
}

void bloomCaptureAlwaysSave(const App& app, const std::string& copied) {
    if (bloomGet("screenshotAlwaysSave") != "1") return;
    std::string dir = app.cfg.screenshotDir.empty() ? "" : expandHome(app.cfg.screenshotDir);
    if (dir.empty()) {  // (upstream's folder, as captureFinish picks it)
        std::string pics = captureArgv({"xdg-user-dir", "PICTURES"});
        while (!pics.empty() && (pics.back() == '\n' || pics.back() == ' ')) pics.pop_back();
        dir = (pics.empty() ? homeDir() + "/Pictures" : pics) + "/Screenshots";
    }
    char stamp[64];
    const std::time_t now = std::time(nullptr);
    std::tm tm{};
    localtime_r(&now, &tm);
    std::strftime(stamp, sizeof stamp, "Screenshot_%Y-%m-%d_%H.%M.%S.png", &tm);
    const std::string file = dir + "/" + stamp;
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    std::filesystem::copy_file(copied, file, std::filesystem::copy_options::overwrite_existing, ec);
    if (!ec) runDetached({"notify-send", "-a", "bloom", "-i", file.c_str(), "Screenshot saved", file.c_str()});
}

void bloomCaptureFrameNext(App& app) {
    g_bloomCap.frameNext = bloomGet("captureWindowFrame") == "1" && app.cap.open();
}

cairo_surface_t* bloomCaptureFramed(const App& app, cairo_surface_t* image) {
    BloomCapture& g = g_bloomCap;
    const bool want = g.frameNext;
    g.frameNext = false;
    const Capture& c = app.cap;
    const Rect& p = g.pickedRect;
    const bool same = std::abs(c.sx - p.x) < 0.5 && std::abs(c.sy - p.y) < 0.5 && std::abs(c.sw - p.w) < 0.5 && std::abs(c.sh - p.h) < 0.5;
    if (!want || !g.picked || !same || c.sw <= 0) return image;  // (moved or resized since: an area like any other)
    const int w = cairo_image_surface_get_width(image), h = cairo_image_surface_get_height(image);
    const double scale = w / c.sw;  // (the image has the screen's real pixels)
    const double r = g.rounding * scale, keySigma = kKeySigma * scale, keyFall = kKeyFall * scale;
    // The margin fits the shadow, which falls: more room below.
    const int reach = static_cast<int>(std::lround(keySigma * 2.6));
    const int top = std::max(0, static_cast<int>(std::lround(reach - keyFall))), bottom = static_cast<int>(std::lround(reach + keyFall));
    const int cw = w + 2 * reach, ch = h + top + bottom;
    const double ox = reach, oy = top;
    cairo_surface_t* key = bloomShadowMask(cw, ch, ox, oy + keyFall, w, h, r, g.power, keySigma, 4);
    cairo_surface_t* contact = bloomShadowMask(cw, ch, ox, oy + kContactFall * scale, w, h, r, g.power, kContactSigma * scale, 1);
    cairo_surface_t* out = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, cw, ch);
    cairo_t* cr = cairo_create(out);
    cairo_save(cr);
    cairo_scale(cr, 4, 4);
    cairo_pattern_t* pat = cairo_pattern_create_for_surface(key);
    cairo_pattern_set_filter(pat, CAIRO_FILTER_BILINEAR);
    cairo_set_source_rgba(cr, 0, 0, 0, kKeyAlpha);
    cairo_mask(cr, pat);
    cairo_pattern_destroy(pat);
    cairo_restore(cr);
    cairo_set_source_rgba(cr, 0, 0, 0, kContactAlpha);
    cairo_mask_surface(cr, contact, 0, 0);
    bloomWindowPath(cr, ox, oy, w, h, r, g.power);
    cairo_clip(cr);
    cairo_set_source_surface(cr, image, ox, oy);
    cairo_paint(cr);
    cairo_destroy(cr);
    cairo_surface_destroy(key);
    cairo_surface_destroy(contact);
    cairo_surface_destroy(image);
    return out;
}

// cairo writes PNGs at zlib's default level, about half a second for a big screen; the lightest level is several times faster and the
// file only a little larger.
bool bloomWritePng(cairo_surface_t* image, const std::string& file) {
    cairo_surface_flush(image);
    const int w = cairo_image_surface_get_width(image), h = cairo_image_surface_get_height(image), stride = cairo_image_surface_get_stride(image);
    const unsigned char* src = cairo_image_surface_get_data(image);
    GdkPixbuf* pb = gdk_pixbuf_new(GDK_COLORSPACE_RGB, TRUE, 8, w, h);
    if (!pb) return cairo_surface_write_to_png(image, file.c_str()) == CAIRO_STATUS_SUCCESS;
    unsigned char* dst = gdk_pixbuf_get_pixels(pb);
    const int drs = gdk_pixbuf_get_rowstride(pb);
    for (int y = 0; y < h; y++) {
        const uint32_t* row = reinterpret_cast<const uint32_t*>(src + y * stride);
        unsigned char* d = dst + y * drs;
        for (int x = 0; x < w; x++, d += 4) {
            const uint32_t v = row[x];
            const unsigned a = v >> 24;
            if (a == 255) { d[0] = (v >> 16) & 255; d[1] = (v >> 8) & 255; d[2] = v & 255; }
            else if (a == 0) d[0] = d[1] = d[2] = 0;
            else {  // (cairo's pixels are premultiplied)
                d[0] = static_cast<unsigned char>((((v >> 16) & 255) * 255 + a / 2) / a);
                d[1] = static_cast<unsigned char>((((v >> 8) & 255) * 255 + a / 2) / a);
                d[2] = static_cast<unsigned char>(((v & 255) * 255 + a / 2) / a);
            }
            d[3] = static_cast<unsigned char>(a);
        }
    }
    const bool ok = gdk_pixbuf_save(pb, file.c_str(), "png", nullptr, "compression", "1", nullptr);
    g_object_unref(pb);
    return ok;
}

// ---- The outline of the editor's text ---------------------------------------------------------------------------------------------------
// A toggle after the sizes, apart from them as the sizes are from the colors: the letter A in the chosen color, outlined as the text will be.
// Selected (the outline on) it sits on the sizes' selected circle.
constexpr double kCapOutlineDot = 24, kCapOutlineGap = 18;
constexpr int kCapOutlineStyle = kCapColors + kCapSizes;

bool bloomCaptureTextOutline() { return bloomGet("captureTextOutline") != "0"; }

Rect bloomCaptureOutlineRect(const CapGeom& g) {
    const Rect& last = g.dot[kCapColors + kCapSizes - 1];
    return {last.x + last.w + kCapOutlineGap, last.y, kCapOutlineDot, kCapOutlineDot};
}

void bloomCaptureStyleExtra(const Capture& c, CapGeom& g) {
    if (!g.hasStyle || c.tool != bText) return;
    const double extra = kCapOutlineGap + kCapOutlineDot;
    const double x = std::clamp(std::round(g.style.x - extra / 2), 8.0, std::max(8.0, std::floor(c.w - g.style.w - extra - 8.0)));
    const double dx = x - g.style.x;
    g.style.x = x;
    g.style.w += extra;
    for (int i = 0; i < kCapColors + kCapSizes; i++) g.dot[i].x += dx;
}

int bloomCaptureStyleAt(const Capture& c, const CapGeom& g, double x, double y) {
    if (!g.hasStyle || c.tool != bText) return -1;
    return bloomCaptureOutlineRect(g).contains(x, y) ? kCapOutlineStyle : -1;
}

void bloomCaptureStylePaint(App& app, cairo_t* cr, const CapGeom& g) {
    const Capture& c = app.cap;
    if (c.tool != bText) return;
    const Rect r = bloomCaptureOutlineRect(g);
    const double cx = r.x + r.w / 2, cy = r.y + r.h / 2;
    const bool on = bloomCaptureTextOutline(), hot = c.hoverStyle == kCapOutlineStyle;
    if (on || hot) {
        cairo_new_sub_path(cr);
        cairo_arc(cr, cx, cy, r.w / 2, 0, 2 * M_PI);
        setSource(cr, app.color(on ? "secondary_container" : "surface_container_highest"));
        cairo_fill(cr);
    }
    const Color col = kCapPalette[c.colorIdx];
    PangoLayout* lay = pango_cairo_create_layout(cr);
    PangoFontDescription* fd = pango_font_description_from_string("Sans Bold");
    pango_font_description_set_absolute_size(fd, 15 * PANGO_SCALE);
    pango_layout_set_font_description(lay, fd);
    pango_font_description_free(fd);
    pango_layout_set_text(lay, "A", -1);
    PangoRectangle ink;
    pango_layout_get_pixel_extents(lay, &ink, nullptr);
    cairo_move_to(cr, cx - ink.x - ink.width / 2.0, cy - ink.y - ink.height / 2.0);
    pango_cairo_layout_path(cr, lay);
    if (on) {  // (as the text draws it: white around a dark color, black around a light one)
        setSource(cr, capLuma(col) < 0.5 ? Color{1, 1, 1} : Color{0, 0, 0}, 0.55);
        cairo_set_line_width(cr, 2.5);
        cairo_stroke_preserve(cr);
    }
    setSource(cr, col);
    cairo_fill(cr);
    g_object_unref(lay);
}

bool bloomCaptureStyleClick(App& app, int style) {
    if (style != kCapOutlineStyle) return false;
    const bool on = !bloomCaptureTextOutline();
    setConfig(app, "captureTextOutline", on ? "1" : "0");
    Capture& c = app.cap;
    if (c.editing >= 0 && c.editing < static_cast<int>(c.items.size())) c.items[c.editing].outline = on;
    captureRedraw(app);
    return true;
}
