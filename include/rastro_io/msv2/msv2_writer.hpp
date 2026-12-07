#pragma once

#include "rastro_io/measurement_set.hpp"
#include "rastro_io/properties.hpp"

#include <bitset>
#include <cstddef>
#include <memory>
#include <string>

namespace rastro {

/// MSv2 writer: turns the format-independent property API into a casacore
/// MeasurementSet v2.
///
/// The main table and its subtables are created in `create`. Bulk visibility
/// data is appended tile by tile in `write_tile`, so the peak memory footprint
/// is one tile.
///
/// casacore is kept out of this header by the pimpl.
class Msv2Writer {
public:
  explicit Msv2Writer(std::string path);
  ~Msv2Writer();

  Msv2Writer(Msv2Writer&&) noexcept;
  Msv2Writer& operator=(Msv2Writer&&) noexcept;
  Msv2Writer(const Msv2Writer&) = delete;
  Msv2Writer& operator=(const Msv2Writer&) = delete;

  const std::string& path() const { return m_path; }

  /// Create the destination store with the given metadata and geometry.
  void create(const MeasurementSetMetadata& metadata, const VisibilityLayout& layout);

  /// Write one tile of visibility data. Tiles may arrive in any order.
  void write_tile(const VisibilityTile& tile);

  /// Commit the store (write indexes, close files, ...).
  void finalize();

private:
  struct Impl;
  std::string m_path;
  std::unique_ptr<Impl> m_impl;
  VisibilityLayout m_layout;
  std::size_t m_rows_written = 0;
  std::size_t m_num_channels = 0;
  std::size_t m_num_correlations = 0;
  /// State bits for the writer's streaming logic.
  static constexpr std::size_t k_created = 0;
  static constexpr std::size_t k_weight_mode_decided = 1;
  static constexpr std::size_t k_write_spectral_weights = 2;
  std::bitset<3> m_state;

  /// Whether the per-channel `WEIGHT_SPECTRUM` column must be materialised.
  ///
  /// A MeasurementSet may store its weights either as a single value per
  /// correlation (`WEIGHT`, shared by every channel) or as a full
  /// `(ncorr, nchan)` spectrum (`WEIGHT_SPECTRUM`). The property API only
  /// exposes the spectral form, so the writer recovers the distinction from
  /// the data: the first non-empty tile decides the mode. Weight layouts are
  /// uniform in practice (a table either has a spectral column for every row
  /// or none at all), and writing the compact scalar column when possible
  /// avoids materialising a full spectrum that would otherwise dwarf the
  /// visibilities.
};

} // namespace rastro
