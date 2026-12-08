#include "commands.hpp"

#include "rastro_io/dataset.hpp"
#include "rastro_io/measurement_set_format.hpp"
#include "rastro_io/msv2/measurement_set.hpp"
#include "rastro_io/msv4/measurement_set.hpp"
#include "rastro_io/uvh5/measurement_set.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>

#include <cxxopts.hpp>

#include <fmt/format.h>

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace rastro {
namespace {

/// Dispatch a summary request to a measurement-set format.
///
/// The format only has to satisfy `MeasurementSetFormat`; the front-end never
/// touches a format-specific header beyond the adapter type. The summary is
/// produced as a string and written with fmt (see misc/CODE_GUIDELINES.md).
template <MeasurementSetFormat Format> bool print_summary_if_format(const std::string& path, bool verbose) {
  if (!Format::detect(path)) {
    return false;
  }
  fmt::print("{}", Format::summary(path, verbose));
  return true;
}

constexpr const char* general_usage = R"(rastro — I/O toolkit for radio astronomy

Usage:
  rastro help [command]
  rastro summary [--verbose] <file>
  rastro convert --to-format=<msv2|msv4|uvh5> <source> <destination>

Commands:
  help      Print usage information
  summary   Print metadata of a visibility file (MeasurementSet v2, MSv4 or UVH5)
  convert   Convert a visibility file between formats
)";

constexpr const char* convert_usage = R"(rastro convert — convert a visibility file between formats

Usage:
  rastro convert --to-format=<msv2|msv4|uvh5> [--time-tile=<n>] [--baseline-tile=<n>]
                 [--compression=<none|zlib|lzf>] [--compression-level=<n>]
                 <source> <destination>

Converts between MeasurementSet v2 (casacore directory), MSv4 (Zarr v3
processing set) and UVH5 (HDF5). The destination is created if its parent
directory does not exist; if the destination itself already exists the command
fails.

Data is streamed tile by tile, so files larger than memory can be converted.

Options:
  --to-format=<msv2|msv4|uvh5>  Output format (required)
  --time-tile=<n>               Integrations per tile (default 1)
  --baseline-tile=<n>           Baselines per tile (default all)
  --compression=<none|zlib|lzf> UVH5 data filter (default zlib)
  --compression-level=<n>       zlib level, 1..9 (default 4)
)";

constexpr const char* summary_usage = R"(rastro summary — print metadata of a visibility file

Usage:
  rastro summary [--verbose] <file>

The file must be a MeasurementSet v2 directory, an MSv4 processing set
(Zarr v3) or a UVH5 file (HDF5). Only the table/array metadata and the small
subtables or coordinate arrays are read; the bulk visibility data is never
loaded, so the command stays cheap even for very large files.

Options:
  --verbose   Print also per-antenna/per-field/per-feed details and the log (HISTORY table or sub-datasets)
)";

void print_general_usage(std::FILE* out = stdout) { fmt::print(out, "{}", general_usage); }

void print_summary_usage(std::FILE* out = stdout) { fmt::print(out, "{}", summary_usage); }

void print_convert_usage(std::FILE* out = stdout) { fmt::print(out, "{}", convert_usage); }

/// Handle `rastro help [command]`.
int run_help(const std::vector<std::string>& args) {
  if (!args.empty() && (args[0] == "summary")) {
    print_summary_usage();
    return 0;
  }
  if (!args.empty() && (args[0] == "convert")) {
    print_convert_usage();
    return 0;
  }
  print_general_usage();
  return 0;
}

/// Turn a token vector into an argv-style vector (cxxopts needs `char*`).
bool parse_options(cxxopts::Options& options, const std::string& program, const std::vector<std::string>& args,
                   cxxopts::ParseResult& result, const char* usage) {
  try {
    std::vector<std::string> tokens;
    tokens.reserve(args.size() + 1);
    tokens.push_back(program);
    tokens.insert(tokens.end(), args.begin(), args.end());

    std::vector<const char*> argv;
    argv.reserve(tokens.size());
    for (const std::string& token : tokens) {
      argv.push_back(token.c_str());
    }
    result = options.parse(static_cast<int>(argv.size()), argv.data());
    return true;
  } catch (const cxxopts::exceptions::exception& exception) {
    fmt::print(stderr, "error: {}\n\n{}", exception.what(), usage);
    return false;
  }
}

/// Handle `rastro summary <file>`.
int run_summary(const std::vector<std::string>& args) {
  cxxopts::Options options("rastro summary", "Print metadata of a visibility file");
  options.add_options()("h,help", "Print usage")(
      "verbose", "Print also per-antenna/per-field/per-feed details and the log (HISTORY table)",
      cxxopts::value<bool>())("file", "Visibility file (MeasurementSet v2 or MSv4)", cxxopts::value<std::string>());
  options.parse_positional({"file"});

  cxxopts::ParseResult result;
  try {
    std::vector<std::string> tokens;
    tokens.reserve(args.size() + 1);
    tokens.emplace_back("rastro summary");
    tokens.insert(tokens.end(), args.begin(), args.end());

    std::vector<const char*> argv;
    argv.reserve(tokens.size());
    for (const std::string& token : tokens) {
      argv.push_back(token.c_str());
    }

    result = options.parse(static_cast<int>(argv.size()), argv.data());
  } catch (const cxxopts::exceptions::exception& error) {
    fmt::print(stderr, "error: {}\n\n", error.what());
    print_summary_usage(stderr);
    return 1;
  }

  if (result.count("help") > 0) {
    print_summary_usage();
    return 0;
  }

  if (result.count("file") == 0) {
    fmt::print(stderr, "error: missing <file> argument\n\n");
    print_summary_usage(stderr);
    return 1;
  }

  const std::string path = result["file"].as<std::string>();

  if (!std::filesystem::exists(path)) {
    fmt::print(stderr, "error: no such file or directory: {}\n", path);
    return 1;
  }

  const bool verbose = result.count("verbose") > 0;

  if (print_summary_if_format<MeasurementSetV2Format>(path, verbose)) {
    return 0;
  }

  if (print_summary_if_format<MeasurementSetV4Format>(path, verbose)) {
    return 0;
  }

  if (print_summary_if_format<MeasurementSetUvh5Format>(path, verbose)) {
    return 0;
  }

  fmt::print(stderr,
             "error: unsupported file format (expected a MeasurementSet v2, an MSv4 processing set or a UVH5 "
             "file): {}\n",
             path);
  return 1;
}

/// Parse the UVH5 compression option.
bool parse_compression(const std::string& value, Uvh5Compression& compression) {
  std::string lowered = value;
  std::transform(lowered.begin(), lowered.end(), lowered.begin(),
                 [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
  if (lowered == "none") {
    compression = Uvh5Compression::None;
    return true;
  }
  if (lowered == "zlib" || lowered == "deflate") {
    compression = Uvh5Compression::Deflate;
    return true;
  }
  if (lowered == "lzf") {
    compression = Uvh5Compression::Lzf;
    return true;
  }
  return false;
}

/// Handle `rastro convert --to-format=<...> <source> <destination>`.
int run_convert(const std::vector<std::string>& args) {
  cxxopts::Options options("rastro convert", "Convert a visibility file between formats");
  options.add_options()("h,help", "Print usage")("to-format", "Output format (msv2, msv4 or uvh5)",
                                                 cxxopts::value<std::string>())(
      "time-tile", "Integrations per tile", cxxopts::value<std::size_t>()->default_value("1"))(
      "baseline-tile", "Baselines per tile (0 = all)", cxxopts::value<std::size_t>()->default_value("0"))(
      "compression", "UVH5 compression (none, zlib, lzf)", cxxopts::value<std::string>()->default_value("zlib"))(
      "compression-level", "UVH5 zlib level (1..9)", cxxopts::value<unsigned>()->default_value("4"))(
      "source", "Source visibility file", cxxopts::value<std::string>())("destination", "Destination visibility file",
                                                                         cxxopts::value<std::string>());
  options.parse_positional({"source", "destination"});

  cxxopts::ParseResult result;
  if (!parse_options(options, "rastro convert", args, result, convert_usage)) {
    return 1;
  }
  if (result.count("help") > 0) {
    print_convert_usage();
    return 0;
  }
  if (result.count("to-format") == 0 || result.count("source") == 0 || result.count("destination") == 0) {
    fmt::print(stderr, "error: expected --to-format, <source> and <destination>\n\n");
    print_convert_usage(stderr);
    return 1;
  }

  const std::string to_format = result["to-format"].as<std::string>();
  const std::string source = result["source"].as<std::string>();
  const std::string destination = result["destination"].as<std::string>();

  if (!std::filesystem::exists(source)) {
    fmt::print(stderr, "error: no such file or directory: {}\n", source);
    return 1;
  }
  if (std::filesystem::exists(destination)) {
    fmt::print(stderr, "error: destination already exists: {}\n", destination);
    return 1;
  }

  std::unique_ptr<MeasurementSetWriter> writer;
  if (to_format == "msv2") {
    writer = std::make_unique<MeasurementSetWriter>(std::in_place_type<Msv2Writer>, destination);
  } else if (to_format == "msv4") {
    writer = std::make_unique<MeasurementSetWriter>(std::in_place_type<Msv4Writer>, destination);
  } else if (to_format == "uvh5") {
    Uvh5WriterOptions uvh5_options;
    if (!parse_compression(result["compression"].as<std::string>(), uvh5_options.compression)) {
      fmt::print(stderr, "error: unknown --compression '{}' (expected none, zlib or lzf)\n",
                 result["compression"].as<std::string>());
      return 1;
    }
    const std::uint32_t level = static_cast<std::uint32_t>(result["compression-level"].as<unsigned>());
    if (level < 1 || level > 9) {
      fmt::print(stderr, "error: --compression-level must be between 1 and 9\n");
      return 1;
    }
    uvh5_options.deflate_level = level;
    writer = std::make_unique<MeasurementSetWriter>(std::in_place_type<Uvh5Writer>, destination, uvh5_options);
  } else {
    fmt::print(stderr, "error: unknown --to-format '{}' (expected msv2, msv4 or uvh5)\n", to_format);
    return 1;
  }

  try {
    const tl::expected<MeasurementSetReader, MeasurementSetError> reader = open_dataset(source);
    if (!reader) {
      fmt::print(stderr, "error: {}\n", to_string(reader.error()));
      return 1;
    }

    const std::filesystem::path parent = std::filesystem::path(destination).parent_path();
    if (!parent.empty()) {
      std::filesystem::create_directories(parent);
    }

    ConversionOptions conversion;
    conversion.time_tile = result["time-tile"].as<std::size_t>();
    conversion.baseline_tile = result["baseline-tile"].as<std::size_t>();

    const VisibilityLayout& grid = rastro::layout(*reader);
    fmt::print("Converting {} [{}] -> {} [{}]\n", source, to_string(format(*reader)), destination, to_format);
    fmt::print("  grid: {} times x {} baselines x {} channels x {} correlations\n", grid.num_times, grid.num_baselines,
               grid.num_channels, grid.num_correlations);

    std::size_t last_percent = static_cast<std::size_t>(-1);
    convert_measurement_set(*reader, *writer, conversion,
                            [&](std::size_t index, std::size_t total, const VisibilityTile&) {
                              const std::size_t percent = total == 0 ? 100 : (100 * (index + 1)) / total;
                              if (percent != last_percent) {
                                fmt::print("  progress: {}% ({}/{})\n", percent, index + 1, total);
                                last_percent = percent;
                              }
                            });
    fmt::print("Done.\n");
    return 0;
  } catch (const std::exception& error) {
    fmt::print(stderr, "error: {}\n", error.what());
    return 1;
  }
}

} // namespace

int run_command_line(int argc, char** argv) {
  if (argc < 2) {
    print_general_usage(stderr);
    return 1;
  }

  const std::string command = argv[1];
  std::vector<std::string> args;
  for (int i = 2; i < argc; ++i) {
    args.emplace_back(argv[i]);
  }

  if (command == "help" || command == "--help" || command == "-h") {
    return run_help(args);
  }
  if (command == "summary") {
    return run_summary(args);
  }
  if (command == "convert") {
    return run_convert(args);
  }

  fmt::print(stderr, "error: unknown command '{}'\n\n", command);
  print_general_usage(stderr);
  return 1;
}

} // namespace rastro
