#include "uvh5_io.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <map>
#include <stdexcept>
#include <string>

namespace rastro::uvh5 {
namespace {

/// WGS84 semi-major axis in metres.
constexpr double k_wgs84_a = 6378137.0;

/// WGS84 first eccentricity squared.
constexpr double k_wgs84_e2 = 6.6943799901413165e-3;

std::string upper_copy(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(),
                 [](unsigned char character) { return static_cast<char>(std::toupper(character)); });
  return value;
}

} // namespace

double julian_date_to_unix(double julian_date) { return (julian_date - k_julian_date_unix_epoch) * k_seconds_per_day; }

double unix_to_julian_date(double unix_seconds) { return unix_seconds / k_seconds_per_day + k_julian_date_unix_epoch; }

std::int32_t aips_code_from_correlation(const std::string& label) {
  // AIPS Memo 117 codes as used by pyuvdata/UVH5. Circular feeds are negative,
  // linear feeds are -5..-8, pseudo-Stokes are 1..4.
  static const std::map<std::string, std::int32_t> table = {
      {"I", 1},   {"Q", 2},   {"U", 3},   {"V", 4},   {"PI", 1},  {"PQ", 2},  {"PU", 3},  {"PV", 4},
      {"RR", -1}, {"LL", -2}, {"RL", -3}, {"LR", -4}, {"XX", -5}, {"YY", -6}, {"XY", -7}, {"YX", -8},
  };
  const auto it = table.find(upper_copy(label));
  return it == table.end() ? 0 : it->second;
}

std::string correlation_from_aips_code(std::int32_t code) {
  switch (code) {
  case 1:
    return "I";
  case 2:
    return "Q";
  case 3:
    return "U";
  case 4:
    return "V";
  case -1:
    return "RR";
  case -2:
    return "LL";
  case -3:
    return "RL";
  case -4:
    return "LR";
  case -5:
    return "XX";
  case -6:
    return "YY";
  case -7:
    return "XY";
  case -8:
    return "YX";
  default:
    return {};
  }
}

void geodetic_to_ecef(double latitude_degrees, double longitude_degrees, double altitude_metres, double& x, double& y,
                      double& z) {
  const double latitude = latitude_degrees * M_PI / 180.0;
  const double longitude = longitude_degrees * M_PI / 180.0;
  const double sin_latitude = std::sin(latitude);
  const double cos_latitude = std::cos(latitude);
  const double prime_vertical = k_wgs84_a / std::sqrt(1.0 - k_wgs84_e2 * sin_latitude * sin_latitude);

  x = (prime_vertical + altitude_metres) * cos_latitude * std::cos(longitude);
  y = (prime_vertical + altitude_metres) * cos_latitude * std::sin(longitude);
  z = (prime_vertical * (1.0 - k_wgs84_e2) + altitude_metres) * sin_latitude;
}

void ecef_to_geodetic(double x, double y, double z, double& latitude_degrees, double& longitude_degrees,
                      double& altitude_metres) {
  const double longitude = std::atan2(y, x);
  const double p = std::sqrt(x * x + y * y);

  if (p < 1.0e-12) {
    // On the polar axis the longitude is undefined; pick zero.
    longitude_degrees = 0.0;
    latitude_degrees = z >= 0.0 ? 90.0 : -90.0;
    altitude_metres = std::abs(z) - k_wgs84_a * std::sqrt(1.0 - k_wgs84_e2);
    return;
  }

  // Bowring's iteration converges in a handful of steps for terrestrial sites.
  double latitude = std::atan2(z, p * (1.0 - k_wgs84_e2));
  double prime_vertical = k_wgs84_a;
  for (std::int32_t iteration = 0; iteration < 8; ++iteration) {
    const double sin_latitude = std::sin(latitude);
    prime_vertical = k_wgs84_a / std::sqrt(1.0 - k_wgs84_e2 * sin_latitude * sin_latitude);
    const double altitude = p / std::cos(latitude) - prime_vertical;
    latitude = std::atan2(z, p * (1.0 - k_wgs84_e2 * prime_vertical / (prime_vertical + altitude)));
  }

  const double sin_latitude = std::sin(latitude);
  prime_vertical = k_wgs84_a / std::sqrt(1.0 - k_wgs84_e2 * sin_latitude * sin_latitude);
  latitude_degrees = latitude * 180.0 / M_PI;
  longitude_degrees = longitude * 180.0 / M_PI;
  altitude_metres = p / std::cos(latitude) - prime_vertical;
}

} // namespace rastro::uvh5
