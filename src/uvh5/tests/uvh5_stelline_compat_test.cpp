// UVH5 compatibility test against the on-disk conventions of Stelline.
//
// Stelline reads and writes UVH5 through `uvh5c99`/`h5dsc99`. Those libraries
// store scalar strings as exactly `strlen` bytes (no trailing NUL) and store
// the 1-D `antenna_names` array as HDF5 variable-length strings. This test
// builds a minimal file using those exact conventions and checks that the
// rastro reader recovers the metadata without reading past the string buffers.

#include <complex>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fmt/format.h>
#include <stdexcept>
#include <string>
#include <vector>

#include <highfive/highfive.hpp>

#include <H5Tpublic.h>

#include "rastro_io/uvh5/uvh5_reader.hpp"

namespace {

std::int32_t g_failures = 0;

void check(bool condition, const std::string& message) {
  if (!condition) {
    fmt::print(stderr, "FAIL: {}\n", message);
    g_failures = g_failures + 1;
  }
}

/// Fixed-length ASCII string with no padding or terminator, matching
/// `h5dsc99::H5DSstringWrite` (datatype size == `strlen`).
class UnpaddedStringType : public HighFive::DataType {
public:
  explicit UnpaddedStringType(std::size_t width) : HighFive::DataType(make_type(width)) {}

private:
  static hid_t make_type(std::size_t width) {
    hid_t type = H5Tcopy(H5T_C_S1);
    if (type < 0) {
      throw std::runtime_error("test: H5Tcopy failed");
    }
    H5Tset_size(type, width);
    H5Tset_strpad(type, H5T_STR_NULLTERM);
    H5Tset_cset(type, H5T_CSET_ASCII);
    return type;
  }
};

/// Variable-length ASCII string array, matching what `uvh5c99` expects for
/// `antenna_names`.
class VariableAsciiStringType : public HighFive::DataType {
public:
  VariableAsciiStringType() : HighFive::DataType(make_type()) {}

private:
  static hid_t make_type() {
    hid_t type = H5Tcopy(H5T_C_S1);
    if (type < 0) {
      throw std::runtime_error("test: H5Tcopy failed");
    }
    H5Tset_size(type, H5T_VARIABLE);
    H5Tset_cset(type, H5T_CSET_ASCII);
    return type;
  }
};

/// Write a scalar string exactly as `h5dsc99` does: `strlen` bytes, no NUL.
void write_unpadded_string(HighFive::Group& group, const std::string& name, const std::string& value) {
  const UnpaddedStringType type(value.size());
  HighFive::DataSet dataset = group.createDataSet(name, HighFive::DataSpace::Scalar(), type);
  dataset.write_raw(value.data(), type);
}

void write_variable_strings(HighFive::Group& group, const std::string& name, const std::vector<std::string>& values) {
  const VariableAsciiStringType type;
  HighFive::DataSet dataset =
      group.createDataSet(name, HighFive::DataSpace(std::vector<std::size_t>{values.size()}), type);
  std::vector<const char*> pointers(values.size());
  for (std::size_t i = 0; i < values.size(); ++i) {
    pointers[i] = values[i].c_str();
  }
  dataset.write_raw(pointers.data(), type);
}

std::filesystem::path write_stelline_style_file() {
  const std::filesystem::path path = std::filesystem::temp_directory_path() / "rastro_stelline_style.h5";
  std::filesystem::remove(path);

  HighFive::File file(path.string(), HighFive::File::Truncate);
  HighFive::Group header = file.createGroup("Header");
  HighFive::Group data = file.createGroup("Data");

  write_unpadded_string(header, "version", "1.1");
  write_unpadded_string(header, "telescope_name", "ATA");
  write_unpadded_string(header, "instrument", "ATA");
  write_unpadded_string(header, "history", "None");

  header.createDataSet("latitude", 40.817);
  header.createDataSet("longitude", -121.47);
  header.createDataSet("altitude", 1000.0);
  header.createDataSet("Nants_data", static_cast<std::int32_t>(2));
  header.createDataSet("Nants_telescope", static_cast<std::int32_t>(2));
  header.createDataSet("Nbls", static_cast<std::int32_t>(1));
  header.createDataSet("Nblts", static_cast<std::int32_t>(1));
  header.createDataSet("Nspws", static_cast<std::int32_t>(1));
  header.createDataSet("Nfreqs", static_cast<std::int32_t>(2));
  header.createDataSet("Npols", static_cast<std::int32_t>(2));
  header.createDataSet("Ntimes", static_cast<std::int32_t>(1));
  header.createDataSet("Nphase", static_cast<std::int32_t>(1));
  header.createDataSet("flex_spw", false);

  write_variable_strings(header, "antenna_names", {"ANT1", "ANT2"});
  header.createDataSet("antenna_numbers", std::vector<std::int32_t>{1, 2});
  header.createDataSet("antenna_positions", std::vector<double>{0.0, 0.0, 0.0, 10.0, 0.0, 0.0});
  header.createDataSet("freq_array", std::vector<double>{1.0e8, 1.1e8});
  header.createDataSet("channel_width", std::vector<double>{1.0e6, 1.0e6});
  header.createDataSet("spw_array", std::vector<std::int32_t>{1});
  header.createDataSet("polarization_array", std::vector<std::int32_t>{-5, -6});

  header.createDataSet("time_array", std::vector<double>{2459000.5});
  header.createDataSet("ant_1_array", std::vector<std::int32_t>{1});
  header.createDataSet("ant_2_array", std::vector<std::int32_t>{2});
  header.createDataSet("uvw_array", std::vector<double>{0.0, 0.0, 0.0});
  header.createDataSet("integration_time", std::vector<double>{1.0});
  header.createDataSet("phase_center_id_array", std::vector<std::int32_t>{0});
  header.createDataSet("phase_center_app_ra", std::vector<double>{1.0});
  header.createDataSet("phase_center_app_dec", std::vector<double>{-0.5});
  header.createDataSet("phase_center_frame_pa", std::vector<double>{0.0});

  HighFive::Group catalog = header.createGroup("phase_center_catalog");
  HighFive::Group entry = catalog.createGroup("0");
  write_unpadded_string(entry, "cat_name", "src");
  write_unpadded_string(entry, "cat_type", "sidereal");
  write_unpadded_string(entry, "cat_frame", "icrs");
  entry.createDataSet("cat_lon", 1.0);
  entry.createDataSet("cat_lat", -0.5);
  entry.createDataSet("cat_epoch", 2000.0);
  entry.createDataSet("cat_pm_ra", 0.0);
  entry.createDataSet("cat_pm_dec", 0.0);

  const HighFive::DataSpace data_space(std::vector<std::size_t>{1, 2, 2});
  data.createDataSet<std::complex<float>>("visdata", data_space);
  data.createDataSet<bool>("flags", data_space);
  data.createDataSet<float>("nsamples", data_space);

  file.flush();
  return path;
}

void verify_stelline_style_file(const std::filesystem::path& path) {
  rastro::Uvh5Reader reader(path.string());
  check(reader.metadata().schema_version == "1.1", "stelline version string");
  check(reader.metadata().observation.telescope_name == "ATA", "stelline telescope name");
  check(reader.metadata().creator == "None", "stelline history string");
  check(reader.metadata().antennas.name.size() == 2, "stelline antenna count");
  check(reader.metadata().antennas.name.size() >= 2 && reader.metadata().antennas.name[0] == "ANT1",
        "stelline antenna name 0");
  check(reader.metadata().antennas.name.size() >= 2 && reader.metadata().antennas.name[1] == "ANT2",
        "stelline antenna name 1");
  check(!reader.metadata().fields.name.empty() && reader.metadata().fields.name[0] == "src", "stelline field name");
}

} // namespace

int main() {
  try {
    const std::filesystem::path path = write_stelline_style_file();
    verify_stelline_style_file(path);
    std::filesystem::remove(path);
  } catch (const std::exception& error) {
    fmt::print(stderr, "FAIL: unexpected exception: {}\n", error.what());
    g_failures = g_failures + 1;
  }

  if (g_failures == 0) {
    fmt::print("uvh5 stelline compatibility test passed\n");
    return 0;
  }
  fmt::print(stderr, "{} checks failed\n", g_failures);
  return 1;
}
