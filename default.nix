# Non-flake entry point for rastro-io (see misc/PACKAGING_GUIDELINES.md).
#
#   nix-build . -A rastro_io
#   nix build -f . rastro_io
#
# It returns the nixpkgs package collection with the locally defined package
# added on top, so every nixpkgs package stays reachable from the same entry
# point (`nix-build . -A hello` also works).
#
# `nixpkgs` and `astro-nix` are optional: dependencies.nix falls back to its
# pinned revisions when they are omitted. Pass `pkgs` (an already imported
# package set) to keep the caller's overlays and configuration.
{
  nixpkgs ? null,
  astro-nix ? null,
  system ? builtins.currentSystem,
  pkgs ? null,
}:
let
  args =
    { inherit system; }
    // (if nixpkgs == null then { } else { inherit nixpkgs; })
    // (if astro-nix == null then { } else { inherit astro-nix; })
    // (if pkgs == null then { } else { inherit pkgs; });

  dependencies = import ./dependencies.nix args;

  rastro_io = dependencies.pkgs.callPackage ./package.nix dependencies.overrides;
in
dependencies.pkgs
// {
  inherit rastro_io;
  default = rastro_io;
}
