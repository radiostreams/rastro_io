#pragma once

#include "rastro_io/reader.hpp"
#include "rastro_io/writer.hpp"

#include <algorithm>
#include <cstddef>
#include <type_traits>

#include <xtensor/views/xslice.hpp>

namespace rastro {

/// Tiling configuration for a conversion.
struct ConversionOptions {
  /// Number of integrations per tile.
  std::size_t time_tile = 1;
  /// Number of baselines per tile; 0 selects all baselines.
  std::size_t baseline_tile = 0;
};

namespace detail {

/// Clamp a tile size to a positive count no larger than `total`.
inline std::size_t effective_tile(std::size_t requested, std::size_t total) {
  if (total == 0) {
    return 0;
  }
  if (requested == 0 || requested > total) {
    return total;
  }
  return requested;
}

} // namespace detail

/// Stream a measurement set from `reader` into `writer`, tile by tile.
///
/// `Reader` and `Writer` may be either the closed `MeasurementSetReader` /
/// `MeasurementSetWriter` variants or concrete reader/writer types; the free
/// accessors used below dispatch accordingly. The metadata and layout are
/// forwarded to the writer, then every tile of the `(time, baseline)` grid is
/// read and written. The peak memory footprint is the size of one tile; no
/// full-dataset buffer is ever allocated.
///
/// `progress`, when provided, is a typed callable invoked after every written
/// tile as `progress(tile_index, tile_count, tile)`. It is a template
/// parameter rather than a `std::function` so that no type erasure or heap
/// allocation is needed (see Dojio usage guideline rule #4).
template <class Reader, class Writer, class Progress = std::nullptr_t>
void convert_measurement_set(const Reader& reader, Writer& writer, const ConversionOptions& options = {},
                             Progress progress = nullptr) {
  const VisibilityLayout& grid = layout(reader);
  const MeasurementSetMetadata& meta = metadata(reader);

  create(writer, meta, grid);

  const std::size_t time_tile = detail::effective_tile(options.time_tile, grid.num_times);
  const std::size_t baseline_tile = detail::effective_tile(options.baseline_tile, grid.num_baselines);

  if (time_tile == 0 || baseline_tile == 0) {
    finalize(writer);
    return;
  }

  const std::size_t time_tiles = (grid.num_times + time_tile - 1) / time_tile;
  const std::size_t baseline_tiles = (grid.num_baselines + baseline_tile - 1) / baseline_tile;
  const std::size_t tile_count = time_tiles * baseline_tiles;

  std::size_t tile_index = 0;
  for (std::size_t time_start = 0; time_start < grid.num_times; time_start += time_tile) {
    const std::size_t time_count = std::min(time_tile, grid.num_times - time_start);
    for (std::size_t baseline_start = 0; baseline_start < grid.num_baselines; baseline_start += baseline_tile) {
      const std::size_t baseline_count = std::min(baseline_tile, grid.num_baselines - baseline_start);
      const VisibilityTile tile = visibilities(reader, xt::range(time_start, time_start + time_count),
                                               xt::range(baseline_start, baseline_start + baseline_count));
      write_tile(writer, tile);
      if constexpr (!std::is_same_v<Progress, std::nullptr_t>) {
        progress(tile_index, tile_count, tile);
      }
      tile_index = tile_index + 1;
    }
  }

  finalize(writer);
}

} // namespace rastro
