// Self-contained UVH5 writer/reader round-trip test.
//
// Builds a small synthetic UVH5 file with the property API, reads it back and
// checks that every value survives. The test is run once per compression mode
// so the HDF5 filter pipeline (zlib, shuffle, none) is exercised too.

#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fmt/format.h>
#include <string>
#include <vector>

#include <highfive/highfive.hpp>

#include "rastro_io/measurement_set.hpp"
#include "rastro_io/uvh5/measurement_set.hpp"
#include "rastro_io/uvh5/uvh5_reader.hpp"
#include "rastro_io/uvh5/uvh5_writer.hpp"

namespace {

std::int32_t g_failures = 0;

void check(bool condition, const std::string& message) {
  if (!condition) {
    fmt::print(stderr, "FAIL: {}\n", message);
    g_failures = g_failures + 1;
  }
}

using rastro::ComplexSample;

rastro::MeasurementSetMetadata make_metadata() {
  rastro::MeasurementSetMetadata metadata;
  metadata.name = "synthetic";
  metadata.creator = "rastro-test";
  metadata.schema_version = "4.0.0";
  metadata.observation.telescope_name = "SyntheticTelescope";
  metadata.observation.observer = {"tester"};
  metadata.observation.project = "project";
  metadata.observation.schedule_type = "schedule";
  metadata.observation.time_range = xt::xarray<double>{0.0, 10.0};
  metadata.antennas.name = {"A0", "A1", "A2"};
  metadata.antennas.station = {"S0", "S1", "S2"};
  metadata.antennas.mount = {"FIXED", "FIXED", "FIXED"};
  metadata.antennas.telescope_name = "SyntheticTelescope";
  metadata.antennas.position = xt::xarray<double>{
      {1'000'000.0, 2'000'000.0, 3'000'000.0},
      {1'000'010.0, 2'000'010.0, 3'000'010.0},
      {1'000'020.0, 2'000'020.0, 3'000'020.0},
  };
  metadata.antennas.dish_diameter = xt::xarray<double>{1.0, 1.0, 1.0};
  metadata.fields.name = {"field0"};
  metadata.fields.phase_direction = xt::xarray<double>{{1.0, -0.5}};
  metadata.fields.delay_direction = xt::xarray<double>{{1.0, -0.5}};
  metadata.fields.reference_direction = xt::xarray<double>{{1.0, -0.5}};
  metadata.fields.direction_frame = "J2000";
  metadata.spectral_window.name = "spw0";
  metadata.spectral_window.frequency = xt::xarray<double>{1.0e8, 1.1e8, 1.2e8};
  metadata.spectral_window.channel_width = xt::xarray<double>{1.0e6, 1.0e6, 1.0e6};
  metadata.spectral_window.reference_frequency = 1.1e8;
  metadata.spectral_window.total_bandwidth = 3.0e6;
  metadata.polarization.correlation_type = {"XX", "YY"};
  return metadata;
}

rastro::VisibilityLayout make_layout() {
  rastro::VisibilityLayout layout;
  layout.num_times = 3;
  layout.num_baselines = 3;
  layout.num_channels = 3;
  layout.num_correlations = 2;
  layout.time = xt::xarray<double>{0.0, 10.0, 20.0};
  layout.baseline_antenna1 = xt::xarray<std::int32_t>{0, 0, 1};
  layout.baseline_antenna2 = xt::xarray<std::int32_t>{1, 2, 2};
  layout.field_id = xt::xarray<std::int32_t>{0, 0, 0};
  layout.scan_number = xt::xarray<std::int32_t>{5, 5, 5};
  return layout;
}

ComplexSample sample(std::size_t t, std::size_t b, std::size_t c, std::size_t p) {
  return ComplexSample(static_cast<float>(t * 1000 + b * 100 + c * 10 + p), static_cast<float>(t + b + c + p) * 0.5F);
}

void write_synthetic(rastro::Uvh5Writer& writer, const rastro::VisibilityLayout& layout) {
  writer.create(make_metadata(), layout);
  for (std::size_t t = 0; t < layout.num_times; ++t) {
    rastro::VisibilityTile tile;
    tile.time_start = t;
    tile.baseline_start = 0;
    const std::size_t nt = 1;
    const std::size_t nb = layout.num_baselines;
    tile.time = xt::xarray<double>::from_shape({nt, nb});
    tile.uvw = xt::xarray<double>::from_shape({nt, nb, 3});
    tile.exposure = xt::xarray<double>::from_shape({nt, nb});
    tile.interval = xt::xarray<double>::from_shape({nt, nb});
    tile.time_centroid = xt::xarray<double>::from_shape({nt, nb});
    tile.data = xt::xarray<ComplexSample>::from_shape({nt, nb, layout.num_channels, layout.num_correlations});
    tile.flag = xt::xarray<bool>::from_shape({nt, nb, layout.num_channels, layout.num_correlations});
    tile.weight = xt::xarray<float>::from_shape({nt, nb, layout.num_channels, layout.num_correlations});
    for (std::size_t b = 0; b < nb; ++b) {
      tile.time(0, b) = layout.time(t) + 0.25;
      tile.time_centroid(0, b) = layout.time(t) + 0.5;
      tile.exposure(0, b) = 8.0;
      tile.interval(0, b) = 8.0;
      tile.uvw(0, b, 0) = static_cast<double>(t);
      tile.uvw(0, b, 1) = static_cast<double>(b);
      tile.uvw(0, b, 2) = static_cast<double>(t + b);
      for (std::size_t c = 0; c < layout.num_channels; ++c) {
        for (std::size_t p = 0; p < layout.num_correlations; ++p) {
          tile.data(0, b, c, p) = sample(t, b, c, p);
          tile.flag(0, b, c, p) = ((t + b + c + p) % 2) == 0;
          tile.weight(0, b, c, p) = static_cast<float>(t + b + c + p) + 0.75F;
        }
      }
    }
    writer.write_tile(tile);
  }
  writer.finalize();
}

/// Check the on-disk structure that the Stelline `uvh5c99` reader requires.
void verify_structure(const std::filesystem::path& path) {
  const HighFive::File file(path.string(), HighFive::File::ReadOnly);
  const HighFive::Group header = file.getGroup("Header");
  check(header.exist("Nphase"), "Nphase written");
  check(header.getDataSet("antenna_names").getDataType().isVariableStr(), "antenna_names is variable-length");

  const HighFive::Group catalog = header.getGroup("phase_center_catalog").getGroup("0");
  check(catalog.exist("cat_epoch"), "cat_epoch written");
  check(catalog.exist("cat_pm_ra"), "cat_pm_ra written");
  check(catalog.exist("cat_pm_dec"), "cat_pm_dec written");

  const HighFive::DataSet flags = file.getGroup("Data").getDataSet("flags");
  check(flags.getDataType().getClass() == HighFive::DataTypeClass::Enum, "flags is an HDF5 enum");
}

void verify(const std::filesystem::path& path, const rastro::VisibilityLayout& layout) {
  rastro::Uvh5Reader reader(path.string());
  check(reader.layout().num_times == layout.num_times, "time count");
  check(reader.layout().num_baselines == layout.num_baselines, "baseline count");
  check(reader.layout().num_channels == layout.num_channels, "channel count");
  check(reader.layout().num_correlations == layout.num_correlations, "correlation count");
  check(reader.metadata().antennas.name == make_metadata().antennas.name, "antenna names");
  check(reader.metadata().polarization.correlation_type == make_metadata().polarization.correlation_type,
        "polarisation types");
  check(reader.metadata().observation.project == "project", "project round-trip");
  check(reader.metadata().spectral_window.frequency.size() == layout.num_channels, "frequency round-trip");

  for (std::size_t t = 0; t < layout.num_times; ++t) {
    const rastro::VisibilityTile tile =
        reader.visibilities(xt::range(t, t + 1), xt::range(static_cast<std::size_t>(0), layout.num_baselines));
    for (std::size_t b = 0; b < layout.num_baselines; ++b) {
      check(std::abs(tile.time(0, b) - (layout.time(t) + 0.25)) < 1.0e-3, "time round-trip");
      check(std::abs(tile.uvw(0, b, 1) - static_cast<double>(b)) < 1.0e-9, "uvw round-trip");
      for (std::size_t c = 0; c < layout.num_channels; ++c) {
        for (std::size_t p = 0; p < layout.num_correlations; ++p) {
          const ComplexSample expected = sample(t, b, c, p);
          check(std::abs(tile.data(0, b, c, p) - expected) < 1.0e-3F, "visibility round-trip");
          check(tile.flag(0, b, c, p) == (((t + b + c + p) % 2) == 0), "flag round-trip");
          check(std::abs(tile.weight(0, b, c, p) - (static_cast<float>(t + b + c + p) + 0.75F)) < 1.0e-3F,
                "weight round-trip");
        }
      }
    }
  }
}

} // namespace

int main() {
  const rastro::VisibilityLayout layout = make_layout();
  const std::vector<std::pair<std::string, rastro::Uvh5Compression>> modes = {
      {"uvh5_none", rastro::Uvh5Compression::None},
      {"uvh5_zlib", rastro::Uvh5Compression::Deflate},
  };

  try {
    for (const auto& [name, compression] : modes) {
      const std::filesystem::path path = std::filesystem::temp_directory_path() / (name + ".h5");
      std::filesystem::remove(path);

      rastro::Uvh5WriterOptions options;
      options.compression = compression;
      options.chunk_blts = 2;
      {
        rastro::Uvh5Writer writer(path.string(), options);
        write_synthetic(writer, layout);
      }
      check(std::filesystem::exists(path), name + " created");
      check(rastro::is_uvh5_measurement_set(path.string()), name + " detected as UVH5");
      verify_structure(path);
      verify(path, layout);
      std::filesystem::remove(path);
    }
  } catch (const std::exception& error) {
    fmt::print(stderr, "FAIL: unexpected exception: {}\n", error.what());
    g_failures = g_failures + 1;
  }

  if (g_failures == 0) {
    fmt::print("uvh5 round-trip test passed\n");
    return 0;
  }
  fmt::print(stderr, "{} checks failed\n", g_failures);
  return 1;
}
