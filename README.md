# rastro-io

## Summary

**rastro-io** is an I/O toolkit for radio astronomy.

Its main objective is to provide a fast, memory-conscious I/O layer for the
[UVH5](https://github.com/RadioAstronomySoftwareGroup/pyuvdata) visibility
format in C++, together with a set of command-line tools to convert back and
forth between UVH5 and other common radio-astronomy formats (notably
MeasurementSet v2).

The project is organised around a single reusable C++ library and the `rastro`
command-line front-end.

## Status

Early development. The current milestone provides the project skeleton, the
Nix/CMake build environment and the first `rastro` subcommands:

- `rastro help` — print usage information.
- `rastro summary <file>` — print metadata of a MeasurementSet v2, an MSv4 or
  a UVH5 visibility file without reading the bulk of the data.
- `rastro convert --to-format=<msv2|msv4|uvh5> <source> <destination>` — convert
  a visibility file between MeasurementSet v2, MSv4 and UVH5. The conversion
  streams the visibilities tile by tile, so datasets larger than memory can be
  converted. UVH5 data can be compressed (`--compression=<none|zlib|lzf>`).

## Requirements

- A C++20 compiler (GCC or Clang)
- CMake >= 3.22
- Ninja (recommended)
- [casacore](https://casacore.github.io/casacore/)
- HDF5
- [HighFive](https://github.com/BlueBrain/HighFive)
- [cxxopts](https://github.com/jarro2783/cxxopts)
- [xtensor](https://github.com/xtensor-stack/xtensor), [xtensor-io](https://github.com/xtensor-stack/xtensor-io) and
  [xtl](https://github.com/xtensor-stack/xtl)
- [tl-expected](https://github.com/TartanLlama/expected)
- [fmt](https://github.com/fmtlib/fmt)

All of them are provided by the Nix environment (see below). Following
[`misc/PACKAGING_GUIDELINES.md`](./misc/PACKAGING_GUIDELINES.md), dependencies
that appear in the public API (xtensor, xtl, xtensor-io, tl-expected) resolve as
external dependencies by default, found through `pkg-config` / `find_package`.
Passing `-DRASTRO_IO_EXTERNAL_XTENSOR=OFF`, `-DRASTRO_IO_EXTERNAL_XTENSOR_IO=OFF`,
`-DRASTRO_IO_EXTERNAL_XTL=OFF` or `-DRASTRO_IO_EXTERNAL_TL_EXPECTED=OFF` falls
back to fetching the pinned upstream sources with CMake `FetchContent`.

## Building

### With Nix (recommended)

```bash
nix develop          # enter a shell with every dependency available
cmake -G Ninja -S . -B build
cmake --build build
./build/src/cli/rastro help
```

The package can also be built directly, without creating a shell first:

```bash
nix build .#rastro_io
./result/bin/rastro help
```

The Nix expressions follow [`misc/PACKAGING_GUIDELINES.md`](./misc/PACKAGING_GUIDELINES.md):
[`dependencies.nix`](./dependencies.nix) pins the dependencies,
[`package.nix`](./package.nix) is the build recipe, and [`default.nix`](./default.nix)
and [`flake.nix`](./flake.nix) are the non-flake and flake entry points.

### Without Nix

Make sure the dependencies above are discoverable by CMake, then:

```bash
cmake -G Ninja -S . -B build
cmake --build build
```

### Fully static binary

The `rastro` binary can be linked as a fully static executable:

```bash
cmake -G Ninja -S . -B build -DRASTRO_STATIC=ON
cmake --build build
```

A fully static link requires static versions of every dependency. With Nix this
is best achieved from a static package set (`pkgsStatic`); see `flake.nix`.

## Usage

```bash
rastro help
rastro summary /path/to/observation.ms
rastro convert --to-format=uvh5 --compression=zlib /path/to/observation.ms /path/to/observation.uvh5
rastro convert --to-format=msv4 /path/to/observation.ms /path/to/observation.ps.zarr
rastro convert --to-format=msv2 /path/to/observation.ps.zarr /path/to/observation.ms
```

`summary` detects MeasurementSet v2, MSv4 and UVH5 inputs and prints the main
metadata (observations, antennas, fields, spectral windows, polarisations, ...)
by reading only the table metadata and subtables, never the bulk visibility
data.

`convert` moves a visibility dataset between formats. The destination is created
(including its parent directories); if it already exists the command fails. Data
is streamed tile by tile through a format-independent property API whose
multi-dimensional content is exposed as xtensor, so the peak memory footprint is
one tile. Chunk I/O goes through `preadv`/`pwritev` rather than iostreams.
The UVH5 reader/writer lives in `src/uvh5/` and is described in
[`specs/uvh5_spec.md`](./specs/uvh5_spec.md). See
[`imaging/IMAGING_REPORT.md`](./imaging/IMAGING_REPORT.md) for the MSv2 ⇄ MSv4
and MSv2 ⇄ UVH5 validation and imaging results on the SKA-Low dataset.

### Compatibility and performance

`summary` was validated against the SKA-Low / OSKAR MeasurementSets of the
`PI26-Low-G3` production datasets (files larger than 100 GB, millions of rows).
Because only the main-table metadata and the small subtables are read, the
command completes in well under a second with a constant, small memory
footprint, independently of the file size.

### Library API

The public headers live under `include/rastro_io/`; private implementation
details stay next to their sources under `src/`. The simplest entry point is
the umbrella header `dataset.hpp`, which brings in the reader/writer variants,
the free functions and the conversion engine:

```cpp
#include "rastro_io/dataset.hpp"
```

`open_dataset(path)` detects the on-disk format and returns
`tl::expected<MeasurementSetReader, MeasurementSetError>`, where
`MeasurementSetReader` is a `std::variant<Msv2Reader, Msv4Reader, Uvh5Reader>`.
The free functions `format`, `metadata`, `layout` and `visibilities` dispatch on
the active alternative, so no virtual base class is involved:

```cpp
auto dataset = rastro::open_dataset("observation.ms");
if (!dataset) {
  fmt::print(stderr, "error: {}\n", rastro::to_string(dataset.error()));
  return 1;
}

const rastro::MeasurementSetMetadata& metadata = rastro::metadata(*dataset);
const rastro::VisibilityLayout& layout = rastro::layout(*dataset);

const rastro::VisibilityTile tile =
    rastro::visibilities(*dataset,
                         xt::range(0, 10),   // time
                         xt::all(),          // baseline
                         xt::range(0, 64),   // frequency
                         xt::all());         // polarization
```

Each slice is an `xt::range(start, stop)` or `xt::all()` (the default); the
tile carries the requested `data`, `flag`, `weight` and `sigma` data variables
along with the matching `time_coordinate`, `frequency` and `polarization`
dimension coordinates (and `antenna1`/`antenna2` for the baseline axis).

A concrete per-format reader (e.g. `Msv2Reader`) exposes the same members
directly (`reader.visibilities(...)`, `reader.metadata()`, ...) for callers that
already know the format. `convert_measurement_set(reader, writer, options,
progress)` streams a dataset tile by tile between any two formats.

### Examples

The [`examples/`](./examples) directory contains two small, self-contained
programs that are built with the project and exercised by the test suite:

- [`examples/inspect.cpp`](./examples/inspect.cpp) — open a dataset with
  `open_dataset`, print its metadata and read one integration.
- [`examples/convert.cpp`](./examples/convert.cpp) — stream a dataset to another
  format with `convert_measurement_set` and a progress callback.

They are built by default and can be run on the committed test data:

```bash
cmake --build build
./build/examples/rastro_example_inspect test_data/ska_low_visibility_subset.ms
./build/examples/rastro_example_convert test_data/ska_low_visibility_subset.ms /tmp/out.uvh5 uvh5
```

Both are also registered as CTest entries (`ctest --test-dir build -R rastro_example`).

## Tests

```bash
ctest --test-dir build -V
```

An optional integration test runs `summary` over every `*.ms` found below a
directory. Point `RASTRO_MS_DATASETS` at it at configure time:

```bash
RASTRO_MS_DATASETS=/path/to/datasets cmake -G Ninja -S . -B build
ctest --test-dir build --output-on-failure
```

## License

This project is released under the [European Union Public Licence v1.2
(EUPL-1.2)](https://eupl.eu/1.2/en/). The full licence text is available in
[`LICENSE`](./LICENSE).

## Contributions

Contributions are welcome when they align with the objectives of the project.
