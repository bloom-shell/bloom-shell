// Volume OSD interaction; no focus grab and no changes to its paint.
using BloomOsdApply = void (*)(App&, int);
void bloomOsdApplyVolume(App& app, int value) {
    app.volume = value;
    app.muted = false;
    runDetached({"wpctl", "set-mute", "@DEFAULT_AUDIO_SINK@", "0"});
    const std::string pct = std::to_string(value) + "%";
    runDetached({"wpctl", "set-volume", "-l", volLimit(app).c_str(), "@DEFAULT_AUDIO_SINK@", pct.c_str()});
    showOsd(app, OsdVolume);
}
BloomOsdApply bloomOsdApply = bloomOsdApplyVolume;

bool bloomOsdHeld(const App& app) {
    return app.osd.open() && app.osd.kind == OsdVolume && (app.osd.hovered || app.osd.dragging);
}
void bloomOsdCancel(App& app) {
    app.osd.hovered = app.osd.dragging = false;
    app.osd.hideAt = std::chrono::steady_clock::now() + std::chrono::milliseconds(app.cfg.osdTimeout);
}
// Rounded capsule, including its end caps, but never the transparent shadow.
bool bloomOsdHit(bool horizontal, double x, double y) {
    x -= kOsdShadowRoom;
    y -= kOsdShadowRoom;
    if (horizontal) std::swap(x, y);
    const double cy = std::clamp(y, kOsdBarW / 2.0, kOsdBarH - kOsdBarW / 2.0);
    return std::hypot(x - kOsdBarW / 2.0, y - cy) <= kOsdBarW / 2.0;
}
void bloomOsdRegion(App& app) {
    Osd& o = app.osd;
    if (o.kind != OsdVolume) bloomOsdCancel(app);
    const bool horizontal = osdHorizontal(osdPosition(app, o.kind));
    if (o.inputKind == o.kind && o.inputHorizontal == horizontal) return;
    wl_region* region = wl_compositor_create_region(app.compositor);
    if (o.kind == OsdVolume) {
        for (int y = kOsdShadowRoom; y < (horizontal ? kOsdSurfW : kOsdSurfH) - kOsdShadowRoom; ++y) {
            int first = -1, last = -1;
            for (int x = 0; x < (horizontal ? kOsdSurfH : kOsdSurfW); ++x)
                if (bloomOsdHit(horizontal, x + .5, y + .5)) {
                    if (first < 0) first = x;
                    last = x;
                }
            if (first >= 0) wl_region_add(region, first, y, last - first + 1, 1);
        }
    }
    wl_surface_set_input_region(o.surface, region);
    wl_region_destroy(region);
    o.inputKind = o.kind;
    o.inputHorizontal = horizontal;
}
void bloomOsdSet(App& app, int value) {
    value = std::clamp(value, 0, app.cfg.volumeMax);
    if (value != app.volume || app.muted) bloomOsdApply(app, value);
}
void bloomOsdDrag(App& app) {
    const Osd& o = app.osd;
    const bool horizontal = osdHorizontal(osdPosition(app, o.kind));
    const double fraction = horizontal ? (o.pointerX - kOsdShadowRoom) / kOsdBarH
                                      : 1 - (o.pointerY - kOsdShadowRoom) / kOsdBarH;
    bloomOsdSet(app, volFromFrac(app, fraction));
}
bool bloomOsdEnter(App& app, wl_surface* surface, double x, double y) {
    Osd& o = app.osd;
    if (!o.open() || surface != o.surface || o.kind != OsdVolume) return false;
    o.hovered = true;
    o.pointerX = x; o.pointerY = y;
    if (popIsOut(o.anim)) popReverse(o.anim, std::chrono::steady_clock::now());
    if (!app.inputTool && app.cursorMgr && app.pointer) {
        if (!app.cursorDev) app.cursorDev = wp_cursor_shape_manager_v1_get_pointer(app.cursorMgr, app.pointer);
        app.cursorShape = WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_DEFAULT;
        wp_cursor_shape_device_v1_set_shape(app.cursorDev, app.enterSerial, app.cursorShape);
    }
    return true;
}
void bloomOsdLeave(App& app, wl_surface* surface) {
    if (surface == app.osd.surface || !surface) bloomOsdCancel(app);
}
bool bloomOsdMotion(App& app, double x, double y) {
    Osd& o = app.osd;
    if (!bloomOsdHeld(app)) return false;
    o.pointerX = x; o.pointerY = y;
    o.hovered = bloomOsdHit(osdHorizontal(osdPosition(app, o.kind)), x, y);
    if (o.dragging) bloomOsdDrag(app);
    if (!bloomOsdHeld(app)) bloomOsdCancel(app);
    return true;
}
bool bloomOsdButton(App& app, uint32_t button, bool pressed) {
    if (!bloomOsdHeld(app)) return false;
    if (button == 0x110) {
        app.osd.dragging = pressed;
        if (pressed) bloomOsdDrag(app);
        else app.osd.hideAt = std::chrono::steady_clock::now() + std::chrono::milliseconds(app.cfg.osdTimeout);
    }
    return true;
}
bool bloomOsdAxis(App& app, bool down) {
    if (!bloomOsdHeld(app)) return false;
    bloomOsdSet(app, app.volume + (down ? -app.cfg.volumeStep : app.cfg.volumeStep));
    return true;
}
