#pragma once

#include "rastro_io/error.hpp"
#include "rastro_io/measurement_set.hpp"
#include "rastro_io/msv2/msv2_reader.hpp"
#include "rastro_io/msv4/msv4_reader.hpp"
#include "rastro_io/properties.hpp"
#include "rastro_io/uvh5/uvh5_reader.hpp"

#include <string>
#include <type_traits>
#include <variant>

#include <tl/expected.hpp>

namespace rastro {

/// A measurement set opened for reading: exactly one alternative per supported
/// format.
///
/// There is no common base class and no virtual function: the free functions
/// below (`format`, `metadata`, `layout`, `visibilities`) dispatch on the
/// active alternative with `std::visit`.
using MeasurementSetReader = std::variant<Msv2Reader, Msv4Reader, Uvh5Reader>;

/// Storage format of an opened reader.
inline MeasurementSetKind format(const MeasurementSetReader& reader) {
  return std::visit([](const auto& value) { return value.format(); }, reader);
}

/// Metadata of an opened reader.
inline const MeasurementSetMetadata& metadata(const MeasurementSetReader& reader) {
  return std::visit([](const auto& value) -> const MeasurementSetMetadata& { return value.metadata(); }, reader);
}

/// Geometry of an opened reader.
inline const VisibilityLayout& layout(const MeasurementSetReader& reader) {
  return std::visit([](const auto& value) -> const VisibilityLayout& { return value.layout(); }, reader);
}

/// Read a region of an opened reader.
///
/// Each slice argument is either `xt::all()` (the default) or an
/// `xt::range(start, stop)`, exactly like the per-format `visibilities` member.
template <class... Slices> VisibilityTile visibilities(const MeasurementSetReader& reader, Slices... slices) {
  return std::visit([&](const auto& value) { return value.visibilities(slices...); }, reader);
}

// Generic accessors so that the conversion engine and tests can also work on a
// concrete reader type directly (no base class involved).

template <class Reader> MeasurementSetKind format(const Reader& reader) { return reader.format(); }

template <class Reader> const MeasurementSetMetadata& metadata(const Reader& reader) { return reader.metadata(); }

template <class Reader> const VisibilityLayout& layout(const Reader& reader) { return reader.layout(); }

template <class Reader, class... Slices>
  requires(!std::is_same_v<std::remove_cvref_t<Reader>, MeasurementSetReader>) //
VisibilityTile visibilities(const Reader& reader, Slices... slices) {
  return reader.visibilities(slices...);
}

/// Open the measurement set stored at `path`.
///
/// The format is detected from the on-disk layout; the matching reader is
/// constructed and returned. A missing path yields an `OSError` carrying the
/// `errno` value, an unrecognised path an `UnsupportedFormatError`, and a file
/// that matches a format but cannot be parsed a `ParseError`.
tl::expected<MeasurementSetReader, MeasurementSetError> open_dataset(const std::string& path);

} // namespace rastro
