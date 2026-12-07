# AGENTS.md

Guidance for anyone (people and coding agents) changing bloom-shell. Read it before the first edit.

## What this is

bloom-shell is a native Wayland desktop shell in C++ (cairo, pango, wayland-client, sd-bus): bar, panels, launcher, notifications,
lock screen, desktop widgets, Settings, and a set of small programs (bloom-play3r, bloom-fil3s, bloom-t3xt, ...). It runs on Hyprland
first, with sway and niri support.

It is a fork of [pctrade/end4pC](https://github.com/pctrade/end4pC), maintained by two people (one on Arch, one on NixOS), and it
keeps pulling upstream. It replaces our previous shell, a Quickshell/QML fork of end-4's illogical-impulse that is also called
bloom-shell.

## Direction

- **The whole shell is Material 3 Expressive (M3E).** Every surface, control, state and animation follows it: dynamic color roles
  (never hard-coded colors), the M3 shape scale and shape morphing, the type scale, spring motion (spatial springs that may overshoot
  for movement, effects springs without overshoot for color and opacity), state layers on hover/press/focus, expressive components
  (connected button groups, wavy progress, loading indicator, morphing FAB-like buttons). When a choice is not covered by existing
  code, follow the M3 Expressive guidelines (m3.material.io), not taste and not what upstream happens to do.
- **The shell does not look as good as its QML predecessor yet, and closing that gap is the current main work.** Visual polish,
  motion and consistency come before new features. When you touch a surface, leave it closer to M3E than you found it.
- **New work is built on `src/m3e/m3e.h`** (tokens, springs, interaction state, type roles, primitives) and follows
  `docs/design.md`, which holds the values and the patterns. Old surfaces are not patched toward M3E: they are rebuilt on it, one at a
  time. The M3E bar is `barStyle` `m3e`; the agent limits widget (`src/parts/bloom_agents.inc`) is the reference widget.
- Colors are matugen roles (`app.color("role")`), library shapes come from `assets/shapes.txt` (`shapePath`), icons via `drawIcon` / `icon`.
- Icons are Material Symbols only (a subset font in `assets/fonts/`). A new icon name must be added to `MAP` in
  `tools/gen-material-assets.py`, then the font is regenerated with that script (it needs python-fonttools and the Material Symbols
  Rounded variable font). `python3 tools/check-material-map.py` must report no missing names.

## Keep upstream merges cheap

Upstream changes the same files we do, every week. Every line we change is a possible conflict, so:

- **Add, don't rewrite.** Our code goes in our own files (`src/parts/bloom_*.inc`, `src/m3e/`, new scripts). Upstream code only gets
  one-line calls into it; every such hook is declared in `src/parts/bloom_hooks.inc`, so the list of places we touch stays visible.
  Settings of ours are declared in `bloomKeys()` (`src/parts/bloom_config.inc`) instead of upstream's Config struct.
- **No drive-by changes in upstream code**: no reformatting, reordering, renaming, comment rewording or warning fixes in lines you do
  not need to change. Don't run a formatter over whole files.
- **Never rename by hand.** The end4pC -> bloom rename is mechanical (`tools/rename.pl`, applied as a merge filter); edits on top of
  it go in separate commits.
- When upstream has a mechanism, extend it rather than building a parallel one. When we must diverge (a removed feature, a different
  default), keep the diff as small and local as possible and say why in the commit message.
- Long one-line lists are common (config keys in `src/parts/04_theme_config.inc`, rows in `src/settings.cpp`): add new entries at the
  end, on their own lines where the format allows it.
- One topic per commit, conventional commit messages (`feat(scope): ...`, `fix(...)`, `refactor(...)`), in English.

Merging upstream: `tools/sync-upstream.sh` (default `upstream/main`; `--continue` after resolving conflicts, `--abort`). It merges
with the rename applied on the fly, so only real changes conflict. Branches from forks that still use the end4pC names merge the
same way: `tools/sync-upstream.sh <remote>/<branch>`. Don't rebase onto upstream.

## Naming

- **bloom-shell** in the repo name and in human-facing text; **bloom** under the hood: binaries `bloom*`, the CLI (`bloom '<cmd>'`),
  sockets, `BLOOM_*` environment variables, `~/.local/state/bloom`, `~/.cache/bloom`, D-Bus names `/org/bloom/...`.
- User config lives in `~/.config/bloom-shell/` (`config.json`, `managed.json`, `integrations*.json`).
- No hyphen in D-Bus identifiers (an object path with one is invalid). Process names are capped at 15 characters (`pgrep -x`).

## Layout

| Path | What |
|---|---|
| `src/main.cpp` + `src/parts/*.inc` | The shell process `bloom`. The parts are included in order into one translation unit, inside an anonymous namespace: what comes first is visible below. `01_types` (App, Config), `04_theme_config` (load/save/set of config.json), `05_icons_tray_quick` (icons, tray), `16_registry_ipc` (the `bloom '<cmd>'` commands). |
| `src/settings.cpp` | `bloom-settings`: the rows of every page are a table near the top (`Toggle`, `Choice`, `Slider`...). |
| `src/tools.cpp` + `src/tools/` | `bloom-tools` (notes, timers, keybinds, converter...). |
| `src/lock.cpp` | `bloom-lock` (ext-session-lock). |
| `src/gui/` | Shared drawing helpers of the standalone programs. |
| `src/{player,files,editor,images,calc,pdf,video,software,disks}/` | The programs Play3r, Fil3s, T3xt, Imag3s, Calculat3, View3r, Vid3os, Softwar3, Part3d. |
| `scripts/` | Helpers the shell runs (Python/shell). Writes to other programs' files go through `scripts/integration.py`. |
| `assets/` | Fonts, icons, shapes, i18n catalogs, `default-config.json`. |
| `hyprland/`, `sway/`, `niri/` | Compositor snippets the user's config can load. `hyprland/surfaces.lua` holds the layer and window rules of the shell's surfaces. |
| `nix/`, `flake.nix` | Package, home-manager module (`programs.bloom-shell`), NixOS module. |
| `installer/` | The Arch installer and the dotfiles it copies. |
| `tests/` | One small executable per test, registered in `meson.build`. |

## Build, run, test

```sh
meson setup build          # once (on NixOS inside `nix-shell`, see shell.nix)
ninja -C build
meson test -C build        # `media` fails on NixOS only (its fake PATH uses /usr/bin:/bin)
```

The binaries run from `build/` and find `assets/` and `scripts/` relative to themselves. Restart the shell after a build:
`scripts/restart.sh` (or `systemctl --user restart bloom-shell` with the home-manager module). Scripts, templates and
`hyprland/*.lua` apply without a rebuild. Settings and the programs can be started on their own from `build/`.

Check visual changes by looking at them (a screenshot of the surface), in both light and dark color modes, and with the animations
on. A change is not done when it only compiles.

Agents: don't commit visual changes until the user has looked at them and confirmed they work and look right. Show the result and
wait; your own screenshot comparison is not that confirmation.

## Rules of the code

- English everywhere: identifiers, comments, commit messages, user-facing text. Translations come from `assets/i18n/*.json`: the
  English sentence is the key, so code never wraps strings; after adding texts run `python3 tools/i18n-extract.py --write`.
- `config.json` is rewritten by the shell from its `Config` struct, so a new setting needs: the field (`01_types.inc`), reading,
  writing and `set` handling (`04_theme_config.inc`), the change check that redraws, a default (`assets/default-config.json`), and a
  row in `src/settings.cpp`. Unknown keys are dropped on the next save.
- Settings fixed in Nix arrive through `~/.config/bloom-shell/managed.json`, which the shell lays over config.json; `set` refuses
  those keys. Don't bypass it.
- Never write another program's config file directly: go through `scripts/integration.py` (`guard(path, purpose)`), which leaves
  Nix-managed files alone, asks for out-of-store Nix links and honours the per-group switches of Settings > System > Integrations.
- Keep the user's setup working on both Arch and NixOS: no hard-coded `/usr/...` paths for tools (use `PATH`), protocol files come
  from pkg-config.
