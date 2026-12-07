# Programs the shell and its scripts run (docs/install.md, "To run"). A missing optional one only turns its feature off.
{ pkgs }:
with pkgs;
[
  bash
  coreutils
  gnused
  gawk
  procps # pgrep, pkill
  python3 # scripts/ (standard library only)
  matugen # palette from the wallpaper
  libnotify # notify-send
  wl-clipboard
  cliphist
  grim
  slurp
  wf-recorder
  hyprpicker
  jq
  curl
  imagemagick
  ffmpeg
  playerctl
  wireplumber # wpctl
  pulseaudio # pactl
  brightnessctl
  ddcutil
  upower
  libsecret # secret-tool
  zenity
  fd
  tesseract
  zxing-cpp
  xdg-utils
  glib # gio
]
