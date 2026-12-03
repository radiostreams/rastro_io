#pragma once

// Small, format-level helpers shared by the UVH5 reader and writer.
//
// Everything here is independent of HDF5 and of the measurement-set property
// API: time conversions, the AIPS Memo 117 polarisation code table and the
// WGS84 geodetic transformations used to convert between the absolute ECEF
// antenna positions of a MeasurementSet and the reference-relative positions
// stored in a UVH5 header.

#include <cstdint>
#include <string>

namespace rastro::uvh5 {

/// Julian Date of the Unix epoch (1970-01-01T00:00:00Z), in days.
inline constexpr double k_julian_date_unix_epoch = 2440587.5;

/// Seconds in one day.
inline constexpr double k_seconds_per_day = 86400.0;

/// Convert a Julian Date to Unix seconds.
double julian_date_to_unix(double julian_date);

/// Convert Unix seconds to a Julian Date.
double unix_to_julian_date(double unix_seconds);

/// AIPS Memo 117 polarisation code from a correlation label (`"XX"`, `"RR"`,
/// `"I"`, ...). Returns `0` when the label is not recognised.
std::int32_t aips_code_from_correlation(const std::string& label);

/// Correlation label (`"XX"`, `"RR"`, `"I"`, ...) from an AIPS Memo 117 code.
/// Returns an empty string when the code is not recognised.
std::string correlation_from_aips_code(std::int32_t code);

/// Geodetic (WGS84) coordinates to Earth-centred Earth-fixed (ECEF), metres.
void geodetic_to_ecef(double latitude_degrees, double longitude_degrees, double altitude_metres, double& x, double& y,
                      double& z);

/// Earth-centred Earth-fixed (ECEF) to geodetic (WGS84), metres/degrees.
void ecef_to_geodetic(double x, double y, double z, double& latitude_degrees, double& longitude_degrees,
                      double& altitude_metres);

} // namespace rastro::uvh5
