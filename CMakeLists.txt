cmake_minimum_required(VERSION 3.22)
project(rastro-io VERSION 0.1.0 LANGUAGES CXX)

include(CTest)

option(RASTRO_STATIC "Link rastro as a fully static binary" OFF)
option(RASTRO_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS TRUE)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE "RelWithDebInfo")
endif()

## Common warnings for every target of the project
list(APPEND RASTRO_COMMON_FLAGS
  "-Wall"
  "-Wextra"
  "-Wshadow"
  "-Wformat-security"
  "-fno-omit-frame-pointer"
)

if(RASTRO_WARNINGS_AS_ERRORS)
  list(APPEND RASTRO_COMMON_FLAGS "-Werror")
endif()

## Fully static binary, if requested
if(RASTRO_STATIC)
  # -static is propagated through the exported helper variable so that the
  # binaries are pure static executables.
  set(RASTRO_STATIC_LINK_FLAGS "-static")
  add_link_options("-static")
  message(STATUS "rastro-io: static binary requested")
endif()

## Dependencies of the whole project
## HighFive and HDF5 will be used by the UVH5 I/O layer.
find_package(PkgConfig REQUIRED)
pkg_check_modules(CASACORE REQUIRED IMPORTED_TARGET casacore)
find_package(HDF5 REQUIRED COMPONENTS C CXX)
find_package(HighFive REQUIRED)
find_package(nlohmann_json REQUIRED)

## xtensor / xtl / xtensor-io
##
## These libraries appear in the public API (properties.hpp exposes xt::xarray),
## so per misc/PACKAGING_GUIDELINES.md they resolve as external dependencies by
## default, found through pkg-config. Passing -DRASTRO_IO_EXTERNAL_*=OFF falls
## back to FetchContent, which builds the pinned upstream sources as part of the
## project (useful for a self-contained developer build).
##
## xtensor-io is imported per instructions/api.md (Task 2) so that array file
## I/O is available to the layer; no source references it yet, so it carries no
## behaviour and can be dropped once it is clear it will not be used.
option(RASTRO_IO_EXTERNAL_XTENSOR "Use an externally installed xtensor (pkg-config)" ON)
option(RASTRO_IO_EXTERNAL_XTENSOR_IO "Use an externally installed xtensor-io (pkg-config)" ON)
option(RASTRO_IO_EXTERNAL_XTL "Use an externally installed xtl (pkg-config)" ON)

include(FetchContent)

## xtl first: xtensor and xtensor-io both depend on it.
add_library(rastro_xtl INTERFACE)
if(RASTRO_IO_EXTERNAL_XTL)
  pkg_check_modules(XTL REQUIRED IMPORTED_TARGET xtl)
  target_link_libraries(rastro_xtl INTERFACE PkgConfig::XTL)
else()
  FetchContent_Declare(xtl
    GIT_REPOSITORY https://github.com/xtensor-stack/xtl.git
    GIT_TAG 0.8.10
  )
  set(XTL_BUILD_TESTS OFF CACHE BOOL "" FORCE)
  FetchContent_MakeAvailable(xtl)
  target_link_libraries(rastro_xtl INTERFACE xtl)
endif()

add_library(rastro_xtensor INTERFACE)
if(RASTRO_IO_EXTERNAL_XTENSOR)
  pkg_check_modules(XTENSOR REQUIRED IMPORTED_TARGET xtensor)
  target_link_libraries(rastro_xtensor INTERFACE PkgConfig::XTENSOR)
else()
  FetchContent_Declare(xtensor
    GIT_REPOSITORY https://github.com/xtensor-stack/xtensor.git
    GIT_TAG 0.27.1
  )
  set(XTENSOR_BUILD_TESTS OFF CACHE BOOL "" FORCE)
  FetchContent_MakeAvailable(xtensor)
  target_link_libraries(rastro_xtensor INTERFACE xtensor)
endif()
target_link_libraries(rastro_xtensor INTERFACE rastro_xtl)

add_library(rastro_xtensor_io INTERFACE)
if(RASTRO_IO_EXTERNAL_XTENSOR_IO)
  pkg_check_modules(XTENSOR_IO REQUIRED IMPORTED_TARGET xtensor-io)
  target_link_libraries(rastro_xtensor_io INTERFACE PkgConfig::XTENSOR_IO)
else()
  FetchContent_Declare(xtensor-io
    GIT_REPOSITORY https://github.com/xtensor-stack/xtensor-io.git
    GIT_TAG 0.12.9
  )
  set(BUILD_TESTS OFF CACHE BOOL "" FORCE)
  set(DOWNLOAD_GBENCHMARK OFF CACHE BOOL "" FORCE)
  FetchContent_MakeAvailable(xtensor-io)
  target_link_libraries(rastro_xtensor_io INTERFACE xtensor-io)
endif()

target_link_libraries(rastro_xtensor_io INTERFACE rastro_xtensor)

## tl::expected (Result/Error management, see misc/CODE_GUIDELINES.md)
##
## It appears in the public API (reader.hpp exposes tl::expected), so per
## misc/PACKAGING_GUIDELINES.md it resolves externally by default (found through
## find_package, which is what the nixpkgs package exports). Passing
## -DRASTRO_IO_EXTERNAL_TL_EXPECTED=OFF falls back to FetchContent.
option(RASTRO_IO_EXTERNAL_TL_EXPECTED "Use an externally installed tl-expected (find_package)" ON)

add_library(rastro_tl_expected INTERFACE)
if(RASTRO_IO_EXTERNAL_TL_EXPECTED)
  find_package(tl-expected REQUIRED)
  target_link_libraries(rastro_tl_expected INTERFACE tl::expected)
else()
  FetchContent_Declare(tl-expected
    GIT_REPOSITORY https://github.com/TartanLlama/expected.git
    GIT_TAG v1.3.1
  )
  set(EXPECTED_BUILD_TESTS OFF CACHE BOOL "" FORCE)
  set(EXPECTED_BUILD_PACKAGE OFF CACHE BOOL "" FORCE)
  FetchContent_MakeAvailable(tl-expected)
  target_link_libraries(rastro_tl_expected INTERFACE tl::expected)
endif()

## fmt (formatting, see misc/CODE_GUIDELINES.md).
##
## It is used header-only (FMT_HEADER_ONLY) by the command-line front-end and
## the tests. It is small and header-only and used only by the CLI/tests, so per
## misc/PACKAGING_GUIDELINES.md it resolves as an embedded dependency by default
## (FetchContent). The RASTRO_IO_EXTERNAL_FMT option reuses an installation
## already present on the system (pkg-config).
option(RASTRO_IO_EXTERNAL_FMT "Use an externally installed fmt (pkg-config)" OFF)

add_library(rastro_fmt INTERFACE)
target_compile_definitions(rastro_fmt INTERFACE FMT_HEADER_ONLY)
if(RASTRO_IO_EXTERNAL_FMT)
  pkg_check_modules(FMT REQUIRED IMPORTED_TARGET fmt)
  target_link_libraries(rastro_fmt INTERFACE PkgConfig::FMT)
else()
  FetchContent_Declare(fmt
    GIT_REPOSITORY https://github.com/fmtlib/fmt.git
    GIT_TAG 12.1.0
  )
  set(FMT_TEST OFF CACHE BOOL "" FORCE)
  set(FMT_INSTALL OFF CACHE BOOL "" FORCE)
  FetchContent_MakeAvailable(fmt)
  target_link_libraries(rastro_fmt INTERFACE fmt::fmt-header-only)
endif()

## cxxopts (command-line parsing, used only by the CLI).
##
## A single header-only library required only by the front-end, so per
## misc/PACKAGING_GUIDELINES.md Step 4 it resolves as an embedded dependency by
## default (FetchContent). The RASTRO_IO_EXTERNAL_CXXOPTS option reuses an
## installation already present on the system (find_package).
option(RASTRO_IO_EXTERNAL_CXXOPTS "Use an externally installed cxxopts (find_package)" OFF)

add_library(rastro_cxxopts INTERFACE)
if(RASTRO_IO_EXTERNAL_CXXOPTS)
  find_package(cxxopts REQUIRED)
  target_link_libraries(rastro_cxxopts INTERFACE cxxopts::cxxopts)
else()
  FetchContent_Declare(cxxopts
    GIT_REPOSITORY https://github.com/jarro2783/cxxopts.git
    GIT_TAG v3.3.1
  )
  set(CXXOPTS_BUILD_TESTS OFF CACHE BOOL "" FORCE)
  set(CXXOPTS_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
  FetchContent_MakeAvailable(cxxopts)
  target_link_libraries(rastro_cxxopts INTERFACE cxxopts::cxxopts)
endif()

add_subdirectory(src)

## Small API usage examples (built, not installed).
add_subdirectory(examples)
