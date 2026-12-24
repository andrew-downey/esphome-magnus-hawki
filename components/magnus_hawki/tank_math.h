#pragma once

// Pure tank-geometry maths. No ESPHome dependencies, so it can be
// unit-tested standalone (see tests/tank_math_test.cpp).
//
// Conventions (all lengths in mm, distances measured from the sensor):
//   offset      sensor -> tank top
//   tank_height sensor -> outflow pipe (legacy config key). 0 = unset.
//   diameter    inner diameter (cylinders)
//   length      inner length along the axis (horizontal cylinder, for litres)
//   width/depth inner footprint (rectangular only)
//   end_depth   spherical-cap height of each end (horizontal, dished only)
//
// "Full" (100%) means the oil surface at the tank top. "Empty" (0%) means
// the surface at the outflow pipe. Oil below the outflow pipe (the heel)
// is never counted in level % or volume.

#include <algorithm>
#include <cmath>

namespace esphome {
namespace magnus_hawki {

enum class TankShape {
  LINEAR,              // Legacy: level % is linear in depth (no diameter given)
  HORIZONTAL_CYLINDER,
  VERTICAL_CYLINDER,
  RECTANGULAR,
};

struct TankGeometry {
  TankShape shape{TankShape::LINEAR};
  float diameter{0};
  float length{0};
  float width{0};
  float depth{0};
  bool dished{false};
  float end_depth{0};
  float tank_height{0};
  float offset{0};
};

struct TankReading {
  bool valid{false};        // false if the geometry cannot produce a level
  float level_percent{0};   // % of usable capacity (above the outflow pipe)
  bool has_volume{false};   // false if litres cannot be computed
  float volume_litres{0};   // usable volume above the outflow pipe
};

namespace tank_math_detail {

// Cross-sectional area filled to depth h (0..2r) in a circle of radius r.
inline float circle_segment_area(float r, float h) {
  if (h <= 0.0f) return 0.0f;
  if (h >= 2.0f * r) return 3.14159265358979323846f * r * r;
  float d = r - h;
  float chord = std::sqrt(std::max(0.0f, 2.0f * r * h - h * h));
  return r * r * std::acos(std::max(-1.0f, std::min(1.0f, d / r))) - d * chord;
}

// Volume (mm^3) below depth h in a horizontal cylinder of diameter D and
// total length L, with optional dished (spherical-cap) ends.
inline float horizontal_cylinder_volume_at_depth(float h, float diameter, float length, bool dished,
                                                 float end_depth) {
  if (h <= 0.0f || diameter <= 0.0f || length <= 0.0f) return 0.0f;
  if (h >= diameter) {
    float total = 3.14159265358979323846f * (diameter / 2.0f) * (diameter / 2.0f) * length;
    if (!dished || end_depth <= 0.0f) return total;
    // Full dished tank: cylindrical core + two full caps.
    float core = 3.14159265358979323846f * (diameter / 2.0f) * (diameter / 2.0f) *
                 (length - 2.0f * end_depth);
    float cap = 3.14159265358979323846f * end_depth *
                (3.0f * (diameter / 2.0f) * (diameter / 2.0f) + end_depth * end_depth) / 6.0f;
    return core + 2.0f * cap;
  }
  if (!dished || end_depth <= 0.0f || 2.0f * end_depth >= length) {
    return circle_segment_area(diameter / 2.0f, h) * length;
  }
  // Cylindrical core plus two caps. A cap is a spherical surface; at axial
  // position x beyond the end plane its cross-section radius is
  // rho(x) = sqrt(Rs^2 - (Rs - c + x)^2), where c = end_depth. Integrate
  // the segment area over x with Simpson's rule (16 intervals).
  float r = diameter / 2.0f;
  float c = end_depth;
  float rs = (r * r + c * c) / (2.0f * c);
  float core = circle_segment_area(r, h) * (length - 2.0f * c);
  auto cap_area_at = [&](float x) {
    float rho2 = rs * rs - (rs - c + x) * (rs - c + x);
    if (rho2 <= 0.0f) return 0.0f;
    return circle_segment_area(std::sqrt(rho2), h);
  };
  const int n = 16;
  float dx = c / n;
  float integral = cap_area_at(0.0f) + cap_area_at(c);
  for (int i = 1; i < n; ++i) {
    integral += (i % 2 == 0 ? 2.0f : 4.0f) * cap_area_at(i * dx);
  }
  integral *= dx / 3.0f;
  return core + 2.0f * integral;
}

inline float clamp_depth(float value, float low, float high) {
  return std::max(low, std::min(high, value));
}

}  // namespace tank_math_detail

inline TankReading calculate_tank_reading(float distance_mm, const TankGeometry &geometry) {
  TankReading reading;
  if (distance_mm < 0.0f) return reading;

  float surface_below_top = distance_mm - geometry.offset;

  switch (geometry.shape) {
    case TankShape::VERTICAL_CYLINDER: {
      if (geometry.diameter <= 0.0f || geometry.tank_height <= 0.0f) return reading;
      float usable = geometry.tank_height - geometry.offset;
      if (usable <= 0.0f) return reading;
      float depth_above_outflow = tank_math_detail::clamp_depth(geometry.tank_height - distance_mm, 0.0f, usable);
      reading.valid = true;
      reading.level_percent = depth_above_outflow / usable * 100.0f;
      reading.has_volume = true;
      reading.volume_litres = 3.14159265358979323846f * (geometry.diameter / 2.0f) *
                              (geometry.diameter / 2.0f) * depth_above_outflow / 1.0e6f;
      return reading;
    }
    case TankShape::RECTANGULAR: {
      if (geometry.width <= 0.0f || geometry.depth <= 0.0f || geometry.tank_height <= 0.0f) return reading;
      float usable = geometry.tank_height - geometry.offset;
      if (usable <= 0.0f) return reading;
      float depth_above_outflow = tank_math_detail::clamp_depth(geometry.tank_height - distance_mm, 0.0f, usable);
      reading.valid = true;
      reading.level_percent = depth_above_outflow / usable * 100.0f;
      reading.has_volume = true;
      reading.volume_litres = geometry.width * geometry.depth * depth_above_outflow / 1.0e6f;
      return reading;
    }
    case TankShape::HORIZONTAL_CYLINDER: {
      if (geometry.diameter <= 0.0f) return reading;  // fall back: invalid, caller keeps legacy path off
      float diameter = geometry.diameter;
      // Top-to-outflow distance. Unset tank_height means the outflow is at
      // the tank bottom (no heel).
      float top_to_outflow = geometry.tank_height > 0.0f
                                 ? tank_math_detail::clamp_depth(geometry.tank_height - geometry.offset, 0.0f, diameter)
                                 : diameter;
      float heel = diameter - top_to_outflow;
      float depth_from_bottom = tank_math_detail::clamp_depth(diameter - surface_below_top, 0.0f, diameter);
      reading.valid = true;
      if (geometry.length > 0.0f) {
        float filled = tank_math_detail::horizontal_cylinder_volume_at_depth(
            depth_from_bottom, diameter, geometry.length, geometry.dished, geometry.end_depth);
        float heel_volume = tank_math_detail::horizontal_cylinder_volume_at_depth(
            heel, diameter, geometry.length, geometry.dished, geometry.end_depth);
        float capacity = tank_math_detail::horizontal_cylinder_volume_at_depth(
            diameter, diameter, geometry.length, geometry.dished, geometry.end_depth) - heel_volume;
        if (capacity > 0.0f) {
          reading.level_percent = tank_math_detail::clamp_depth(
              std::max(0.0f, filled - heel_volume) / capacity * 100.0f, 0.0f, 100.0f);
          reading.has_volume = true;
          reading.volume_litres = std::max(0.0f, filled - heel_volume) / 1.0e6f;
        }
      } else if (!geometry.dished) {
        // Length cancels for flat ends: % from segment areas alone.
        float area = tank_math_detail::circle_segment_area(diameter / 2.0f, depth_from_bottom);
        float heel_area = tank_math_detail::circle_segment_area(diameter / 2.0f, heel);
        float capacity = 3.14159265358979323846f * (diameter / 2.0f) * (diameter / 2.0f) - heel_area;
        if (capacity > 0.0f) {
          reading.level_percent = tank_math_detail::clamp_depth(
              std::max(0.0f, area - heel_area) / capacity * 100.0f, 0.0f, 100.0f);
        }
      }
      // Dished ends without a length: % depends on length, so leave 0.
      return reading;
    }
    case TankShape::LINEAR:
    default: {
      if (geometry.tank_height <= 0.0f) return reading;
      float usable = geometry.tank_height - geometry.offset;
      if (usable <= 0.0f) return reading;
      // Depth above the outflow is tank_height - distance; the offset
      // cancels (it is already inside tank_height). The old code added
      // offset back, overstating depth whenever offset != 0.
      float depth_above_outflow = tank_math_detail::clamp_depth(geometry.tank_height - distance_mm, 0.0f, usable);
      reading.valid = true;
      reading.level_percent = depth_above_outflow / usable * 100.0f;
      return reading;
    }
  }
}

}  // namespace magnus_hawki
}  // namespace esphome
