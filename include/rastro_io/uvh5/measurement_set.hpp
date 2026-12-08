#pragma once

#include "rastro_io/measurement_set_format.hpp"

#include <string>

namespace rastro {

/// Returns true when `path` is a readable UVH5 HDF5 file.
///
/// Only the header is inspected; no visibility data is read.
bool is_uvh5_measurement_set(const std::string& path);

/// Render the metadata of a UVH5 file as a string.
///
/// The whole `/Header` group is read (it is small) but the bulk `/Data` group
/// is never touched, so the operation stays cheap for arbitrarily large files.
std::string uvh5_summary(const std::string& path, bool verbose = false);

/// UVH5 adapter for the `MeasurementSetFormat` concept.
struct MeasurementSetUvh5Format {
  static bool detect(const std::string& path) { return is_uvh5_measurement_set(path); }
  static std::string summary(const std::string& path, bool verbose) { return uvh5_summary(path, verbose); }
};

static_assert(MeasurementSetFormat<MeasurementSetUvh5Format>);

} // namespace rastro
