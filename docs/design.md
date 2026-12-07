# Design: Material 3 Expressive

Every surface of bloom-shell is Material 3 Expressive (M3E). This page holds the rules and the values; `src/m3e/m3e.h` holds them as code.
New work uses that header. Old surfaces are not patched toward M3E piece by piece: they are rebuilt on the header, one at a time.

## Principles

- **The bar is calm, the transient surfaces are expressive.** The always-visible bar has no idle animation and one accent at most; cards,
  the launcher, OSDs and the media widget carry the shape morphs, library shapes and bigger motion.
- **Roles, never raw colors.** Every color is a matugen role (`app.color("secondary_container")`). Text and icons use the `on_` partner of
  the fill under them. `*_container` roles are fills only.
- **Hierarchy by tone, not by shadows or outlines.** Regions are separated by surface-container tiers (`surface_container` card,
  `surface_container_high` blocks in it). Shadows only under what floats (popups, menus, dragged items). No outlines as decoration.
- **One primary thing per surface.** The strongest color goes to one element; the rest is tonal or plain.
- **Shape tells state, together with a second cue** (color, fill, weight): a pressed control squeezes its corners, a selected toggle keeps
  square-ish corners and a secondary-container fill, its icon gets filled.

## Values

| | |
|---|---|
| Corners | 0 · 4 · 8 · 12 · 16 · 20 · 28 · 32 · 48 · full (half the height). Nested corners are concentric: inner = outer − padding. |
| Spacing | the 4 px grid: 4, 8, 12, 16, 24, 32 |
| State layers | the content color over the container: hover 8 %, focus 10 %, pressed 10 % (it replaces hover), dragged 16 % |
| Disabled | content 38 %, container 12 % |
| Controls | XS 32 tall (icon 20, padding 12, icon–label gap 8, pressed corner 8, selected corner 12), S 40, M 56 |
| Type | the M3 roles (`m3e::type::labelLarge`...), emphasized = heavier weight for what matters (selection, key numbers, titles); tabular figures for numbers that change |
| Icons | Material Symbols Rounded, 20 px in XS controls; filled when selected/on |

## Motion

Everything moves on springs (`m3e::Spring`), never on fixed curves, so an interrupted motion turns around smoothly.

| Change | Spring (ratio / stiffness) |
|---|---|
| State layer, color change of a control | fast effects (1 / 3800) |
| Press morph, selection change of shape | fast spatial (0.6 / 800) |
| Popup / card enter | fast spatial for the reveal, fast effects for the fade; the content fades in after the container |
| Popup / card exit | fast effects, no bounce, faster than the enter |
| Panels, sheets, card expand | default spatial (0.8 / 380) + default effects (1 / 1600) |
| Full screen | slow spatial (0.8 / 200) |

Spatial springs (position, size, corners, shape) may overshoot; effects springs (color, opacity) never do. Popups grow out of the widget
that opened them, away from the screen edge. With animations off (`reducedMotion`) springs jump to their target.

Hover intent: a hover card opens after the pointer rests 150 ms on its widget and closes 300 ms after the pointer has left both.
Actions fire on release, press feedback is immediate.

## The M3E bar

`barStyle` `m3e` ("Expressive" in Settings), modelled on bloom-shell's QML bar:

1. Islands: one per zone, full pills on `surface`, 40 tall (the lowest tier, so everything on them reads).
2. Pills: each widget in a pill of its own inside its island, 32 tall, full corners, 4 px from the island's edge and from each other.
   The pill's color says what the widget is: `primary_container` by default, `secondary_container` for media and tray,
   `tertiary_container` for resources, and one bright `primary` pill for the status icons (network, volume, bluetooth, notifications;
   18 px icons, 12 px of air at its ends). Workspaces, avatar, launcher, tools and the active window have none.
3. Accents inside a pill, 4 px in (24 tall, so their full corners are concentric with the pill's): the time in a `primary` pill, the
   agents' usage ring. Workspaces: 30 px cells, occupied runs in a `surface_container_highest` pill, the active one a `primary` circle.

Text is 13.5 px (what the QML bar's 15 px Qt text measures here), the shell's weight; numbers that change use tabular figures. The font
is Google Sans Flex with Google Sans for the scripts Flex lacks (Cyrillic...).

Widgets made for it:

- hover and press as an animated state layer over their pill, the corners squeezing a little while pressed; icons in the shared status
  pill are icon buttons of their own;
- when they open something, their pill turns `primary` until it closes;
- keep color for meaning (a limit near its end turns tertiary, then error).

Rebuilt so far: workspaces, clock, power, the status icons, agent limits. The other upstream widgets keep their frameless look inside
their pills until they are rebuilt.

## Building a widget

The agent limits widget (`src/parts/bloom_agents.inc`) is the reference. The pattern:

1. Data in a background thread (a script's output, `ServiceWake` to wake it), copied to the main thread in `bloomTick`.
2. The bar part: a `BarControl` (box + `m3e::Interaction`), painted with `paintStandardToggle` and the type roles, its width from
   `bloomModuleWidth`, its hits from `bloomHitTest`.
3. The card: an own layer surface; `m3e::Spring`s for reveal and fade, stepped in `bloomTick`; segmented blocks (outer corners concentric
   with the card, 4 px inner corners, 2 px gaps), library shapes from `assets/shapes.txt` for the hero marks.
4. Settings: keys declared in `bloomKeys()` (`src/parts/bloom_config.inc`), rows in `src/settings.cpp`.

Upstream code only gets one-line calls into our parts (`src/parts/bloom_hooks.inc` lists them), so merges stay cheap.
