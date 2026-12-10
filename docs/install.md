[← bloom-shell docs](README.md)

# Requirements and install

### To build

On Arch (package names):

```text
meson ninja gcc pkgconf
wayland wayland-protocols wlr-protocols
cairo pango gdk-pixbuf2 librsvg
poppler-glib                  # View3r only
libxkbcommon pam systemd-libs
ffmpeg taglib pipewire        # Play3r only
```

`ffmpeg`, `taglib` and `pipewire` are only for Play3r: without them everything else builds and Play3r is skipped (the build says so).

The separate programs (Play3r, Fil3s, T3xt, Imag3s, Calculat3, View3r, Vid3os, Softwar3, Disk Manag3r) are optional: the installer asks which ones you want (or `--apps play3r,fil3s`, `--apps none`). By hand it is the meson option `apps`: `meson setup build -Dapps=play3r,fil3s` (all of them when it is not given), and later `meson configure build -Dapps=...` and `ninja -C build`.

The build looks for the protocol XML files in `/usr/share/wayland-protocols` and `/usr/share/wlr-protocols`. If `wlr-protocols` is missing (Void does not package it), the copy in [`protocols/`](../protocols/) is used. It needs `wayland-protocols` 1.37 or newer: the overview and the window switcher use `ext-image-copy-capture`.

### To run

- `hyprland` **0.55 or newer** (the rules and binds in this repo are Lua), or niri, or sway/SwayFX, or MangoWC (`mangowm` on Arch, `mangowc` on Void).
- On MangoWC the shell reads the tags, the window lists, the focused window and the keyboard layout through `mmsg` (`watch all-monitors` and the `get` queries). The bar's workspaces are the focused monitor's tags, so a tag change in MangoWC is a workspace change in the shell. Features that need Hyprland itself (its overview, cursor zoom, key-bind list and palette border colours) stay off.
- Helper tools. Most are optional: a missing one only disables the feature that uses it.

| Feature | Packages |
|---|---|
| Palette from the wallpaper | `matugen`, `python` |
| AI usage in the bar | `python` (reads `~/.claude` and `~/.codex`; nothing is sent anywhere, except the optional "Codex resets" switch, which asks Codex over the network every 5 minutes) |
| Screenshots, recording | `grim`, `slurp`, `wf-recorder`, `wl-clipboard`, `swappy` (optional editor), `jq` |
| OCR, QR | `tesseract`, `zxing-cpp` or `zbar` (reading QR codes) |
| Audio, microphone | `wireplumber` (`wpctl`), `pipewire-pulse` (`pactl`) |
| Fil3s conversions and archives | `imagemagick`, `ffmpeg`, `zip`, `7zip`, `libarchive` (bsdtar), optionally `rar` |
| Media player, Play3r | `playerctl`, `cava` (optional visualizer); Play3r also uses `zenity` (folder chooser) and `python` (lyrics) |
| Wi-Fi, Bluetooth, battery | `networkmanager`, `bluez-utils`, `upower` |
| Power profile | `power-profiles-daemon` |
| Brightness | `ddcutil` (external monitors) or `brightnessctl` |
| Online wallpaper keys | `libsecret` (`secret-tool`) and a keyring such as `gnome-keyring` |
| Clipboard history | `cliphist` |
| File choosers, thumbnails | `zenity`, `imagemagick` |
| File search | `fd` |
| Removable drives | `udisks2` |
| Weather | `curl` (Open-Meteo, no key; the city is found by your IP unless you set one) |
| Night light | `hyprsunset` or `wlsunset` |
| Updates counter | `pacman-contrib` (`checkupdates`), `paru` or `yay`, `flatpak` |
| Score (Tools) | `python` (standard library only), `wl-clipboard` (to copy a booking code) |

> [!IMPORTANT]
> Stop any other bar, notification daemon or wallpaper tool first (waybar, mako, swaync, swww, Quickshell...). bloom-shell owns the notification service, the tray and the wallpaper. Do not run another polkit agent (polkit-kde, polkit-gnome, hyprpolkitagent...) at the same time: only one can be registered per session.

## Install

The shell has to live in **`~/Projects/bloom-shell`**: the Hyprland, niri, sway and MangoWC files of this repository point there.

### Arch Linux, Fedora and Void Linux: the installer

The installer picks `pacman`, `dnf` or `xbps-install` by what it finds. On Fedora, Hyprland is not in the repositories: it comes from the `lionheartp/Hyprland` COPR (a repository kept by one person, so the installer asks first), and the Nerd fonts are downloaded from their project. Fedora has plain sway, not SwayFX. Void may ship plain sway too; its MangoWC package is called `mangowc`. Void does not package Hyprland itself (only `hyprpicker`/`hyprutils`), so on Void pick niri, sway or MangoWC, or build Hyprland yourself. On Fedora, MangoWC (`mangowm`) likewise comes from a COPR (`kaleedtc/mangowm`, asked about first).

```bash
git clone https://github.com/pctrade/end4pC.git ~/Projects/bloom-shell
~/Projects/bloom-shell/installer/install.sh --dry-run    # shows what it would do, changes nothing
~/Projects/bloom-shell/installer/install.sh              # asks before it does anything
```

It installs the packages, sets up the compositors you pick (Hyprland, niri, sway, MangoWC) with their configs and dotfiles, and builds the shell. A config folder you already have is moved to `~/.local/share/bloom-installer/backup-<date>/`, never deleted. Details and options: [installer/README.md](../installer/README.md).

### Any other distribution: build it yourself

```bash
git clone https://github.com/pctrade/end4pC.git ~/Projects/bloom-shell
cd ~/Projects/bloom-shell
meson setup build
ninja -C build
```

Binaries produced in `build/`:

| Binary | What it is |
|---|---|
| `bloom` | The shell (bar, popups, wallpaper, widgets) **and** its own command line |
| `bloom-settings` | The Settings window |
| `bloom-tools` | The Tools window |
| `bloom-play3r` | The music player |
| `bloom-fil3s` | The file manager |
| `bloom-t3xt` | The text editor |
| `bloom-imag3s` | The image viewer |
| `bloom-calculat3` | The calculator |
| `bloom-part3d` | The disk manager (reads `lsblk`; making a bootable USB uses `pkexec`, `umount` and `zenity` or the file chooser) |
| `bloom-part3d-write` | The part of Disk Manag3r that writes an image to a USB drive, as root, through `pkexec` |
| `bloom-view3r` | The PDF viewer (needs `poppler-glib`; it is not built without it) |
| `bloom-vid3os` | The video player (needs `libmpv`, in the `mpv` package) |
| `bloom-softwar3` | The software store (uses `flatpak`, `pacman`, and `yay` or `paru` for the AUR, if you have them) |
| `bloom-lock` | The lock screen |
| `bloom-greet` | The greetd login screen (optional; see [installer/greetd](../installer/greetd/README.md)) |

<details>
<summary><b>Connect Hyprland</b></summary>

Add this block to your `~/.config/hypr/hyprland.lua`:

```lua
-- bloom-shell shell: layer rules, keybinds and autostart
do
    local ok, err = pcall(dofile, os.getenv("HOME") .. "/Projects/bloom-shell/hyprland/bloom.lua")
    if not ok then print("bloom: " .. tostring(err)) end
end
```

[`hyprland/bloom.lua`](hyprland/bloom.lua) holds the layer rules (blur, animations), the window rule of the Settings app, loads the key binds ([`hyprland/binds.lua`](hyprland/binds.lua)) and **starts the shell with the session**. Read it before using it: some binds replace ones you may already have (`SUPER+L`, `SUPER+P`).

Machine-specific rules go in `hyprland/local.lua`: it is loaded when it exists and is not in git. Then `hyprctl reload`, or log out and in.

</details>

<details>
<summary><b>Connect niri or sway</b></summary>

See [niri/README.md](../niri/README.md), [sway/README.md](../sway/README.md) and [mango/README.md](../mango/README.md).

</details>

<details>
<summary><b>Connect MangoWC</b></summary>

The installer does this for you (see above; pick MangoWC in the compositors step, or `--compositors mango`; a new install gets the TOML template `~/.config/mango/config.toml`, which sources `bloom.conf` for the shell's start). Settings → Mango edits that config (gaps, master, borders, shadows, blur, animations, input, cursor) with a checked, reloadable save — see [mango/README.md](../mango/README.md). By hand, start the shell with the session in `~/.config/mango/config.conf`:

```conf
exec_once=/home/you/Projects/bloom-shell/build/bloom run
```

(write your full home path; `~` is not expanded in a config file). In a TOML config put the same path in the `exec_once` list under `[global]`, or source a file that has the line. The shell then reads tags, windows and the keyboard layout with `mmsg`; nothing else is needed. MangoWC's own workspace overview is separate from the shell's Hyprland overview, which stays off.

</details>

### Update

```bash
bloom update              # shows what is new and asks before applying it
bloom update --check      # only says whether there is something new
bloom update -y           # applies it without asking
bloom update --rollback   # goes back to the version that ran before the last update
bloom --version
```

It follows the `stable` branch (`git fetch` + fast-forward, then `ninja`) and only touches the shell's own code and assets. Your settings, dotfiles and compositor configs are never changed. Shell files you edited yourself are set aside instead of overwritten. Restart the shell afterwards (`SUPER + R`).

### Lock screen

The lock screen checks your password through PAM. It uses `/etc/pam.d/bloom-lock` if it exists, otherwise `hyprlock`, otherwise `login`, so on most systems it works without setup.

### Login screen (greetd)

`bloom-greet` is a greetd greeter with the lock screen's face, drawn inside a private mango/niri/Hyprland/sway host that `greet-session` spawns per boot. Try it over your session with `bloom-greet --demo` (password `bloom`), and install it with `installer/greetd/install-system.sh` (see [installer/greetd/README.md](../installer/greetd/README.md)). The shell publishes its colours and wallpaper to `/var/lib/bloom-greet/look` on every theme change.

## Launch

Once the block above is in your Hyprland config, **the shell starts with the session**. By hand:

```bash
bloom run                          # detached; does nothing if it is already running
~/Projects/bloom-shell/build/bloom       # foreground, prints its log (useful when debugging)
bloom restart                      # or SUPER + R, works even if the shell is stuck
```

Open Settings from the bar's gear, with `SUPER + Escape`, or `bloom settings`.
