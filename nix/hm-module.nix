# home-manager module: `imports = [ inputs.bloom-shell.homeManagerModules.default ];` then `programs.bloom-shell.enable = true;`.
#
# What is declared here is fixed: `settings` go to ~/.config/bloom-shell/managed.json, which the shell lays over its own config.json
# and Settings shows as "set in your Nix config". Everything else stays editable from Settings. Files of other programs (kitty.conf,
# gtk.css, hypridle.conf...) that home-manager generates are never written by the shell; System > Integrations lists them.
self:
{
  config,
  lib,
  pkgs,
  ...
}:

let
  cfg = config.programs.bloom-shell;
  inherit (lib)
    mkEnableOption
    mkIf
    mkMerge
    mkOption
    types
    ;

  generated = "${config.xdg.stateHome}/bloom/generated";
  runtimeDeps = import ./runtime-deps.nix { inherit pkgs; } ++ cfg.extraPackages;

  # The binaries a checkout builds (meson.build): linked into the profile so `bloom ...` works from binds and terminals.
  binaries = [
    "bloom"
    "bloom-settings"
    "bloom-tools"
    "bloom-lock"
    "bloom-play3r"
    "bloom-fil3s"
    "bloom-t3xt"
    "bloom-imag3s"
    "bloom-calculat3"
    "bloom-view3r"
    "bloom-vid3os"
    "bloom-softwar3"
    "bloom-part3d"
    "bloom-portal-filechooser"
  ];
  # Plain links to the checkout (not copies), so /proc/self/exe still points into it and a rebuild with ninja applies at once.
  sourceBins = pkgs.runCommand "bloom-shell-source-bins" { } ''
    mkdir -p $out/bin
    ${lib.concatMapStrings (b: "ln -s ${lib.escapeShellArg "${cfg.source}/build/${b}"} $out/bin/${b}\n") binaries}
  '';
  binDir = if cfg.source != null then "${cfg.source}/build" else "${cfg.package}/share/bloom-shell/build";

  run = pkgs.writeShellScript "bloom-shell-run" ''
    export PATH="$PATH:${lib.makeBinPath runtimeDeps}"
    exec ${binDir}/bloom
  '';

  # The shell reads integers for switches: Nix booleans become 1 / 0.
  toValue = v: if builtins.isBool v then (if v then 1 else 0) else v;
  managed =
    lib.mapAttrs (_: toValue) (
      lib.optionalAttrs cfg.templates.kitty { templateKitty = 1; }
      // lib.optionalAttrs cfg.templates.ghostty { templateGhostty = 1; }
      // lib.optionalAttrs cfg.templates.gtk { templateGtk = 1; }
      // cfg.settings
    );

  env =
    lib.optionalAttrs (cfg.hyprland.overridesFile != null) { BLOOM_HYPR_OVERRIDES = cfg.hyprland.overridesFile; }
    // lib.optionalAttrs (cfg.hyprland.animationsFile != null) { BLOOM_HYPR_ANIMATIONS = cfg.hyprland.animationsFile; }
    // lib.optionalAttrs (cfg.hyprland.monitorsFile != null) { BLOOM_HYPR_MONITORS = cfg.hyprland.monitorsFile; }
    // lib.optionalAttrs (cfg.hyprland.hypridleFile != null) { BLOOM_HYPRIDLE = cfg.hyprland.hypridleFile; }
    // cfg.environment;

  pathOption =
    description:
    mkOption {
      type = types.nullOr types.str;
      default = null;
      inherit description;
    };
in
{
  options.programs.bloom-shell = {
    enable = mkEnableOption "bloom-shell, a native Wayland desktop shell";

    package = mkOption {
      type = types.package;
      default = self.packages.${pkgs.stdenv.hostPlatform.system}.default;
      defaultText = lib.literalExpression "bloom-shell.packages.\${system}.default";
      description = "The shell to run, unless `source` is set.";
    };

    source = mkOption {
      type = types.nullOr types.str;
      default = null;
      example = "/home/me/Projects/bloom-shell";
      description = ''
        A checkout to run instead of the package: its build/ folder (`ninja -C build`). For working on the shell itself: a rebuild
        applies on the next restart of the service, without home-manager.
      '';
    };

    settings = mkOption {
      type =
        with types;
        attrsOf (oneOf [
          bool
          int
          float
          str
          (listOf str)
        ]);
      default = { };
      example = {
        barPosition = "top";
        clock24 = true;
        weatherCity = "Berlin";
      };
      description = ''
        Settings fixed in Nix, by their config.json keys (`bloom config` prints them). Written to ~/.config/bloom-shell/managed.json:
        the shell uses these values, Settings shows them as set in Nix, and `bloom "set ..."` refuses them. Keys left out stay
        editable from Settings.
      '';
    };

    templates = {
      kitty = mkEnableOption "the shell's colours in kitty (an include line in programs.kitty.extraConfig)";
      ghostty = mkEnableOption "the shell's colours in Ghostty (a config-file entry in programs.ghostty.settings)";
      gtk = mkEnableOption "the shell's colours in GTK 3 and 4 apps (an @import in gtk.gtk3/gtk4.extraCss)";
    };

    hyprland = {
      overridesFile = pathOption "Where Settings > Hyprland saves options (default ~/.config/hypr/hyprland/shellOverrides/main.lua). Load it from your Hyprland config for the changes to outlive a reload.";
      animationsFile = pathOption "Where the animation preset is saved (default ~/.config/hypr/hyprland/shellOverrides/animations.lua).";
      monitorsFile = pathOption "The Lua file with your hl.monitor(...) lines, for Settings > Hyprland > Displays (default ~/.config/hypr/monitors.lua).";
      hypridleFile = pathOption "The hypridle.conf for Settings > Hyprland > Idle (default ~/.config/hypr/hypridle.conf).";
    };

    integrations.off = mkOption {
      type = types.listOf (
        types.enum [
          "hyprland"
          "terminal"
          "gtk"
          "kde"
          "desktop"
          "niri"
        ]
      );
      default = [ ];
      example = [ "hyprland" ];
      description = ''
        Groups of other programs' files the shell must never change (Settings > System > Integrations shows them as set in Nix).
        "hyprland" also hides Settings > Hyprland and stops every live change from it.
      '';
    };

    environment = mkOption {
      type = types.attrsOf types.str;
      default = { };
      description = "Extra environment variables for the shell service (e.g. BLOOM_KITTY_CONF).";
    };

    extraPackages = mkOption {
      type = types.listOf types.package;
      default = [ ];
      description = "Added to the shell's PATH, after the user's own.";
    };

    systemd.enable = mkOption {
      type = types.bool;
      default = true;
      description = "Run the shell as a user service of graphical-session.target (restarted if it ever crashes).";
    };
  };

  config = mkIf cfg.enable (mkMerge [
    {
      home.packages = [ (if cfg.source != null then sourceBins else cfg.package) ];

      xdg.configFile."bloom-shell/managed.json" = mkIf (managed != { }) {
        text = builtins.toJSON managed;
      };

      xdg.configFile."bloom-shell/integrations-managed.json" = mkIf (cfg.integrations.off != [ ]) {
        text = builtins.toJSON { groups = lib.genAttrs cfg.integrations.off (_: "deny"); };
      };

      systemd.user.services.bloom-shell = mkIf cfg.systemd.enable {
        Unit = {
          Description = "bloom-shell";
          PartOf = [ "graphical-session.target" ];
          After = [ "graphical-session.target" ];
          StartLimitIntervalSec = 0;
        };
        Service = {
          ExecStart = "${run}";
          Restart = "always";
          RestartSec = 3;
          Slice = "session.slice";
          Environment = lib.mapAttrsToList (k: v: "${k}=${v}") env;
        };
        Install.WantedBy = [ "graphical-session.target" ];
      };
    }

    (mkIf cfg.templates.kitty {
      programs.kitty.extraConfig = "include ${generated}/terminal/kitty-theme.conf";
    })
    (mkIf cfg.templates.ghostty {
      programs.ghostty.settings.config-file = [ "?${generated}/terminal/ghostty-theme.conf" ];
    })
    (mkIf cfg.templates.gtk {
      gtk.gtk3.extraCss = ''@import url("file://${generated}/gtk.css");'';
      gtk.gtk4.extraCss = ''@import url("file://${generated}/gtk.css");'';
    })
  ]);
}
