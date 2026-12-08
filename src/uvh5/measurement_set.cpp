#include "rastro_io/uvh5/measurement_set.hpp"

#include "rastro_io/uvh5/uvh5_reader.hpp"

#include <cstddef>
#include <exception>
#include <filesystem>
#include <iomanip>
#include <ostream>
#include <sstream>
#include <string>
#include <vector>

#include <highfive/highfive.hpp>

namespace rastro {
namespace {

std::string join(const std::vector<std::string>& values, const std::string& separator) {
  std::string result;
  for (std::size_t i = 0; i < values.size(); ++i) {
    if (i != 0) {
      result += separator;
    }
    result += values[i];
  }
  return result;
}

} // namespace

bool is_uvh5_measurement_set(const std::string& path) {
  if (!std::filesystem::is_regular_file(path)) {
    return false;
  }
  try {
    const HighFive::File file(path, HighFive::File::ReadOnly);
    return file.exist("Header") && file.exist("Data") && file.getGroup("Header").exist("Nblts");
  } catch (const HighFive::Exception&) {
    return false;
  } catch (const std::exception&) {
    return false;
  }
}

void print_uvh5_summary(const std::string& path, std::ostream& out, bool verbose) {
  const Uvh5Reader reader(path);
  const MeasurementSetMetadata& metadata = reader.metadata();
  const VisibilityLayout& layout = reader.layout();

  out << std::setprecision(10);
  out << "Summary:\n";
  out << "  filename          : " << path << "\n";
  out << "  format            : UVH5 (" << metadata.schema_version << ")\n";
  out << "  number of blts    : " << (layout.num_times * layout.num_baselines) << "\n";
  out << "\n";

  out << "Observation:\n";
  out << "  telescope name : " << metadata.observation.telescope_name << "\n";
  if (!metadata.observation.observer.empty()) {
    out << "  observer       : " << join(metadata.observation.observer, ", ") << "\n";
  }
  if (!metadata.observation.project.empty()) {
    out << "  project        : " << metadata.observation.project << "\n";
  }
  if (metadata.observation.time_range.size() >= 2) {
    out << "  time range     : " << metadata.observation.time_range(0) << " -> " << metadata.observation.time_range(1)
        << " (unix s)\n";
  }
  out << "\n";

  out << "Antennas: " << metadata.antennas.name.size() << "\n";
  if (verbose) {
    for (std::size_t i = 0; i < metadata.antennas.name.size(); ++i) {
      out << "  - [" << i << "] " << metadata.antennas.name[i] << "\n";
    }
  }
  out << "\n";

  out << "Fields: " << metadata.fields.name.size() << "\n";
  if (verbose) {
    for (std::size_t i = 0; i < metadata.fields.name.size(); ++i) {
      out << "  - [" << i << "] " << metadata.fields.name[i];
      if (has_values(metadata.fields.phase_direction) && i < metadata.fields.phase_direction.shape()[0]) {
        out << "  phase dir [" << metadata.fields.phase_direction(i, 0) << ", " << metadata.fields.phase_direction(i, 1)
            << "] rad";
      }
      out << "\n";
    }
  }
  out << "\n";

  out << "Spectral windows: 1\n";
  out << "  num channels    : " << layout.num_channels << "\n";
  out << "  ref frequency   : " << metadata.spectral_window.reference_frequency / 1.0e6 << " MHz\n";
  out << "  total bandwidth : " << metadata.spectral_window.total_bandwidth / 1.0e6 << " MHz\n";
  out << "  flex spw        : false\n";
  out << "\n";

  out << "Polarizations: " << layout.num_correlations << "\n";
  out << "  correlations    : " << join(metadata.polarization.correlation_type, " ") << "\n";
  out << "\n";

  out << "Visibility grid:\n";
  out << "  times           : " << layout.num_times << "\n";
  out << "  baselines       : " << layout.num_baselines << "\n";
  out << "  blts            : " << (layout.num_times * layout.num_baselines) << "\n";
  out << "  channels        : " << layout.num_channels << "\n";
  out << "  correlations    : " << layout.num_correlations << "\n";
}

std::string uvh5_summary(const std::string& path, bool verbose) {
  std::ostringstream out;
  print_uvh5_summary(path, out, verbose);
  return out.str();
}

} // namespace rastro
