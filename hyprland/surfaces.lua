-- bloom-shell: how Hyprland shows the shell's own surfaces (layer rules: blur, animations) and windows (Settings, Tools,
-- the separate programs: floating, size). Nothing here changes your windows, binds or options, so a declarative Hyprland
-- config can load just this file:  pcall(dofile, "<project>/hyprland/surfaces.lua")
-- hyprland/bloom.lua (the full integration) loads it too.

------------------------------------------------------------------------------------------------------------------
-- Layer rules. Namespaces: bloom-bar, bloom-frame (the black screen frame), bloom-wallpaper.
------------------------------------------------------------------------------------------------------------------

-- Blur behind the bar. ignore_alpha must stay above 0: the float and island styles leave parts of the bar surface
-- transparent, and those must not be blurred. 0.35 also skips the faint anti-aliased fringe of the curved edges (hug
-- pieces, rounded ends): blurred, that fringe showed as light dots over white windows. The price: a bar more see-through
-- than barOpacity 35 is not blurred at all.
-- xray = false lets the blur show the windows under the bar, not just the wallpaper.
hl.layer_rule({match = {namespace = "bloom-bar"}, blur = true, xray = false, ignore_alpha = 0.35})

-- Wallpaper selector (an overlay layer, not a window). Same blur as the bar so it follows `barOpacity`;
-- It grows in from its centre by itself (the shell animates it, no_anim below), the same on every compositor. ignore_alpha 0.35 for the same reason as the bar: with 0 the
-- whole rectangle of the surface was blurred, corners outside the rounded panel included, and the faint fringe of the curve
-- showed as light dots over bright wallpapers. (Like the bar: a barOpacity under 35 turns its blur off.)
hl.layer_rule({match = {namespace = "bloom-selector"}, blur = true, xray = false, ignore_alpha = 0.35})
hl.layer_rule({match = {namespace = "bloom-selector"}, no_anim = true})

-- Screenshot tool (a full screen overlay holding the frozen screen): it must appear and vanish at once, or the picture would seem to jump.
hl.layer_rule({match = {namespace = "bloom-capture"}, no_anim = true})

-- Launcher (overlay). Its surface is bigger than the pill (room for the drop shadow), so ignore_alpha has to sit
-- between the shadow (at most ~0.22 near the pill) and the pill itself (barOpacity, 0.5 by default): only the
-- painted pill gets blurred, not the shadow or the empty margin. If you set barOpacity below 25 the blur turns off.
hl.layer_rule({match = {namespace = "bloom-launcher"}, blur = true, xray = false, ignore_alpha = 0.35})
hl.layer_rule({match = {namespace = "bloom-launcher"}, no_anim = true})

-- Notification popups (cards at the top right). Same blur as the bar so they follow barOpacity; the surface is much
-- taller than the cards, so ignore_alpha keeps the blur off the transparent rest.
hl.layer_rule({match = {namespace = "bloom-notifications"}, blur = true, xray = false, ignore_alpha = 0.05})
hl.layer_rule({match = {namespace = "bloom-notifications"}, no_anim = true})

-- Notification panel (history card that opens from the bell). Its surface is bigger than the card (room for the drop
-- shadow), so ignore_alpha sits above the faint shadow: only the card is blurred.
hl.layer_rule({match = {namespace = "bloom-notif-panel"}, blur = true, xray = false, ignore_alpha = 0.35})
hl.layer_rule({match = {namespace = "bloom-notif-panel"}, no_anim = true})

-- Sidebar (bloom_sidebar.inc). It slides and fades itself in step with the screen's refresh; a compositor animation on top
-- of that doubles the motion and slows its frame callbacks down.
hl.layer_rule({match = {namespace = "bloom-sidebar"}, no_anim = true})

-- Player card (opens from the media widget). It animates itself like the clock popup. The card is opaque (its own blurred cover), so no compositor blur.
hl.layer_rule({match = {namespace = "bloom-media"}, no_anim = true})

-- Clock popup: it animates itself (grows out of the clock, shrinks back into it), so Hyprland must not add its own popin/fade on top.
hl.layer_rule({match = {namespace = "bloom-clock"}, no_anim = true})
-- Blur behind the card, so it follows barOpacity like the other panels (ignore_alpha keeps it off the faint shadow).
hl.layer_rule({match = {namespace = "bloom-clock"}, blur = true, xray = false, ignore_alpha = 0.35})

-- Dock (the bottom pill): it slides itself when it auto-hides, so no Hyprland animation; the same blur as the bar's cards.
-- Overview strip (SUPER + O): the dark band and the thumbnails are translucent, so what is behind (wallpaper, widgets) is blurred like the
-- bar. No animation: the strip is drawn at once and the windows slide by themselves with the gap.
hl.layer_rule({match = {namespace = "bloom-overview"}, blur = true, xray = false, ignore_alpha = 0.2})
hl.layer_rule({match = {namespace = "bloom-overview"}, no_anim = true})

hl.layer_rule({match = {namespace = "bloom-dock"}, no_anim = true})
hl.layer_rule({match = {namespace = "bloom-dock"}, blur = true, xray = false, ignore_alpha = 0.35})

-- On-screen display (volume / brightness bar at the right edge). Opaque, so no blur; it just slides in from the edge.
hl.layer_rule({match = {namespace = "bloom-osd"}, no_anim = true})

-- Desktop visualizer: a background layer under the widgets, drawn each frame, so no fade or slide when it appears.
hl.layer_rule({match = {namespace = "bloom-desk-viz"}, no_anim = true})

-- The frame is solid black: nothing to blur. The wallpaper is a plain background layer.
-- hl.layer_rule({match = {namespace = "bloom-frame"}, blur = false})


-- Settings app (bloom-settings): a normal window, always floating, centred and with a fixed size.
hl.window_rule({
    name  = "bloom-settings",
    match = { class = "^bloom-settings$" },

    float  = true,
    center = true,
    size   = "1000 720",
    -- The app draws its own rounded corners (radius 36). The compositor rounds the window to the same radius, so a blur turned on in Rules
    -- (or a see-through window) is cut to that shape and does not show in the corners. It adds no border or shadow of its own.
    rounding    = 36,
    border_size = 0,
    no_shadow   = true,
    no_blur     = true,   -- blur is off by default (a rule in Settings > Hyprland > Rules can turn it on)
    no_dim      = true,
    decorate    = false,
})

-- Tools app (bloom-tools): a normal window, always floating, centred and with a fixed size.
hl.window_rule({
    name  = "bloom-tools",
    match = { class = "^bloom-tools$" },

    float  = true,
    center = true,
    size   = "1240 740",
    -- The app draws its own rounded corners (radius 36). The compositor rounds the window to the same radius, so a blur turned on in Rules
    -- (or a see-through window) is cut to that shape and does not show in the corners. It adds no border or shadow of its own.
    rounding    = 36,
    border_size = 0,
    no_shadow   = true,
    no_blur     = true,   -- blur is off by default (a rule in Settings > Hyprland > Rules can turn it on)
    no_dim      = true,
    decorate    = false,
})

-- Fil3s picker opens in front of Tools without changing normal Fil3s windows.
hl.window_rule({
    name  = "bloom-fil3s-picker",
    match = { class = "^bloom-fil3s-picker$" },
    float  = true,
    center = true,
    size   = "(monitor_w*0.6) (monitor_h*0.7)",
})

-- Calculat3 is always a floating window in the middle of the screen.
hl.window_rule({
    name  = "bloom-calculat3",
    match = { class = "^bloom-calculat3$" },
    float  = true,
    center = true,
    size   = "(monitor_w*0.5) (monitor_h*0.78)",
})

-- Disk Manag3r is always a floating window in the middle of the screen.
hl.window_rule({
    name  = "bloom-part3d",
    match = { class = "^bloom-part3d$" },
    float  = true,
    center = true,
    size   = "(monitor_w*0.59) (monitor_h*0.58)",
})

-- Task Manager (bloom-tools tasks): the same kind of window as Tools, with a name of its own.
hl.window_rule({
    name  = "bloom-tasks",
    match = { class = "^bloom-tasks$" },

    float  = true,
    center = true,
    size   = "1240 740",
    rounding    = 36,
    border_size = 0,
    no_shadow   = true,
    no_blur     = true,
    no_dim      = true,
    decorate    = false,
})

-- scrcpy (the phone mirror that Tools > Phone starts): the window is always floating and centred, so it keeps the shape of the phone's screen
-- instead of being tiled.
hl.window_rule({
    name  = "bloom-scrcpy",
    match = { class = "^scrcpy$" },

    float  = true,
    center = true,
})


-- Power menu (overlay with lock, logout, suspend, shutdown, hibernate, reboot).
hl.layer_rule({match = {namespace = "bloom-power"}, blur = true, xray = false, ignore_alpha = 0})
hl.layer_rule({match = {namespace = "bloom-power"}, no_anim = true})

-- Window switcher (Alt+Tab): the bind opens it and moves to the next window; letting go of Alt picks it. Shift goes backwards.
hl.layer_rule({match = {namespace = "bloom-switcher"}, blur = true, xray = false, ignore_alpha = 0.35})
hl.layer_rule({match = {namespace = "bloom-switcher"}, no_anim = true})

-- Password dialog (polkit): a scrim over the screen with the dialog in the middle (solid), so only the scrim is blurred.
hl.layer_rule({match = {namespace = "bloom-polkit"}, blur = true, xray = false, ignore_alpha = 0})
hl.layer_rule({match = {namespace = "bloom-polkit"}, no_anim = true})

-- Control center (opens from the avatar). Its surface is bigger than the card (room for the shadow), so ignore_alpha
-- sits above the faint shadow: only the card is blurred.
hl.layer_rule({match = {namespace = "bloom-control"}, blur = true, xray = false, ignore_alpha = 0.35})
hl.layer_rule({match = {namespace = "bloom-control"}, no_anim = true})

-- Menu of a tray icon (drawn by the shell from the app's own menu). Same as the control center: blur only under the card, not
-- under its faint shadow.
hl.layer_rule({match = {namespace = "bloom-tray-menu"}, blur = true, xray = false, ignore_alpha = 0.35})
hl.layer_rule({match = {namespace = "bloom-tray-menu"}, animation = "popin 85%"})

-- Volume popup (a left click on the volume icon: the output and input devices). The same card as the tray menu: blur under
-- the card only, and the same pop-in.
hl.layer_rule({match = {namespace = "bloom-audio-menu"}, blur = true, xray = false, ignore_alpha = 0.35})
-- It animates itself (it grows out of the volume icon and is swallowed back into it), so no Hyprland pop-in on top.
hl.layer_rule({match = {namespace = "bloom-audio-menu"}, no_anim = true})

-- Bluetooth popup (the bar's Bluetooth icon): the same card, blur under it only, and it animates itself like the volume popup.
hl.layer_rule({match = {namespace = "bloom-bt-menu"}, blur = true, xray = false, ignore_alpha = 0.35})
hl.layer_rule({match = {namespace = "bloom-bt-menu"}, no_anim = true})

-- Removable drives popup (the bar's drives icon): the same card, blur under it only, and it animates itself.
hl.layer_rule({match = {namespace = "bloom-drives-menu"}, blur = true, xray = false, ignore_alpha = 0.35})
hl.layer_rule({match = {namespace = "bloom-drives-menu"}, no_anim = true})

-- Game overlay and crosshair: they animate themselves; no blur (the game stays sharp under the dimming)
hl.layer_rule({match = {namespace = "bloom-game-overlay"}, no_anim = true})
hl.layer_rule({match = {namespace = "bloom-crosshair"}, no_anim = true})

-- The dynamic island's expansion: the island's own body grows into a card (an overlay that takes the island's place), so it blurs like the bar
-- and animates itself.
hl.layer_rule({match = {namespace = "bloom-island-card"}, blur = true, xray = false, ignore_alpha = 0.35})
hl.layer_rule({match = {namespace = "bloom-island-card"}, no_anim = true})

-- Desktop menu (right click on the wallpaper): blur under its cards only, and the same pop-in as the control center.
hl.layer_rule({match = {namespace = "bloom-desktop-menu"}, blur = true, xray = false, ignore_alpha = 0.35})
hl.layer_rule({match = {namespace = "bloom-desktop-menu"}, no_anim = true})

-- To-Do desktop widget: blur under its card. The card is 90% opaque; its soft shadow (50% at most, a little more just under the card
-- because it is drawn 3 px lower) must not be blurred, or a dark band shows below the card: ignore_alpha sits between the two.
hl.layer_rule({match = {namespace = "bloom-widget-todo"}, blur = true, xray = false, ignore_alpha = 0.6})

-- Calendar desktop widget: a card of 94% opacity, blurred under it like the To-Do.
hl.layer_rule({match = {namespace = "bloom-widget-calendar"}, blur = true, xray = false, ignore_alpha = 0.6})

-- Resources desktop widget: four translucent tiles (the empty part of each is 34% opaque, so ignore_alpha has to sit under 0.34), blurred
-- under the tiles. The widget's own shadow reaches at most ~0.25 outside the tiles, so 0.3 keeps the blur off it.
hl.layer_rule({match = {namespace = "bloom-widget-resources"}, blur = true, xray = false, ignore_alpha = 0.3})

-- Desktop widgets (every layer called bloom-widget-<name>, so a new widget needs no new rule): no open / close / resize
-- animation. A drag makes the surface the whole screen and back to a card; Hyprland would animate that as a big zoom (the
-- "boing"). The widgets draw their own movement.
hl.layer_rule({match = {namespace = "bloom-widget-.*"}, no_anim = true})


-- Unlock is animated by the locker after the session lock is released.
hl.layer_rule({match = {namespace = "bloom-unlock"}, no_anim = true})

-- Agent limits card (bloom-shell): it grows out of its widget on its own springs, so Hyprland adds no animation of its own.
hl.layer_rule({match = {namespace = "bloom-agents"}, no_anim = true})

-- Wallpaper Engine panel (bloom-shell): it grows on its own springs, and out of the wallpaper selector in place of it, so Hyprland
-- adds no animation of its own (one would show it fading in over the selector that just went). The selector's blur, so the first
-- frame, which still shows the selector's see-through card, looks the same.
hl.layer_rule({match = {namespace = "bloom-workshop"}, blur = true, xray = false, ignore_alpha = 0.35})
hl.layer_rule({match = {namespace = "bloom-workshop"}, no_anim = true})
