#include "rastro_io/uvh5/uvh5_reader.hpp"

#include "uvh5_io.hpp"

#include <algorithm>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

#include <highfive/highfive.hpp>

namespace rastro {
namespace {

constexpr std::size_t k_missing_row = std::numeric_limits<std::size_t>::max();

/// Read every element of a numeric dataset, whatever its rank.
template <class T> std::vector<T> read_array(const HighFive::DataSet& dataset) {
  const std::size_t count = dataset.getElementCount();
  std::vector<T> values(count);
  if (count > 0) {
    dataset.read_raw(values.data(), HighFive::create_datatype<T>());
  }
  return values;
}

/// Read a fixed- or variable-length string array.
std::vector<std::string> read_strings(const HighFive::DataSet& dataset) {
  const HighFive::DataType type = dataset.getDataType();
  if (type.isVariableStr()) {
    // A scalar variable-length string has no dimensions and must not be read
    // through the array accessor.
    if (dataset.getDimensions().empty()) {
      return {dataset.read<std::string>()};
    }
    return dataset.read<std::vector<std::string>>();
  }
  const std::size_t width = type.getSize();
  const std::size_t count = dataset.getElementCount();
  std::vector<char> buffer(count * width, '\0');
  if (count > 0 && width > 0) {
    dataset.read_raw(buffer.data(), type);
  }
  std::vector<std::string> values(count);
  for (std::size_t i = 0; i < count; ++i) {
    // h5dsc99/uvh5c99 store fixed-length strings as exactly `strlen` bytes,
    // without a null terminator; bound the scan by the element width so the
    // read can never run past the buffer.
    const char* entry = buffer.data() + static_cast<std::ptrdiff_t>(i * width);
    std::size_t length = 0;
    while (length < width && entry[length] != '\0') {
      length = length + 1;
    }
    values[i] = std::string(entry, length);
  }
  return values;
}

std::string read_string(const HighFive::DataSet& dataset) {
  const std::vector<std::string> values = read_strings(dataset);
  return values.empty() ? std::string{} : values.front();
}

/// Read a scalar with a fallback when the dataset is missing or ill-typed.
template <class T> T read_scalar_or(const HighFive::Group& group, const std::string& name, T fallback) {
  if (!group.exist(name)) {
    return fallback;
  }
  try {
    return group.getDataSet(name).read<T>();
  } catch (const HighFive::Exception&) {
    return fallback;
  }
}

std::string read_string_or(const HighFive::Group& group, const std::string& name, const std::string& fallback) {
  if (!group.exist(name)) {
    return fallback;
  }
  try {
    return read_string(group.getDataSet(name));
  } catch (const HighFive::Exception&) {
    return fallback;
  }
}

/// One entry of the phase-centre catalog.
struct CatalogEntry {
  std::int32_t id = 0;
  std::string name;
  std::string frame = "icrs";
  double longitude = 0.0;
  double latitude = 0.0;
};

std::vector<CatalogEntry> read_catalog(const HighFive::Group& header) {
  std::vector<CatalogEntry> entries;
  if (!header.exist("phase_center_catalog")) {
    return entries;
  }
  const HighFive::Group catalog = header.getGroup("phase_center_catalog");
  if (catalog.getNumberObjects() == 0) {
    return entries;
  }
  for (const std::string& key : catalog.listObjectNames()) {
    std::int32_t id = 0;
    try {
      id = static_cast<std::int32_t>(std::stoi(key));
    } catch (const std::exception&) {
      continue;
    }
    const HighFive::Group entry = catalog.getGroup(key);
    CatalogEntry result;
    result.id = id;
    result.name = read_string_or(entry, "cat_name", "field_" + key);
    result.frame = read_string_or(entry, "cat_frame", "icrs");
    result.longitude = read_scalar_or<double>(entry, "cat_lon", 0.0);
    result.latitude = read_scalar_or<double>(entry, "cat_lat", 0.0);
    entries.push_back(result);
  }
  std::sort(entries.begin(), entries.end(),
            [](const CatalogEntry& left, const CatalogEntry& right) { return left.id < right.id; });
  return entries;
}

} // namespace

struct Uvh5Reader::Impl {
  HighFive::File file;

  HighFive::DataSet visdata;
  HighFive::DataSet flags;
  HighFive::DataSet nsamples;
  HighFive::DataSet uvw;
  HighFive::DataSet time;
  HighFive::DataSet integration_time;

  std::size_t num_blts = 0;
  std::size_t num_times = 0;
  std::size_t num_baselines = 0;
  std::size_t num_channels = 0;
  std::size_t num_correlations = 0;

  std::vector<std::size_t> row_of_cell;
  std::vector<std::size_t> cell_of_row;

  /// Presence bits for the optional `/Data` and `/Header` datasets.
  static constexpr std::size_t k_has_flags = 0;
  static constexpr std::size_t k_has_uvw = 1;
  static constexpr std::size_t k_has_time = 2;
  static constexpr std::size_t k_has_integration = 3;
  std::bitset<4> present;

  explicit Impl(const std::string& path) : file(path, HighFive::File::ReadOnly) {}
};

Uvh5Reader::Uvh5Reader(const std::string& path) : m_impl(std::make_unique<Impl>(path)) {
  HighFive::File& file = m_impl->file;
  if (!file.exist("Header") || !file.exist("Data")) {
    throw std::runtime_error(path + " is not a UVH5 file (missing Header/Data group)");
  }

  const HighFive::Group header = file.getGroup("Header");

  m_metadata.name = "visibility";
  m_metadata.creator = read_string_or(header, "history", "rastro-io");
  m_metadata.schema_version = read_string_or(header, "version", "1.1");
  if (header.exist("extra_keywords")) {
    const HighFive::Group extra = header.getGroup("extra_keywords");
    m_metadata.creator = read_string_or(extra, "creator", m_metadata.creator);
  }

  m_metadata.observation.telescope_name = read_string_or(header, "telescope_name", "");
  m_metadata.observation.project = read_string_or(header, "project", "");
  m_metadata.observation.schedule_type = read_string_or(header, "schedule_type", "");
  if (header.exist("extra_keywords")) {
    const HighFive::Group extra = header.getGroup("extra_keywords");
    m_metadata.observation.project = read_string_or(extra, "project", m_metadata.observation.project);
    m_metadata.observation.schedule_type = read_string_or(extra, "schedule_type", m_metadata.observation.schedule_type);
    m_metadata.observation.release_date = read_string_or(extra, "release_date", "");
    const std::string observer = read_string_or(extra, "observer", "");
    if (!observer.empty()) {
      m_metadata.observation.observer = {observer};
    }
    m_metadata.processor.type = read_string_or(extra, "processor_type", "");
    m_metadata.processor.sub_type = read_string_or(extra, "processor_sub_type", "");
    m_metadata.spectral_window.name = read_string_or(extra, "spectral_window_name", "");
    m_metadata.spectral_window.reference_frequency = read_scalar_or<double>(extra, "reference_frequency", 0.0);
    m_metadata.spectral_window.total_bandwidth = read_scalar_or<double>(extra, "total_bandwidth", 0.0);
  }

  // ---- Frequency and polarisation --------------------------------------
  m_impl->num_channels = static_cast<std::size_t>(read_scalar_or<std::int32_t>(header, "Nfreqs", 0));
  m_impl->num_correlations = static_cast<std::size_t>(read_scalar_or<std::int32_t>(header, "Npols", 0));
  if (m_impl->num_channels == 0 || m_impl->num_correlations == 0) {
    throw std::runtime_error(path + " is not a supported UVH5 file (empty frequency or polarisation axis)");
  }

  {
    const std::vector<double> frequency = read_array<double>(header.getDataSet("freq_array"));
    m_metadata.spectral_window.frequency = xt::xarray<double>::from_shape({frequency.size()});
    std::copy(frequency.begin(), frequency.end(), m_metadata.spectral_window.frequency.begin());

    if (header.exist("channel_width")) {
      const std::vector<double> width = read_array<double>(header.getDataSet("channel_width"));
      m_metadata.spectral_window.channel_width = xt::xarray<double>::from_shape({width.size()});
      std::copy(width.begin(), width.end(), m_metadata.spectral_window.channel_width.begin());
    }
    if (m_metadata.spectral_window.total_bandwidth == 0.0 && has_values(m_metadata.spectral_window.channel_width)) {
      double bandwidth = 0.0;
      for (const double width : m_metadata.spectral_window.channel_width) {
        bandwidth += width;
      }
      m_metadata.spectral_window.total_bandwidth = bandwidth;
    }
    if (m_metadata.spectral_window.reference_frequency == 0.0 && !frequency.empty()) {
      m_metadata.spectral_window.reference_frequency = frequency.front();
    }
  }
  {
    const std::vector<std::int32_t> codes = read_array<std::int32_t>(header.getDataSet("polarization_array"));
    for (const std::int32_t code : codes) {
      const std::string label = uvh5::correlation_from_aips_code(code);
      if (!label.empty()) {
        m_metadata.polarization.correlation_type.push_back(label);
      }
    }
  }

  // The header scalars `Nfreqs`/`Npols` are advisory: derive the grid extents
  // from the arrays actually parsed so the dimension coordinates and the
  // visibility data can never disagree (unrecognised AIPS codes are dropped).
  m_impl->num_channels = m_metadata.spectral_window.frequency.size();
  m_impl->num_correlations = m_metadata.polarization.correlation_type.size();
  if (m_impl->num_channels == 0 || m_impl->num_correlations == 0) {
    throw std::runtime_error(path + " is not a supported UVH5 file (empty frequency or polarisation axis)");
  }

  // ---- Antennas ---------------------------------------------------------
  std::map<std::int32_t, std::int32_t> antenna_number_to_index;
  {
    const std::vector<std::int32_t> numbers = read_array<std::int32_t>(header.getDataSet("antenna_numbers"));
    for (std::size_t i = 0; i < numbers.size(); ++i) {
      antenna_number_to_index[numbers[i]] = static_cast<std::int32_t>(i);
    }
    m_metadata.antennas.name = read_strings(header.getDataSet("antenna_names"));

    double latitude = read_scalar_or<double>(header, "latitude", 0.0);
    double longitude = read_scalar_or<double>(header, "longitude", 0.0);
    double altitude = read_scalar_or<double>(header, "altitude", 0.0);
    double ref_x = 0.0;
    double ref_y = 0.0;
    double ref_z = 0.0;
    uvh5::geodetic_to_ecef(latitude, longitude, altitude, ref_x, ref_y, ref_z);

    const std::vector<double> relative = read_array<double>(header.getDataSet("antenna_positions"));
    const std::size_t count = m_metadata.antennas.name.size();
    m_metadata.antennas.position = xt::xarray<double>::from_shape({count, 3});
    for (std::size_t i = 0; i < count; ++i) {
      for (std::size_t d = 0; d < 3; ++d) {
        const std::size_t index = i * 3 + d;
        const double value = index < relative.size() ? relative[index] : 0.0;
        m_metadata.antennas.position(i, d) = (d == 0 ? ref_x : d == 1 ? ref_y : ref_z) + value;
      }
    }
    if (header.exist("antenna_diameters")) {
      const std::vector<double> diameters = read_array<double>(header.getDataSet("antenna_diameters"));
      m_metadata.antennas.dish_diameter = xt::xarray<double>::from_shape({diameters.size()});
      std::copy(diameters.begin(), diameters.end(), m_metadata.antennas.dish_diameter.begin());
    }
    m_metadata.antennas.telescope_name = m_metadata.observation.telescope_name;
  }

  // ---- Fields -----------------------------------------------------------
  const std::vector<CatalogEntry> catalog = read_catalog(header);
  std::map<std::int32_t, std::int32_t> field_of_catalog;
  if (!catalog.empty()) {
    m_metadata.fields.name.reserve(catalog.size());
    m_metadata.fields.phase_direction = xt::xarray<double>::from_shape({catalog.size(), 2});
    for (std::size_t i = 0; i < catalog.size(); ++i) {
      m_metadata.fields.name.push_back(catalog[i].name);
      m_metadata.fields.phase_direction(i, 0) = catalog[i].longitude;
      m_metadata.fields.phase_direction(i, 1) = catalog[i].latitude;
      m_metadata.fields.direction_frame = catalog[i].frame;
      field_of_catalog[catalog[i].id] = static_cast<std::int32_t>(i);
    }
    m_metadata.fields.delay_direction = m_metadata.fields.phase_direction;
    m_metadata.fields.reference_direction = m_metadata.fields.phase_direction;
  } else {
    m_metadata.fields.name = {"field0"};
    m_metadata.fields.phase_direction = xt::xarray<double>::from_shape({1, 2});
    m_metadata.fields.delay_direction = m_metadata.fields.phase_direction;
    m_metadata.fields.reference_direction = m_metadata.fields.phase_direction;
  }

  // ---- Baseline-time axis ----------------------------------------------
  const std::vector<double> julian_times = read_array<double>(header.getDataSet("time_array"));
  const std::vector<std::int32_t> ant_1 = read_array<std::int32_t>(header.getDataSet("ant_1_array"));
  const std::vector<std::int32_t> ant_2 = read_array<std::int32_t>(header.getDataSet("ant_2_array"));
  m_impl->num_blts = julian_times.size();
  if (m_impl->num_blts == 0) {
    throw std::runtime_error(path + " is not a supported UVH5 file (empty time axis)");
  }

  std::vector<double> unix_times(m_impl->num_blts);
  for (std::size_t i = 0; i < m_impl->num_blts; ++i) {
    unix_times[i] = uvh5::julian_date_to_unix(julian_times[i]);
  }
  std::vector<double> unique_times = unix_times;
  std::sort(unique_times.begin(), unique_times.end());
  unique_times.erase(std::unique(unique_times.begin(), unique_times.end()), unique_times.end());
  m_impl->num_times = unique_times.size();

  std::vector<std::pair<std::int32_t, std::int32_t>> row_baselines(m_impl->num_blts);
  for (std::size_t i = 0; i < m_impl->num_blts; ++i) {
    const std::int32_t first = antenna_number_to_index.count(ant_1[i]) ? antenna_number_to_index[ant_1[i]] : -1;
    const std::int32_t second = antenna_number_to_index.count(ant_2[i]) ? antenna_number_to_index[ant_2[i]] : -1;
    row_baselines[i] = {first, second};
  }
  std::vector<std::pair<std::int32_t, std::int32_t>> unique_baselines = row_baselines;
  std::sort(unique_baselines.begin(), unique_baselines.end());
  unique_baselines.erase(std::unique(unique_baselines.begin(), unique_baselines.end()), unique_baselines.end());
  m_impl->num_baselines = unique_baselines.size();

  m_layout.num_times = m_impl->num_times;
  m_layout.num_baselines = m_impl->num_baselines;
  m_layout.num_channels = m_impl->num_channels;
  m_layout.num_correlations = m_impl->num_correlations;
  m_layout.time = xt::xarray<double>::from_shape({m_impl->num_times});
  std::copy(unique_times.begin(), unique_times.end(), m_layout.time.begin());
  m_layout.baseline_antenna1 = xt::xarray<std::int32_t>::from_shape({m_impl->num_baselines});
  m_layout.baseline_antenna2 = xt::xarray<std::int32_t>::from_shape({m_impl->num_baselines});
  for (std::size_t i = 0; i < m_impl->num_baselines; ++i) {
    m_layout.baseline_antenna1(i) = unique_baselines[i].first;
    m_layout.baseline_antenna2(i) = unique_baselines[i].second;
  }

  const std::size_t cell_count = m_impl->num_times * m_impl->num_baselines;
  if (cell_count > 500'000'000ULL) {
    throw std::runtime_error("Uvh5Reader: visibility grid is too large to index (" + std::to_string(cell_count) +
                             " cells)");
  }
  m_impl->row_of_cell.assign(cell_count, k_missing_row);
  m_impl->cell_of_row.assign(m_impl->num_blts, k_missing_row);

  std::vector<std::int32_t> phase_center_ids;
  if (header.exist("phase_center_id_array")) {
    phase_center_ids = read_array<std::int32_t>(header.getDataSet("phase_center_id_array"));
  }
  m_layout.field_id = xt::xarray<std::int32_t>::from_shape({m_impl->num_times});
  m_layout.scan_number = xt::xarray<std::int32_t>::from_shape({m_impl->num_times});
  std::fill(m_layout.field_id.begin(), m_layout.field_id.end(), 0);
  std::fill(m_layout.scan_number.begin(), m_layout.scan_number.end(), 0);

  std::vector<bool> time_seen(m_impl->num_times, false);
  for (std::size_t row = 0; row < m_impl->num_blts; ++row) {
    const auto time_it = std::lower_bound(unique_times.begin(), unique_times.end(), unix_times[row]);
    const std::size_t time_index = static_cast<std::size_t>(time_it - unique_times.begin());
    const auto baseline_it = std::lower_bound(unique_baselines.begin(), unique_baselines.end(), row_baselines[row]);
    const std::size_t baseline_index = static_cast<std::size_t>(baseline_it - unique_baselines.begin());
    const std::size_t cell = time_index * m_impl->num_baselines + baseline_index;
    m_impl->row_of_cell[cell] = row;
    m_impl->cell_of_row[row] = cell;
    if (!time_seen[time_index]) {
      time_seen[time_index] = true;
      if (row < phase_center_ids.size()) {
        const auto field_it = field_of_catalog.find(phase_center_ids[row]);
        m_layout.field_id(time_index) = field_it == field_of_catalog.end() ? 0 : field_it->second;
      }
    }
  }

  if (header.exist("extra_keywords")) {
    const HighFive::Group extra = header.getGroup("extra_keywords");
    if (extra.exist("scan_number")) {
      const std::vector<std::int32_t> scans = read_array<std::int32_t>(extra.getDataSet("scan_number"));
      for (std::size_t row = 0; row < std::min(scans.size(), m_impl->num_blts); ++row) {
        const std::size_t cell = m_impl->cell_of_row[row];
        if (cell != k_missing_row) {
          m_layout.scan_number(cell / m_impl->num_baselines) = scans[row];
        }
      }
    }
  }

  if (m_impl->num_times > 0) {
    const double minimum = *std::min_element(unique_times.begin(), unique_times.end());
    const double maximum = *std::max_element(unique_times.begin(), unique_times.end());
    m_metadata.observation.time_range = xt::xarray<double>{minimum, maximum};
  }

  const HighFive::Group data = file.getGroup("Data");
  m_impl->visdata = data.getDataSet("visdata");
  m_impl->present.set(Impl::k_has_flags, data.exist("flags"));
  if (m_impl->present.test(Impl::k_has_flags)) {
    m_impl->flags = data.getDataSet("flags");
  }
  if (data.exist("nsamples")) {
    m_impl->nsamples = data.getDataSet("nsamples");
  }
  m_impl->present.set(Impl::k_has_uvw, header.exist("uvw_array"));
  if (m_impl->present.test(Impl::k_has_uvw)) {
    m_impl->uvw = header.getDataSet("uvw_array");
  }
  m_impl->present.set(Impl::k_has_time, header.exist("time_array"));
  if (m_impl->present.test(Impl::k_has_time)) {
    m_impl->time = header.getDataSet("time_array");
  }
  m_impl->present.set(Impl::k_has_integration, header.exist("integration_time"));
  if (m_impl->present.test(Impl::k_has_integration)) {
    m_impl->integration_time = header.getDataSet("integration_time");
  }
}

Uvh5Reader::~Uvh5Reader() = default;

Uvh5Reader::Uvh5Reader(Uvh5Reader&&) noexcept = default;

Uvh5Reader& Uvh5Reader::operator=(Uvh5Reader&&) noexcept = default;

VisibilityTile Uvh5Reader::read_region(const VisibilityRegion& region) const {
  Impl& impl = *m_impl;
  const std::size_t time_start = region.time_start;
  const std::size_t baseline_start = region.baseline_start;
  const std::size_t num_times = region.num_times;
  const std::size_t num_baselines = region.num_baselines;
  const std::size_t channels = region.num_channels;
  const std::size_t correlations = region.num_correlations;
  const std::size_t freq_start = region.frequency_start;
  const std::size_t pol_start = region.polarization_start;
  const std::size_t cell_size = channels * correlations;

  VisibilityTile tile;
  tile.time_start = time_start;
  tile.baseline_start = baseline_start;
  tile.frequency_start = freq_start;
  tile.polarization_start = pol_start;

  tile.time_coordinate = xt::xarray<double>::from_shape({num_times});
  for (std::size_t t = 0; t < num_times; ++t) {
    tile.time_coordinate(t) = m_layout.time(time_start + t);
  }
  tile.antenna1 = xt::xarray<std::int32_t>::from_shape({num_baselines});
  tile.antenna2 = xt::xarray<std::int32_t>::from_shape({num_baselines});
  for (std::size_t b = 0; b < num_baselines; ++b) {
    tile.antenna1(b) = m_layout.baseline_antenna1(baseline_start + b);
    tile.antenna2(b) = m_layout.baseline_antenna2(baseline_start + b);
  }
  tile.frequency = xt::xarray<double>::from_shape({channels});
  for (std::size_t c = 0; c < channels; ++c) {
    tile.frequency(c) = m_metadata.spectral_window.frequency(freq_start + c);
  }
  tile.polarization.assign(m_metadata.polarization.correlation_type.begin() + static_cast<std::ptrdiff_t>(pol_start),
                           m_metadata.polarization.correlation_type.begin() +
                               static_cast<std::ptrdiff_t>(pol_start + correlations));

  tile.time = xt::xarray<double>::from_shape({num_times, num_baselines});
  tile.uvw = xt::xarray<double>::from_shape({num_times, num_baselines, 3});
  tile.exposure = xt::xarray<double>::from_shape({num_times, num_baselines});
  tile.interval = xt::xarray<double>::from_shape({num_times, num_baselines});
  tile.time_centroid = xt::xarray<double>::from_shape({num_times, num_baselines});
  tile.scan_number = xt::xarray<std::int32_t>::from_shape({num_times, num_baselines});
  tile.field_id = xt::xarray<std::int32_t>::from_shape({num_times, num_baselines});
  tile.data = xt::xarray<ComplexSample>::from_shape({num_times, num_baselines, channels, correlations});
  tile.flag = xt::xarray<bool>::from_shape({num_times, num_baselines, channels, correlations});
  tile.weight = xt::xarray<float>::from_shape({num_times, num_baselines, channels, correlations});
  std::fill(tile.data.begin(), tile.data.end(), ComplexSample(0.0F, 0.0F));
  std::fill(tile.flag.begin(), tile.flag.end(), true);
  std::fill(tile.weight.begin(), tile.weight.end(), 0.0F);
  std::fill(tile.exposure.begin(), tile.exposure.end(), 0.0);
  std::fill(tile.interval.begin(), tile.interval.end(), 0.0);
  std::fill(tile.scan_number.begin(), tile.scan_number.end(), 0);
  std::fill(tile.field_id.begin(), tile.field_id.end(), 0);
  std::vector<bool> filled(num_times * num_baselines, false);

  // Collect the rows that exist for the requested tile, in (time, baseline)
  // order, together with the cell each row belongs to.
  std::vector<std::size_t> rows;
  std::vector<std::pair<std::size_t, std::size_t>> cells;
  rows.reserve(num_times * num_baselines);
  cells.reserve(num_times * num_baselines);
  for (std::size_t t = 0; t < num_times; ++t) {
    for (std::size_t b = 0; b < num_baselines; ++b) {
      const std::size_t cell = (time_start + t) * impl.num_baselines + (baseline_start + b);
      const std::size_t row = impl.row_of_cell[cell];
      if (row != k_missing_row) {
        rows.push_back(row);
        cells.emplace_back(t, b);
      }
    }
  }

  const bool ordered = std::is_sorted(rows.begin(), rows.end());

  // Read a contiguous run of `length` rows starting at `row` into the tile.
  const auto read_run = [&](std::size_t row, std::size_t first, std::size_t length) {
    if (length == 0) {
      return;
    }
    const std::vector<std::size_t> offset = {row, freq_start, pol_start};
    const std::vector<std::size_t> count = {length, channels, correlations};

    std::vector<ComplexSample> data(length * cell_size);
    impl.visdata.select(offset, count).read_raw(data.data(), HighFive::create_datatype<ComplexSample>());
    for (std::size_t i = 0; i < length; ++i) {
      const std::size_t t = cells[first + i].first;
      const std::size_t b = cells[first + i].second;
      std::copy(data.begin() + static_cast<std::ptrdiff_t>(i * cell_size),
                data.begin() + static_cast<std::ptrdiff_t>((i + 1) * cell_size),
                tile.data.begin() + static_cast<std::ptrdiff_t>(((t * num_baselines) + b) * cell_size));
    }

    if (impl.present.test(Impl::k_has_flags)) {
      std::vector<std::int8_t> flags(length * cell_size);
      impl.flags.select(offset, count).read_raw(flags.data(), HighFive::create_datatype<bool>());
      for (std::size_t i = 0; i < length; ++i) {
        const std::size_t t = cells[first + i].first;
        const std::size_t b = cells[first + i].second;
        for (std::size_t c = 0; c < cell_size; ++c) {
          tile.flag.data()[((t * num_baselines) + b) * cell_size + c] = flags[i * cell_size + c] != 0;
        }
      }
    }
    if (impl.nsamples.isValid()) {
      std::vector<float> weights(length * cell_size);
      impl.nsamples.select(offset, count).read_raw(weights.data(), HighFive::create_datatype<float>());
      for (std::size_t i = 0; i < length; ++i) {
        const std::size_t t = cells[first + i].first;
        const std::size_t b = cells[first + i].second;
        for (std::size_t c = 0; c < cell_size; ++c) {
          tile.weight.data()[((t * num_baselines) + b) * cell_size + c] = weights[i * cell_size + c];
        }
      }
    }
    if (impl.present.test(Impl::k_has_uvw)) {
      std::vector<double> uvw(length * 3);
      impl.uvw.select({row, 0}, {length, 3}).read_raw(uvw.data(), HighFive::create_datatype<double>());
      for (std::size_t i = 0; i < length; ++i) {
        const std::size_t t = cells[first + i].first;
        const std::size_t b = cells[first + i].second;
        for (std::size_t d = 0; d < 3; ++d) {
          tile.uvw(t, b, d) = uvw[i * 3 + d];
        }
      }
    }
    if (impl.present.test(Impl::k_has_time)) {
      std::vector<double> times(length);
      impl.time.select({row}, {length}).read_raw(times.data(), HighFive::create_datatype<double>());
      for (std::size_t i = 0; i < length; ++i) {
        const std::size_t t = cells[first + i].first;
        const std::size_t b = cells[first + i].second;
        tile.time(t, b) = uvh5::julian_date_to_unix(times[i]);
        tile.time_centroid(t, b) = tile.time(t, b);
      }
    }
    if (impl.present.test(Impl::k_has_integration)) {
      std::vector<double> intervals(length);
      impl.integration_time.select({row}, {length}).read_raw(intervals.data(), HighFive::create_datatype<double>());
      for (std::size_t i = 0; i < length; ++i) {
        const std::size_t t = cells[first + i].first;
        const std::size_t b = cells[first + i].second;
        tile.interval(t, b) = intervals[i];
        tile.exposure(t, b) = intervals[i];
      }
    }
    for (std::size_t i = 0; i < length; ++i) {
      filled[cells[first + i].first * num_baselines + cells[first + i].second] = true;
    }
  };

  if (ordered) {
    std::size_t i = 0;
    while (i < rows.size()) {
      std::size_t j = i;
      while (j + 1 < rows.size() && rows[j + 1] == rows[j] + 1) {
        j = j + 1;
      }
      read_run(rows[i], i, j - i + 1);
      i = j + 1;
    }
  } else {
    // Arbitrary row order: fall back to one read per row.
    for (std::size_t i = 0; i < rows.size(); ++i) {
      read_run(rows[i], i, 1);
    }
  }

  // Cells with no stored row keep their default flags/weights and take the
  // time and identifiers from the layout.
  for (std::size_t t = 0; t < num_times; ++t) {
    const std::int32_t field = m_layout.field_id.size() > time_start + t ? m_layout.field_id(time_start + t) : 0;
    const std::int32_t scan = m_layout.scan_number.size() > time_start + t ? m_layout.scan_number(time_start + t) : 0;
    for (std::size_t b = 0; b < num_baselines; ++b) {
      if (!filled[t * num_baselines + b]) {
        tile.time(t, b) = m_layout.time(time_start + t);
        tile.time_centroid(t, b) = tile.time(t, b);
      }
      tile.field_id(t, b) = field;
      tile.scan_number(t, b) = scan;
    }
  }
  return tile;
}

} // namespace rastro
