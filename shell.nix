# Build environment for NixOS: `nix-shell --run 'meson setup build && ninja -C build'`
{ pkgs ? import <nixpkgs> { } }:
pkgs.mkShell {
  nativeBuildInputs = with pkgs; [ meson ninja pkg-config wayland-scanner ];
  buildInputs = with pkgs; [
    wayland wayland-protocols wlr-protocols hyprland-protocols
    cairo pango fontconfig gdk-pixbuf librsvg glib
    libxkbcommon pam systemd libGL libglvnd
    poppler ffmpeg taglib pipewire mpv libjxl zxing-cpp
  ];
}
