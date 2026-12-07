# NixOS module: the system side of the shell. The lock screen authenticates through PAM; without its own service it falls back to
# "login", which works but may run more than a lock screen needs (e.g. session modules).
{ config, lib, ... }:
{
  options.programs.bloom-shell.enable = lib.mkEnableOption "the system side of bloom-shell (a PAM service for its lock screen)";

  config = lib.mkIf config.programs.bloom-shell.enable {
    security.pam.services.bloom-lock = { };
  };
}
