#pragma once

#include <cstdint>
#include <string>
#include <type_traits>
#include <variant>

namespace rastro {

/// Operating-system / filesystem level failure, carrying the `errno` value that
/// caused it.
///
/// `code` is the value of `errno` at the point of failure and `message` its
/// `std::strerror` rendering, so callers can either inspect the numeric code or
/// print a ready-made description.
struct OSError {
  /// Value of `errno` when the failing call returned.
  std::int32_t code = 0;
  /// Name of the failing operation, e.g. `stat` or `open`.
  std::string operation;
  /// Path the operation was applied to.
  std::string path;
  /// Human-readable description of `code` (`std::strerror`).
  std::string message;
};

/// The path does not correspond to any supported measurement-set format.
struct UnsupportedFormatError {
  std::string path;
  std::string message;
};

/// The path matches a supported format but could not be opened or parsed.
struct ParseError {
  std::string path;
  std::string message;
};

/// Every error the dataset API may return, one alternative per error type.
using MeasurementSetError = std::variant<OSError, UnsupportedFormatError, ParseError>;

/// Human-readable rendering of any `MeasurementSetError`.
inline std::string to_string(const MeasurementSetError& error) {
  return std::visit(
      [](const auto& value) -> std::string {
        using Error = std::decay_t<decltype(value)>;
        if constexpr (std::is_same_v<Error, OSError>) {
          return value.operation + " '" + value.path + "' failed: " + value.message + " (errno " +
                 std::to_string(value.code) + ")";
        } else if constexpr (std::is_same_v<Error, UnsupportedFormatError>) {
          return "unsupported format '" + value.path + "': " + value.message;
        } else {
          return "failed to parse '" + value.path + "': " + value.message;
        }
      },
      error);
}

} // namespace rastro
