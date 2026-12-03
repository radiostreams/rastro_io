#pragma once

#include "meas/measurement_set.hpp"

#include <cstddef>
#include <memory>
#include <string>

namespace rastro {

/// UVH5 reader: adapts a UVH5 HDF5 file to the format-independent property API.
///
/// The whole `/Header` group is read once at construction. Bulk visibility data
/// is read tile by tile from `/Data`; a tile maps onto one contiguous block of
/// baseline-time rows per integration, so the default `--time-tile=1` conversion
/// performs one HDF5 read per dataset per integration.
class Uvh5Reader : public MeasurementSetReader {
public:
  explicit Uvh5Reader(const std::string& path);
  ~Uvh5Reader() override;

  Uvh5Reader(const Uvh5Reader&) = delete;
  Uvh5Reader& operator=(const Uvh5Reader&) = delete;

  MeasurementSetKind format() const override { return MeasurementSetKind::Uvh5; }
  const MeasurementSetMetadata& metadata() const override { return m_metadata; }
  const VisibilityLayout& layout() const override { return m_layout; }

  VisibilityTile read_tile(std::size_t time_start, std::size_t baseline_start, std::size_t num_times,
                           std::size_t num_baselines) const override;

private:
  struct Impl;
  std::unique_ptr<Impl> m_impl;
  MeasurementSetMetadata m_metadata;
  VisibilityLayout m_layout;
};

} // namespace rastro
