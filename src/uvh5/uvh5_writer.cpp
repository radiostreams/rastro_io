#include "rastro_io/uvh5/uvh5_writer.hpp"

#include "uvh5_io.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include <highfive/highfive.hpp>

#include <H5Ppublic.h>
#include <H5Tpublic.h>
#include <H5Zpublic.h>

namespace rastro {
namespace {

/// LZF filter id used by h5py and the HDF5 external filter plugins.
constexpr H5Z_filter_t k_hdf5_lzf_filter = 32000;

/// HDF5 datatype for a fixed-length, null-terminated, ASCII string.
///
/// The UVH5 memo mandates fixed-length ASCII strings for interoperability; the
/// default HighFive string datatype is variable-length UTF-8.
class FixedStringType : public HighFive::DataType {
public:
  explicit FixedStringType(std::size_t width) : HighFive::DataType(make_type(width)) {}

private:
  static hid_t make_type(std::size_t width) {
    hid_t type = H5Tcopy(H5T_C_S1);
    if (type < 0) {
      throw std::runtime_error("uvh5: H5Tcopy failed");
    }
    H5Tset_size(type, width == 0 ? 1 : width);
    H5Tset_strpad(type, H5T_STR_NULLPAD);
    H5Tset_cset(type, H5T_CSET_ASCII);
    return type;
  }
};

/// HDF5 datatype for a variable-length ASCII string.
///
/// UVH5 requires every scalar string to be fixed-length, but the UVH5 C
/// library used by Stelline (`uvh5c99`/`h5dsc99`) reads the 1-D `antenna_names`
/// array through `H5DSread_all` into a `char**`, which only works when the
/// dataset uses HDF5 variable-length strings. Keeping the scalars fixed-length
/// is required by `H5DSread_string`, so the two string types are kept apart.
class VariableAsciiStringType : public HighFive::DataType {
public:
  VariableAsciiStringType() : HighFive::DataType(make_type()) {}

private:
  static hid_t make_type() {
    hid_t type = H5Tcopy(H5T_C_S1);
    if (type < 0) {
      throw std::runtime_error("uvh5: H5Tcopy failed");
    }
    if (H5Tset_size(type, H5T_VARIABLE) < 0 || H5Tset_cset(type, H5T_CSET_ASCII) < 0) {
      H5Tclose(type);
      throw std::runtime_error("uvh5: failed to configure variable-length ASCII string datatype");
    }
    return type;
  }
};

/// Custom LZF filter applied to a dataset creation property list.
struct LzfFilter {
  void apply(hid_t plist) const {
    if (H5Zfilter_avail(k_hdf5_lzf_filter) <= 0) {
      throw std::runtime_error("uvh5: the HDF5 LZF filter (id 32000) is not available; "
                               "use --compression=zlib or load the LZF plugin");
    }
    if (H5Pset_filter(plist, k_hdf5_lzf_filter, H5Z_FLAG_OPTIONAL, 0, nullptr) < 0) {
      throw std::runtime_error("uvh5: failed to install the LZF filter");
    }
  }
};

void write_string(HighFive::Group& group, const std::string& name, const std::string& value) {
  const std::size_t width = value.size() + 1;
  const FixedStringType type(width);
  HighFive::DataSet dataset = group.createDataSet(name, HighFive::DataSpace::Scalar(), type);

  std::vector<char> buffer(width, '\0');
  std::copy(value.begin(), value.end(), buffer.begin());
  dataset.write_raw(buffer.data(), type);
}

/// Write a 1-D array of variable-length ASCII strings.
///
/// This is the on-disk representation `uvh5c99` expects for `antenna_names`.
void write_variable_strings(HighFive::Group& group, const std::string& name, const std::vector<std::string>& values) {
  if (values.empty()) {
    return;
  }
  const VariableAsciiStringType type;
  HighFive::DataSet dataset =
      group.createDataSet(name, HighFive::DataSpace(std::vector<std::size_t>{values.size()}), type);

  std::vector<const char*> pointers(values.size());
  for (std::size_t i = 0; i < values.size(); ++i) {
    pointers[i] = values[i].c_str();
  }
  dataset.write_raw(pointers.data(), type);
}

/// Chunk shape for the `(blt, freq, pol)` data arrays.
std::vector<hsize_t> data_chunks(std::size_t blt_count, std::size_t channel_count, std::size_t correlation_count,
                                 std::size_t element_bytes, std::size_t requested_blts) {
  const std::size_t per_blt = std::max<std::size_t>(channel_count * correlation_count * element_bytes, 1);
  constexpr std::size_t budget = 64ULL * 1024ULL * 1024ULL;
  std::size_t blts = requested_blts != 0 ? requested_blts : std::max<std::size_t>(budget / per_blt, 1);
  blts = std::min(std::max<std::size_t>(blts, 1), std::max<std::size_t>(blt_count, 1));
  return {static_cast<hsize_t>(blts), static_cast<hsize_t>(std::max<std::size_t>(channel_count, 1)),
          static_cast<hsize_t>(std::max<std::size_t>(correlation_count, 1))};
}

/// Build the creation property list shared by the `/Data` datasets.
HighFive::DataSetCreateProps make_props(const std::vector<hsize_t>& chunks, const Uvh5WriterOptions& options) {
  HighFive::DataSetCreateProps props;
  props.add(HighFive::Chunking(chunks));
  if (options.compression == Uvh5Compression::Deflate) {
    props.add(HighFive::Shuffle());
    props.add(HighFive::Deflate(static_cast<unsigned>(options.deflate_level)));
  } else if (options.compression == Uvh5Compression::Lzf) {
    props.add(LzfFilter{});
  }
  return props;
}

/// Write one contiguous block of rows into a dataset.
template <class T>
void write_block(HighFive::DataSet& dataset, const std::vector<std::size_t>& offset,
                 const std::vector<std::size_t>& count, std::span<const T> data) {
  if (count.empty() || count[0] == 0 || data.empty()) {
    return;
  }
  dataset.select(offset, count).write_raw(data.data(), HighFive::create_datatype<T>());
}

/// Write one contiguous block of flags as the h5py-compatible bool enum.
/// An empty `flags` span writes an all-false block.
void write_flag_block(HighFive::DataSet& dataset, const std::vector<std::size_t>& offset,
                      const std::vector<std::size_t>& count, std::span<const bool> flags, std::size_t elements) {
  if (count.empty() || count[0] == 0) {
    return;
  }
  std::vector<std::int8_t> buffer(elements, 0);
  for (std::size_t i = 0; i < flags.size() && i < elements; ++i) {
    buffer[i] = flags[i] ? 1 : 0;
  }
  dataset.select(offset, count).write_raw(buffer.data(), HighFive::create_datatype<bool>());
}

/// Create a typed numeric dataset of the given shape.
template <class T>
HighFive::DataSet create_array(HighFive::Group& group, const std::string& name, const std::vector<std::size_t>& shape) {
  return group.createDataSet<T>(name, HighFive::DataSpace(shape));
}

/// Write a flat buffer into a (possibly multi-dimensional) dataset.
template <class T> void write_array(HighFive::DataSet& dataset, const std::vector<T>& values) {
  if (!values.empty()) {
    dataset.write_raw(values.data(), HighFive::create_datatype<T>());
  }
}

/// Index of the first antenna that actually appears in the baseline table.
std::size_t reference_antenna(const VisibilityLayout& layout) {
  if (layout.baseline_antenna1.size() > 0 && layout.baseline_antenna1(0) >= 0) {
    return static_cast<std::size_t>(layout.baseline_antenna1(0));
  }
  return 0;
}

} // namespace

struct Uvh5Writer::Impl {
  Uvh5WriterOptions options;
  HighFive::File file;
  VisibilityLayout layout;
  MeasurementSetMetadata metadata;

  std::size_t num_blts = 0;
  std::size_t num_channels = 0;
  std::size_t num_correlations = 0;

  // Header datasets that are filled while streaming the tiles.
  HighFive::DataSet uvw;
  HighFive::DataSet time;
  HighFive::DataSet integration_time;

  // `/Data` datasets.
  HighFive::DataSet visdata;
  HighFive::DataSet flags;
  HighFive::DataSet nsamples;

  bool created = false;

  Impl(std::string path, Uvh5WriterOptions writer_options)
      : options(writer_options), file(path, HighFive::File::Truncate) {}
};

Uvh5Writer::Uvh5Writer(std::string path, Uvh5WriterOptions options)
    : m_path(std::move(path)), m_impl(std::make_unique<Impl>(m_path, options)) {}

Uvh5Writer::~Uvh5Writer() = default;

Uvh5Writer::Uvh5Writer(Uvh5Writer&&) noexcept = default;

Uvh5Writer& Uvh5Writer::operator=(Uvh5Writer&&) noexcept = default;

void Uvh5Writer::create(const MeasurementSetMetadata& metadata, const VisibilityLayout& layout) {
  if (layout.num_times == 0 || layout.num_baselines == 0 || layout.num_channels == 0 || layout.num_correlations == 0) {
    throw std::invalid_argument("Uvh5Writer: cannot create an empty visibility grid");
  }

  m_impl->layout = layout;
  m_impl->metadata = metadata;
  m_impl->num_blts = layout.num_times * layout.num_baselines;
  m_impl->num_channels = layout.num_channels;
  m_impl->num_correlations = layout.num_correlations;

  const std::size_t num_times = layout.num_times;
  const std::size_t num_baselines = layout.num_baselines;
  const std::size_t num_blts = m_impl->num_blts;
  const std::size_t num_antennas = metadata.antennas.name.size();

  // Number of phase centres. It must cover every catalog id referenced by the
  // `phase_center_id_array`, because readers index the catalog by that id.
  std::size_t num_fields = std::max<std::size_t>(1, metadata.fields.name.size());
  if (has_values(metadata.fields.phase_direction)) {
    num_fields = std::max(num_fields, metadata.fields.phase_direction.shape()[0]);
  }
  if (has_values(layout.field_id)) {
    for (const std::int32_t id : layout.field_id) {
      if (id >= 0) {
        num_fields = std::max(num_fields, static_cast<std::size_t>(id) + 1);
      }
    }
  }

  HighFive::File& file = m_impl->file;
  HighFive::Group header = file.createGroup("Header");
  HighFive::Group data = file.createGroup("Data");

  // ---- Site reference ---------------------------------------------------
  //
  // UVH5 stores the antenna positions relative to the telescope reference,
  // which is defined by latitude/longitude/altitude. MeasurementSet v2 stores
  // absolute ECEF positions, so use the first antenna as the reference.
  double ref_x = 0.0;
  double ref_y = 0.0;
  double ref_z = 0.0;
  const bool has_positions = has_values(metadata.antennas.position) && metadata.antennas.position.shape()[0] > 0;
  if (has_positions) {
    const std::size_t antenna = std::min(reference_antenna(layout), metadata.antennas.position.shape()[0] - 1);
    ref_x = metadata.antennas.position(antenna, 0);
    ref_y = metadata.antennas.position(antenna, 1);
    ref_z = metadata.antennas.position(antenna, 2);
  }
  double latitude = 0.0;
  double longitude = 0.0;
  double altitude = 0.0;
  uvh5::ecef_to_geodetic(ref_x, ref_y, ref_z, latitude, longitude, altitude);

  header.createDataSet("latitude", latitude);
  header.createDataSet("longitude", longitude);
  header.createDataSet("altitude", altitude);

  // ---- Basic scalars ----------------------------------------------------
  const std::string telescope = metadata.observation.telescope_name;
  write_string(header, "telescope_name", telescope);
  write_string(header, "instrument", telescope);
  write_string(header, "history", metadata.creator.empty() ? "rastro-io" : metadata.creator);
  write_string(header, "version", "1.1");
  write_string(header, "vis_units", "uncalib");

  header.createDataSet("Nants_data", static_cast<std::int32_t>(num_antennas));
  header.createDataSet("Nants_telescope", static_cast<std::int32_t>(num_antennas));
  header.createDataSet("Nbls", static_cast<std::int32_t>(num_baselines));
  header.createDataSet("Nblts", static_cast<std::int32_t>(num_blts));
  header.createDataSet("Nspws", static_cast<std::int32_t>(1));
  header.createDataSet("Nfreqs", static_cast<std::int32_t>(m_impl->num_channels));
  header.createDataSet("Npols", static_cast<std::int32_t>(m_impl->num_correlations));
  header.createDataSet("Ntimes", static_cast<std::int32_t>(num_times));
  header.createDataSet("Nphase", static_cast<std::int32_t>(num_fields));
  header.createDataSet("flex_spw", false);

  // ---- Antennas ---------------------------------------------------------
  {
    std::vector<std::int32_t> numbers(num_antennas);
    std::vector<double> positions(num_antennas * 3, 0.0);
    std::vector<double> diameters(num_antennas, 0.0);
    for (std::size_t i = 0; i < num_antennas; ++i) {
      numbers[i] = static_cast<std::int32_t>(i);
      if (has_positions && i < metadata.antennas.position.shape()[0]) {
        positions[i * 3 + 0] = metadata.antennas.position(i, 0) - ref_x;
        positions[i * 3 + 1] = metadata.antennas.position(i, 1) - ref_y;
        positions[i * 3 + 2] = metadata.antennas.position(i, 2) - ref_z;
      }
      if (has_values(metadata.antennas.dish_diameter) && i < metadata.antennas.dish_diameter.size()) {
        diameters[i] = metadata.antennas.dish_diameter(i);
      }
    }
    HighFive::DataSet numbers_dataset =
        create_array<std::int32_t>(header, "antenna_numbers", std::vector<std::size_t>{num_antennas});
    write_array(numbers_dataset, numbers);
    HighFive::DataSet position_dataset =
        create_array<double>(header, "antenna_positions", std::vector<std::size_t>{num_antennas, 3});
    write_array(position_dataset, positions);
    if (has_values(metadata.antennas.dish_diameter)) {
      HighFive::DataSet diameter_dataset =
          create_array<double>(header, "antenna_diameters", std::vector<std::size_t>{num_antennas});
      write_array(diameter_dataset, diameters);
    }
    write_variable_strings(header, "antenna_names", metadata.antennas.name);
  }

  // ---- Frequency / polarisation ----------------------------------------
  {
    const std::size_t channels = m_impl->num_channels;
    std::vector<double> frequency(channels, 0.0);
    std::vector<double> width(channels, 0.0);
    for (std::size_t c = 0; c < channels; ++c) {
      if (has_values(metadata.spectral_window.frequency) && c < metadata.spectral_window.frequency.size()) {
        frequency[c] = metadata.spectral_window.frequency(c);
      }
      if (has_values(metadata.spectral_window.channel_width) && c < metadata.spectral_window.channel_width.size()) {
        width[c] = metadata.spectral_window.channel_width(c);
      }
    }
    HighFive::DataSet frequency_dataset =
        create_array<double>(header, "freq_array", std::vector<std::size_t>{channels});
    write_array(frequency_dataset, frequency);
    HighFive::DataSet width_dataset = create_array<double>(header, "channel_width", std::vector<std::size_t>{channels});
    write_array(width_dataset, width);

    const std::vector<std::int32_t> spw = {0};
    HighFive::DataSet spw_dataset = create_array<std::int32_t>(header, "spw_array", std::vector<std::size_t>{1});
    write_array(spw_dataset, spw);
  }
  {
    std::vector<std::int32_t> polarization;
    polarization.reserve(metadata.polarization.correlation_type.size());
    for (const std::string& label : metadata.polarization.correlation_type) {
      polarization.push_back(uvh5::aips_code_from_correlation(label));
    }
    HighFive::DataSet dataset =
        create_array<std::int32_t>(header, "polarization_array", std::vector<std::size_t>{polarization.size()});
    write_array(dataset, polarization);
  }

  // ---- Baseline-time arrays known before streaming ---------------------
  {
    std::vector<std::int32_t> ant_1(num_blts, 0);
    std::vector<std::int32_t> ant_2(num_blts, 0);
    std::vector<std::int32_t> phase_center(num_blts, 0);
    for (std::size_t t = 0; t < num_times; ++t) {
      const std::int32_t field =
          layout.field_id.size() == num_times ? layout.field_id(t) : static_cast<std::int32_t>(0);
      for (std::size_t b = 0; b < num_baselines; ++b) {
        const std::size_t blt = t * num_baselines + b;
        ant_1[blt] = layout.baseline_antenna1.size() > b ? layout.baseline_antenna1(b) : 0;
        ant_2[blt] = layout.baseline_antenna2.size() > b ? layout.baseline_antenna2(b) : 0;
        phase_center[blt] = field >= 0 ? field : 0;
      }
    }
    HighFive::DataSet ant1_dataset =
        create_array<std::int32_t>(header, "ant_1_array", std::vector<std::size_t>{num_blts});
    write_array(ant1_dataset, ant_1);
    HighFive::DataSet ant2_dataset =
        create_array<std::int32_t>(header, "ant_2_array", std::vector<std::size_t>{num_blts});
    write_array(ant2_dataset, ant_2);
    HighFive::DataSet phase_center_dataset =
        create_array<std::int32_t>(header, "phase_center_id_array", std::vector<std::size_t>{num_blts});
    write_array(phase_center_dataset, phase_center);

    // The apparent coordinates are not tracked by the property API; use the
    // catalog phase centre as a stand-in so the header is self-consistent.
    std::vector<double> app_ra(num_blts, 0.0);
    std::vector<double> app_dec(num_blts, 0.0);
    std::vector<double> frame_pa(num_blts, 0.0);
    for (std::size_t t = 0; t < num_times; ++t) {
      const std::int32_t field =
          layout.field_id.size() == num_times ? layout.field_id(t) : static_cast<std::int32_t>(0);
      double ra = 0.0;
      double dec = 0.0;
      if (has_values(metadata.fields.phase_direction) && field >= 0 &&
          static_cast<std::size_t>(field) < metadata.fields.phase_direction.shape()[0]) {
        ra = metadata.fields.phase_direction(static_cast<std::size_t>(field), 0);
        dec = metadata.fields.phase_direction(static_cast<std::size_t>(field), 1);
      }
      for (std::size_t b = 0; b < num_baselines; ++b) {
        app_ra[t * num_baselines + b] = ra;
        app_dec[t * num_baselines + b] = dec;
      }
    }
    HighFive::DataSet app_ra_dataset =
        create_array<double>(header, "phase_center_app_ra", std::vector<std::size_t>{num_blts});
    write_array(app_ra_dataset, app_ra);
    HighFive::DataSet app_dec_dataset =
        create_array<double>(header, "phase_center_app_dec", std::vector<std::size_t>{num_blts});
    write_array(app_dec_dataset, app_dec);
    HighFive::DataSet frame_pa_dataset =
        create_array<double>(header, "phase_center_frame_pa", std::vector<std::size_t>{num_blts});
    write_array(frame_pa_dataset, frame_pa);
  }

  // ---- Phase-centre catalog --------------------------------------------
  //
  // UVH5 v1.1 stores one subgroup per catalog id and every reader indexes that
  // list by `phase_center_id_array`. `uvh5c99` additionally reads `cat_epoch`
  // for every entry and `cat_pm_ra`/`cat_pm_dec` for sidereal entries, so these
  // datasets are always written even when their value is a constant.
  {
    const std::string frame = metadata.fields.direction_frame.empty() ? "icrs" : metadata.fields.direction_frame;
    const bool is_driftscan = frame == "altaz" || frame == "ALTAZ";
    HighFive::Group catalog = header.createGroup("phase_center_catalog");
    for (std::size_t f = 0; f < num_fields; ++f) {
      HighFive::Group entry = catalog.createGroup(std::to_string(f));
      const std::string name = f < metadata.fields.name.size() && !metadata.fields.name[f].empty()
                                   ? metadata.fields.name[f]
                                   : "field_" + std::to_string(f);
      write_string(entry, "cat_name", name);
      write_string(entry, "cat_type", is_driftscan ? "driftscan" : "sidereal");
      write_string(entry, "cat_frame", frame);
      double ra = 0.0;
      double dec = 0.0;
      if (has_values(metadata.fields.phase_direction) && f < metadata.fields.phase_direction.shape()[0]) {
        ra = metadata.fields.phase_direction(f, 0);
        dec = metadata.fields.phase_direction(f, 1);
      }
      entry.createDataSet("cat_lon", ra);
      entry.createDataSet("cat_lat", dec);
      entry.createDataSet("cat_epoch", is_driftscan ? 0.0 : 2000.0);
      if (!is_driftscan) {
        entry.createDataSet("cat_pm_ra", 0.0);
        entry.createDataSet("cat_pm_dec", 0.0);
      }
    }
  }

  // ---- Per-blt datasets filled while streaming -------------------------
  m_impl->uvw = create_array<double>(header, "uvw_array", std::vector<std::size_t>{num_blts, 3});
  m_impl->time = create_array<double>(header, "time_array", std::vector<std::size_t>{num_blts});
  m_impl->integration_time = create_array<double>(header, "integration_time", std::vector<std::size_t>{num_blts});

  // ---- Extra keywords ---------------------------------------------------
  {
    HighFive::Group extra = header.createGroup("extra_keywords");
    const auto write_optional = [&](const std::string& key, const std::string& value) {
      if (!value.empty()) {
        write_string(extra, key, value);
      }
    };
    write_optional("creator", metadata.creator);
    write_optional("observer", metadata.observation.observer.empty() ? "" : metadata.observation.observer.front());
    write_optional("project", metadata.observation.project);
    write_optional("schedule_type", metadata.observation.schedule_type);
    write_optional("release_date", metadata.observation.release_date);
    write_optional("processor_type", metadata.processor.type);
    write_optional("processor_sub_type", metadata.processor.sub_type);
    write_optional("spectral_window_name", metadata.spectral_window.name);
    write_optional("direction_frame", metadata.fields.direction_frame);
    extra.createDataSet("reference_frequency", metadata.spectral_window.reference_frequency);
    extra.createDataSet("total_bandwidth", metadata.spectral_window.total_bandwidth);

    if (layout.scan_number.size() == num_times) {
      std::vector<std::int32_t> scans(num_blts, 0);
      for (std::size_t t = 0; t < num_times; ++t) {
        for (std::size_t b = 0; b < num_baselines; ++b) {
          scans[t * num_baselines + b] = layout.scan_number(t);
        }
      }
      HighFive::DataSet dataset = create_array<std::int32_t>(extra, "scan_number", std::vector<std::size_t>{num_blts});
      write_array(dataset, scans);
    }
  }

  // ---- Data group -------------------------------------------------------
  const std::vector<hsize_t> chunks = data_chunks(num_blts, m_impl->num_channels, m_impl->num_correlations,
                                                  sizeof(ComplexSample), m_impl->options.chunk_blts);
  const HighFive::DataSetCreateProps props = make_props(chunks, m_impl->options);

  const HighFive::DataSpace data_space(
      std::vector<std::size_t>{num_blts, m_impl->num_channels, m_impl->num_correlations});
  m_impl->visdata = data.createDataSet<ComplexSample>("visdata", data_space, props);
  m_impl->flags = data.createDataSet<bool>("flags", data_space, props);
  m_impl->nsamples = data.createDataSet<float>("nsamples", data_space, props);

  m_impl->created = true;
}

void Uvh5Writer::write_tile(const VisibilityTile& tile) {
  if (!m_impl->created) {
    throw std::logic_error("Uvh5Writer: write_tile called before create");
  }
  if (tile.data.size() == 0) {
    return;
  }

  const std::size_t num_baselines = m_impl->layout.num_baselines;
  const std::size_t cells_per_time = num_baselines;

  const std::size_t num_times = tile.data.shape()[0];
  const std::size_t tile_baselines = tile.data.shape()[1];
  const std::size_t num_channels = tile.data.shape()[2];
  const std::size_t num_correlations = tile.data.shape()[3];

  for (std::size_t t = 0; t < num_times; ++t) {
    const std::size_t row = (tile.time_start + t) * cells_per_time + tile.baseline_start;
    const std::vector<std::size_t> offset = {row, tile.frequency_start, tile.polarization_start};
    const std::vector<std::size_t> count = {tile_baselines, num_channels, num_correlations};
    const std::size_t elements = tile_baselines * num_channels * num_correlations;

    write_block<ComplexSample>(m_impl->visdata, offset, count,
                               std::span<const ComplexSample>(tile.data.data() + t * elements, elements));

    if (tile.flag.size() == tile.data.size()) {
      write_flag_block(m_impl->flags, offset, count, std::span<const bool>(tile.flag.data() + t * elements, elements),
                       elements);
    } else {
      write_flag_block(m_impl->flags, offset, count, std::span<const bool>(), elements);
    }

    if (tile.weight.size() == tile.data.size()) {
      write_block<float>(m_impl->nsamples, offset, count,
                         std::span<const float>(tile.weight.data() + t * elements, elements));
    } else {
      const std::vector<float> unit_weights(elements, 1.0F);
      write_block<float>(m_impl->nsamples, offset, count,
                         std::span<const float>(unit_weights.data(), unit_weights.size()));
    }

    if (has_values(tile.uvw)) {
      const std::vector<std::size_t> uvw_offset = {row, 0};
      const std::vector<std::size_t> uvw_count = {tile_baselines, 3};
      write_block<double>(m_impl->uvw, uvw_offset, uvw_count,
                          std::span<const double>(tile.uvw.data() + t * tile_baselines * 3, tile_baselines * 3));
    }

    if (has_values(tile.time)) {
      // UVH5 stores the time axis as Julian Dates while the property API uses
      // Unix seconds; convert before writing.
      std::vector<double> julian(tile_baselines);
      for (std::size_t b = 0; b < tile_baselines; ++b) {
        julian[b] = uvh5::unix_to_julian_date(tile.time.data()[t * tile_baselines + b]);
      }
      const std::vector<std::size_t> time_offset = {row};
      const std::vector<std::size_t> time_count = {tile_baselines};
      write_block<double>(m_impl->time, time_offset, time_count, std::span<const double>(julian.data(), julian.size()));
    }

    if (has_values(tile.interval)) {
      const std::vector<std::size_t> interval_offset = {row};
      const std::vector<std::size_t> interval_count = {tile_baselines};
      write_block<double>(m_impl->integration_time, interval_offset, interval_count,
                          std::span<const double>(tile.interval.data() + t * tile_baselines, tile_baselines));
    } else if (has_values(tile.exposure)) {
      const std::vector<std::size_t> exposure_offset = {row};
      const std::vector<std::size_t> exposure_count = {tile_baselines};
      write_block<double>(m_impl->integration_time, exposure_offset, exposure_count,
                          std::span<const double>(tile.exposure.data() + t * tile_baselines, tile_baselines));
    }
  }
}

void Uvh5Writer::finalize() {
  if (m_impl) {
    m_impl->file.flush();
  }
}

} // namespace rastro
