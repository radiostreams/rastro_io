#pragma once

#include "measurement_set_format.hpp"

#include <iosfwd>
#include <string>

namespace rastro {

/// Returns true when `path` is a readable UVH5 HDF5 file.
///
/// Only the header is inspected; no visibility data is read.
bool is_uvh5_measurement_set(const std::string& path);

/// Print the metadata of a UVH5 file.
///
/// The whole `/Header` group is read (it is small) but the bulk `/Data` group
/// is never touched, so the command stays cheap for arbitrarily large files.
void print_uvh5_summary(const std::string& path, std::ostream& out, bool verbose = false);

/// UVH5 adapter for the `MeasurementSetFormat` concept.
struct MeasurementSetUvh5Format {
  static bool detect(const std::string& path) { return is_uvh5_measurement_set(path); }
  static void summary(const std::string& path, std::ostream& out, bool verbose) {
    print_uvh5_summary(path, out, verbose);
  }
};

static_assert(MeasurementSetFormat<MeasurementSetUvh5Format>);

} // namespace rastro
