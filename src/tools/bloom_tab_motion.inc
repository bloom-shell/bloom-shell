// The tab row of bloom-tools on M3E springs. When the row is compact only the active tab shows its label, so a switch changes the width of
// two tabs and with it the width of the whole (centred) row: the labels now unfold and fold on springs and the row and the active pill
// follow, instead of the row jumping to its new layout at once. Part of tools.cpp, included right before drawTabs().

#include "../m3e/m3e.h"

constexpr m3e::SpringSpec kTabMorph{0.85, 700};  // brisk, next to no bounce: a label must not grow past its text

struct TabMotion {
    std::vector<m3e::Spring> label;  // how far each tab's label is unfolded (0..1)
    m3e::Spring pad{kTabMorph}, pillX{kTabMorph}, pillW{kTabMorph};
    m3e::FrameClock clock;
    int width = -1;
    bool moving = false;
};
TabMotion g_tabMotion;

double tabMotionNow() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

bool bloomTabsMoving() { return g_tabMotion.moving; }

// Draws the tab row as it is right now. Hit testing keeps using the settled layout (tabLayout()).
void bloomDrawTabs(cairo_t* cr) {
    const auto& layout = tabLayout();
    TabMotion& M = g_tabMotion;
    const size_t count = layout.rects.size();
    const bool fresh = M.label.size() != count || M.width != g.width;  // first draw, tabs added or removed, window resized: no motion
    if (M.label.size() != count) M.label.assign(count, m3e::Spring{kTabMorph});
    M.width = g.width;

    for (size_t i = 0; i < count; i++) {
        const bool shown = !layout.compact || (layout.activeLabel && static_cast<int>(i) == g.page);
        if (fresh) M.label[i].snap(shown ? 1 : 0);
        else M.label[i].to(shown ? 1 : 0);
    }
    if (fresh) M.pad.snap(layout.buttonPad);
    else M.pad.to(layout.buttonPad);
    const double dt = M.clock.tick(tabMotionNow());
    bool moving = false;
    if (!fresh) {
        for (auto& s : M.label) moving = s.step(dt) || moving;
        moving = M.pad.step(dt) || moving;
    }

    // The row as it stands at this frame, centred like the settled one.
    const double pad = M.pad.value, tabBase = 2 * pad + kBtnIcon;
    std::vector<Rect> t(count);
    double total = 2 * kSegPad;
    for (size_t i = 0; i < count; i++) total += tabBase + std::max(0.0, M.label[i].value) * (kBtnGap + layout.labelWidths[i]);
    const Rect s{(g.width - total) / 2, layout.segment.y, total, layout.segment.h};
    double x = s.x + kSegPad;
    for (size_t i = 0; i < count; i++) {
        const double w = tabBase + std::max(0.0, M.label[i].value) * (kBtnGap + layout.labelWidths[i]);
        t[i] = {x, layout.rects[i].y, w, layout.rects[i].h};
        x += w;
    }

    // The pill chases the active tab wherever that is right now.
    const Rect b = t[g.page];
    if (fresh) { M.pillX.snap(b.x); M.pillW.snap(b.w); }
    else {
        M.pillX.to(b.x);
        M.pillW.to(b.w);
        moving = M.pillX.step(dt) || moving;
        moving = M.pillW.step(dt) || moving;
    }
    M.moving = moving;
    if (!moving) M.clock.rest();

    rrect(cr, s.x, s.y, s.w, s.h, s.h / 2);
    src(cr, g.color("surface_container_high"));
    cairo_fill(cr);
    const double hx = M.pillX.value, hw = std::max(b.h, M.pillW.value);
    rrect(cr, hx, b.y, hw, b.h, b.h / 2);
    src(cr, g.color("primary"));
    cairo_fill(cr);
    for (size_t i = 0; i < count; i++) {
        const bool on = static_cast<int>(i) == g.page, hot = static_cast<int>(i) == g.hoverTab;
        if (hot && !on) {
            rrect(cr, t[i].x, t[i].y, t[i].w, t[i].h, t[i].h / 2);
            src(cr, g.color("surface_container_highest"));
            cairo_fill(cr);
        }
        const double over = std::clamp(1 - std::abs(t[i].x + t[i].w / 2 - (hx + hw / 2)) / (t[i].w / 2), 0.0, 1.0);
        const Color c = mix(g.color("on_primary"), g.color(hot ? "on_surface" : "on_surface_variant"), over);
        icon(cr, g.pages[i]->icon(), t[i].x + pad, t[i].y + (t[i].h - kBtnIcon) / 2, static_cast<int>(kBtnIcon), c, on);
        const double reveal = std::clamp(M.label[i].value, 0.0, 1.0);
        if (reveal <= 0.01) continue;
        // A folding label is cut by its tab and fades with it, so it never spills over the next one.
        cairo_save(cr);
        cairo_rectangle(cr, t[i].x, t[i].y, t[i].w - pad * reveal, t[i].h);
        cairo_clip(cr);
        cairo_push_group(cr);
        text(cr, g.pages[i]->name(), t[i].x + pad + kBtnIcon + kBtnGap, t[i].y + (t[i].h - layout.labelHeights[i]) / 2, kLabelPx, true, c);
        cairo_pop_group_to_source(cr);
        cairo_paint_with_alpha(cr, reveal * reveal);
        cairo_restore(cr);
    }
}
