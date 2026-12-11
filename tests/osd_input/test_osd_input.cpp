#define main bloom_application_main
#include "../../src/main.cpp"
#undef main

int main() {
    int failures = 0, calls = 0;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "line %d: %s\n", __LINE__, #c); ++failures; } } while (0)
    static int applied = 0;
    bloomOsdApply = [](App& app, int value) { ++applied; app.volume = value; app.muted = false; };
    App app{};
    app.cfg.volumeMax = 150;
    app.cfg.volumeStep = 5;
    app.cfg.volumeOsdPosition = "right";
    app.osd.surface = reinterpret_cast<wl_surface*>(uintptr_t{1});
    CHECK(!bloomOsdHit(false, 20, 20));
    CHECK(bloomOsdHit(false, 52, 136));
    CHECK(!bloomOsdHit(true, 0, 52));
    CHECK(bloomOsdEnter(app, app.osd.surface, 52, 136));
    CHECK(bloomOsdHeld(app));
    bloomOsdButton(app, 0x110, true);
    CHECK(app.volume == 75 && app.osd.dragging);
    calls = applied;
    bloomOsdMotion(app, 52, 136);
    CHECK(applied == calls);
    bloomOsdMotion(app, 52, -100);
    CHECK(app.volume == 150 && app.osd.dragging);
    bloomOsdButton(app, 0x110, false);
    CHECK(!app.osd.dragging && !bloomOsdHeld(app));
    CHECK(app.osd.hideAt > std::chrono::steady_clock::now());
    app.cfg.volumeOsdPosition = "bottom";
    bloomOsdEnter(app, app.osd.surface, 136, 52);
    bloomOsdButton(app, 0x110, true);
    CHECK(app.volume == 75);
    bloomOsdMotion(app, 20, 52);
    CHECK(app.volume == 0);
    bloomOsdMotion(app, 252, 52);
    CHECK(app.volume == 150);
    bloomOsdAxis(app, false);
    CHECK(app.volume == 150);
    bloomOsdAxis(app, true);
    CHECK(app.volume == 145);
    bloomOsdCancel(app);
    CHECK(!app.osd.dragging && !bloomOsdHeld(app));
    bloomOsdEnter(app, app.osd.surface, 136, 52);
    bloomOsdLeave(app, app.osd.surface);
    CHECK(!bloomOsdHeld(app));
    app.osd.kind = OsdBrightness;
    CHECK(!bloomOsdEnter(app, app.osd.surface, 136, 52));
    CHECK(!bloomOsdAxis(app, true));
    CHECK(!bloomOsdButton(app, 0x110, true));
    CHECK(!bloomOsdMotion(app, 20, 52));
    // Real central routing, with no configured surface or live backend.
    app.osd.kind = OsdVolume;
    app.cfg.volumeOsdPosition = "right";
    popRetract(app.osd.anim, std::chrono::steady_clock::now());
    CHECK(popIsOut(app.osd.anim));
    onPointerEnter(&app, nullptr, 1, app.osd.surface, wl_fixed_from_int(52), wl_fixed_from_int(136));
    CHECK(!popIsOut(app.osd.anim) && bloomOsdHeld(app));
    onPointerButton(&app, nullptr, 1, 0, 0x110, WL_POINTER_BUTTON_STATE_PRESSED);
    CHECK(app.osd.dragging && app.volume == 75 && app.inputButtons.count(0x110));
    onPointerMotion(&app, nullptr, 0, wl_fixed_from_int(52), wl_fixed_from_int(500));
    CHECK(app.osd.dragging && !app.osd.hovered && app.volume == 0);
    onPointerButton(&app, nullptr, 1, 0, 0x110, WL_POINTER_BUTTON_STATE_RELEASED);
    CHECK(!app.osd.dragging && app.inputButtons.empty() && !bloomOsdHeld(app));
    onPointerLeave(&app, nullptr, 1, app.osd.surface);
    onPointerEnter(&app, nullptr, 2, app.osd.surface, wl_fixed_from_int(52), wl_fixed_from_int(136));
    CHECK(bloomOsdHeld(app));
    app.muted = true;
    app.volume = 0;
    calls = applied;
    onPointerAxis(&app, nullptr, 0, WL_POINTER_AXIS_VERTICAL_SCROLL, wl_fixed_from_int(15));
    onPointerFrame(&app, nullptr);
    CHECK(app.volume == 0 && !app.muted && applied == calls + 1);
    calls = applied;
    onPointerAxis(&app, nullptr, 0, WL_POINTER_AXIS_VERTICAL_SCROLL, wl_fixed_from_int(15));
    onPointerFrame(&app, nullptr);
    CHECK(app.volume == 0 && applied == calls);
    onPointerAxis(&app, nullptr, 0, WL_POINTER_AXIS_VERTICAL_SCROLL, wl_fixed_from_int(-15));
    onPointerFrame(&app, nullptr);
    CHECK(app.volume > 0);
    onPointerButton(&app, nullptr, 2, 0, 0x110, WL_POINTER_BUTTON_STATE_PRESSED);
    CHECK(app.osd.dragging);
    app.osd.kind = OsdBrightness;
    bloomOsdCancel(app); // Same cancellation used by the brightness region switch.
    cancelInput(app);
    onPointerLeave(&app, nullptr, 2, app.osd.surface);
    onPointerEnter(&app, nullptr, 3, app.osd.surface, wl_fixed_from_int(52), wl_fixed_from_int(136));
    CHECK(!app.osd.dragging && !bloomOsdHeld(app));
    calls = applied;
    onPointerMotion(&app, nullptr, 0, wl_fixed_from_int(52), wl_fixed_from_int(100));
    CHECK(applied == calls);
    // Surface destruction cancels the real routing/implicit press state.
    app.osd.kind = OsdVolume;
    onPointerEnter(&app, nullptr, 4, app.osd.surface, wl_fixed_from_int(52), wl_fixed_from_int(136));
    onPointerButton(&app, nullptr, 4, 0, 0x110, WL_POINTER_BUTTON_STATE_PRESSED);
    CHECK(app.osd.dragging && app.mouseSurface == app.osd.surface);
    CHECK(app.inputSurface == app.osd.surface && app.inputButtons.count(0x110));
    inputSurfaceDestroyed(app, app.osd.surface);
    CHECK(app.mouseSurface == nullptr && app.inputSurface == nullptr);
    CHECK(app.inputTool == nullptr && app.inputButtons.empty());
    CHECK(!app.osd.dragging && !app.osd.hovered);
    return failures ? 1 : 0;
}
