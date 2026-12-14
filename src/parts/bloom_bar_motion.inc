// Included by bloom_m3e_bar.inc. Geometry follows spatial springs, ink follows effects
// springs. Advance them only on the main loop, never when a paint happens to measure again.
void bloomForgetBar(Bar& bar) {
    g_barMotion.erase(&bar);
    g_barControls.erase(&bar);
    g_m3eLayouts.erase(&bar);
}

Hit bloomLegacyHover(const Bar& bar) {
    const App& app = *bar.app;
    if (bloomM3eBar(app) || app.hoverBar != &bar) return HitNone;
    return hitTest(bar, app.pointerX, app.pointerY);
}

void bloomPaintActiveWindow(cairo_t* cr, const Bar& bar, PangoLayout* layout) {
    const App& app = *bar.app;
    const double x = slotX(bar, "activewindow"), y = (bar.height - kQuickBox) / 2.0;
    const double target = awinBarW(app), width = bloomBarWidth(bar, "activewindow", target);
    // Ellipsize once at the destination width. Reveal the same glyphs as the
    // island grows instead of swapping the last word for an ellipsis mid-flight.
    cairo_save(cr);
    if (width < target) {
        cairo_rectangle(cr, x, 0, width, bar.height);
        cairo_clip(cr);
    }
    awinPaint(cr, app, layout, x, y, target, kQuickBox, false);
    cairo_restore(cr);
}

bool bloomIslandStep(const App& app, double& value, double& velocity, double target, double dt) {
    if (!bloomM3eBar(app)) return false;
    m3e::Spring spring(m3e::springs::defaultSpatial, value);
    spring.velocity = velocity;
    spring.to(target);
    spring.step(dt * g_animSpeed / 100.0);
    value = spring.value;
    velocity = spring.velocity;
    return true;
}

m3e::Spring g_trayFade{m3e::springs::defaultEffects};
double bloomTrayOpacity(const App& app, double progress) {
    return bloomM3eBar(app) ? std::clamp(g_trayFade.value, 0.0, 1.0) : progress;
}

bool bloomTrayArrow(cairo_t* cr, const App& app, bool forward, double x, double y) {
    if (!bloomM3eBar(app)) return false;
    cairo_save(cr);
    cairo_translate(cr, x + kQuickBox / 2.0, y + kQuickBox / 2.0);
    cairo_rotate(cr, (forward ? 1 : -1) * M_PI * bloomTrayProgress(app));
    drawIcon(cr, forward ? "alt-arrow-right" : "alt-arrow-left", -9, -9, 18, app.color("on_secondary_container"));
    cairo_restore(cr);
    return true;
}

double bloomAvatarScale(const Bar& bar, double fallback) {
    if (!bloomM3eBar(*bar.app)) return fallback;
    return 1 + (kM3AvatarHover - 1) * g_barMotion[&bar].avatar.value;
}

// Resolve a fading layer against this frame's layout. A layer stays on its own
// button when a neighbour changes size, even after the pointer has left.
void bloomBarLayers(cairo_t* cr, const Bar& bar) {
    const App& app = *bar.app;
    if (!bloomM3eBar(app)) return;
    const auto& motion = g_barMotion[&bar];
    for (const auto& [id, ia] : motion.layers) {
        if (ia.layer() <= 0) continue;
        auto layer = [&](double x, double w, const char* ink, double h = kQuickBox) {
            m3e::fill(cr, {x, (bar.height - h) / 2, w, h}, ia.corner(h), role(app, ink), ia.layer());
        };
        if (id >= kHitDtp && id < kHitDiv) {
            const size_t index = id - kHitDtp;
            if (hasSlot(bar, "docktopanel") && !app.dtp.dragging && index < dtpItems(app).size())
                layer(slotX(bar, "docktopanel") + dtpItemOffset(app, index), kDtpBtn, "on_surface", kDtpBtn);
            continue;
        }
        if (id == HitTray || (id >= kHitTray && id < kHitDtp)) {
            if (!hasSlot(bar, "systray")) continue;
            std::vector<int> pin, other;
            traySplit(app, pin, other);
            const double x = slotX(bar, "systray"), end = x + bloomPinWidth(bar, pin.size());
            const bool forward = trayForward(app, false);
            if (id == HitTray && !other.empty())
                layer(end + (forward ? 0 : other.size() * kTrayItem * bloomTrayProgress(app)), kQuickBox, "on_secondary_container");
            for (size_t i = 0; i < pin.size(); ++i)
                if (id == kHitTray + pin[i]) layer(x + bloomPin(bar, pin[i], i).x, kTrayItem, "on_secondary_container");
            if (bloomTrayProgress(app) > 0.99)
                for (size_t i = 0; i < other.size(); ++i)
                    if (id == kHitTray + other[i]) layer(end + (forward ? kQuickBox : 0) + i * kTrayItem, kTrayItem, "on_secondary_container");
            continue;
        }
        const char* module = hitModule(id);
        if (!module || !hasSlot(bar, module)) continue;
        const double x = slotX(bar, module);
        const std::string m = module;
        if (m == "workspaces") {
            const int s = id - kHitWs;
            if (s > 0 && s <= wsShown(app))
                layer(x + (s - 0.5) * kM3eWsCell - kM3eWsDot / 2, kM3eWsDot,
                      std::abs(motion.workspace.value - s) < 0.5 ? "on_primary" : "on_surface", kM3eWsDot);
        } else if (m == "quickactions") {
            const auto shown = quickShown(app);
            for (size_t i = 0; i < shown.size(); ++i)
                if (id == kHitQuick + shown[i])
                    layer(x + quickPadX(app) + quickItemX(app, i), quickItemW(app, shown[i]), "on_primary_container", quickBase(app));
        } else if (m == "media") {
            const double ctrl = x + musicCtrlX(app) + bloomMediaDelta(bar) + (musicM3(app) ? 0 : musicPad(app));
            if (id == HitMedia) {
                const double w = mediaHorizontalCompact(app) ? kMediaCompactWidth :
                                 musicProgress(app) ? musicW(app) + bloomMediaDelta(bar) : ctrl - x - kMusicGap / 2;
                layer(x, w, "on_secondary_container");
            } else if (musicM3(app)) {
                if (id == HitPlay) layer(ctrl, kMediaPillW, app.musicStatus == "Playing" ? "on_primary" : "on_primary_container", kM3Disc);
                if (id == HitNext) layer(ctrl + kMediaNextX, kM3Disc, "on_primary_container", kM3Disc);
            } else {
                layer(ctrl + (id == HitPrev ? 0 : id == HitPlay ? 1 : 2) * kMusicBtn, kQuickBox, "on_secondary_container");
            }
        } else if (m == "resources") {
            const double w = resOneW(app) + resValW(app);
            double left = x;
            for (const auto& item : resItems(app)) {
                if (id == kHitRes + item.kind) layer(left, w, "on_tertiary_container");
                left += w + 6;
            }
        } else {
            const auto group = pillGroup(m);
            const double pad = group.empty() ? 0 : kM3ePillPad;
            layer(x - pad, bloomBarWidth(bar, module, moduleWidth(app, bar, m)) + 2 * pad,
                  group.empty() ? "on_surface" : pillInk(group), kM3ePillH);
        }
    }
}

bool m3eControlsStep(App& app, double dt, bool pressedLeft, bool agentsOpen = false) {
    static m3e::Spring tray{m3e::springs::defaultSpatial};
    static m3e::Spring grow[8];
    if (!bloomM3eBar(app)) {
        tray.snap(bloomTrayProgress(app));
        g_trayFade.snap(tray.value);
        for (int i = 0; i < 8; ++i) grow[i].snap(app.quickGrow[i]);
        g_barControls.clear();
        g_barMotion.clear();
        return false;
    }
    dt *= g_animSpeed / 100.0;
    bool moving = false;
    auto advance = [&](m3e::Spring& spring, double target) {
        const double old = spring.value;
        spring.to(target);
        moving |= spring.step(dt);
        return old != spring.value;
    };
    const Hit hot = app.hoverBar ? hitTest(*app.hoverBar, app.pointerX, app.pointerY) : HitNone;
    advance(tray, app.trayOpen && !app.tray.empty() ? 1 : 0);
    const double progress = std::clamp(tray.value, 0.0, 1.0);
    bool shared = advance(g_trayFade, tray.target) || progress != app.trayT;
    app.trayT = progress;
    const bool expand = widgetStyle(app, "quickactions") == "m3" && inBarLayout(app, "quickactions");
    for (int i = 0; i < 8; ++i) {
        grow[i].spec = m3e::springs::fastSpatial;
        const bool on = expand && (hot == kHitQuick + i || (i == kQaRecord && app.recording));
        advance(grow[i], on ? 1 : 0);
        const double value = std::max(0.0, grow[i].value);
        shared |= app.quickGrow[i] != value;
        app.quickGrow[i] = value;
    }
    for (auto& bp : app.bars) {
        Bar& bar = *bp;
        if (!bar.configured || !bar.width) continue;
        auto& motion = g_barMotion[&bar];
        bool dirty = shared;
        dirty |= advance(motion.pinWidth, motion.pinWidth.target);
        for (auto& [key, pin] : motion.pins) {
            dirty |= advance(pin.offset, pin.offset.target);
            dirty |= advance(pin.alpha, pin.alpha.target);
        }
        for (auto& [name, spring] : motion.widths)
            dirty |= advance(spring, spring.target);
        if (hasSlot(bar, "workspaces") && motion.wsReady) {
            dirty |= advance(motion.workspace, std::clamp(wsSlotOf(bar, wsActiveId(bar)), 1, std::max(1, wsShown(app))));
            for (size_t s = 0; s < motion.occupied.size(); ++s)
                dirty |= advance(motion.occupied[s], app.occupied.count(wsIdOf(bar, int(s) + 1)) ? 1 : 0);
        } else {
            motion.wsReady = false;
            motion.occupied.clear();
        }

        auto interact = [&](m3e::Interaction& ia, bool over, bool selected) {
            const bool changed = ia.hover.target != over || ia.press.target != (over && pressedLeft) || ia.select.target != selected;
            dirty |= changed || ia.moving();
            ia.update(over, over && pressedLeft, selected);
            moving |= ia.step(dt);
        };
        for (auto& [m, c] : g_barControls[&bar]) {
            const bool selected = m == "clock" ? app.clockP.open() && app.clockP.kind == 0 :
                                  m == "power" ? app.power.open() : m == "notifications" ? app.panel.open() :
                                  m == "volume" ? app.amenu.open() : m == "bluetooth" ? app.btMenu.open() :
                                  m == "aiusage" && agentsOpen;
            interact(c.ia, hasSlot(bar, m.c_str()) && c.hovered(app), selected);
        }
        const Hit over = app.hoverBar == &bar ? hot : HitNone;
        dirty |= advance(motion.avatar, over == HitAvatar && !pressedLeft ? 1 : 0);
        const char* module = hitModule(over);
        if (over == HitTray || (over >= kHitTray && over < kHitDiv) ||
            (module && (!bloomPaints(app, module) || std::strcmp(module, "workspaces") == 0)))
            motion.layers.try_emplace(over);
        for (auto i = motion.layers.begin(); i != motion.layers.end();) {
            interact(i->second, i->first == over, false);
            if (i->first != over && !i->second.moving()) i = motion.layers.erase(i);
            else ++i;
        }
        // Include the settling frame and reduced-motion snaps, but commit at most
        // once per bar even when multiple controls are changing together.
        if (dirty) draw(bar);
    }
    return moving;
}
