#pragma once

#include "rastro_io/measurement_set.hpp"
#include "rastro_io/properties.hpp"

#include <memory>
#include <string>

namespace rastro {

/// UVH5 reader: full typed access to a UVH5 HDF5 file.
///
/// The whole `/Header` group is read once at construction. Bulk visibility data
/// is read tile by tile from `/Data`; a tile maps onto one contiguous block of
/// baseline-time rows per integration, so the default `--time-tile=1` conversion
/// performs one HDF5 read per dataset per integration.
///
/// HDF5 and HighFive are kept out of this header by the pimpl.
class Uvh5Reader {
public:
  explicit Uvh5Reader(const std::string& path);
  ~Uvh5Reader();

  Uvh5Reader(Uvh5Reader&&) noexcept;
  Uvh5Reader& operator=(Uvh5Reader&&) noexcept;
  Uvh5Reader(const Uvh5Reader&) = delete;
  Uvh5Reader& operator=(const Uvh5Reader&) = delete;

  /// Storage format of this reader, always `MeasurementSetKind::Uvh5`.
  MeasurementSetKind format() const { return MeasurementSetKind::Uvh5; }

  /// All the metadata, read once when the reader is constructed.
  const MeasurementSetMetadata& metadata() const { return m_metadata; }

  /// Geometry of the visibility grid.
  const VisibilityLayout& layout() const { return m_layout; }

  /// Read the region of the visibility grid selected by one range per
  /// dimension.
  ///
  /// Each argument is either `xt::all()` (the default) or an
  /// `xt::range(start, stop)`; the ranges are given in grid coordinates and are
  /// clamped to the corresponding dimension.
  template <class TimeSlice = xt::xall_tag, class BaselineSlice = xt::xall_tag, class FrequencySlice = xt::xall_tag,
            class PolarizationSlice = xt::xall_tag>
  VisibilityTile visibilities(TimeSlice time = xt::all(), BaselineSlice baseline = xt::all(),
                              FrequencySlice frequency = xt::all(), PolarizationSlice polarization = xt::all()) const {
    const VisibilityLayout& grid = layout();
    VisibilityRegion region;
    detail::resolve_dimension(time, grid.num_times, region.time_start, region.num_times);
    detail::resolve_dimension(baseline, grid.num_baselines, region.baseline_start, region.num_baselines);
    detail::resolve_dimension(frequency, grid.num_channels, region.frequency_start, region.num_channels);
    detail::resolve_dimension(polarization, grid.num_correlations, region.polarization_start, region.num_correlations);
    return read_region(region);
  }

private:
  /// Read one already-resolved region from the underlying HDF5 datasets.
  VisibilityTile read_region(const VisibilityRegion& region) const;

  struct Impl;
  std::unique_ptr<Impl> m_impl;
  MeasurementSetMetadata m_metadata;
  VisibilityLayout m_layout;
};

} // namespace rastro
