# The shell as a Nix package. The binaries find the project (assets, scripts, matugen...) two folders above themselves, so the
# whole tree is installed under share/bloom-shell with the binaries in its build/ folder, as in a checkout. The helpers it runs
# (runtime-deps.nix) are put on PATH by the home-manager module's service; a store path with "/build/" in it cannot carry a
# makeWrapper wrapper (the /build reference check rejects it).
{
  lib,
  stdenv,
  src,
  meson,
  ninja,
  pkg-config,
  wayland-scanner,
  wayland,
  wayland-protocols,
  wlr-protocols,
  hyprland-protocols,
  cairo,
  pango,
  fontconfig,
  gdk-pixbuf,
  librsvg,
  glib,
  libxkbcommon,
  pam,
  systemd,
  libGL,
  libglvnd,
  poppler,
  ffmpeg,
  taglib,
  pipewire,
  mpv,
  libjxl,
  zxing-cpp,
  callPackage,
  # The separate programs to build (meson option `apps`); null builds all of them.
  apps ? null,
  # Helpers looked up on PATH (exported for the home-manager module).
  runtimeDeps ? callPackage ./runtime-deps.nix { },
}:

stdenv.mkDerivation {
  pname = "bloom-shell";
  version = lib.strings.trim (builtins.readFile (src + "/VERSION"));
  inherit src;

  nativeBuildInputs = [
    meson
    ninja
    pkg-config
    wayland-scanner
  ];
  buildInputs = [
    wayland
    wayland-protocols
    wlr-protocols
    hyprland-protocols
    cairo
    pango
    fontconfig
    gdk-pixbuf
    librsvg
    glib
    libxkbcommon
    pam
    systemd
    libGL
    libglvnd
    poppler
    ffmpeg
    taglib
    pipewire
    mpv
    libjxl
    zxing-cpp
  ];

  mesonFlags = [
    "-Dproject_dir=${placeholder "out"}/share/bloom-shell"
  ]
  ++ lib.optional (apps != null) "-Dapps=${lib.concatStringsSep "," apps}";

  installPhase = ''
    runHook preInstall
    share=$out/share/bloom-shell
    mkdir -p $share $out/bin
    cp -r ${src}/. $share/
    chmod -R u+w $share
    rm -rf $share/build && mkdir $share/build
    for f in bloom bloom-*; do
      case "$f" in *-debug|*.p) continue ;; esac
      [ -f "$f" ] && [ -x "$f" ] || continue
      cp "$f" $share/build/
      ln -s $share/build/$f $out/bin/$f
    done
    runHook postInstall
  '';

  passthru = { inherit runtimeDeps; };

  meta = {
    description = "A light, native Wayland desktop shell (bar, launcher, notifications, lock screen, settings)";
    license = lib.licenses.gpl3Only;
    platforms = lib.platforms.linux;
    mainProgram = "bloom";
  };
}
