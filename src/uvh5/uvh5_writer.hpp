#pragma once

#include "meas/measurement_set.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

namespace rastro {

/// HDF5 filter applied to the `/Data` datasets of a UVH5 file.
enum class Uvh5Compression : std::uint8_t {
  /// No compression (chunking is still used so tiles can be written).
  None,
  /// zlib/deflate (`H5Z_FILTER_DEFLATE`), always available in HDF5.
  Deflate,
  /// LZF (`H5Z_FILTER_LZF`, id 32000), the h5py/pyuvdata default.
  Lzf,
};

/// Tunables of the UVH5 writer.
struct Uvh5WriterOptions {
  /// Filter applied to `visdata`, `flags` and `nsamples`.
  Uvh5Compression compression = Uvh5Compression::Deflate;
  /// zlib compression level (1..9); ignored by the other filters.
  std::uint32_t deflate_level = 4;
  /// Number of baseline-times per HDF5 chunk; `0` selects an automatic size
  /// targeting roughly 64 MiB per chunk.
  std::size_t chunk_blts = 0;
};

/// UVH5 writer: turns the format-independent property API into a UVH5 HDF5
/// file.
///
/// `create` writes the whole `/Header` group and creates the `/Data` datasets
/// with their chunked, optionally compressed layout. `write_tile` then streams
/// the visibilities, flags and weights into the `(blt, freq, pol)` datasets;
/// because HDF5 handles partial chunks, a tile never needs to be aligned with
/// the chunk boundaries. The peak memory footprint is one tile.
class Uvh5Writer : public MeasurementSetWriter {
public:
  explicit Uvh5Writer(std::string path, Uvh5WriterOptions options = {});
  ~Uvh5Writer() override;

  Uvh5Writer(const Uvh5Writer&) = delete;
  Uvh5Writer& operator=(const Uvh5Writer&) = delete;

  const std::string& path() const { return m_path; }

  void create(const MeasurementSetMetadata& metadata, const VisibilityLayout& layout) override;
  void write_tile(const VisibilityTile& tile) override;
  void finalize() override;

private:
  struct Impl;
  std::string m_path;
  std::unique_ptr<Impl> m_impl;
};

} // namespace rastro
