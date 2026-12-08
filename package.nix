# Build recipe for rastro-io (see misc/PACKAGING_GUIDELINES.md).
#
# Every dependency is a lambda parameter and no dependency version or repository
# address appears here: dependencies are resolved by dependencies.nix (non-flake
# builds) or by the flake, which then calls nixpkgs' callPackage on this file.
{
  lib,
  stdenv,
  cmake,
  ninja,
  gcc,
  clang-tools,
  pkg-config,
  # external dependencies (see dependencies.nix)
  highfive,
  hdf5,
  cxxopts,
  casacore,
  xtensor,
  xtensor-io,
  xtl,
  nlohmann_json,
  tl-expected,
  fmt,
  c-blosc,
  zstd,
  zlib,
  lz4,
}:
stdenv.mkDerivation {
  pname = "rastro-io";
  version = "0.1.0";

  # the build/ and build-agent/ trees of the working directory are not sources
  src = lib.cleanSourceWith {
    src = ./.;
    filter =
      path: type:
      lib.cleanSourceFilter path type
      && !(builtins.elem (baseNameOf path) [
        "build"
        "build-agent"
        "result"
      ]);
  };

  nativeBuildInputs = [
    cmake
    ninja
    gcc
    clang-tools
    pkg-config
  ];

  buildInputs = [
    highfive
    hdf5
    cxxopts
    casacore
    xtensor
    xtensor-io
    xtl
    nlohmann_json
    tl-expected
    fmt
    c-blosc
    zstd
    zlib
    lz4
  ];

  # every dependency is resolved externally (pkg-config / find_package), as
  # required for transitive and library/module dependencies
  cmakeFlags = [
    "-DCMAKE_BUILD_TYPE=RelWithDebInfo"
    "-DRASTRO_IO_EXTERNAL_XTENSOR=ON"
    "-DRASTRO_IO_EXTERNAL_XTENSOR_IO=ON"
    "-DRASTRO_IO_EXTERNAL_XTL=ON"
    "-DRASTRO_IO_EXTERNAL_TL_EXPECTED=ON"
    "-DRASTRO_IO_EXTERNAL_FMT=ON"
    "-DRASTRO_IO_EXTERNAL_CXXOPTS=ON"
  ];

  doCheck = true;
  enableParallelBuilding = true;

  meta = {
    description = "An I/O toolkit for radio astronomy (UVH5, MSv2, MSv4)";
    homepage = "https://github.com/adevress/rastro_io";
    license = lib.licenses.eupl12;
    platforms = lib.platforms.linux;
  };
}
