# Dependency listing for rastro-io (see misc/PACKAGING_GUIDELINES.md).
#
# External dependencies are taken from a nixpkgs collection. The pinned
# revisions below are the default for non-flake consumers (`nix-build . -A
# rastro_io`); a `nixpkgs` / `astro-nix` passed in the lambda (flake input or
# path) takes precedence, and an already imported `pkgs` set is used as-is so
# that overlays and configuration of the caller are preserved.
#
# Only dependencies that the caller's nixpkgs does not already provide are
# defined here: casacore (from astro-nix) and xtensor-io. highfive is overridden
# only when nixpkgs ships a release older than the one the code requires.
{
  # nixpkgs source; ignored when `pkgs` is provided
  nixpkgs ? builtins.fetchTarball {
    # nixpkgs 25.11 (rev pinned by flake.lock)
    url = "https://github.com/NixOS/nixpkgs/archive/871b9fd269ff6246794583ce4ee1031e1da71895.tar.gz";
    sha256 = "sha256-M101xMtWdF1eSD0xhiR8nG8CXRlHmv6V+VoY65Smwf4=";
  },
  # astro-nix source (casacore is not part of nixpkgs 25.11); ignored when
  # `astro-pkgs` is provided
  astro-nix ? builtins.fetchTarball {
    # astro-nix (rev pinned by flake.lock)
    url = "https://github.com/adevress/astro-nix/archive/bd2e7d9ad3246832782d8d2b35641b337ae3b227.tar.gz";
    sha256 = "sha256-TkR0qkcUnCOF3R3414Y7td2RYKO9B4yqHTbOfH6XODQ=";
  },
  system ? builtins.currentSystem,
  # already imported package set (overlays, config, cross compilation)
  pkgs ? import nixpkgs { inherit system; },
  astro-pkgs ? import astro-nix { inherit system; },
}:
let
  inherit (pkgs) lib;

  # xtensor-io is not packaged in nixpkgs: build the pinned upstream release.
  xtensor-io = pkgs.stdenv.mkDerivation {
    pname = "xtensor-io";
    version = "0.12.9";
    src = pkgs.fetchFromGitHub {
      owner = "xtensor-stack";
      repo = "xtensor-io";
      rev = "0.12.9";
      hash = "sha256-JiN9ohw6h1orVa0bsMjvR9SoALB1N7ItE+knys/6lTo=";
    };
    nativeBuildInputs = [ pkgs.cmake ];
    buildInputs = [
      pkgs.xtensor
      pkgs.xtl
    ];
    cmakeFlags = [
      "-DBUILD_TESTS=OFF"
      "-DDOWNLOAD_GBENCHMARK=OFF"
    ];
    # Upstream's `xtensor-io.pc` joins `${prefix}` with the absolute store path
    # nix passes as `CMAKE_INSTALL_LIBDIR`, producing `${prefix}//nix/store/...`
    # that the nixpkgs pkg-config sanity check rejects. Rewrite the offending
    # line before fixup runs.
    preFixup = ''
      sed -i "s|^libdir=.*|libdir=$out/lib|" "$out/lib/pkgconfig/xtensor-io.pc"
    '';
  };

  # The code needs HighFive >= 3.3.0; use the nixpkgs release when it is recent
  # enough, otherwise override it to the pinned upstream release.
  highfive =
    if lib.versionAtLeast pkgs.highfive.version "3.3.0" then
      pkgs.highfive
    else
      pkgs.highfive.overrideAttrs (old: rec {
        version = "3.3.0";
        src = pkgs.fetchFromGitHub {
          owner = "highfive-devs";
          repo = "highfive";
          rev = "v${version}";
          hash = "sha256-BuDvoQgMdZIDHYwXqigM78DQ+WtT+K0FdXERMUjmXc0=";
        };
      });
in
{
  inherit pkgs;

  # Attributes handed to `pkgs.callPackage ./package.nix` (see default.nix and
  # flake.nix). Everything else is resolved from the caller's nixpkgs.
  overrides = {
    inherit highfive xtensor-io;
    casacore = astro-pkgs.casacore;
  };
}
