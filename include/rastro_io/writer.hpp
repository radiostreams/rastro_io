#pragma once

#include "rastro_io/measurement_set.hpp"
#include "rastro_io/msv2/msv2_writer.hpp"
#include "rastro_io/msv4/msv4_writer.hpp"
#include "rastro_io/properties.hpp"
#include "rastro_io/uvh5/uvh5_writer.hpp"

#include <type_traits>
#include <variant>

namespace rastro {

/// A measurement set opened for writing: exactly one alternative per supported
/// format.
///
/// There is no common base class and no virtual function: the free functions
/// below dispatch on the active alternative with `std::visit`.
using MeasurementSetWriter = std::variant<Msv2Writer, Msv4Writer, Uvh5Writer>;

/// Create the destination store of an opened writer.
inline void create(MeasurementSetWriter& writer, const MeasurementSetMetadata& metadata,
                   const VisibilityLayout& layout) {
  std::visit([&](auto& value) { value.create(metadata, layout); }, writer);
}

/// Write one tile into an opened writer.
inline void write_tile(MeasurementSetWriter& writer, const VisibilityTile& tile) {
  std::visit([&](auto& value) { value.write_tile(tile); }, writer);
}

/// Commit an opened writer.
inline void finalize(MeasurementSetWriter& writer) {
  std::visit([](auto& value) { value.finalize(); }, writer);
}

// Generic overloads so that the conversion engine and tests can also work on a
// concrete writer type directly (no base class involved).

template <class Writer>
  requires(!std::is_same_v<std::remove_cvref_t<Writer>, MeasurementSetWriter>) //
void create(Writer& writer, const MeasurementSetMetadata& metadata, const VisibilityLayout& layout) {
  writer.create(metadata, layout);
}

template <class Writer>
  requires(!std::is_same_v<std::remove_cvref_t<Writer>, MeasurementSetWriter>) //
void write_tile(Writer& writer, const VisibilityTile& tile) {
  writer.write_tile(tile);
}

template <class Writer>
  requires(!std::is_same_v<std::remove_cvref_t<Writer>, MeasurementSetWriter>) //
void finalize(Writer& writer) {
  writer.finalize();
}

} // namespace rastro
