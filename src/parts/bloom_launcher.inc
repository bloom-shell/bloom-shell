// The launcher's size and place (Settings > Services > Search): Normal or Large (wider, a taller field, bigger rows with the apps'
// descriptions, a longer list: the QML shell's standalone launcher), at the top (upstream's), in the middle of the screen, or at the
// bottom. At the bottom the field sits at the bottom of the pill and the list grows up above it: the pill is painted with the field and
// list sections swapped, and the pointer is mapped back, so upstream's layout and hit tests (field on top) stay as they are.
// Part of main.cpp: included at the end, inside its anonymous namespace.

enum class BloomLaunchPos { Top, Center, Bottom };

BloomLaunchPos bloomLauncherPos(const App& app) {
    if (app.ov.surface) return BloomLaunchPos::Top;  // (with the overview it sits under the overview's strip)
    const std::string& p = bloomGet("launcherPosition");
    return p == "center" ? BloomLaunchPos::Center : p == "bottom" ? BloomLaunchPos::Bottom : BloomLaunchPos::Top;
}
bool bloomLauncherLarge() { return bloomGet("launcherSize") == "large"; }

void bloomLauncherMetrics(App&) {
    const bool big = bloomLauncherLarge();
    kLaunExpandedW = big ? 640 : 500;
    kLaunCollapsedW = big ? 470 : 370;
    kLaunW = static_cast<int>(kLaunExpandedW) + 2 * 20;
    kLaunBarH = big ? 64 : 56;
    kLaunRadius = big ? 32 : 28;
    kLaunPreviewH = big ? 500 : 420;
    kLaunItemH = big ? 60 : 48;
    kLaunListMax = big ? 720 : 600;
    kLaunIcon = big ? 40 : 32;
    kLaunH = static_cast<int>(kLaunPadTop + kLaunBarH + 1 + kLaunListMax) + 27;
    kLaunFieldFont = big ? "Sans 12.5" : "Sans 11";
    kLaunNameFont = big ? "Sans 12.5" : "Sans 11";
    kLaunSmallFont = big ? "Sans 9.5" : "Sans 9";
}

// Anchors the launcher's surface for the middle and the bottom; false: the top, upstream's anchor and margin stay.
bool bloomLauncherPlace(App& app, zwlr_layer_surface_v1* layer) {
    switch (bloomLauncherPos(app)) {
        case BloomLaunchPos::Top: return false;
        case BloomLaunchPos::Center:
            zwlr_layer_surface_v1_set_anchor(layer, 0);
            zwlr_layer_surface_v1_set_margin(layer, 0, 0, 0, 0);
            return true;
        case BloomLaunchPos::Bottom: {
            const double margin = app.cfg.frame + (app.cfg.barPosition == "bottom" ? kBarHeight : 0) + 30 - kLaunPadTop;
            zwlr_layer_surface_v1_set_anchor(layer, ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM);
            zwlr_layer_surface_v1_set_margin(layer, 0, 0, static_cast<int>(margin), 0);
            return true;
        }
    }
    return false;
}

bool bloomLauncherBottom(const App& app) { return bloomLauncherPos(app) == BloomLaunchPos::Bottom; }
// The pill's top in the surface: under the top edge, or resting on the bottom one (it grows up).
double bloomLauncherPillTop(const App& app, const LaunLayout& g) { return bloomLauncherBottom(app) ? kLaunH - kLaunPadTop - g.ph : kLaunPadTop; }
double bloomLauncherFieldShift(const App& app, const LaunLayout& g) { return bloomLauncherBottom(app) ? g.ph - kLaunBarH : 0; }
double bloomLauncherListShift(const App& app, const LaunLayout& g) { return bloomLauncherBottom(app) ? -(kLaunBarH + 1) : 0; }
double bloomLauncherDividerY(const App& app, const LaunLayout& g) { return bloomLauncherBottom(app) ? g.ph - kLaunBarH - 1 : kLaunBarH; }
double bloomLauncherOriginY(const App& app, const LaunLayout& g) { return bloomLauncherBottom(app) ? kLaunH - kLaunPadTop - 24.0 : kLaunPadTop + 24.0; }

// The pointer's y in the pill, as if the field were on top (what upstream's hit tests expect). Outside the pill it stays outside.
double bloomLauncherPy(const App& app) {
    if (!bloomLauncherBottom(app)) return app.pointerY - kLaunPadTop;
    const LaunLayout g = launcherLayout(app);
    const double y = app.pointerY - bloomLauncherPillTop(app, g);
    if (y < 0 || y > g.ph) return y < 0 ? y : g.ph + 1 + y;
    return y >= g.ph - kLaunBarH ? y - (g.ph - kLaunBarH) : y + kLaunBarH + 1;
}

std::string bloomLauncherDescription(const LauncherResult& r) { return bloomLauncherLarge() && r.kind == ResApp ? r.comment : std::string(); }

// ---- The pill's shadow, without blurring a new mask on every frame
// Upstream builds the shadow mask (a box blur of the pill's shape, makeShadowMask) for the pill's exact size, so while the pill grows
// or shrinks (typing, results coming in) a new mask was blurred on every frame: 4-6 ms of a 5.5 ms frame at 180 Hz. Here a mask of one
// fixed size per radius is blurred once and put down in nine parts: the corners as they are, the edges repeated from a band of the mask
// where the blur no longer sees the corners (its rows or columns are all alike there). The middle is left out: it lies under the pill,
// which upstream clears of the shadow right after. Pills smaller than the fixed size (the collapsed field) get the exact mask, cached.
struct BloomLaunchShadow {
    int radius = -1;
    double size = 0;  // the pill size the parts come from (square)
    int split = 0;    // where the near parts end and the far parts begin, mask pixels from the top / left
    cairo_surface_t* corners = nullptr;  // the whole mask
    cairo_surface_t* top = nullptr;      // kTile wide: the band column repeated, rows 0..split
    cairo_surface_t* bottom = nullptr;   // rows split..end
    cairo_surface_t* left = nullptr;     // kTile high: the band row repeated, columns 0..split
    cairo_surface_t* right = nullptr;    // columns split..end
    static constexpr int kTile = 128;
};
BloomLaunchShadow g_launShadow;

void bloomLauncherShadowParts(int radius) {
    BloomLaunchShadow& S = g_launShadow;
    if (S.radius == radius && S.corners) return;
    for (cairo_surface_t* s : {S.corners, S.top, S.bottom, S.left, S.right}) if (s) cairo_surface_destroy(s);
    constexpr int kBlur = 15;  // how far the blur reaches (makeShadowMaskOf: three passes of radius 5)
    S.radius = radius;
    S.size = 2 * radius + 2 * kBlur + 16;
    S.corners = makeShadowMask(S.size, S.size, radius);
    const int mw = cairo_image_surface_get_width(S.corners), mh = cairo_image_surface_get_height(S.corners);
    S.split = mw / 2;
    const int band = kLaunShadow + radius + kBlur + 8;  // a row / column in the middle of the band
    cairo_surface_flush(S.corners);
    const unsigned char* src = cairo_image_surface_get_data(S.corners);
    const int ss = cairo_image_surface_get_stride(S.corners);
    auto strip = [&](int w, int h, auto&& value) {
        cairo_surface_t* s = cairo_image_surface_create(CAIRO_FORMAT_A8, w, h);
        unsigned char* d = cairo_image_surface_get_data(s);
        const int ds = cairo_image_surface_get_stride(s);
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) d[y * ds + x] = value(x, y);
        cairo_surface_mark_dirty(s);
        return s;
    };
    S.top = strip(BloomLaunchShadow::kTile, S.split, [&](int, int y) { return src[y * ss + band]; });
    S.bottom = strip(BloomLaunchShadow::kTile, mh - S.split, [&](int, int y) { return src[(S.split + y) * ss + band]; });
    S.left = strip(S.split, BloomLaunchShadow::kTile, [&](int x, int) { return src[band * ss + x]; });
    S.right = strip(mw - S.split, BloomLaunchShadow::kTile, [&](int x, int) { return src[band * ss + S.split + x]; });
}

// Puts `m` down at (x, y) inside the box (bx, by, bw, bh), repeated every `stepX` / `stepY` (0: once).
void bloomMaskTiled(cairo_t* cr, cairo_surface_t* m, double bx, double by, double bw, double bh, double x, double y, double stepX, double stepY) {
    if (bw <= 0 || bh <= 0) return;
    cairo_save(cr);
    cairo_rectangle(cr, bx, by, bw, bh);
    cairo_clip(cr);
    for (double ty = y; ty < by + bh; ty += stepY > 0 ? stepY : 1e9)
        for (double tx = x; tx < bx + bw; tx += stepX > 0 ? stepX : 1e9) cairo_mask_surface(cr, m, tx, ty);
    cairo_restore(cr);
}

void bloomLauncherShadow(cairo_t* cr, App& app, const LaunLayout& g) {
    Launcher& L = app.launcher;
    const double x = g.px - kLaunShadow, y = bloomLauncherPillTop(app, g) - kLaunShadow + 2;
    const int radius = static_cast<int>(kLaunRadius);
    bloomLauncherShadowParts(radius);
    const BloomLaunchShadow& S = g_launShadow;
    setSource(cr, app.color("shadow"), 0.3);
    if (g.pw < S.size || g.ph < S.size) {
        if (!L.shadow || L.shadowW != static_cast<int>(g.pw) || L.shadowH != static_cast<int>(g.ph)) {
            if (L.shadow) cairo_surface_destroy(L.shadow);
            L.shadow = makeShadowMask(g.pw, g.ph, kLaunRadius);
            L.shadowW = static_cast<int>(g.pw);
            L.shadowH = static_cast<int>(g.ph);
        }
        cairo_mask_surface(cr, L.shadow, x, y);
        return;
    }
    const double mw = cairo_image_surface_get_width(S.corners), mh = cairo_image_surface_get_height(S.corners);
    const double W = g.pw + 2 * kLaunShadow, H = g.ph + 2 * kLaunShadow, sp = S.split;
    const double farW = mw - sp, farH = mh - sp, midW = W - sp - farW, midH = H - sp - farH;
    const double rx = x + W - farW, by = y + H - farH;  // where the right column and the bottom row of parts start
    const double tile = BloomLaunchShadow::kTile;
    bloomMaskTiled(cr, S.corners, x, y, sp, sp, x, y, 0, 0);                        // top left
    bloomMaskTiled(cr, S.corners, rx, y, farW, sp, rx - sp, y, 0, 0);               // top right
    bloomMaskTiled(cr, S.corners, x, by, sp, farH, x, by - sp, 0, 0);               // bottom left
    bloomMaskTiled(cr, S.corners, rx, by, farW, farH, rx - sp, by - sp, 0, 0);      // bottom right
    bloomMaskTiled(cr, S.top, x + sp, y, midW, sp, x + sp, y, tile, 0);             // top edge
    bloomMaskTiled(cr, S.bottom, x + sp, by, midW, farH, x + sp, by, tile, 0);      // bottom edge
    bloomMaskTiled(cr, S.left, x, y + sp, sp, midH, x, y + sp, 0, tile);            // left edge
    bloomMaskTiled(cr, S.right, rx, y + sp, farW, midH, rx, y + sp, 0, tile);       // right edge
}

// ---- The pop (open, close) on the graphics card
// Upstream paints the launcher once into a picture and scales that picture on every frame of the pop: 2-4.5 ms of cairo per frame at
// the launcher's size. With the GPU renderer (Settings: renderer) those frames put the picture down through m3e::Target instead (one
// textured quad); the frames at rest stay upstream's CPU frames. The surface takes both kinds of buffer.
m3e::Target g_launTarget;

bool bloomLauncherPopFrame(App& app, const LaunLayout& g, double rev, double ox, double oy) {
    if (bloomRenderer() != m3e::Backend::Gpu) return false;
    Launcher& L = app.launcher;
    const int W = kLaunW, H = kLaunH;
    const double scale = L.scale.factor();
    m3e::Canvas* cv = g_launTarget.begin(m3e::Backend::Gpu, W, H, scale, "bloom-launcher");
    if (!cv) return false;
    if (!g_launTarget.onGpu()) {  // (no GPU frame yet: upstream's CPU frame)
        g_launTarget.abandon();
        return false;
    }
    cv->clear();
    // A new picture whenever it is painted again: the GPU keeps one texture per picture.
    if (!L.animatedContent || L.animatedScale != scale || L.contentDirty || L.sliding || !app.cfg.renderOptimizations) {
        if (L.animatedContent) cairo_surface_destroy(L.animatedContent);
        L.animatedContent = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, hidpi::bufferExtent(W, scale), hidpi::bufferExtent(H, scale));
        cairo_surface_set_device_scale(L.animatedContent, scale, scale);
        L.animatedScale = scale;
        paintLauncher(app, L.animatedContent, g);
        cairo_surface_flush(L.animatedContent);
    }
    if (rev > 0.001) {
        // popPaintSource's motion: its pattern matrix maps the frame back into the picture.
        const cairo_matrix_t m = popSourceMatrix(rev, ox, oy, W / 2.0, H / 2.0);
        double alpha = L.anim.phase == kPopOut ? 1.0 : std::min(1.0, rev * 8);
        if (g_animStyle != "boing") alpha *= std::clamp(rev, 0.0, 1.0);
        const double s = 1 / m.xx;
        cv->image(L.animatedContent, {-m.x0 * s, -m.y0 * s, W * s, H * s}, alpha, true);
    }
    L.contentDirty = L.redrawPending = false;
    updateBlurRegion(app, L.surface, L.blur, W, H, [&](cairo_t* m) {
        if (rev <= 0.001) return;
        popPaintGrown(m, rev, ox, oy, 1.0, [&] {
            cairo_translate(m, 0, bloomLauncherPillTop(app, g));
            roundedRect(m, g.px, 0, g.pw, g.ph, kLaunRadius);
            cairo_fill(m);
        });
    });
    L.frameCallback = wl_surface_frame(L.surface);
    if (L.frameCallback) wl_callback_add_listener(L.frameCallback, &kLauncherFrameListener, &L);
    g_launTarget.present(L.surface, L.scale, app.shm, &kBufferListener);
    return true;
}

void bloomLauncherClosed() { g_launTarget.release(); }
