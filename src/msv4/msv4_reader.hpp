#pragma once

#include "meas/measurement_set.hpp"
#include "msv4/measurement_set.hpp"

#include <bitset>
#include <cstddef>
#include <optional>
#include <string>

namespace rastro {

/// MSv4 reader: adapts an MSv4 processing set to the format-independent
/// property API used by the conversion engine.
class Msv4Reader : public MeasurementSetReader {
public:
  explicit Msv4Reader(const std::string& path);

  MeasurementSetKind format() const override { return MeasurementSetKind::Msv4; }
  const MeasurementSetMetadata& metadata() const override { return m_metadata; }
  const VisibilityLayout& layout() const override { return m_layout; }

  VisibilityTile read_tile(std::size_t time_start, std::size_t baseline_start, std::size_t num_times,
                           std::size_t num_baselines) const override;

private:
  ProcessingSet m_set;
  std::string m_partition;
  std::optional<MeasurementSetV4> m_ms;
  MeasurementSetMetadata m_metadata;
  VisibilityLayout m_layout;
  /// Presence bits for the optional MSv4 data variables.
  static constexpr std::size_t k_has_flag = 0;
  static constexpr std::size_t k_has_weight = 1;
  static constexpr std::size_t k_has_time_centroid = 2;
  static constexpr std::size_t k_has_effective_integration_time = 3;
  std::bitset<4> m_present;
};

} // namespace rastro
