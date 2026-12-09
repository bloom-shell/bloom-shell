// QR codes on the frozen screen of the expressive snip overlay (Settings > System > Capture > Find QR codes), as the QML shell's
// QrCodeHint.qml: each code found gets a frame that snaps onto it (the code undimmed inside, a ring that keeps rippling out of it), and a
// card next to it that says what the code holds and opens or copies it. zxing-cpp reads the frame in a thread while the overlay is
// already shown, from the image the overlay holds (no file, no process); the cards come in when it is done.
// Part of main.cpp: included at the end, after bloom_capture.inc, inside its anonymous namespace.

#include "../qrcontent.h"

struct BloomQrFound {
    std::string text;
    double x = 0, y = 0, w = 0, h = 0;  // the box around the code, in the frame's pixels
};
// One reading, shared with its thread: the overlay may close before it ends (the frame is its own reference).
struct BloomQrJob {
    std::atomic<bool> done{false};
    std::vector<BloomQrFound> found;
};

struct BloomQrCode {
    BloomQrFound at;
    qrcontent::Content content;
    double enter = 0;  // when its frame comes in (seconds since the overlay opened): one after another
    m3e::Spring frameAlpha{m3e::springs::defaultEffects}, frameScale{m3e::springs::defaultSpatial, 1.4};
    m3e::Spring cardAlpha{m3e::springs::defaultEffects}, cardScale{m3e::springs::defaultSpatial, 0.6}, spin{m3e::springs::defaultSpatial, -120};
    m3e::Spring hover[2] = {m3e::Spring(m3e::springs::fastEffects), m3e::Spring(m3e::springs::fastEffects)};  // open, copy
    bool copied = false;
    // Where it was last drawn (screen coordinates): for the pointer and for what the next frame repaints.
    Rect frame{}, card{}, button[2]{};
    bool hasOpen = false, below = true;
    std::shared_ptr<cairo_surface_t> shadow;  // the card's blurred silhouette, made again when its size changes
    double shadowW = 0, shadowH = 0;
};

struct BloomQr {
    std::shared_ptr<BloomQrJob> job;
    std::vector<BloomQrCode> codes;
    double found = -1;      // when the reading came back
    double closeAt = -1;    // a copy closes the overlay once its check mark has landed
    int pressed = -1;       // code * 2 + button, while the pointer is down on it
    bool ours = false;      // the press was on a card
};
BloomQr g_bloomQr;

constexpr double kQrFramePad = 8, kQrRadius = 17, kQrCardGap = 14, kQrMargin = 12, kQrCardPad = 8, kQrShape = 40, kQrButtonH = 40;

bool bloomQrWanted(const App& app) {
#ifdef BLOOM_HAVE_ZXING
    return bloomGet("captureQrCodes") == "1" && !app.cap.record;
#else
    (void)app;
    return false;
#endif
}

void bloomQrReset() { g_bloomQr = BloomQr{}; }

void bloomQrStart(App& app) {
    bloomQrReset();
    if (!bloomQrWanted(app) || !app.cap.shot) return;
#ifdef BLOOM_HAVE_ZXING
    auto job = std::make_shared<BloomQrJob>();
    g_bloomQr.job = job;
    cairo_surface_t* shot = cairo_surface_reference(app.cap.shot);
    std::thread([job, shot] {
        cairo_surface_flush(shot);
        const int w = cairo_image_surface_get_width(shot), h = cairo_image_surface_get_height(shot), stride = cairo_image_surface_get_stride(shot);
        // (cairo's ARGB32 is B, G, R, A in memory: zxing's BGRA, named BGRX before zxing-cpp 2.3)
        const ZXing::ImageView image(cairo_image_surface_get_data(shot), w, h, static_cast<ZXing::ImageFormat>(0x04020100), stride);
        ZXing::ReaderOptions options;
        options.setFormats(ZXing::BarcodeFormat::QRCode | ZXing::BarcodeFormat::MicroQRCode | ZXing::BarcodeFormat::RMQRCode);
        std::vector<BloomQrFound> found;
        try {
            for (const auto& code : ZXing::ReadBarcodes(image, options)) {
                const std::string text = code.text();
                if (!code.isValid() || text.empty()) continue;
                bool seen = false;
                for (const auto& f : found) seen = seen || f.text == text;
                if (seen) continue;
                const auto& p = code.position();
                const int xs[4] = {p.topLeft().x, p.topRight().x, p.bottomRight().x, p.bottomLeft().x};
                const int ys[4] = {p.topLeft().y, p.topRight().y, p.bottomRight().y, p.bottomLeft().y};
                const int l = *std::min_element(xs, xs + 4), r = *std::max_element(xs, xs + 4), t = *std::min_element(ys, ys + 4), b = *std::max_element(ys, ys + 4);
                found.push_back({text, double(l), double(t), double(r - l), double(b - t)});
            }
        } catch (...) {}
        job->found = std::move(found);
        cairo_surface_destroy(shot);
        job->done = true;
    }).detach();
#endif
}

// Hidden while an area is drawn or edited, or a window is picked.
bool bloomQrShown(const App& app) {
    const Capture& c = app.cap;
    return !c.has && c.mode == kCapIdle && !c.windowMenu && c.windowFd < 0;
}

// ---- layout -----------------------------------------------------------------------------------------------------------------------------
PangoFontDescription* bloomQrFont(double px, bool medium = false) {
    PangoFontDescription* fd = pango_font_description_from_string(medium ? "Sans Medium" : "Sans");
    pango_font_description_set_absolute_size(fd, px * PANGO_SCALE);
    return fd;
}
// Sets the layout to `text` in a font of `px`, at most `maxW` wide (elided); returns its size.
std::pair<double, double> bloomQrText(PangoLayout* layout, const std::string& text, double px, double maxW = -1, PangoEllipsizeMode ell = PANGO_ELLIPSIZE_END, bool medium = false) {
    PangoFontDescription* fd = bloomQrFont(px, medium);
    pango_layout_set_font_description(layout, fd);
    pango_font_description_free(fd);
    pango_layout_set_single_paragraph_mode(layout, TRUE);
    pango_layout_set_width(layout, maxW > 0 ? static_cast<int>(maxW * PANGO_SCALE) : -1);
    pango_layout_set_ellipsize(layout, maxW > 0 ? ell : PANGO_ELLIPSIZE_NONE);
    pango_layout_set_text(layout, text.c_str(), -1);
    int w = 0, h = 0;
    pango_layout_get_pixel_size(layout, &w, &h);
    return {double(w), double(h)};
}
void bloomQrLayoutDone(PangoLayout* layout) {
    pango_layout_set_width(layout, -1);
    pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_NONE);
    pango_layout_set_single_paragraph_mode(layout, FALSE);
}

double bloomQrButtonW(PangoLayout* layout, const std::string& text) {
    if (text.empty()) return kQrButtonH;
    return 20 + 6 + bloomQrText(layout, text, 15).first + 32;
}
std::string bloomQrCopyText(const BloomQrCode& q) { return q.hasOpen ? "" : i18n::tr(q.content.copyText.empty() ? "Copy" : q.content.copyText.c_str()); }

// Places the frame and the card of each code (the card under the code, or over it when there is no room under it).
void bloomQrPlace(const App& app, PangoLayout* layout) {
    const Capture& c = app.cap;
    const double k = c.w / double(cairo_image_surface_get_width(c.shot));
    for (BloomQrCode& q : g_bloomQr.codes) {
        q.hasOpen = !q.content.url.empty();
        q.frame = {q.at.x * k - kQrFramePad, q.at.y * k - kQrFramePad, q.at.w * k + 2 * kQrFramePad, q.at.h * k + 2 * kQrFramePad};
        const double labelW = bloomQrText(layout, i18n::tr(q.content.label.c_str()), 12).first;
        const double displayW = std::min(320.0, bloomQrText(layout, q.content.display, 17).first);
        const double openW = q.hasOpen ? bloomQrButtonW(layout, i18n::tr("Open")) : 0, copyW = bloomQrButtonW(layout, bloomQrCopyText(q));
        const double rowW = kQrShape + 12 + std::max(labelW, displayW) + 12 + 4 + (q.hasOpen ? openW + 4 : 0) + copyW;
        const double w = rowW + 2 * kQrCardPad + 6, h = kQrButtonH + 2 * kQrCardPad;
        const Rect& f = q.frame;
        q.below = f.y + f.h + kQrCardGap + h <= c.h - kQrMargin || f.y - kQrCardGap - h < kQrMargin;
        const double x = std::clamp(f.x + f.w / 2 - w / 2, kQrMargin, std::max(kQrMargin, c.w - w - kQrMargin));
        const double y = q.below ? std::min(f.y + f.h + kQrCardGap, c.h - h - kQrMargin) : f.y - kQrCardGap - h;
        q.card = {x, y, w, h};
        double bx = x + w - kQrCardPad - 6 - copyW;
        q.button[1] = {bx, y + kQrCardPad, copyW, kQrButtonH};
        if (q.hasOpen) q.button[0] = {bx - 4 - openW, y + kQrCardPad, openW, kQrButtonH};
        else q.button[0] = {};
    }
    bloomQrLayoutDone(layout);
}

// ---- drawing ----------------------------------------------------------------------------------------------------------------------------
// The ring rippling out of the frame: 0.3 s still, 1.1 s out (out cubic), 0.9 s still.
bool bloomQrPulse(double since, double& scale, double& alpha) {
    const double t = std::fmod(std::max(0.0, since), 2.3);
    if (t < 0.3 || t >= 1.4) return false;
    const double e = 1 - std::pow(1 - (t - 0.3) / 1.1, 3);
    scale = 1 + 0.18 * e;
    alpha = 0.9 * (1 - e);
    return true;
}

void bloomQrDrawButton(cairo_t* cr, PangoLayout* layout, const App& app, const Rect& r, bool filled, const char* icon, const std::string& text, double hover) {
    roundedRect(cr, r.x, r.y, r.w, r.h, r.h / 2);
    setSource(cr, app.color(filled ? "primary" : "secondary_container"));
    cairo_fill(cr);
    const Color ink = app.color(filled ? "on_primary" : "on_secondary_container");
    if (hover > 0.001) {  // (the state layer)
        roundedRect(cr, r.x, r.y, r.w, r.h, r.h / 2);
        setSource(cr, ink, m3e::state::hover * hover);
        cairo_fill(cr);
    }
    double tw = 0, th = 0;
    if (!text.empty()) std::tie(tw, th) = bloomQrText(layout, text, 15);
    const double cw = 20 + (text.empty() ? 0 : 6 + tw), x = r.x + (r.w - cw) / 2;
    drawIcon(cr, icon, x, r.y + (r.h - 20) / 2, 20, ink, true);
    if (!text.empty()) {
        setSource(cr, ink);
        cairo_move_to(cr, x + 26, r.y + (r.h - th) / 2);
        pango_cairo_show_layout(cr, layout);
    }
}

void bloomQrDraw(App& app, cairo_t* cr, PangoLayout* layout) {
    BloomQr& Q = g_bloomQr;
    const Capture& c = app.cap;
    if (Q.codes.empty() || !c.shot) return;
    bloomQrPlace(app, layout);
    const double now = bloomCaptureSince(std::chrono::steady_clock::now());
    const Color accent = app.color("primary");
    const double k = cairo_image_surface_get_width(c.shot) / double(c.w);
    for (BloomQrCode& q : Q.codes) {
        const Rect& f = q.frame;
        const double fa = std::clamp(q.frameAlpha.value, 0.0, 1.0);
        if (fa > 0.001) {
            cairo_save(cr);
            const double gx = f.w * 0.25 + 4, gy = f.h * 0.25 + 4;  // (as large as it comes in)
            cairo_rectangle(cr, f.x - gx, f.y - gy, f.w + 2 * gx, f.h + 2 * gy);
            cairo_clip(cr);  // (the group below takes this size, not the frame's whole clip)
            cairo_translate(cr, f.x + f.w / 2, f.y + f.h / 2);
            cairo_scale(cr, q.frameScale.value, q.frameScale.value);
            cairo_translate(cr, -(f.x + f.w / 2), -(f.y + f.h / 2));
            cairo_push_group(cr);
            roundedRect(cr, f.x, f.y, f.w, f.h, kQrRadius);
            setSource(cr, accent, 0.15);
            cairo_fill(cr);
            // The code undimmed, inset far enough that its square corners stay inside the round border.
            const double inset = std::ceil(kQrRadius * (1 - M_SQRT1_2)) + 1;
            cairo_save(cr);
            cairo_rectangle(cr, f.x + inset, f.y + inset, f.w - 2 * inset, f.h - 2 * inset);
            cairo_clip(cr);
            cairo_scale(cr, 1 / k, 1 / k);
            cairo_set_source_surface(cr, c.shot, 0, 0);
            cairo_paint(cr);
            cairo_restore(cr);
            roundedRect(cr, f.x + 1.5, f.y + 1.5, f.w - 3, f.h - 3, kQrRadius - 1.5);
            setSource(cr, accent);
            cairo_set_line_width(cr, 3);
            cairo_stroke(cr);
            cairo_pop_group_to_source(cr);
            cairo_paint_with_alpha(cr, fa);
            cairo_restore(cr);
            double ps = 1, pa = 0;
            if (bloomQrPulse(now - q.enter, ps, pa)) {
                cairo_save(cr);
                cairo_translate(cr, f.x + f.w / 2, f.y + f.h / 2);
                cairo_scale(cr, ps, ps);
                cairo_translate(cr, -(f.x + f.w / 2), -(f.y + f.h / 2));
                roundedRect(cr, f.x + 1, f.y + 1, f.w - 2, f.h - 2, kQrRadius - 1);
                setSource(cr, accent, pa * fa);
                cairo_set_line_width(cr, 2 / ps);
                cairo_stroke(cr);
                cairo_restore(cr);
            }
        }
        const double ca = std::clamp(q.cardAlpha.value, 0.0, 1.0);
        if (ca <= 0.001) continue;
        const Rect& r = q.card;
        const double ox = r.x + r.w / 2, oy = q.below ? r.y : r.y + r.h;
        cairo_save(cr);
        cairo_rectangle(cr, r.x - 18, r.y - 18, r.w + 36, r.h + 38);
        cairo_clip(cr);  // (the card with its shadow: the group below takes this size)
        cairo_translate(cr, ox, oy);
        cairo_scale(cr, q.cardScale.value, q.cardScale.value);
        cairo_translate(cr, -ox, -oy);
        cairo_push_group(cr);
        // A soft shadow, as the QML shell's elevation (blur 9, spread 1, 1 px down, the shadow role at 30 %).
        constexpr double kSigma = 4.5, kSpread = 1, kFall = 1;
        const int m = static_cast<int>(std::ceil(3 * kSigma + kSpread)) + 1;
        if (!q.shadow || q.shadowW != r.w || q.shadowH != r.h) {
            const double sc = std::max(1.0, app.cap.scale.factor());
            const int pw = static_cast<int>(std::ceil((r.w + 2 * m) * sc)), ph = static_cast<int>(std::ceil((r.h + 2 * m) * sc));
            cairo_surface_t* mask = cairo_image_surface_create(CAIRO_FORMAT_A8, pw, ph);
            cairo_t* mc = cairo_create(mask);
            cairo_scale(mc, sc, sc);
            roundedRect(mc, m - kSpread, m - kSpread, r.w + 2 * kSpread, r.h + 2 * kSpread, r.h / 2 + kSpread);
            cairo_set_source_rgba(mc, 0, 0, 0, 1);
            cairo_fill(mc);
            cairo_destroy(mc);
            bloomBlurA8(mask, kSigma * sc);
            cairo_surface_set_device_scale(mask, sc, sc);
            q.shadow.reset(mask, cairo_surface_destroy);
            q.shadowW = r.w;
            q.shadowH = r.h;
        }
        setSource(cr, app.color("shadow"), 0.3);
        cairo_mask_surface(cr, q.shadow.get(), r.x - m, r.y - m + kFall);
        roundedRect(cr, r.x, r.y, r.w, r.h, r.h / 2);
        setSource(cr, app.color("surface_container"));
        cairo_fill(cr);
        // Its kind: an icon in a cookie that turns into place.
        const double sx = r.x + kQrCardPad, sy = r.y + (r.h - kQrShape) / 2;
        cairo_save(cr);
        cairo_translate(cr, sx + kQrShape / 2, sy + kQrShape / 2);
        cairo_rotate(cr, q.spin.value * M_PI / 180);
        cairo_translate(cr, -(sx + kQrShape / 2), -(sy + kQrShape / 2));
        shapePath(cr, "Cookie7Sided", sx, sy, kQrShape);
        setSource(cr, app.color("primary_container"));
        cairo_fill(cr);
        static const std::map<std::string, const char*> kIcons = {{"link", "link"}, {"mail", "letter"}, {"call", "phone"}, {"wifi", "wifi"}, {"notes", "notes"}};
        const auto icon = kIcons.find(q.content.icon);
        drawIcon(cr, icon != kIcons.end() ? icon->second : "notes", sx + 9, sy + 9, 22, app.color("on_primary_container"), true);
        cairo_restore(cr);
        // What it is, and what it holds.
        const double tx = sx + kQrShape + 12, maxW = (q.hasOpen ? q.button[0].x : q.button[1].x) - 4 - 12 - tx;
        const auto [lw, lh] = bloomQrText(layout, i18n::tr(q.content.label.c_str()), 12, maxW);
        (void)lw;
        const double lineH = lh;
        auto [dw, dh] = bloomQrText(layout, q.content.display, 17, std::min(320.0, maxW), q.hasOpen ? PANGO_ELLIPSIZE_MIDDLE : PANGO_ELLIPSIZE_END);
        (void)dw;
        const double top = r.y + (r.h - lineH - dh) / 2;
        setSource(cr, app.color("on_surface"));
        cairo_move_to(cr, tx, top + lineH);
        pango_cairo_show_layout(cr, layout);
        bloomQrText(layout, i18n::tr(q.content.label.c_str()), 12, maxW);
        setSource(cr, app.color("outline"));
        cairo_move_to(cr, tx, top);
        pango_cairo_show_layout(cr, layout);
        if (q.hasOpen) bloomQrDrawButton(cr, layout, app, q.button[0], true, "square-arrow-right-up", i18n::tr("Open"), q.hover[0].value);
        bloomQrDrawButton(cr, layout, app, q.button[1], !q.hasOpen, q.copied ? "check" : "copy", bloomQrCopyText(q), q.hover[1].value);
        bloomQrLayoutDone(layout);
        cairo_pop_group_to_source(cr);
        cairo_paint_with_alpha(cr, ca);
        cairo_restore(cr);
    }
}

// What the codes cover this frame (their frames as large as they get, the ring, the cards and their shadows): repainted every frame.
void bloomQrDamage(const App& app, cairo_region_t* region, double sc) {
    for (const BloomQrCode& q : g_bloomQr.codes) {
        const Rect& f = q.frame;
        const double gx = f.w * 0.25 + 4, gy = f.h * 0.25 + 4;  // (the frame comes in at 1.4 times its size, the ring goes out to 1.18)
        bloomRegionAdd(region, f.x - gx, f.y - gy, f.w + 2 * gx, f.h + 2 * gy, sc);
        const Rect& r = q.card;
        bloomRegionAdd(region, r.x - 18, r.y - 18, r.w + 36, r.h + 38, sc);  // (with its shadow)
    }
    (void)app;
}

// ---- motion -----------------------------------------------------------------------------------------------------------------------------
// Takes in a finished reading, and steps the springs; true while something moves (the rings always do while they show).
bool bloomQrAnimating(App& app, double dt) {
    BloomQr& Q = g_bloomQr;
    const double now = bloomCaptureSince(std::chrono::steady_clock::now());
    if (Q.job && Q.job->done) {
        for (const BloomQrFound& f : Q.job->found) {
            BloomQrCode q;
            q.at = f;
            q.content = qrcontent::read(f.text);
            q.enter = now + 0.07 * Q.codes.size();
            Q.codes.push_back(std::move(q));
        }
        Q.job.reset();
        Q.found = now;
        if (!Q.codes.empty()) ++app.cap.scene;  // (the first frame with them repaints all)
    }
    if (Q.closeAt >= 0 && now >= Q.closeAt) {
        Q.closeAt = -1;
        closeCapture(app);
        return false;
    }
    const bool shown = bloomQrShown(app);
    bool moving = false;
    for (BloomQrCode& q : Q.codes) {
        const bool frameIn = now >= q.enter, cardIn = now >= q.enter + 0.09;
        q.frameAlpha.to(frameIn && shown ? 1 : 0);
        if (frameIn) q.frameScale.to(1);
        q.cardAlpha.to(cardIn && shown ? 1 : 0);
        if (cardIn) { q.cardScale.to(1); q.spin.to(0); }
        for (int b = 0; b < 2; b++) {
            const Rect& r = q.button[b];
            q.hover[b].to(shown && r.w > 0 && r.contains(app.pointerX, app.pointerY) && app.onCap ? 1 : 0);
        }
        for (m3e::Spring* s : {&q.frameAlpha, &q.frameScale, &q.cardAlpha, &q.cardScale, &q.spin, &q.hover[0], &q.hover[1]}) moving = s->step(dt) || moving;
        moving = moving || !frameIn || !cardIn || q.frameAlpha.value > 0.001;
    }
    return moving || Q.job != nullptr;
}

int bloomQrButtonAt(const App& app, double x, double y) {
    if (!bloomQrShown(app)) return -1;
    for (int i = 0; i < static_cast<int>(g_bloomQr.codes.size()); i++) {
        const BloomQrCode& q = g_bloomQr.codes[i];
        if (q.cardAlpha.value < 0.5) continue;
        for (int b = 0; b < 2; b++)
            if (q.button[b].w > 0 && q.button[b].contains(x, y)) return i * 2 + b;
        if (q.card.contains(x, y)) return -2 - i;  // (on the card, not on a button)
    }
    return -1;
}

// A press on a card is the card's: a button acts when it is let go over it.
bool bloomCaptureQrButton(App& app, uint32_t button, bool pressed) {
    g_bloomInstantHeld = bloomCaptureInstantWanted(app);  // (every button of the snip comes here first: a window picked by it is copied or not)
    if (!bloomCaptureExpressive(app) || g_bloomQr.codes.empty()) return false;
    BloomQr& Q = g_bloomQr;
    const int at = bloomQrButtonAt(app, app.pointerX, app.pointerY);
    if (pressed) {
        if (at == -1) return false;
        Q.ours = true;
        Q.pressed = button == 0x110 ? at : -1;
        return true;
    }
    const int was = Q.pressed;
    const bool ours = Q.ours;
    Q.pressed = -1;
    Q.ours = false;
    if (!ours) return false;
    if (was >= 0 && was == at) {
        BloomQrCode& q = Q.codes[was / 2];
        if (was % 2 == 0) {
            runDetached({"xdg-open", q.content.url.c_str()});
            closeCapture(app);
        } else {
            runDetached({"wl-copy", "--", q.content.copy.c_str()});
            q.copied = true;
            Q.closeAt = bloomCaptureSince(std::chrono::steady_clock::now()) + 0.45;
            captureRedraw(app);
        }
    }
    return true;
}

// The pointer's shape in the expressive overlay: a hand over the QR cards' buttons, an arrow over the rest of a card, and the cross over
// a window that can be picked, as the QML shell's (the window is outlined already; upstream shows a hand there).
int bloomCaptureCursor(const App& app) {
    if (!bloomCaptureExpressive(app)) return 0;
    const Capture& c = app.cap;
    if (!g_bloomQr.codes.empty()) {
        const int at = bloomQrButtonAt(app, app.pointerX, app.pointerY);
        if (at >= 0) return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_POINTER;
        if (at <= -2) return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_DEFAULT;
    }
    if (c.windowHover >= 0 && !c.windowMenu && !c.windowButtonHot) return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_CROSSHAIR;
    return 0;
}
