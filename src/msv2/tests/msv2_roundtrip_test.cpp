// Self-contained MSv2 writer/reader round-trip test.
//
// Builds a small synthetic MeasurementSet v2 with the property API, reads it
// back with the MSv2 reader and checks that every value survives. This
// validates the casacore array (de)serialisation and tiling.

#include <complex>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fmt/format.h>
#include <string>
#include <vector>

#include "rastro_io/measurement_set.hpp"
#include "rastro_io/msv2/measurement_set.hpp"
#include "rastro_io/msv2/msv2_reader.hpp"
#include "rastro_io/msv2/msv2_writer.hpp"

#include <casacore/casa/Arrays/Array.h>
#include <casacore/casa/Arrays/IPosition.h>
#include <casacore/ms/MeasurementSets/MeasurementSet.h>
#include <casacore/tables/Tables/ArrayColumn.h>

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
  metadata.observation.time_range = xt::xarray<double>{0.0, 100.0};
  metadata.antennas.name = {"A0", "A1", "A2"};
  metadata.antennas.station = {"S0", "S1", "S2"};
  metadata.antennas.mount = {"FIXED", "FIXED", "FIXED"};
  metadata.antennas.position = xt::xarray<double>{{0.0, 0.0, 0.0}, {1.0, 0.0, 0.0}, {2.0, 0.0, 0.0}};
  metadata.antennas.dish_diameter = xt::xarray<double>{1.0, 1.0, 1.0};
  metadata.fields.name = {"field0"};
  metadata.fields.phase_direction = xt::xarray<double>{{1.0, -0.5}};
  metadata.fields.delay_direction = xt::xarray<double>{{1.0, -0.5}};
  metadata.fields.reference_direction = xt::xarray<double>{{1.0, -0.5}};
  metadata.fields.direction_frame = "J2000";
  metadata.spectral_window.name = "spw0";
  metadata.spectral_window.frequency = xt::xarray<double>{1.0e8, 1.1e8, 1.2e8};
  metadata.spectral_window.channel_width = xt::xarray<double>{1.0e6, 1.0e6, 1.0e6};
  metadata.spectral_window.reference_frequency = 1.05e8;
  metadata.spectral_window.total_bandwidth = 2.0e6;
  metadata.polarization.correlation_type = {"XX", "YY"};
  return metadata;
}

rastro::VisibilityLayout make_layout() {
  rastro::VisibilityLayout layout;
  layout.num_times = 2;
  layout.num_baselines = 3;
  layout.num_channels = 3;
  layout.num_correlations = 2;
  layout.time = xt::xarray<double>{0.0, 10.0};
  layout.baseline_antenna1 = xt::xarray<std::int32_t>{0, 0, 1};
  layout.baseline_antenna2 = xt::xarray<std::int32_t>{1, 2, 2};
  layout.field_id = xt::xarray<std::int32_t>{0, 0};
  layout.scan_number = xt::xarray<std::int32_t>{5, 5};
  return layout;
}

ComplexSample sample(std::size_t t, std::size_t b, std::size_t c, std::size_t p) {
  return ComplexSample(static_cast<float>(t * 1000 + b * 100 + c * 10 + p), static_cast<float>(t + b + c + p) * 0.5F);
}

/// True when the weights vary with the channel, i.e. a genuine
/// `WEIGHT_SPECTRUM`; false when they are constant along the channel axis and
/// can be stored in the compact scalar `WEIGHT` column.
float weight_value(std::size_t t, std::size_t b, std::size_t c, std::size_t p, bool spectral_weights) {
  return static_cast<float>(t + b + p + (spectral_weights ? c : 0)) + 0.75F;
}

void write_synthetic(rastro::Msv2Writer& writer, const rastro::VisibilityLayout& layout, bool spectral_weights = true) {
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
          tile.weight(0, b, c, p) = weight_value(t, b, c, p, spectral_weights);
        }
      }
    }
    writer.write_tile(tile);
  }
  writer.finalize();
}

} // namespace

int main() {
  const std::filesystem::path root = std::filesystem::temp_directory_path() / "rastro_msv2_roundtrip.ms";
  std::filesystem::remove_all(root);

  const rastro::VisibilityLayout layout = make_layout();

  try {
    {
      rastro::Msv2Writer writer(root.string());
      write_synthetic(writer, layout);
    }

    check(rastro::is_msv2_measurement_set(root.string()), "written file is detected as MSv2");

    {
      casacore::MeasurementSet check_ms(root.string());
      casacore::ArrayColumn<casacore::Complex> col(check_ms, "DATA");
      casacore::Array<casacore::Complex> cell;
      col.get(0, cell);
      const casacore::IPosition shape = cell.shape();
      const casacore::Complex c00 = cell(casacore::IPosition(2, 0, 0));
      const casacore::Complex c01 = cell(casacore::IPosition(2, 0, 1));
      const casacore::Complex c10 = cell(casacore::IPosition(2, 1, 0));
      fmt::print(stderr, "[single-row get] shape=({},{}) (0,0)=({},{}) (0,1)=({},{}) (1,0)=({},{})\n", shape[0],
                 shape[1], c00.real(), c00.imag(), c01.real(), c01.imag(), c10.real(), c10.imag());
    }

    rastro::Msv2Reader reader(root.string());
    check(reader.layout().num_times == layout.num_times, "time count");
    check(reader.layout().num_baselines == layout.num_baselines, "baseline count");
    check(reader.layout().num_channels == layout.num_channels, "channel count");
    check(reader.layout().num_correlations == layout.num_correlations, "correlation count");
    check(reader.metadata().antennas.name == make_metadata().antennas.name, "antenna names");
    check(reader.metadata().polarization.correlation_type == make_metadata().polarization.correlation_type,
          "polarisation types");

    for (std::size_t t = 0; t < layout.num_times; ++t) {
      const rastro::VisibilityTile tile =
          reader.visibilities(xt::range(t, t + 1), xt::range(static_cast<std::size_t>(0), layout.num_baselines));
      for (std::size_t b = 0; b < layout.num_baselines; ++b) {
        check(std::abs(tile.time(0, b) - (layout.time(t) + 0.25)) < 1.0e-6, "time round-trip");
        check(std::abs(tile.exposure(0, b) - 8.0) < 1.0e-6, "exposure round-trip");
        for (std::size_t c = 0; c < layout.num_channels; ++c) {
          for (std::size_t p = 0; p < layout.num_correlations; ++p) {
            const ComplexSample expected = sample(t, b, c, p);
            check(std::abs(tile.data(0, b, c, p) - expected) < 1.0e-3F, "visibility round-trip");
            check(tile.flag(0, b, c, p) == (((t + b + c + p) % 2) == 0), "flag round-trip");
            check(std::abs(tile.weight(0, b, c, p) - weight_value(t, b, c, p, true)) < 1.0e-3F,
                  "spectral weight round-trip");
          }
        }
      }
    }

    // A channel-constant weight must be collapsed into the compact scalar
    // WEIGHT column; no WEIGHT_SPECTRUM may be materialised.
    const std::filesystem::path scalar_root =
        std::filesystem::temp_directory_path() / "rastro_msv2_roundtrip_scalar.ms";
    std::filesystem::remove_all(scalar_root);
    {
      rastro::Msv2Writer writer(scalar_root.string());
      write_synthetic(writer, make_layout(), false);
    }
    {
      casacore::MeasurementSet check_ms(scalar_root.string());
      check(!check_ms.tableDesc().isColumn("WEIGHT_SPECTRUM"), "scalar weights do not create WEIGHT_SPECTRUM");
      check(check_ms.tableDesc().isColumn("WEIGHT"), "scalar WEIGHT column exists");
    }
    {
      rastro::Msv2Reader scalar_reader(scalar_root.string());
      for (std::size_t t = 0; t < layout.num_times; ++t) {
        const rastro::VisibilityTile tile = scalar_reader.visibilities(
            xt::range(t, t + 1), xt::range(static_cast<std::size_t>(0), layout.num_baselines));
        for (std::size_t b = 0; b < layout.num_baselines; ++b) {
          for (std::size_t c = 0; c < layout.num_channels; ++c) {
            for (std::size_t p = 0; p < layout.num_correlations; ++p) {
              check(std::abs(tile.weight(0, b, c, p) - weight_value(t, b, c, p, false)) < 1.0e-3F,
                    "scalar weight round-trip");
            }
          }
        }
      }
    }
    std::filesystem::remove_all(scalar_root);
  } catch (const std::exception& error) {
    fmt::print(stderr, "FAIL: unexpected exception: {}\n", error.what());
    g_failures = g_failures + 1;
  }

  std::filesystem::remove_all(root);

  if (g_failures == 0) {
    fmt::print("msv2 round-trip test passed\n");
    return 0;
  }
  fmt::print(stderr, "{} checks failed\n", g_failures);
  return 1;
}
