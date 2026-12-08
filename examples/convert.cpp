// Basic usage example: convert a measurement set to another format, streaming
// the visibilities tile by tile so that the peak memory footprint stays bounded.
//
// Run: rastro_example_convert <source> <destination> <msv2|msv4|uvh5>
// e.g. rastro_example_convert observation.ms observation.uvh5 uvh5

#include "rastro_io/dataset.hpp"

#include <cstddef>
#include <stdexcept>
#include <string>

#include <fmt/format.h>

namespace {

/// Build the writer variant for the requested output format.
rastro::MeasurementSetWriter make_writer(const std::string& format, const std::string& destination) {
  if (format == "msv2") {
    return rastro::MeasurementSetWriter{std::in_place_type<rastro::Msv2Writer>, destination};
  }
  if (format == "msv4") {
    return rastro::MeasurementSetWriter{std::in_place_type<rastro::Msv4Writer>, destination};
  }
  if (format == "uvh5") {
    rastro::Uvh5WriterOptions options;
    options.compression = rastro::Uvh5Compression::Deflate;
    return rastro::MeasurementSetWriter{std::in_place_type<rastro::Uvh5Writer>, destination, options};
  }
  throw std::invalid_argument("unknown output format: " + format);
}

} // namespace

int main(int argc, char** argv) {
  if (argc != 4) {
    fmt::print(stderr, "usage: {} <source> <destination> <msv2|msv4|uvh5>\n", argv[0]);
    return 2;
  }

  const std::string source = argv[1];
  const std::string destination = argv[2];
  const std::string format = argv[3];

  if (format != "msv2" && format != "msv4" && format != "uvh5") {
    fmt::print(stderr, "error: unknown output format '{}' (expected msv2, msv4 or uvh5)\n", format);
    return 2;
  }

  const tl::expected<rastro::MeasurementSetReader, rastro::MeasurementSetError> reader = rastro::open_dataset(source);
  if (!reader) {
    fmt::print(stderr, "error: {}\n", rastro::to_string(reader.error()));
    return 1;
  }

  rastro::MeasurementSetWriter writer = make_writer(format, destination);

  // One integration per tile, all baselines. `progress` is a plain typed
  // callable (no std::function), invoked after every written tile.
  rastro::ConversionOptions options;
  options.time_tile = 1;
  options.baseline_tile = 0;

  fmt::print("converting {} [{}] -> {} [{}]\n", source, rastro::to_string(rastro::format(*reader)), destination,
             format);
  rastro::convert_measurement_set(*reader, writer, options,
                                  [](std::size_t index, std::size_t count, const rastro::VisibilityTile&) {
                                    fmt::print("  tile {}/{}\n", index + 1, count);
                                  });
  fmt::print("done\n");
  return 0;
}
