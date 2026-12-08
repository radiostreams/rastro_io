// Basic usage example: open a measurement set, inspect its metadata and read a
// single integration of visibilities.
//
// The example uses the format-independent dataset API: `open_dataset` returns a
// `MeasurementSetReader` variant and the free accessors (`format`, `metadata`,
// `layout`, `visibilities`) dispatch on the active alternative.
//
// Run: rastro_example_inspect test_data/ska_low_visibility_subset.ms

#include "rastro_io/dataset.hpp"

#include <cstddef>
#include <string>

#include <fmt/format.h>
#include <xtensor/views/xslice.hpp>

int main(int argc, char** argv) {
  if (argc != 2) {
    fmt::print(stderr, "usage: {} <measurement-set>\n", argv[0]);
    return 2;
  }

  const std::string path = argv[1];

  // `open_dataset` detects the on-disk format and returns either the reader
  // variant or a typed error (OSError / UnsupportedFormatError / ParseError).
  const tl::expected<rastro::MeasurementSetReader, rastro::MeasurementSetError> dataset = rastro::open_dataset(path);
  if (!dataset) {
    fmt::print(stderr, "error: {}\n", rastro::to_string(dataset.error()));
    return 1;
  }

  // The free accessors dispatch on the variant alternative.
  const rastro::MeasurementSetMetadata& metadata = rastro::metadata(*dataset);
  const rastro::VisibilityLayout& layout = rastro::layout(*dataset);

  fmt::print("format    : {}\n", rastro::to_string(rastro::format(*dataset)));
  fmt::print("telescope : {}\n", metadata.observation.telescope_name);
  fmt::print("antennas  : {}\n", metadata.antennas.name.size());
  fmt::print("fields    : {}\n", metadata.fields.name.size());
  fmt::print("grid      : {} times x {} baselines x {} channels x {} correlations\n", layout.num_times,
             layout.num_baselines, layout.num_channels, layout.num_correlations);

  // Read the first integration only. The slice arguments follow the
  // `(time, baseline, frequency, polarization)` grid, each being either
  // `xt::all()` (the default) or an `xt::range(start, stop)`.
  const rastro::VisibilityTile tile = rastro::visibilities(*dataset, xt::range(std::size_t{0}, std::size_t{1}));

  fmt::print("tile data : shape ({}, {}, {}, {})\n", tile.data.shape()[0], tile.data.shape()[1], tile.data.shape()[2],
             tile.data.shape()[3]);
  fmt::print("tile time : {} s (unix)\n", tile.time_coordinate(0));
  return 0;
}
