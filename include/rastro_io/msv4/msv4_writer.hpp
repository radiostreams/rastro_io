#pragma once

#include "rastro_io/measurement_set.hpp"
#include "rastro_io/properties.hpp"

#include <cstdint>
#include <memory>
#include <string>

namespace rastro {

/// On-disk encoding used for MSv4 string coordinates.
///
/// Zarr v3 defines two string representations: the variable-length `string`
/// data type (UTF-8, `vlen-utf8` codec) and the `fixed_length_utf32` extension.
/// The MSv4 specification documents `fixed_length_utf32`, but UTF-8 is the
/// default here because it is far more compact for the short, mostly-ASCII
/// labels these arrays hold.
enum class Msv4StringEncoding : std::uint8_t {
  /// Registered `string` data type with the `vlen-utf8` codec (default).
  Utf8,
  /// `fixed_length_utf32` extension data type, as documented by the MSv4 spec.
  Utf32,
};

/// MSv4 writer: turns the format-independent property API into an MSv4
/// processing set stored as a Zarr v3 hierarchy.
///
/// Metadata is written once when `create` is called. Bulk visibility data is
/// streamed tile by tile through `write_tile`, and each tile is written as a
/// Zarr region so that the peak memory footprint is one tile plus one chunk.
///
/// The Zarr store is kept out of this header by the pimpl.
class Msv4Writer {
public:
  explicit Msv4Writer(std::string root, Msv4StringEncoding strings = Msv4StringEncoding::Utf8);
  ~Msv4Writer();

  Msv4Writer(Msv4Writer&&) noexcept;
  Msv4Writer& operator=(Msv4Writer&&) noexcept;
  Msv4Writer(const Msv4Writer&) = delete;
  Msv4Writer& operator=(const Msv4Writer&) = delete;

  const std::string& root() const { return m_root; }
  const std::string& partition() const { return m_partition; }

  /// Create the destination store with the given metadata and geometry.
  void create(const MeasurementSetMetadata& metadata, const VisibilityLayout& layout);

  /// Write one tile of visibility data. Tiles may arrive in any order.
  void write_tile(const VisibilityTile& tile);

  /// Commit the store (write indexes, close files, ...).
  void finalize();

private:
  struct Impl;
  std::string m_root;
  std::string m_partition;
  std::unique_ptr<Impl> m_impl;
};

} // namespace rastro
