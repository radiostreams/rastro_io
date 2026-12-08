// Format detection and construction of the reader variant.
//
// `open_dataset` is the single entry point that turns a path into a typed
// `MeasurementSetReader`. It lives in its own small library because it is the
// only place that needs to know about every format at once: the format
// libraries themselves depend on `rastro_meas` and must not depend on each
// other.

#include "rastro_io/reader.hpp"

#include "rastro_io/msv2/measurement_set.hpp"
#include "rastro_io/msv4/measurement_set.hpp"
#include "rastro_io/uvh5/measurement_set.hpp"

#include <cerrno>
#include <cstring>
#include <exception>
#include <string>
#include <sys/stat.h>

namespace rastro {
namespace {

/// Build an `OSError` from the current `errno` value.
///
/// Must be called immediately after the failing C call, before anything else
/// can clobber `errno`.
OSError make_os_error(std::string operation, std::string path) {
  const std::int32_t code = errno;
  return OSError{code, std::move(operation), std::move(path), std::string(std::strerror(code))};
}

} // namespace

tl::expected<MeasurementSetReader, MeasurementSetError> open_dataset(const std::string& path) {
  struct stat info;
  if (::stat(path.c_str(), &info) != 0) {
    return tl::unexpected(MeasurementSetError{make_os_error("stat", path)});
  }

  try {
    if (is_msv2_measurement_set(path)) {
      return MeasurementSetReader{std::in_place_type<Msv2Reader>, path};
    }
    if (is_msv4_processing_set(path)) {
      return MeasurementSetReader{std::in_place_type<Msv4Reader>, path};
    }
    if (is_uvh5_measurement_set(path)) {
      return MeasurementSetReader{std::in_place_type<Uvh5Reader>, path};
    }
  } catch (const std::exception& error) {
    return tl::unexpected(MeasurementSetError{ParseError{path, error.what()}});
  }

  return tl::unexpected(
      MeasurementSetError{UnsupportedFormatError{path, "not a MeasurementSet v2, MSv4 or UVH5 file"}});
}

} // namespace rastro
