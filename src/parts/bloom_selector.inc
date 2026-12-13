// The wallpaper selector drawn through m3e::Canvas (src/m3e/canvas.h), so it can be drawn on the graphics card (Settings: renderer) as
// well as on the CPU. The picture is upstream's drawSelector (08_shapes_selector.inc), call for call; that function hands every frame
// here (bloomDrawSelector) and its own body no longer runs. Its geometry, hit testing and state stay upstream's.
//
// The pop in and out: on the GPU the selector is drawn into a layer every frame and the layer is scaled (nothing is rasterized on the CPU
// for it); on the CPU the first frame of the motion is kept as a picture and that picture is scaled, as upstream does.
// Part of main.cpp: included at the end, inside its anonymous namespace.

namespace selcv {

m3e::Target g_target;
bool g_warm = false;  // the opening's unseen first frame was drawn

m3e::Box box(const Rect& r) { return {r.x, r.y, r.w, r.h}; }

double frameScale(const App& app) { return std::max(1.0, app.sel.scale.factor()); }

// drawIcon on a canvas: the same masks, one mask pixel per buffer pixel.
void icon(m3e::Canvas& cv, const App& app, const std::string& name, double x, double y, int size, const m3e::Rgb& c, bool filled = false, double alpha = 1) {
    const int scaled = g_iconScale == 100 ? size : std::max(8, static_cast<int>(std::lround(size * g_iconScale / 100.0)));
    if (cairo_surface_t* mask = iconMaskPx(name, filled, scaled, hidpi::bufferExtent(scaled, frameScale(app))))
        cv.mask(mask, x + (size - scaled) / 2.0, y + (size - scaled) / 2.0, c, alpha);
}

// A library shape (shapePath) `size` wide as a mask at the frame's scale, kept for the session.
cairo_surface_t* shapeMask(const std::string& name, double size, double scale) {
    static std::map<std::string, cairo_surface_t*> cache;
    const int px = hidpi::bufferExtent(static_cast<int>(size), scale);
    const std::string key = name + "|" + std::to_string(px);
    if (auto it = cache.find(key); it != cache.end()) return it->second;
    cairo_surface_t* m = cairo_image_surface_create(CAIRO_FORMAT_A8, px, px);
    cairo_surface_set_device_scale(m, px / size, px / size);
    cairo_t* cr = cairo_create(m);
    shapePath(cr, name, 0, 0, size);
    cairo_fill(cr);
    cairo_destroy(cr);
    cairo_surface_flush(m);
    return cache[key] = m;
}

// The tip of a tooltip (src/bubble.h): 14 x 7.5 px, pointing down (`down`) or up from its base.
cairo_surface_t* tipMask(bool down, double scale) {
    static std::map<std::pair<int, bool>, cairo_surface_t*> cache;
    const int pw = hidpi::bufferExtent(14, scale), ph = hidpi::bufferExtent(8, scale);
    const std::pair<int, bool> key{pw * 1000 + ph, down};
    if (auto it = cache.find(key); it != cache.end()) return it->second;
    cairo_surface_t* m = cairo_image_surface_create(CAIRO_FORMAT_A8, pw, ph);
    cairo_surface_set_device_scale(m, pw / 14.0, ph / 8.0);
    cairo_t* cr = cairo_create(m);
    if (down) {
        cairo_move_to(cr, 0, 0);
        cairo_line_to(cr, 7, 7.5);
        cairo_line_to(cr, 14, 0);
    } else {
        cairo_move_to(cr, 0, 7.5);
        cairo_line_to(cr, 7, 0);
        cairo_line_to(cr, 14, 7.5);
    }
    cairo_close_path(cr);
    cairo_fill(cr);
    cairo_destroy(cr);
    cairo_surface_flush(m);
    return cache[key] = m;
}

// bubbleDraw (src/bubble.h) on a canvas: the tooltip springs out of its tip. true while it moves.
bool bubble(m3e::Canvas& cv, const App& app, const Bubble& b, const m3e::Rgb& bg, const m3e::Rgb& fg) {
    if (b.key.empty()) return false;
    const double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - b.since).count();
    PangoLayout* layout = cv.createLayout();
    PangoFontDescription* f = pango_font_description_from_string("Sans Bold");
    pango_font_description_set_absolute_size(f, 13 * PANGO_SCALE);
    pango_layout_set_font_description(layout, f);
    pango_font_description_free(f);
    pango_layout_set_text(layout, b.text.c_str(), -1);
    int tw = 0, th = 0;
    pango_layout_get_pixel_size(layout, &tw, &th);
    const double bw = tw + 26, bh = th + 16, tip = 7, gap = 4;
    const double tcx = b.ax + b.aw / 2;
    const bool above = b.ay - bh - tip - gap >= 6;
    const double bx = std::clamp(tcx - bw / 2, 8.0, std::max(8.0, b.viewW - bw - 8));
    const double by = above ? b.ay - bh - tip - gap : b.ay + b.ah + tip + gap;
    const double tipY = above ? by + bh + tip : by - tip;
    const double s = t < 0.7 ? std::max(0.0, bubbleSpring(t)) : 1.0;
    const double alpha = std::min(1.0, t / 0.09);
    // Where it reaches at the top of its spring (the overshoot stays below 1.5x), around the tip.
    const double left = std::min(bx, tcx - tip) - 2, top = std::min(by, tipY) - 2;
    const double right = std::max(bx + bw + 1, tcx + tip) + 2, bottom = std::max(by + bh + 3, tipY) + 2;
    const double l = tcx + 1.5 * (left - tcx) - 2, tp = tipY + 1.5 * (top - tipY) - 2;
    const double r = tcx + 1.5 * (right - tcx) + 2, bt = tipY + 1.5 * (bottom - tipY) + 2;
    cv.pushClip({l, tp, r - l, bt - tp});
    cv.pushLayer();
    cv.fill({bx + 1, by + 3, bw, bh}, 12, {0, 0, 0}, 0.22);
    cv.fill({bx, by, bw, bh}, 12, bg);
    cv.mask(tipMask(above, frameScale(app)), tcx - tip, above ? by + bh - 0.5 : tipY, bg);
    cv.layout(layout, bx + 13, by + (bh - th) / 2.0, fg);
    cv.popLayer(alpha, {s, tcx, tipY});
    cv.popClip();
    g_object_unref(layout);
    return t < 0.7;
}

// Everything the selector shows, in its own coordinates (upstream's drawSelector between its frame and its pop). `bare`: without the
// see-through fill of its card (the picture the Wallpaper Engine panel grows out of lies on a card of its own, which has that fill).
void paint(m3e::Canvas& cv, App& app, bool bare = false) {
    Selector& sel = app.sel;
    const int W = kSelW, H = kSelH;
    refreshWallpaperTargets(app);
    const auto& wallpaper = selectorWallpaper(app);
    const SelGeom G = selGeom(sel);
    const m3e::Rgb white{1, 1, 1}, black{0, 0, 0};
    auto col = [&](const char* name) { return role(app, name); };

    if (!bare) cv.fill({0, 0, double(W), double(H)}, kSelRadius, col("surface"), app.cfg.barOpacity / 100.0);
    cv.stroke({0.5, 0.5, W - 1.0, H - 1.0}, kSelRadius, 1, col("outline_variant"), 0.5);

    PangoLayout* layout = cv.createLayout();
    auto setFont = [&](const char* fontName, double maxW) {
        PangoFontDescription* fdesc = pango_font_description_from_string(fontName);
        pango_layout_set_font_description(layout, fdesc);
        pango_font_description_free(fdesc);
        pango_layout_set_width(layout, maxW > 0 ? static_cast<int>(maxW * PANGO_SCALE) : -1);
        pango_layout_set_ellipsize(layout, maxW > 0 ? PANGO_ELLIPSIZE_END : PANGO_ELLIPSIZE_NONE);
    };
    auto text = [&](const std::string& t, const char* fontName, double x, double y, const m3e::Rgb& c, double a = 1.0, double maxW = -1) {
        setFont(fontName, maxW);
        pango_layout_set_text(layout, t.c_str(), -1);
        int w = 0, h = 0;
        pango_layout_get_pixel_size(layout, &w, &h);
        cv.layout(layout, x, y, c, a);
        return w;
    };
    auto textW = [&](const std::string& t, const char* fontName) {
        setFont(fontName, -1);
        pango_layout_set_text(layout, t.c_str(), -1);
        int w = 0, h = 0;
        pango_layout_get_pixel_size(layout, &w, &h);
        return std::pair<int, int>(w, h);
    };
    // The picture covering `b` (cut to it), its middle in the middle.
    auto cover = [&](cairo_surface_t* img, const m3e::Box& b) {
        double sx = 1, sy = 1;
        cairo_surface_get_device_scale(img, &sx, &sy);
        const double iw = cairo_image_surface_get_width(img) / sx, ih = cairo_image_surface_get_height(img) / sy;
        if (iw <= 0 || ih <= 0) return;
        const double sc = std::max(b.w / iw, b.h / ih);
        cv.pushClip(b);
        cv.image(img, {b.x + (b.w - iw * sc) / 2, b.y + (b.h - ih * sc) / 2, iw * sc, ih * sc}, 1, true);
        cv.popClip();
    };
    auto circle = [&](const Rect& r, const m3e::Rgb& c, double a = 1) { cv.fill(box(r), r.w / 2, c, a); };
    // A circle's outline 1 px wide just inside its edge (cairo_arc at radius - 0.5).
    auto ring = [&](const Rect& r, const m3e::Rgb& c, double a) { cv.stroke({r.x + 0.5, r.y + 0.5, r.w - 1, r.h - 1}, (r.w - 1) / 2, 1, c, a); };

    // ---- The side column: title, categories, light and dark
    cv.fill({12, 12, 216, H - 24.0}, 24, col("surface_container"), 0.7);
    constexpr double kShapeBox = 44;
    cv.mask(shapeMask(app.cfg.selectorShape, kShapeBox, frameScale(app)), 28, 26, col("secondary_container"));
    icon(cv, app, "gallery", 28 + (kShapeBox - 24) / 2.0, 26 + (kShapeBox - 24) / 2.0, 24, col("on_secondary_container"));
    text("Wallpapers", kSelTitleFont, 84, 27, col("on_surface"));
    text(std::to_string(sel.allFiles.size()) + " images", kSelSmallFont, 84, 50, col("on_surface_variant"));
    cv.pushClip({0, G.navTop, kMainX - 12.0, G.navBottom - G.navTop});
    for (const auto& [ly, lt] : G.labels) text(lt, "Sans Bold 8", 38, ly, col("on_surface_variant"), 0.8);
    const bool navSliding = sel.navAnim.moving() && !G.nav.empty();
    if (navSliding) {
        const double pos = sel.navAnim.drawPos(static_cast<int>(G.nav.size()), 40, 0);
        const size_t i0 = static_cast<size_t>(std::clamp(static_cast<int>(std::floor(pos)), 0, static_cast<int>(G.nav.size()) - 1));
        const size_t i1 = std::min(i0 + 1, G.nav.size() - 1);
        const double f = std::clamp(pos - static_cast<double>(i0), 0.0, 1.0);
        cv.fill({G.nav[i0].x, G.nav[i0].y + (G.nav[i1].y - G.nav[i0].y) * f, G.nav[i0].w, G.nav[i0].h}, 20, col("secondary_container"));
    }
    for (size_t i = 0; i < G.nav.size(); i++) {
        const Rect& r = G.nav[i];
        const bool on = navSliding ? std::fabs(sel.navAnim.pos - static_cast<double>(i)) < 0.5 : static_cast<int>(i) == sel.cat;
        const std::string& kind = sel.cats[i].second;
        if (on && !navSliding) cv.fill(box(r), 20, col("secondary_container"));
        else if (!on && sel.hoverNav == static_cast<int>(i)) cv.fill(box(r), 20, col("on_surface"), 0.08);
        const m3e::Rgb ink = col(on ? "on_secondary_container" : "on_surface_variant");
        const char* ic = kind == "all" ? "gallery" : kind == "fav" ? "star" : kind == "recent" ? "history" : kind.rfind("online:", 0) == 0 ? "global" : "folder";
        icon(cv, app, ic, r.x + 14, r.y + 10, 20, ink, on);
        text(sel.cats[i].first, "Sans 10", r.x + 46, r.y + 11, col(on ? "on_secondary_container" : "on_surface"), 1.0, r.w - 58);
    }
    if (G.navMax > 0) {  // a thin bar says the list goes on
        const double trackH = G.navBottom - G.navTop, thumbH = std::max(24.0, trackH * trackH / (trackH + G.navMax));
        cv.fill({kMainX - 20.0, G.navTop + (trackH - thumbH) * sel.navScroll / G.navMax, 3, thumbH}, 1.5, col("outline"), 0.5);
    }
    cv.popClip();

    // ---- The search field
    cv.fill(box(G.search), 22, col("surface_container_high"));
    icon(cv, app, "magnifer", G.search.x + 16, G.search.y + 13, 18, col("on_surface_variant"));
    if (sel.query.empty()) {
        text(sel.onlineProvider.empty() ? "Search wallpapers by name…" : "Search " + providerLabel(sel.onlineProvider) + "… and press Enter", "Sans 10", G.search.x + 46, G.search.y + 13, col("on_surface_variant"), 0.8);
    } else {
        textsel::Field qf(sel.query, sel.qCur, sel.qAnc);
        const double tx0 = G.search.x + 46, maxW = G.search.w - (G.targetButton.w > 0 ? 160 + G.targetButton.w : 160);
        const auto xAt = [&](size_t i) { return std::min(maxW, static_cast<double>(textW(sel.query.substr(0, i), "Sans 10").first)); };
        if (qf.hasSel()) {
            const double x0 = xAt(qf.lo()), x1 = xAt(qf.hi());
            cv.fill({tx0 + x0 - 1, G.search.y + 8, x1 - x0 + 2, G.search.h - 16}, 7, col("primary"), 0.35);
        }
        const double caret = xAt(qf.caret);
        text(sel.query, "Sans 10", tx0, G.search.y + 13, col("on_surface"), 1.0, maxW);
        cv.fill({tx0 + 1 + caret, G.search.y + 11, 1.5, 22}, 0, col("primary"));
    }
    {
        const long pics = static_cast<long>(sel.files.size()) - std::count_if(sel.files.begin(), sel.files.end(), isFolderTile);
        const std::string cnt = sel.onlineProvider.empty() || sel.onlineState != 1 ? std::to_string(pics) + (pics == 1 ? " result" : " results") : "Loading…";
        const auto [cw, ch] = textW(cnt, kSelSmallFont);
        text(cnt, kSelSmallFont, (G.targetButton.w > 0 ? G.targetButton.x : G.search.x + G.search.w) - 18 - cw, G.search.y + (G.search.h - ch) / 2.0, col("on_surface_variant"));
    }

    // ---- The hero: the wallpaper in use, its name, its buttons
    {
        const Rect& h = G.hero;
        const bool hasOverrides = defaultPreviewHasOverrides(app);
        // The layers (base, picture, shade) go into a layer and the rounded shape cuts it once: cut one by one, the edge pixels blend
        // each of them and the unshaded picture shows through as a fringe of light dots.
        cv.pushClip(box(h), 28);
        cv.pushLayer();
        cv.fill(box(h), 0, col("surface_container_highest"));
        cairo_surface_t* big = heroFor(app);
        if (hasOverrides) big = blurredSelectorHero(sel, big);
        else if (!big) {
            const auto it = sel.thumbs.find(wallpaper);
            big = it != sel.thumbs.end() ? it->second : nullptr;
        }
        if (big) cover(big, box(h));
        // (upstream's shade: black from 0.78 through 0.38 at 55% to nothing at 70% of the width, in two ramps)
        const double xm = std::round(h.x + h.w * 0.7 * 0.55), x1 = h.x + h.w * 0.7;
        cv.gradient({h.x, h.y, xm - h.x, h.h}, h.x, 0, xm, 0, black, 0.78, 0.38);
        cv.gradient({xm, h.y, h.x + h.w - xm, h.h}, xm, 0, x1, 0, black, 0.38, 0.0);
        cv.popLayer(1);
        cv.popClip();

        const double tx = h.x + 28;
        const std::string badge = hasOverrides ? "Default wallpaper" : "Now using";
        const double badgeW = hasOverrides ? textW(badge, "Sans Bold 9").first + 40 : 112;
        cv.fill({tx, h.y + 26, badgeW, 28}, 14, white, 0.16);
        cv.fill({tx + 12, h.y + 36, 8, 8}, 4, col("primary"));
        text(badge, "Sans Bold 9", tx + 28, h.y + 32, white, 0.95);
        std::string title = wallpaper.empty() ? "No wallpaper" : baseName(wallpaper, true), place = baseName(dirName(wallpaper), false);
        bloomHeroNames(wallpaper, title, place);
        text(title, "Sans Bold 26", tx, h.y + 72, white, 1.0, h.w - 56);
        std::string detail;
        if (sel.heroW > 0) detail = std::to_string(sel.heroW) + " × " + std::to_string(sel.heroH);
        if (!wallpaper.empty()) detail += (detail.empty() ? "" : "  ·  ") + place;
        text(detail, "Sans 10", tx, h.y + 112, white, 0.78, h.w - 56);
        if (hasOverrides) {
            text("Some connected monitors use their own wallpaper.", "Sans Bold 11", tx, h.y + 145, white, 1, h.w - 56);
            text("Changing the default keeps those assignments.", "Sans 10", tx, h.y + 168, white, 0.9, h.w - 56);
        }

        if (!sel.onlineProvider.empty()) {
            auto chip = [&](const Rect& r, const std::string& label, bool on, bool hot) {
                if (on) cv.fill(box(r), 17, col("primary"));
                else cv.fill(box(r), 17, black, hot ? 0.62 : 0.42);
                if (!on) cv.stroke({r.x + 0.5, r.y + 0.5, r.w - 1, r.h - 1}, 16.5, 1, white, hot ? 0.30 : 0.14);
                const auto [lw, lh] = textW(label, "Sans Bold 10");
                text(label, "Sans Bold 10", r.x + (r.w - lw) / 2.0, r.y + (r.h - lh) / 2.0, on ? col("on_primary") : white);
            };
            if (!sel.keyPanel) {
                if (!G.sortChips.empty()) text("ORDER", "Sans Bold 8", G.sortLabelX + 4, G.chipLabelY, white, 0.75);
                for (size_t i = 0; i < G.sortChips.size(); i++) chip(G.sortChips[i], kWallhavenSorts[i].first, kWallhavenSorts[i].second == sel.onlineSort, sel.hoverBtn == 20 + static_cast<int>(i));
                text("SIZE", "Sans Bold 8", G.resLabelX + 4, G.chipLabelY, white, 0.75);
                for (int i = 0; i < 3; i++) chip(G.resChips[i], kOnlineResLabels[i], i == sel.onlineRes, sel.hoverBtn == 30 + i);
            }
        } else {
            cv.fill(box(G.shuffle), 23, col(sel.hoverBtn == 0 ? "primary_fixed_dim" : "primary"));
            icon(cv, app, "shuffle", G.shuffle.x + 22, G.shuffle.y + 13, 20, col("on_primary"), true);
            text("Shuffle", "Sans Bold 11", G.shuffle.x + 54, G.shuffle.y + 13, col("on_primary"));
            const bool isFav = !wallpaper.empty() && isFavourite(sel, wallpaper);
            for (int b = 1; b <= 2; b++) {
                const Rect& r = b == 1 ? G.fav : G.folder;
                circle(r, white, sel.hoverBtn == b ? 0.30 : 0.18);
                icon(cv, app, b == 1 ? "star" : "folder_open", r.x + 13, r.y + 13, 20, b == 1 && isFav ? col("primary") : white, b == 1 && isFav);
            }
        }

        circle(G.pick, black, sel.hoverBtn == 4 ? 0.62 : 0.42);
        ring(G.pick, white, sel.hoverBtn == 4 ? 0.30 : 0.14);
        icon(cv, app, "pipette", G.pick.x + (G.pick.w - 22) / 2.0, G.pick.y + (G.pick.h - 22) / 2.0, 22, white);
    }

    if (G.close.w > 0) {
        const bool hot = sel.hoverBtn == 5;
        const m3e::Rgb base = col("surface_container_highest"), ink = col("on_surface");
        circle(G.close, hot ? m3e::Rgb{ink.r * 0.08 + base.r * 0.92, ink.g * 0.08 + base.g * 0.92, ink.b * 0.08 + base.b * 0.92} : base);
        icon(cv, app, "close", G.close.x + 9, G.close.y + 9, 22, col(hot ? "on_surface" : "on_surface_variant"));
    }

    // ---- Light and dark
    {
        cv.fill({G.light.x, G.light.y, G.light.w * 2, G.light.h}, 23, col("surface_container_high"));
        const double hx = G.light.x + (G.dark.x - G.light.x) * sel.modeT;
        cv.fill({hx + 4, G.light.y + 4, G.light.w - 8, G.light.h - 8}, 19, col("primary"));
        for (int m = 0; m < 2; m++) {
            const Rect& r = m == 0 ? G.light : G.dark;
            const double closeness = m == 0 ? 1 - sel.modeT : sel.modeT;
            if (sel.hoverMode == m && closeness < 0.5) cv.fill({r.x + 4, r.y + 4, r.w - 8, r.h - 8}, 19, col("on_surface"), 0.08);
            const m3e::Rgb on = col("on_primary"), off = col("on_surface_variant");
            const m3e::Rgb ink{off.r + (on.r - off.r) * closeness, off.g + (on.g - off.g) * closeness, off.b + (on.b - off.b) * closeness};
            const std::string label = m == 0 ? "Light" : "Dark";
            const auto [lw, lh] = textW(label, "Sans Bold 10");
            const double cx = r.x + (r.w - (20 + 8 + lw)) / 2.0;
            icon(cv, app, m == 0 ? "light_mode" : "dark_mode", cx, r.y + (r.h - 20) / 2.0, 20, ink, closeness > 0.5);
            text(label, "Sans Bold 10", cx + 28, r.y + (r.h - lh) / 2.0, ink);
        }
    }

    // ---- The grid's heading, its messages, the API key panel, the empty states
    const bool onlineList = !sel.onlineProvider.empty();
    {
        const std::string& kind = sel.cats[std::clamp(sel.cat, 0, static_cast<int>(sel.cats.size()) - 1)].second;
        const std::string name = kind == "all" ? "All wallpapers" : kind == "fav" ? "Favorites" : kind == "recent" ? "Recently used" : sel.cats[sel.cat].first;
        const std::string shown = sel.browse.empty() ? name : baseName(sel.browse, false);
        text(shown, "Sans Bold 13", kMainX + 4, kHeadY + 2, col("on_surface"));
        if (onlineList && providerNeedsKey(sel.onlineProvider) && !sel.keyPanel) {
            cv.fill(box(G.change), 16, col("surface_container_high"));
            if (sel.hoverBtn == 6) cv.fill(box(G.change), 16, col("on_surface"), 0.08);
            icon(cv, app, "key", G.change.x + 14, G.change.y + 6, 20, col("on_surface_variant"));
            text("Change API key", "Sans Bold 9", G.change.x + 42, G.change.y + 8, col("on_surface_variant"));
        }
        {
            const bool isErr = !sel.onlineError.empty() && !sel.files.empty();
            const std::string msg = isErr ? sel.onlineError : sel.onlineNote;
            if (msg != sel.msgShown) { sel.msgShown = msg; sel.msgAt = std::chrono::steady_clock::now(); }
            const double age = std::chrono::duration<double>(std::chrono::steady_clock::now() - sel.msgAt).count();
            if (!msg.empty() && age >= 4.0) { sel.onlineNote.clear(); if (isErr) sel.onlineError.clear(); sel.msgShown.clear(); }
            else if (!msg.empty()) {
                const double alpha = std::clamp((4.0 - age) / 0.5, 0.0, 1.0);
                const double right = onlineList && providerNeedsKey(sel.onlineProvider) && !sel.keyPanel ? G.change.x - 12 : kMainX + kMainW - 4;
                const auto [mw, mh] = textW(msg, "Sans 10");
                const double bw = std::min<double>(mw + 28, right - kMainX - 200), bx = right - bw, by = kHeadY - 8;
                cv.fill({bx, by, bw, 32}, 16, isErr ? col("error_container") : col("secondary_container"), alpha);
                text(msg, "Sans 10", bx + 14, by + (32 - mh) / 2.0, isErr ? col("on_error_container") : col("on_secondary_container"), alpha, bw - 28);
            }
        }
    }
    if (onlineList && sel.keyPanel) {
        const Rect& c = G.keyCard;
        cv.fill(box(c), 28, col("surface_container"));
        cv.fill({c.x + c.w / 2 - 28, c.y + 18, 56, 56}, 28, col("secondary_container"));
        icon(cv, app, "key", c.x + c.w / 2 - 14, c.y + 32, 28, col("on_secondary_container"), true);
        const std::string pname = providerLabel(sel.onlineProvider);
        {
            const std::string title = pname + " needs an API key";
            const auto [tw, th] = textW(title, "Sans Bold 16");
            text(title, "Sans Bold 16", c.x + (c.w - tw) / 2.0, c.y + 88, col("on_surface"));
            (void)th;
        }
        const bool unsplash = sel.onlineProvider == "unsplash";
        const std::string steps = unsplash
            ? "1.  Open unsplash.com/developers and sign in.\n2.  Create a new application and accept the terms.\n3.  Copy the Access Key and paste it below."
            : "1.  Open pexels.com/api and sign in.\n2.  Ask for a free API key.\n3.  Copy it and paste it below.";
        {
            std::istringstream lines(steps);
            std::string ln;
            for (int i = 0; std::getline(lines, ln); i++) text(ln, "Sans 10", c.x + 56, c.y + 128 + i * 25, col("on_surface_variant"), 1.0, c.w - 112);
        }
        const Rect& in = G.keyInput;
        cv.fill(box(in), 26, col("surface_container_highest"));
        cv.stroke({in.x + 1, in.y + 1, in.w - 2, in.h - 2}, 25, 2, col(sel.keyMsg.empty() ? "primary" : "error"), 0.9);
        icon(cv, app, "lock", in.x + 18, in.y + 15, 22, col("on_surface_variant"));
        if (sel.keyInput.empty()) {
            text("Paste your key here", "Sans 11", in.x + 52, in.y + 15, col("on_surface_variant"), 0.8);
        } else {
            std::string shown;
            if (sel.keyReveal) shown = sel.keyInput;
            else for (size_t i = 0; i < sel.keyInput.size(); i++) shown += "•";
            const int tw = text(shown, "Sans 11", in.x + 52, in.y + 15, col("on_surface"), 1.0, in.w - 52 - 60);
            cv.fill({in.x + 53 + tw, in.y + 13, 1.5, 26}, 0, col("primary"));
        }
        if (sel.hoverBtn == 9) cv.fill({G.keyEye.x, G.keyEye.y, 36, 36}, 18, col("on_surface"), 0.10);
        icon(cv, app, sel.keyReveal ? "eye-closed" : "eye", G.keyEye.x + 8, G.keyEye.y + 8, 20, col("on_surface_variant"));
        if (!sel.keyMsg.empty()) text(sel.keyMsg, "Sans 10", in.x + 18, in.y + in.h + 8, col("error"), 1.0, in.w - 36);
        const bool canSave = !sel.keyInput.empty() && !sel.keySaving;
        if (canSave) cv.fill(box(G.keySave), 23, col(sel.hoverBtn == 7 ? "primary_fixed_dim" : "primary"));
        else cv.fill(box(G.keySave), 23, col("on_surface"), 0.12);
        {
            const std::string lab = sel.keySaving ? "Saving…" : "Save key";
            const auto [lw, lh] = textW(lab, "Sans Bold 11");
            text(lab, "Sans Bold 11", G.keySave.x + (G.keySave.w - lw) / 2.0, G.keySave.y + (G.keySave.h - lh) / 2.0, canSave ? col("on_primary") : col("on_surface"), canSave ? 1.0 : 0.38);
        }
        cv.fill(box(G.keyOpen), 23, col("secondary_container"), sel.hoverBtn == 8 ? 1.0 : 0.7);
        {
            const auto [lw, lh] = textW("Open the site", "Sans Bold 11");
            text("Open the site", "Sans Bold 11", G.keyOpen.x + (G.keyOpen.w - lw) / 2.0, G.keyOpen.y + (G.keyOpen.h - lh) / 2.0, col("on_secondary_container"));
        }
        {
            const std::string note = "Saved in your system keyring (GNOME Keyring, KWallet…), never in a file.";
            const auto [nw, nh] = textW(note, "Sans 9");
            const double nx = c.x + (c.w - (nw + 24)) / 2.0, ny = c.y + 392;
            (void)nh;
            icon(cv, app, "lock-keyhole", nx, ny, 16, col("on_surface_variant"), false);
            text(note, "Sans 9", nx + 22, ny + 1, col("on_surface_variant"));
        }
    } else if (sel.files.empty()) {
        const std::string& kind = sel.cats[std::clamp(sel.cat, 0, static_cast<int>(sel.cats.size()) - 1)].second;
        std::string msg = !sel.query.empty() && !onlineList ? "Nothing matches “" + sel.query + "”"
                        : kind == "fav" ? "No favorites yet: the star on a wallpaper adds it here."
                        : kind == "recent" ? "Wallpapers you apply show up here."
                        : onlineList ? (sel.onlineState == 1 ? "Looking for wallpapers…" : sel.onlineState == 2 ? sel.onlineError : "Nothing found. Try another search.")
                        : "No wallpapers in " + app.cfg.wallpaperDir;
        text(msg, "Sans 11", kMainX + 4, sel.gridY + 24, col(onlineList && sel.onlineState == 2 ? "error" : "on_surface_variant"));
        if (onlineList && sel.onlineState == 2) {
            cv.fill(box(G.retry), 20, col("secondary_container"), sel.hoverBtn == 10 ? 1.0 : 0.7);
            const auto [rw, rh] = textW("Try again", "Sans Bold 10");
            text("Try again", "Sans Bold 10", G.retry.x + (G.retry.w - rw) / 2.0, G.retry.y + (G.retry.h - rh) / 2.0, col("on_secondary_container"));
        }
    }

    // ---- The tiles
    for (int r = 0; r < kVisRows; r++)
        for (int c = 0; c < kCols; c++) {
            const int idx = (sel.scrollRow + r) * kCols + c;
            if (idx >= static_cast<int>(sel.files.size())) continue;
            const Rect t = tileRect(sel, r, c);
            const m3e::Box tb = box(t);
            const bool folderTile = isFolderTile(sel.files[idx]);
            const bool hot = sel.hoverTile == idx;
            const OnlineItem* oit = isOnlineTile(sel.files[idx]) ? onlineItemFor(sel, sel.files[idx]) : nullptr;
            const bool downloading = oit && sel.downloading.count(sel.onlineProvider + ":" + oit->id);
            // (shades over the picture go into a layer the rounded corners cut once, as the hero's; a plain picture needs none)
            const bool layered = hot || downloading;
            cv.pushClip(tb, 18);
            if (layered) cv.pushLayer();
            if (folderTile) {
                const bool up = sel.files[idx].rfind("up:", 0) == 0;
                cv.fill(tb, 0, col("surface_container_high"));
                icon(cv, app, up ? "alt-arrow-left" : "folder-with-files", t.x + (t.w - 48) / 2.0, t.y + 22, 48, col(up ? "on_surface_variant" : "primary"));
                const std::string name = up ? "Back" : baseName(folderTilePath(sel.files[idx]), false);
                const auto cnt = sel.folderCount.find(sel.files[idx]);
                const auto [nw, nh] = textW(name, "Sans Bold 10");
                text(name, "Sans Bold 10", t.x + std::max(10.0, (t.w - nw) / 2.0), t.y + 78, col("on_surface"), 1.0, t.w - 20);
                if (!up && cnt != sel.folderCount.end()) {
                    const std::string n = std::to_string(cnt->second) + (cnt->second == 1 ? " image" : " images");
                    const auto [cw, ch] = textW(n, kSelSmallFont);
                    text(n, kSelSmallFont, t.x + (t.w - cw) / 2.0, t.y + 78 + nh + 4, col("on_surface_variant"));
                }
            } else if (cairo_surface_t* th = thumbFor(app, sel.files[idx])) {
                double sx = 1, sy = 1;
                cairo_surface_get_device_scale(th, &sx, &sy);
                cv.image(th, {t.x, t.y, cairo_image_surface_get_width(th) / sx, cairo_image_surface_get_height(th) / sy});
            } else {
                cv.fill(tb, 0, col("surface_container_highest"));
                icon(cv, app, "gallery", t.x + (t.w - 28) / 2.0, t.y + (t.h - 28) / 2.0, 28, col("on_surface_variant"));
            }
            if (hot && folderTile) {
                cv.fill(tb, 0, col("on_surface"), 0.10);
            } else if (hot) {
                cv.fill(tb, 0, col("on_surface"), 0.10);
                cv.gradient(tb, 0, t.y + t.h - 46, 0, t.y + t.h, black, 0, 0.7);
                std::string label = oit ? (!oit->title.empty() ? oit->title : oit->author) : bloomTileName(sel.files[idx], true);
                if (oit && !oit->author.empty() && !oit->title.empty()) label = oit->author + " · " + oit->title;
                text(label, "Sans 9", t.x + 12, t.y + t.h - 24, white, 0.95, oit ? t.w - 24 - 92 : t.w - 24 - 46);
                if (!oit && !bloomLiveProject(sel.files[idx])) {
                    const Rect b = tileDlBtn(t, 1);
                    const bool bh = sel.hoverBtn == 13;
                    circle(b, bh ? col("error") : black, bh ? 0.95 : 0.6);
                    icon(cv, app, "trash-bin-minimalistic", b.x + 7, b.y + 7, 20, bh ? col("on_error") : white);
                }
                if (oit) {
                    for (int k = 0; k < 2; k++) {
                        const Rect b = tileDlBtn(t, k);
                        const bool bh = sel.hoverBtn == 11 + k;
                        if (k == 1) circle(b, col(bh ? "primary_fixed_dim" : "primary"));
                        else circle(b, black, bh ? 0.82 : 0.6);
                        if (k == 0) ring(b, white, 0.25);
                        icon(cv, app, k == 0 ? "download-minimalistic" : "gallery-check", b.x + 7, b.y + 7, 20, k == 0 ? white : col("on_primary"), k == 1);
                    }
                }
            }
            if (downloading) {
                cv.fill(tb, 0, black, 0.58);
                const auto [dw, dh] = textW("Downloading…", "Sans Bold 10");
                text("Downloading…", "Sans Bold 10", t.x + (t.w - dw) / 2.0, t.y + (t.h - dh) / 2.0, white);
            }
            if (layered) cv.popLayer(1);
            cv.popClip();
            const bool fav = !oit && !folderTile && isFavourite(sel, sel.files[idx]);
            if (!oit && !folderTile && (hot || fav)) {
                const bool starHot = hot && sel.hoverBtn == 3;
                cv.fill({t.x + t.w - 38, t.y + 8, 30, 30}, 15, black, starHot ? 0.62 : 0.42);
                icon(cv, app, "star", t.x + t.w - 33, t.y + 13, 20, fav ? col("primary") : white, fav);
            }
            if (sel.kbFocus && idx == sel.focusIdx) cv.stroke({t.x - 4, t.y - 4, t.w + 8, t.h + 8}, 22, 2.5, col("tertiary"));
            if (sel.files[idx] == wallpaper) cv.stroke({t.x + 1.5, t.y + 1.5, t.w - 3, t.h - 3}, 17, 3, col("primary"));
        }

    if (totalRows(sel) > kVisRows && sel.overGrid) {
        const double trackH = kVisRows * kTileH + (kVisRows - 1) * kTileGap;
        const double thumbH = std::max(24.0, trackH * kVisRows / totalRows(sel));
        const double thumbY = sel.gridY + (trackH - thumbH) * sel.scrollRow / std::max(1, maxScrollRow(sel));
        cv.fill({kSelW - 12.0, thumbY, 4, thumbH}, 2, col("outline"), 0.7);
    }

    // ---- Move to trash?
    if (!sel.confirmPath.empty()) {
        cv.fill({0, 0, double(W), double(H)}, kSelRadius, black, 0.58);
        const Rect& c = G.dlgCard;
        cv.fill(box(c), 28, col("surface_container_high"));
        cv.pushClip(box(G.dlgPreview), 18);
        cv.pushLayer();
        cv.fill(box(G.dlgPreview), 0, col("surface_container_highest"));
        if (cairo_surface_t* th = thumbFor(app, sel.confirmPath)) cover(th, box(G.dlgPreview));
        cv.popLayer(1);
        cv.popClip();
        const std::string name = baseName(sel.confirmPath, false);
        const auto [tw, th2] = textW("Move to trash?", "Sans Bold 15");
        text("Move to trash?", "Sans Bold 15", c.x + (c.w - tw) / 2.0, c.y + 278, col("on_surface"));
        (void)th2;
        const auto [nw, nh] = textW(name, "Sans 10");
        text(name, "Sans 10", c.x + std::max(40.0, (c.w - std::min<double>(nw, c.w - 80)) / 2.0), c.y + 308, col("on_surface_variant"), 1.0, c.w - 80);
        (void)nh;
        {
            const std::string hint = "You can restore it from the trash.";
            const auto [hw, hh] = textW(hint, "Sans 9");
            text(hint, "Sans 9", c.x + (c.w - hw) / 2.0, c.y + 330, col("on_surface_variant"), 0.8);
            (void)hh;
        }
        cv.fill(box(G.dlgCancel), 23, col("secondary_container"), sel.hoverBtn == 14 ? 1.0 : 0.7);
        {
            const auto [lw, lh] = textW("Cancel", "Sans Bold 11");
            text("Cancel", "Sans Bold 11", G.dlgCancel.x + (G.dlgCancel.w - lw) / 2.0, G.dlgCancel.y + (G.dlgCancel.h - lh) / 2.0, col("on_secondary_container"));
        }
        cv.fill(box(G.dlgOk), 23, col("error"), sel.hoverBtn == 15 ? 1.0 : 0.88);
        {
            const auto [lw, lh] = textW("Move to trash", "Sans Bold 11");
            const double cx = G.dlgOk.x + (G.dlgOk.w - (22 + 8 + lw)) / 2.0;
            icon(cv, app, "trash-bin-minimalistic", cx, G.dlgOk.y + (G.dlgOk.h - 22) / 2.0, 22, col("on_error"));
            text("Move to trash", "Sans Bold 11", cx + 30, G.dlgOk.y + (G.dlgOk.h - lh) / 2.0, col("on_error"));
        }
    }

    // ---- Which monitor gets the wallpaper
    if (G.targetButton.w > 0) {
        const Rect& button = G.targetButton;
        const bool lit = sel.wallpaperMenuOpen || sel.hoverBtn == 39;
        cv.fill(box(button), 18, col(lit ? "secondary_container" : "surface_container_high"));
        const m3e::Rgb ink = col(lit ? "on_secondary_container" : "on_surface");
        icon(cv, app, "monitor", button.x + 11, button.y + 9, 18, ink);
        const std::string target = sel.wallpaperTarget.empty() ? "All monitors" : sel.wallpaperTarget;
        text(target, "Sans Bold 10", button.x + 37, button.y + 9, ink, 1, button.w - 68);
        icon(cv, app, sel.wallpaperMenuOpen ? "alt-arrow-up" : "alt-arrow-down", button.x + button.w - 27, button.y + 9, 18, ink);
    }
    if (!G.targets.empty()) {
        cv.fill(box(G.targetMenu), 18, col("surface_container_high"));
        for (size_t i = 0; i < G.targets.size(); ++i) {
            const Rect& row = G.targets[i];
            const bool selected = i == 0 ? sel.wallpaperTarget.empty() : sel.wallpaperTarget == sel.wallpaperTargets[i - 1];
            const bool hot = sel.hoverBtn == 41 + static_cast<int>(i);
            if (selected || hot) cv.fill(box(row), 14, col("secondary_container"));
            const m3e::Rgb ink = col(selected || hot ? "on_secondary_container" : "on_surface");
            if (selected) icon(cv, app, "check-circle", row.x + 12, row.y + 8, 18, ink);
            text(i == 0 ? "All monitors (default)" : sel.wallpaperTargets[i - 1], "Sans 10", row.x + 40, row.y + 9, ink, 1, row.w - 52);
        }
    }

    // ---- The tooltip of the button under the pointer
    {
        const char* tip = sel.hoverBtn == 4 ? "Pick a color" : sel.hoverBtn == 2 ? "Open the folder" : sel.hoverBtn == 1 ? (!wallpaper.empty() && isFavourite(sel, wallpaper) ? "Remove from favorites" : "Add to favorites")
                        : sel.hoverBtn == 11 ? "Download" : sel.hoverBtn == 12 ? "Download and use as wallpaper" : sel.hoverBtn == 13 ? "Move to trash" : nullptr;
        Rect tileBtn{};
        if ((sel.hoverBtn == 11 || sel.hoverBtn == 12 || sel.hoverBtn == 13) && sel.hoverTile >= 0) {
            const int rel = sel.hoverTile - sel.scrollRow * kCols;
            tileBtn = tileDlBtn(tileRect(sel, rel / kCols, rel % kCols), sel.hoverBtn == 13 ? 1 : sel.hoverBtn - 11);
        }
        const Rect* anchor = sel.hoverBtn == 5 ? &G.close : sel.hoverBtn == 4 ? &G.pick : sel.hoverBtn == 2 ? &G.folder : (sel.hoverBtn >= 11 && sel.hoverBtn <= 13) ? &tileBtn : &G.fav;
        if (tip) bubbleShow(sel.bubble, std::string("btn") + std::to_string(sel.hoverBtn) + tip, tip, anchor->x, anchor->y, anchor->w, anchor->h, kSelW, kSelH);
        else bubbleHide(sel.bubble);
        sel.bubbleMoving = bubble(cv, app, sel.bubble, col("inverse_surface"), col("inverse_on_surface"));
    }

    g_object_unref(layout);
}

// On the CPU the pop scales a picture of the selector taken at its start (upstream's way: a frame is then one paint of a picture).
cairo_surface_t* snapshot(App& app) {
    Selector& sel = app.sel;
    if (sel.animPicture) return sel.animPicture;
    const double scale = frameScale(app);
    sel.animPicture = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, hidpi::bufferExtent(kSelW, scale), hidpi::bufferExtent(kSelH, scale));
    cairo_surface_set_device_scale(sel.animPicture, scale, scale);
    cairo_t* cr = mkcr(sel.animPicture);
    m3e::CairoCanvas pc(cr);
    paint(pc, app);
    cairo_destroy(cr);
    cairo_surface_flush(sel.animPicture);
    return sel.animPicture;
}

}  // namespace selcv

bool bloomSelectorWantsFrame();

// Every frame of the selector (upstream's drawSelector hands it over).
bool bloomDrawSelector(App& app) {
    using namespace selcv;
    Selector& sel = app.sel;
    if (!sel.open() || !sel.configured) return true;
    if (g_target.defer([&app] { drawSelector(app); })) return true;
    const int W = kSelW, H = kSelH;
    m3e::Canvas* cv = g_target.begin(bloomRenderer(), W, H, sel.scale.factor(), "bloom-selector");
    if (!cv) return true;
    cv->clear();  // (a GPU buffer still holds an older frame)

    const bool grown = sel.anim.phase != kPopOpen;
    const double rev = std::max(0.0, sel.anim.reveal);
    if (!grown && sel.animPicture) { cairo_surface_destroy(sel.animPicture); sel.animPicture = nullptr; }
    if (!grown) {
        paint(*cv, app);
    } else if (rev <= 0.001 && sel.anim.phase == kPopIn && sel.anim.from == 0 && !g_warm) {
        // The opening's first frame shows nothing yet: it draws everything unseen (the pictures are read from disk and, on the GPU,
        // uploaded: 30-60 ms), and the motion starts after it, or that time would be a jump in it.
        g_warm = true;
        if (g_target.onGpu()) {
            cv->pushLayer();
            paint(*cv, app);
            cv->popLayer(0);
        } else {
            snapshot(app);
        }
        sel.anim.animStart = std::chrono::steady_clock::now();
    } else if (rev > 0.001) {
        // popGroupEnd's motion as a move of the layer (its pattern matrix maps the frame back into the picture).
        const cairo_matrix_t m = popSourceMatrix(rev, W / 2.0, H / 2.0, W / 2.0, H / 2.0);
        double alpha = sel.anim.phase == kPopOut ? 1.0 : std::min(1.0, rev * 8);
        if (g_animStyle != "boing") alpha *= std::clamp(rev, 0.0, 1.0);
        const double s = 1 / m.xx;
        const m3e::Move move{s, 0, 0, -m.x0 * s, -m.y0 * s};
        cv->pushLayer();
        if (g_target.onGpu()) paint(*cv, app);
        else cv->image(snapshot(app), {0, 0, double(W), double(H)});
        cv->popLayer(alpha, move);
    }

    // The Wallpaper Engine panel grows out of a picture of the selector without its card's fill: under it the panel's card has that
    // fill already, and the two together were darker than either (the background lightened when the selector came back).
    cairo_surface_t* picture = nullptr;
    if (bloomSelectorWantsFrame()) {
        const double scale = frameScale(app);
        picture = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, hidpi::bufferExtent(W, scale), hidpi::bufferExtent(H, scale));
        cairo_surface_set_device_scale(picture, scale, scale);
        cairo_t* cr = mkcr(picture);
        m3e::CairoCanvas pc(cr);
        paint(pc, app, true);
        cairo_destroy(cr);
        cairo_surface_flush(picture);
    }
    bloomSelectorFrame(app, picture);
    if (picture) cairo_surface_destroy(picture);
    updateBlurRegion(app, sel.surface, sel.blur, W, H, [&](cairo_t* mc) {
        if (grown && rev <= 0.001) return;
        const auto panel = [&] { roundedRect(mc, 0, 0, W, H, kSelRadius); cairo_fill(mc); };
        if (grown) popPaintGrown(mc, rev, W / 2.0, H / 2.0, 1.0, panel);
        else panel();
    });
    g_target.present(sel.surface, sel.scale, app.shm, &kBufferListener);
    return true;
}

// Before the selector's surface goes (closeSelector).
void bloomSelectorClosed() {
    selcv::g_target.release();
    selcv::g_warm = false;
}
