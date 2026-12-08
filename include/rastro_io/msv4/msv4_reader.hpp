#pragma once

#include "rastro_io/measurement_set.hpp"
#include "rastro_io/properties.hpp"

#include <memory>
#include <string>

namespace rastro {

/// MSv4 reader: full typed access to an MSv4 processing set (Zarr v3).
///
/// The Zarr store and its parsed metadata are held behind a pimpl, so no Zarr
/// or JSON type appears in the public API and the reader stays movable.
class Msv4Reader {
public:
  explicit Msv4Reader(const std::string& path);
  ~Msv4Reader();

  Msv4Reader(Msv4Reader&&) noexcept;
  Msv4Reader& operator=(Msv4Reader&&) noexcept;
  Msv4Reader(const Msv4Reader&) = delete;
  Msv4Reader& operator=(const Msv4Reader&) = delete;

  /// Storage format of this reader, always `MeasurementSetKind::Msv4`.
  MeasurementSetKind format() const { return MeasurementSetKind::Msv4; }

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
  /// Read one already-resolved region from the underlying Zarr store.
  VisibilityTile read_region(const VisibilityRegion& region) const;

  struct Impl;
  std::unique_ptr<Impl> m_impl;
  MeasurementSetMetadata m_metadata;
  VisibilityLayout m_layout;
};

} // namespace rastro
