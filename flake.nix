{
  description = "bloom-shell: a light, native Wayland desktop shell";

  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";

  outputs =
    { self, nixpkgs }:
    let
      systems = [
        "x86_64-linux"
        "aarch64-linux"
      ];
      forAll = f: nixpkgs.lib.genAttrs systems (system: f nixpkgs.legacyPackages.${system});
    in
    {
      packages = forAll (pkgs: rec {
        bloom-shell = pkgs.callPackage ./nix/package.nix { src = self; };
        default = bloom-shell;
      });

      devShells = forAll (pkgs: {
        default = import ./shell.nix { inherit pkgs; };
      });

      homeManagerModules.default = import ./nix/hm-module.nix self;
      nixosModules.default = import ./nix/nixos-module.nix;
    };
}
