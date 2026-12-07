# Flake entry point for rastro-io (see misc/PACKAGING_GUIDELINES.md).
#
#   nix build .#rastro_io
#   nix develop
#
# Dependency resolution lives in dependencies.nix and the build recipe in
# package.nix, both shared with the non-flake entry point (default.nix).
{
  description = "rastro-io — I/O toolkit for radio astronomy";

  inputs = {
    # Same nixpkgs release as astro-nix, for ABI-consistent dependencies.
    nixpkgs.url = "github:NixOS/nixpkgs/25.11";
    # casacore is not part of nixpkgs 25.11; astro-nix packages it.
    astro-nix.url = "github:adevress/astro-nix";
  };

  outputs =
    { self, nixpkgs, astro-nix }:
    let
      systems = [
        "x86_64-linux"
        "aarch64-linux"
      ];
      for_all_systems = f: nixpkgs.lib.genAttrs systems f;

      # the nixpkgs package collection with the rastro-io package added on top;
      # the same union default.nix returns for non-flake consumers
      packages_for = system: import ./default.nix { inherit nixpkgs astro-nix system; };

      dependencies_for = system: import ./dependencies.nix { inherit nixpkgs astro-nix system; };

      # the targets this repository defines, added on top of nixpkgs
      variants =
        system:
        let
          all = packages_for system;
        in
        {
          rastro_io = all.rastro_io;
          default = all.rastro_io;
        };
    in
    {
      # full inheritance: every nixpkgs package plus the rastro-io targets
      legacyPackages = for_all_systems packages_for;

      # the local targets, e.g. `nix build .#rastro_io` or `nix build`
      packages = for_all_systems variants;

      checks = for_all_systems (system: removeAttrs (variants system) [ "default" ]);

      devShells = for_all_systems (
        system:
        let
          dependencies = dependencies_for system;
          inherit (dependencies) pkgs overrides;
        in
        {
          default = pkgs.mkShell {
            packages = [
              pkgs.cmake
              pkgs.ninja
              pkgs.gcc
              pkgs.clang-tools
              pkgs.pkg-config
              pkgs.go-task
              overrides.highfive
              overrides.xtensor-io
              overrides.casacore
              pkgs.hdf5
              pkgs.cxxopts
              pkgs.xtensor
              pkgs.xtl
              pkgs.nlohmann_json
              pkgs.tl-expected
              pkgs.fmt
              pkgs.c-blosc
              pkgs.zstd
              pkgs.zlib
              pkgs.lz4
            ];
          };
        }
      );
    };
}
