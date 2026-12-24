#include <cassert>
#include <cmath>
#include <iostream>
#include "tank_math.h"

using namespace esphome::magnus_hawki;

static bool near(float a, float b, float tol = 0.15f) { return std::fabs(a - b) <= tol; }

int main() {
  // Horizontal cylinder, flat ends, no heel: D=1040, L=2000.
  TankGeometry g;
  g.shape = TankShape::HORIZONTAL_CYLINDER;
  g.diameter = 1040;
  g.length = 2000;

  // Half depth (distance 520) must be exactly 50% and half of pi*520^2*2000.
  auto half = calculate_tank_reading(520, g);
  assert(half.valid && half.has_volume);
  assert(near(half.level_percent, 50.0f, 0.01f));
  assert(near(half.volume_litres, 849.5f, 1.0f));

  // Quarter depth (distance 780): segment area = 19.6% of circle.
  auto quarter = calculate_tank_reading(780, g);
  assert(near(quarter.level_percent, 19.6f, 0.15f));
  assert(near(quarter.volume_litres, 333.0f, 2.0f));

  // README example: distance 95 -> depth 945 = 90.9% linear, ~95.4% true.
  auto ex = calculate_tank_reading(95, g);
  assert(near(ex.level_percent, 95.4f, 0.15f));
  assert(ex.level_percent > 90.9f);

  // Empty / full clamps.
  assert(near(calculate_tank_reading(1040, g).level_percent, 0.0f));
  assert(near(calculate_tank_reading(0, g).level_percent, 100.0f));
  assert(near(calculate_tank_reading(2000, g).level_percent, 0.0f));  // below outflow

  // Flat ends: level % must not depend on length.
  TankGeometry short_tank = g;
  short_tank.length = 500;
  assert(near(calculate_tank_reading(780, short_tank).level_percent, quarter.level_percent, 0.001f));

  // Heel: outflow 100 mm above the bottom (tank_height 940, offset 0).
  // Surface at the outflow -> 0%; surface at top -> 100%; surface 100 mm
  // above outflow (depth 200 from bottom) -> segment(200) relative.
  TankGeometry heel = g;
  heel.tank_height = 940;
  assert(near(calculate_tank_reading(940, heel).level_percent, 0.0f));
  assert(near(calculate_tank_reading(0, heel).level_percent, 100.0f));
  assert(calculate_tank_reading(840, heel).volume_litres < 200.0f);  // shallow sliver
  assert(near(calculate_tank_reading(840, heel).level_percent, 9.0f, 0.15f));

  // Offset: sensor 50 mm above the top. distance 95+50=145 is the same
  // physical surface as distance 95 with offset 0.
  TankGeometry off = g;
  off.offset = 50;
  assert(near(calculate_tank_reading(145, off).level_percent, ex.level_percent, 0.001f));

  // Vertical cylinder: linear, with litres.
  TankGeometry v;
  v.shape = TankShape::VERTICAL_CYLINDER;
  v.diameter = 1000;
  v.tank_height = 2000;
  auto vv = calculate_tank_reading(500, v);
  assert(vv.valid && vv.has_volume);
  assert(near(vv.level_percent, 75.0f, 0.01f));
  assert(near(vv.volume_litres, 1178.1f, 1.0f));  // pi*500^2*1500 / 1e6

  // Rectangular: 1000 x 500 footprint, usable height 2000.
  TankGeometry r;
  r.shape = TankShape::RECTANGULAR;
  r.width = 1000;
  r.depth = 500;
  r.tank_height = 2000;
  auto rr = calculate_tank_reading(500, r);
  assert(near(rr.level_percent, 75.0f, 0.01f));
  assert(near(rr.volume_litres, 750.0f, 0.01f));

  // Legacy linear: tank_height only, offset must not inflate depth.
  TankGeometry lin;
  lin.shape = TankShape::LINEAR;
  lin.tank_height = 1040;
  lin.offset = 50;
  assert(near(calculate_tank_reading(95, lin).level_percent, 945.0f / 990.0f * 100.0f, 0.01f));

  // Unconfigured geometry is invalid.
  TankGeometry none;
  assert(!calculate_tank_reading(100, none).valid);

  // Dished ends: more volume than the flat core of the same length, level
  // monotonic in depth, full tank > flat full tank of same overall length.
  TankGeometry d = g;
  d.dished = true;
  d.end_depth = 260;  // D/4
  auto d_half = calculate_tank_reading(520, d);
  auto d_quarter = calculate_tank_reading(780, d);
  auto d_full = calculate_tank_reading(0, d);
  assert(d_half.valid && d_half.has_volume);
  // Half depth is >50% with dished ends: small end cross-sections fill
  // disproportionately (unlike flat ends, where it is exactly 50%).
  assert(d_half.level_percent > 50.0f && d_half.level_percent < 55.0f);
  assert(d_quarter.volume_litres < d_half.volume_litres);
  assert(d_half.volume_litres < d_full.volume_litres);
  assert(d_full.volume_litres < 1699.0f);  // total length includes the caps, so core is shorter than flat
  assert(near(calculate_tank_reading(1040, d).level_percent, 0.0f));

  std::cout << "all tank_math tests passed\n"
            << "flat D1040x2000: half=" << half.volume_litres << " L, quarter=" << quarter.volume_litres
            << " L, distance95=" << ex.level_percent << "%\n"
            << "dished end_depth=260: half=" << d_half.volume_litres << " L, full=" << d_full.volume_litres
            << " L\n";
  return 0;
}
