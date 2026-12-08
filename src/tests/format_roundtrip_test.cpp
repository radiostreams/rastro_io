// Cross-format round-trip test over the committed real-data subset.
//
// `test_data/ska_low_visibility_subset.ms` is a small MSv2 extracted from the
// SKA-Low `pb-low68s_notec_mild_rescaled_small` observation. For each output
// format the test:
//   1. reads the MSv2 origin with the library reader,
//   2. streams it into the target format with the library writer,
//   3. reads the produced file back with the library reader,
//   4. compares the geometry, the metadata and every visibility sample against
//      the origin within a tight epsilon.
//
// A faithful MSv2 -> MSv2 copy must preserve *everything*, while the MSv4 and
// UVH5 schemas only carry a subset of the MSv2 metadata; the comparison is
// therefore scoped to the fields each format is expected to store, and the
// bulk visibility content is always compared in full.
//
// Usage: rastro_format_roundtrip_test <msv2|msv4|uvh5>

#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fmt/format.h>

#include <memory>
#include <string>
#include <vector>

#include "rastro_io/dataset.hpp"

namespace {

using rastro::convert_measurement_set;
using rastro::FeedProperties;
using rastro::MeasurementSetMetadata;
using rastro::MeasurementSetReader;
using rastro::MeasurementSetWriter;
using rastro::Msv2Reader;
using rastro::Msv2Writer;
using rastro::Msv4Reader;
using rastro::Msv4Writer;
using rastro::Uvh5Reader;
using rastro::Uvh5Writer;
using rastro::VisibilityLayout;
using rastro::VisibilityTile;

/// Target format the test is currently exercising.
enum class TargetFormat : std::uint8_t { Msv2, Msv4, Uvh5 };

/// Location of the committed test dataset, injected by CMake.
constexpr const char* k_test_data_dir = RASTRO_TEST_DATA_DIR;

/// Tight tolerances: the round-trip must not lose accuracy.
constexpr double k_time_epsilon = 1.0e-6;
/// UVH5 stores times as Julian Dates, so the Unix -> JD -> Unix round-trip is
/// limited by the double precision of a ~2.45e6-day value (~5e-5 s).
constexpr double k_julian_time_epsilon = 1.0e-3;
constexpr double k_uvw_epsilon = 1.0e-6;
constexpr double k_position_epsilon = 1.0e-3;
constexpr double k_angle_epsilon = 1.0e-9;
constexpr double k_frequency_epsilon = 1.0e-3;
constexpr double k_visibility_epsilon = 1.0e-3;
constexpr double k_weight_epsilon = 1.0e-5;

std::int32_t g_failures = 0;

void check(bool condition, const std::string& message) {
  if (!condition) {
    fmt::print(stderr, "FAIL: {}\n", message);
    g_failures = g_failures + 1;
  }
}

/// Compare two flat xtensor arrays element by element within `epsilon`.
///
/// Works for `bool`, integer, floating-point and `std::complex` scalars: the
/// difference of a complex value is itself complex and `std::abs` returns the
/// magnitude. The first mismatch short-circuits to keep the output readable.
template <class T>
void compare_numeric(const xt::xarray<T>& origin, const xt::xarray<T>& candidate, double epsilon,
                     const std::string& label) {
  if (origin.dimension() != candidate.dimension() || origin.size() != candidate.size()) {
    check(false, label + ": shape mismatch");
    return;
  }
  for (std::size_t i = 0; i < origin.size(); ++i) {
    if (std::abs(origin.data()[i] - candidate.data()[i]) > epsilon) {
      check(false, label + ": value mismatch at flat index " + std::to_string(i));
      return;
    }
  }
}

void compare_strings(const std::vector<std::string>& origin, const std::vector<std::string>& candidate,
                     const std::string& label) {
  check(origin == candidate, label + ": mismatch");
}

/// Compare name lists where the target format may substitute a placeholder for
/// an empty source name (UVH5 phase-centre catalogs must be named).
void compare_names_or_placeholder(const std::vector<std::string>& origin, const std::vector<std::string>& candidate,
                                  const std::string& label) {
  check(origin.size() == candidate.size(), label + ".size: mismatch");
  if (origin.size() != candidate.size()) {
    return;
  }
  for (std::size_t i = 0; i < origin.size(); ++i) {
    if (origin[i].empty()) {
      continue;
    }
    check(origin[i] == candidate[i], label + "[" + std::to_string(i) + "]: mismatch");
  }
}

void compare_scalar(double origin, double candidate, double epsilon, const std::string& label) {
  check(std::abs(origin - candidate) <= epsilon, label + ": mismatch");
}

void compare_layout(const VisibilityLayout& origin, const VisibilityLayout& candidate, double time_epsilon,
                    const std::string& label) {
  check(origin.num_times == candidate.num_times, label + ".num_times: mismatch");
  check(origin.num_baselines == candidate.num_baselines, label + ".num_baselines: mismatch");
  check(origin.num_channels == candidate.num_channels, label + ".num_channels: mismatch");
  check(origin.num_correlations == candidate.num_correlations, label + ".num_correlations: mismatch");
  compare_numeric(origin.time, candidate.time, time_epsilon, label + ".time");
  compare_numeric(origin.baseline_antenna1, candidate.baseline_antenna1, 0.0, label + ".baseline_antenna1");
  compare_numeric(origin.baseline_antenna2, candidate.baseline_antenna2, 0.0, label + ".baseline_antenna2");
  compare_numeric(origin.field_id, candidate.field_id, 0.0, label + ".field_id");
  compare_numeric(origin.scan_number, candidate.scan_number, 0.0, label + ".scan_number");
}

void compare_feeds(const FeedProperties& origin, const FeedProperties& candidate, const std::string& label) {
  compare_numeric(origin.antenna_id, candidate.antenna_id, 0.0, label + ".antenna_id");
  compare_numeric(origin.feed_id, candidate.feed_id, 0.0, label + ".feed_id");
  compare_numeric(origin.spectral_window_id, candidate.spectral_window_id, 0.0, label + ".spectral_window_id");
  compare_numeric(origin.num_receptors, candidate.num_receptors, 0.0, label + ".num_receptors");
  compare_numeric(origin.beam_id, candidate.beam_id, 0.0, label + ".beam_id");
  compare_numeric(origin.position, candidate.position, k_position_epsilon, label + ".position");
  compare_numeric(origin.beam_offset, candidate.beam_offset, k_position_epsilon, label + ".beam_offset");
  compare_numeric(origin.polarization_angle, candidate.polarization_angle, k_angle_epsilon,
                  label + ".polarization_angle");
  compare_strings(origin.polarization_type, candidate.polarization_type, label + ".polarization_type");
}

void compare_metadata(const MeasurementSetMetadata& origin, const MeasurementSetMetadata& candidate,
                      TargetFormat format, const std::string& label) {
  // Observation: every format stores the telescope, observer, project and
  // schedule type. Only MSv2 preserves the exact observation time range; the
  // other readers derive it from the visibility times.
  check(origin.observation.telescope_name == candidate.observation.telescope_name,
        label + ".observation.telescope_name: mismatch");
  compare_strings(origin.observation.observer, candidate.observation.observer, label + ".observation.observer");
  check(origin.observation.project == candidate.observation.project, label + ".observation.project: mismatch");
  check(origin.observation.schedule_type == candidate.observation.schedule_type,
        label + ".observation.schedule_type: mismatch");
  if (format == TargetFormat::Msv2) {
    compare_numeric(origin.observation.time_range, candidate.observation.time_range, k_time_epsilon,
                    label + ".observation.time_range");
  }

  // Antennas: names, geocentric positions and diameters are common to all
  // formats. Station, mount, type and offset are only stored by MSv2 (and, for
  // station/mount, by MSv4).
  compare_strings(origin.antennas.name, candidate.antennas.name, label + ".antennas.name");
  compare_numeric(origin.antennas.position, candidate.antennas.position, k_position_epsilon,
                  label + ".antennas.position");
  compare_numeric(origin.antennas.dish_diameter, candidate.antennas.dish_diameter, 1.0e-6,
                  label + ".antennas.dish_diameter");
  if (format == TargetFormat::Msv2 || format == TargetFormat::Msv4) {
    compare_strings(origin.antennas.station, candidate.antennas.station, label + ".antennas.station");
    compare_strings(origin.antennas.mount, candidate.antennas.mount, label + ".antennas.mount");
  }
  if (format == TargetFormat::Msv2) {
    compare_strings(origin.antennas.type, candidate.antennas.type, label + ".antennas.type");
    compare_numeric(origin.antennas.offset, candidate.antennas.offset, k_position_epsilon, label + ".antennas.offset");
    compare_numeric(origin.antennas.flag_row, candidate.antennas.flag_row, 0.0, label + ".antennas.flag_row");
  }

  // Fields: name and phase centre are common. MSv4/UVH5 reconstruct the delay
  // and reference directions from the phase centre, so only MSv2 can assert
  // them independently.
  if (format == TargetFormat::Uvh5) {
    compare_names_or_placeholder(origin.fields.name, candidate.fields.name, label + ".fields.name");
  } else {
    compare_strings(origin.fields.name, candidate.fields.name, label + ".fields.name");
  }
  compare_numeric(origin.fields.phase_direction, candidate.fields.phase_direction, k_angle_epsilon,
                  label + ".fields.phase_direction");
  if (format == TargetFormat::Msv2) {
    compare_strings({origin.fields.direction_frame}, {candidate.fields.direction_frame},
                    label + ".fields.direction_frame");
    compare_strings(origin.fields.code, candidate.fields.code, label + ".fields.code");
    compare_numeric(origin.fields.source_id, candidate.fields.source_id, 0.0, label + ".fields.source_id");
    compare_numeric(origin.fields.delay_direction, candidate.fields.delay_direction, k_angle_epsilon,
                    label + ".fields.delay_direction");
    compare_numeric(origin.fields.reference_direction, candidate.fields.reference_direction, k_angle_epsilon,
                    label + ".fields.reference_direction");
  }

  // Spectral window: the full per-channel axis is stored by every format.
  compare_numeric(origin.spectral_window.frequency, candidate.spectral_window.frequency, k_frequency_epsilon,
                  label + ".spectral_window.frequency");
  compare_numeric(origin.spectral_window.channel_width, candidate.spectral_window.channel_width, k_frequency_epsilon,
                  label + ".spectral_window.channel_width");
  compare_scalar(origin.spectral_window.reference_frequency, candidate.spectral_window.reference_frequency,
                 k_frequency_epsilon, label + ".spectral_window.reference_frequency");
  compare_scalar(origin.spectral_window.total_bandwidth, candidate.spectral_window.total_bandwidth, k_frequency_epsilon,
                 label + ".spectral_window.total_bandwidth");
  check(origin.spectral_window.name == candidate.spectral_window.name, label + ".spectral_window.name: mismatch");

  compare_strings(origin.polarization.correlation_type, candidate.polarization.correlation_type,
                  label + ".polarization.correlation_type");
  check(origin.processor.type == candidate.processor.type, label + ".processor.type: mismatch");
  check(origin.processor.sub_type == candidate.processor.sub_type, label + ".processor.sub_type: mismatch");

  // Sources are stored by MSv2 and MSv4 only.
  if (format == TargetFormat::Msv2 || format == TargetFormat::Msv4) {
    compare_strings(origin.sources.name, candidate.sources.name, label + ".sources.name");
    if (!origin.sources.name.empty()) {
      compare_numeric(origin.sources.direction, candidate.sources.direction, k_angle_epsilon,
                      label + ".sources.direction");
    }
  }

  // Feeds are an MSv2-only concept.
  if (format == TargetFormat::Msv2) {
    compare_feeds(origin.feeds, candidate.feeds, label + ".feeds");
  }
}

/// Compare every visibility tile of the grid, one integration at a time.
void compare_tiles(const MeasurementSetReader& origin, const MeasurementSetReader& candidate,
                   const VisibilityLayout& layout, double time_epsilon, const std::string& label) {
  for (std::size_t t = 0; t < layout.num_times; ++t) {
    const std::string tile_label = label + ".tile[" + std::to_string(t) + "]";
    const VisibilityTile origin_tile =
        visibilities(origin, xt::range(t, t + 1), xt::range(static_cast<std::size_t>(0), layout.num_baselines));
    const VisibilityTile candidate_tile =
        visibilities(candidate, xt::range(t, t + 1), xt::range(static_cast<std::size_t>(0), layout.num_baselines));

    compare_numeric(origin_tile.time, candidate_tile.time, time_epsilon, tile_label + ".time");
    compare_numeric(origin_tile.time_centroid, candidate_tile.time_centroid, time_epsilon,
                    tile_label + ".time_centroid");
    compare_numeric(origin_tile.exposure, candidate_tile.exposure, 1.0e-6, tile_label + ".exposure");
    compare_numeric(origin_tile.interval, candidate_tile.interval, 1.0e-6, tile_label + ".interval");
    compare_numeric(origin_tile.scan_number, candidate_tile.scan_number, 0.0, tile_label + ".scan_number");
    compare_numeric(origin_tile.field_id, candidate_tile.field_id, 0.0, tile_label + ".field_id");
    compare_numeric(origin_tile.uvw, candidate_tile.uvw, k_uvw_epsilon, tile_label + ".uvw");
    compare_numeric(origin_tile.data, candidate_tile.data, k_visibility_epsilon, tile_label + ".data");
    compare_numeric(origin_tile.weight, candidate_tile.weight, k_weight_epsilon, tile_label + ".weight");
    check(origin_tile.flag.dimension() == candidate_tile.flag.dimension() &&
              origin_tile.flag.size() == candidate_tile.flag.size(),
          tile_label + ".flag: shape mismatch");
    if (origin_tile.flag.size() == candidate_tile.flag.size()) {
      bool same = true;
      for (std::size_t i = 0; i < origin_tile.flag.size(); ++i) {
        if (origin_tile.flag.data()[i] != candidate_tile.flag.data()[i]) {
          same = false;
          break;
        }
      }
      check(same, tile_label + ".flag: mismatch");
    }
  }
}

const char* to_string(TargetFormat format) {
  switch (format) {
  case TargetFormat::Msv2:
    return "msv2";
  case TargetFormat::Msv4:
    return "msv4";
  case TargetFormat::Uvh5:
    return "uvh5";
  }
  return "unknown";
}

MeasurementSetWriter make_writer(TargetFormat format, const std::string& path) {
  switch (format) {
  case TargetFormat::Msv2:
    return MeasurementSetWriter{std::in_place_type<Msv2Writer>, path};
  case TargetFormat::Msv4:
    return MeasurementSetWriter{std::in_place_type<Msv4Writer>, path};
  case TargetFormat::Uvh5:
    return MeasurementSetWriter{std::in_place_type<Uvh5Writer>, path};
  }
  return MeasurementSetWriter{std::in_place_type<Msv2Writer>, path};
}

MeasurementSetReader make_reader(TargetFormat format, const std::string& path) {
  switch (format) {
  case TargetFormat::Msv2:
    return MeasurementSetReader{std::in_place_type<Msv2Reader>, path};
  case TargetFormat::Msv4:
    return MeasurementSetReader{std::in_place_type<Msv4Reader>, path};
  case TargetFormat::Uvh5:
    return MeasurementSetReader{std::in_place_type<Uvh5Reader>, path};
  }
  return MeasurementSetReader{std::in_place_type<Msv2Reader>, path};
}

std::filesystem::path output_path(TargetFormat format) {
  const std::filesystem::path root = std::filesystem::temp_directory_path();
  switch (format) {
  case TargetFormat::Msv2:
    return root / "rastro_roundtrip.ms";
  case TargetFormat::Msv4:
    return root / "rastro_roundtrip.ps.zarr";
  case TargetFormat::Uvh5:
    return root / "rastro_roundtrip.h5";
  }
  return root / "rastro_roundtrip";
}

bool parse_format(const std::string& value, TargetFormat& format) {
  if (value == "msv2") {
    format = TargetFormat::Msv2;
    return true;
  }
  if (value == "msv4") {
    format = TargetFormat::Msv4;
    return true;
  }
  if (value == "uvh5") {
    format = TargetFormat::Uvh5;
    return true;
  }
  return false;
}

} // namespace

int main(int argc, char** argv) {
  if (argc != 2) {
    fmt::print(stderr, "usage: rastro_format_roundtrip_test <msv2|msv4|uvh5>\n");
    return 2;
  }

  TargetFormat format = TargetFormat::Msv2;
  if (!parse_format(argv[1], format)) {
    fmt::print(stderr, "error: unknown format '{}'\n", argv[1]);
    return 2;
  }

  const std::filesystem::path test_data = std::filesystem::path(k_test_data_dir) / "ska_low_visibility_subset.ms";
  if (!std::filesystem::exists(test_data)) {
    fmt::print(stderr, "error: test dataset is missing: {}\n", test_data.string());
    return 2;
  }

  const std::filesystem::path output = output_path(format);
  std::filesystem::remove_all(output);

  try {
    const MeasurementSetReader origin = make_reader(TargetFormat::Msv2, test_data.string());

    {
      MeasurementSetWriter writer = make_writer(format, output.string());
      convert_measurement_set(origin, writer);
    }

    const MeasurementSetReader candidate = make_reader(format, output.string());
    const std::string label = std::string("msv2->") + to_string(format);
    const double time_epsilon = format == TargetFormat::Uvh5 ? k_julian_time_epsilon : k_time_epsilon;

    compare_layout(layout(origin), layout(candidate), time_epsilon, label + ".layout");
    compare_metadata(metadata(origin), metadata(candidate), format, label + ".metadata");
    compare_tiles(origin, candidate, layout(origin), time_epsilon, label);
  } catch (const std::exception& error) {
    fmt::print(stderr, "FAIL: unexpected exception: {}\n", error.what());
    g_failures = g_failures + 1;
  }

  std::filesystem::remove_all(output);

  if (g_failures == 0) {
    fmt::print("round-trip msv2 -> {} passed\n", to_string(format));
    return 0;
  }
  fmt::print(stderr, "{} checks failed for msv2 -> {}\n", g_failures, to_string(format));
  return 1;
}
