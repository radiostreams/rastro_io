#pragma once

#include <cstdint>
#include <string>

namespace rastro {

/// Storage format of a measurement set.
enum class MeasurementSetKind : std::uint8_t {
  /// MeasurementSet v2, backed by casacore tables.
  Msv2,
  /// MSv4 processing set, backed by Zarr v3.
  Msv4,
  /// UVH5 visibility file, backed by HDF5.
  Uvh5,
  /// In-memory measurement set, used by the conversion tests.
  Memory,
};

/// Human-readable name of a measurement-set kind (`msv2`, `msv4`, ...).
inline std::string to_string(MeasurementSetKind kind) {
  switch (kind) {
  case MeasurementSetKind::Msv2:
    return "msv2";
  case MeasurementSetKind::Msv4:
    return "msv4";
  case MeasurementSetKind::Uvh5:
    return "uvh5";
  case MeasurementSetKind::Memory:
    return "memory";
  }
  return "unknown";
}

} // namespace rastro
