# ESPHome Magnus HAWKi BLE Component

ESPHome external component for the **Magnus HAWKi** radar oil tank level monitor. Reads oil level via BLE from an ESP32 and exposes it to Home Assistant.

## Fork differences from upstream

This fork is based on [denislooby/esphome-magnus-hawki](https://github.com/denislooby/esphome-magnus-hawki). As of this writing, upstream `main` still uses the original linear level calculation and connected reads only. This fork adds the following:

### Included from upstream PR #2 (not yet merged upstream)

From [PR #2 by Huckcity](https://github.com/denislooby/esphome-magnus-hawki/pull/2) — advertisement decoding and a connection fix:

- **Passive readings from BLE advertisements.** The HAWKi broadcasts its latest reading (timestamp, distance, battery %, firmware version) in manufacturer data. The component decodes these without connecting, so readings arrive hourly at no cost to the HAWKi battery and without blocking the Magnus app.
- **`battery_level` sensor.** Battery % decoded from advertisements — the value the Magnus app shows. The temporary `1930`/`1967` battery-candidate reads are removed.
- **Fix: drop unrequested connections.** `BLEClient::setup()` re-enables the client after this component's `setup()`, so with `auto_connect` it connected at boot on its own — and with `update_interval: never` it stayed connected indefinitely. The component now tracks requested connections and drops any it didn't ask for.

### Fork-only: configurable tank geometry

Upstream calculates level as depth ÷ height (linear), which is wrong for a horizontal cylinder by up to ~5.8 percentage points. This fork replaces it with shape-based volume calculation:

- **`tank_shape`**: `horizontal_cylinder` (circular-segment area, heel-aware), `vertical_cylinder`, `rectangular`, or `linear` (legacy depth-only, still supported for existing configs).
- **Configurable dimensions**: `tank_diameter`, `tank_length`, `tank_width`, `tank_depth`, `tank_ends` (`flat` / `dished`) and `end_depth` (spherical-cap height for dished ends). `level` is % of *usable* capacity (surface at the outflow pipe = 0%, at the tank top = 100%); oil below the outflow pipe is never counted.
- **New `volume` sensor** (litres above the outflow pipe), in addition to `distance` and `level`.
- **Fix: `offset` double-count.** Depth above the outflow is `tank_height - distance`; the old formula added `offset` back, overstating depth whenever `offset != 0`.
- **Pure, unit-tested maths** in `components/magnus_hawki/tank_math.h` (no ESPHome dependencies), with tests in `tests/tank_math_test.cpp`.
- Shape-specific config validation in `__init__.py` (e.g. a cylinder without a diameter is rejected at `esphome config` time).

See [Tank Calibration](#tank-calibration) below for the formulas.

## What is the Magnus HAWKi?

The [Magnus HAWKi](https://magnusmonitors.com/) is a battery-powered radar sensor that measures oil tank levels through plastic without drilling. It uses an Acconeer pulsed coherent radar on a Nordic nRF52840 chip, communicating via BLE only (no WiFi/cloud on consumer version).

## Hardware Requirements

- **ESP32** board (any variant with BLE support)
- ESP32 must be within BLE range of the HAWKi sensor (~10m through walls)
- The HAWKi sensor installed on your oil tank

## Installation

Add to your ESPHome YAML:

```yaml
external_components:
  - source: github://andrew-downey/esphome-magnus-hawki
    components: [magnus_hawki]
```

## Configuration

### Full Example

```yaml
esp32_ble_tracker:

ble_client:
  - mac_address: "XX:XX:XX:XX:XX:XX"
    id: hawki_ble

magnus_hawki:
  ble_client_id: hawki_ble
  tank_shape: horizontal_cylinder
  tank_diameter: 1040      # mm - inner diameter
  tank_length: 2000        # mm - inner length (needed for the volume sensor)
  tank_height: 1040        # mm - distance from sensor to outflow pipe
  offset: 0                # mm - distance from sensor to tank top (0 if flush)
  update_interval: 14400s

sensor:
  - platform: magnus_hawki
    distance:
      name: "Oil Tank Distance"
    level:
      name: "Oil Tank Level"
    battery_level:
      name: "Oil Tank Battery"
    volume:
      name: "Oil Tank Volume"

text_sensor:
  - platform: magnus_hawki
    last_read:
      name: "Oil Tank Last Read"

button:
  - platform: magnus_hawki
    measure:
      name: "Oil Tank Measure Now"
    read_cache:
      name: "Oil Tank Read Cache"
```

### Configuration Variables

**Hub (`magnus_hawki`)**

| Variable | Required | Default | Description |
|---|---|---|---|
| `ble_client_id` | Yes | - | ID of the `ble_client` connected to your HAWKi |
| `tank_shape` | No | inferred | `horizontal_cylinder`, `vertical_cylinder`, `rectangular`, or `linear` (legacy depth-only). Inferred as `horizontal_cylinder` when `tank_diameter` is set, otherwise `linear` |
| `tank_diameter` | Shape-dependent | - | Inner diameter in mm (cylinders; required) |
| `tank_length` | No | - | Inner length in mm along the axis (horizontal cylinder; required for the volume sensor and for dished ends) |
| `tank_width` / `tank_depth` | Shape-dependent | - | Inner footprint dimensions in mm (`rectangular`; both required) |
| `tank_ends` | No | `flat` | `flat` or `dished` (horizontal cylinder only) |
| `end_depth` | Dished only | - | Spherical-cap height of each dished end in mm (required when `tank_ends: dished`) |
| `tank_height` | Shape-dependent | - | Distance from sensor to outflow pipe in mm. Required for `vertical_cylinder`, `rectangular`, and `linear`; for a horizontal cylinder, omit to assume the outflow is at the tank bottom |
| `offset` | No | `0` | Distance from sensor to tank top in mm (0 if flush-mounted) |
| `update_interval` | No | `14400s` | How often to connect and read cached data (4 hours). Advertisements already deliver each hourly reading, so this can be long or `never` |

**Sensor Platform**

| Sensor | Unit | Description |
|---|---|---|
| `distance` | mm | Raw distance from radar sensor to oil surface |
| `level` | % | Oil level as % of usable capacity (surface at the outflow pipe = 0%, at the tank top = 100%) |
| `volume` | L | Usable volume above the outflow pipe (requires dimensions sufficient for litres) |
| `battery_level` | % | HAWKi battery, decoded from advertisements (the value the Magnus app shows) |

**Text Sensor Platform**

| Sensor | Description |
|---|---|
| `last_read` | Time the ESP32 last got a reading (`YYYY-MM-DD HH:MM:SS`, ESP32 local time). Needs a `time:` source, shows `unknown` until time is synced |

**Button Platform**

| Button | Description |
|---|---|
| `measure` | Trigger a fresh radar measurement (uses more battery) |
| `read_cache` | Read the cached measurement now, without waiting for `update_interval` |

## Finding Your Device MAC Address

The Magnus HAWKi advertises as `Magnus-{ID}-{suffix}`. To find the MAC address:

1. Use the ESPHome BLE tracker in scan mode:
   ```yaml
   esp32_ble_tracker:
     scan_parameters:
       active: true
   ```
2. Check the ESPHome logs for a device starting with `Magnus-`
3. Or use nRF Connect app on your phone to scan for nearby BLE devices

## Tank Calibration

These match the values you set during Magnus app setup:

- **`offset`**: Distance from the sensor to the top of the tank (in mm). Set to `0` if the sensor is flush-mounted at the tank top.
- **`tank_height`**: Distance from the sensor down to the outflow pipe (in mm). This is the usable oil depth — the distance the oil can fill from outflow pipe up to the tank top. For a horizontal cylinder, omit it to assume the outflow is at the tank bottom. Oil below the outflow pipe (the heel) is never counted in `level` or `volume`.
- **`tank_diameter` / `tank_length`**: Inner diameter and length of a horizontal cylinder (mm). `level` uses the circular-segment area; `volume` additionally needs `tank_length`. Set `tank_ends: dished` plus `end_depth` (spherical-cap height of each end) for dished ends.
- **`vertical_cylinder`**: `tank_diameter` + `tank_height` (level is linear; volume is area × depth above the outflow).
- **`rectangular`**: `tank_width` + `tank_depth` (footprint) + `tank_height`.
- **`linear`** (or `tank_height` alone, for existing configs): legacy depth-only percentage.

The level percentage is the **volume above the outflow pipe as a percentage of usable capacity** (100% = surface at the tank top). For a horizontal cylinder, with depth `h` from the tank bottom and radius `r`:

```
A(h)     = r²·acos((r−h)/r) − (r−h)·√(2rh − h²)
level_%  = (A(h) − A(heel)) / (π·r² − A(heel)) × 100
volume   = (A(h) − A(heel)) × length
```

For example, with diameter 1040 mm and `offset: 0`, a distance reading of 95 mm (depth 945 mm) gives **95.4%** — not the 90.9% the old linear formula reported.

## How It Works

The component gets readings in three ways, all designed to preserve the HAWKi's CR123A battery.

**Advertisements (passive, no connection):**
The HAWKi measures hourly and broadcasts the latest reading in its BLE advertisements, along with its battery level. The component decodes every advertisement it hears: battery is published when it changes, and distance/level/`last_read` are published whenever the advertised reading time changes. This costs the HAWKi nothing extra and never blocks the Magnus app. Format: [Advertisement data](docs/ble-protocol.md#advertisement-data).

For the two connection modes below, the BLE client stays disabled between operations and only connects when it needs a reading.

**Cached read (every `update_interval`, or the `read_cache` button):**
1. **Connect** to the HAWKi via `ble_client`
2. **Read** characteristic `1962` for the cached measurement, e.g. `00095 001 304 0` (first field = distance in mm)
3. **Disconnect** immediately (~3 seconds total). The radar is not powered on.

**Fresh measurement (the `measure` button):**
1. **Connect** and subscribe to `1969` (debug log, required for the radar to power on)
2. **Subscribe** to `2014` (result), then `1960` (subscribing to `1960` starts the measurement)
3. The device runs through states `01` -> `02` -> `05` (~6 seconds)
4. **Receive** the result on `2014` as ASCII, e.g. `distance_mid  95/0`
5. **Disconnect**

After any of these paths, the component publishes the distance and level, and sets `last_read` to the ESP32's current time.

**Reliability:**
- If the connection fails, the component retries up to 3 times, 30 seconds apart
- A 5-minute watchdog forces a disconnect if an operation hangs

The component disconnects after each operation so the Magnus app can connect normally. No authentication or bonding is required.

## Troubleshooting

**Device not connecting:**
- Verify the MAC address is correct
- Ensure the ESP32 is within BLE range (check RSSI > -80 dBm)
- The HAWKi only allows one BLE connection at a time - close the Magnus app first

**No distance readings:**
- Check ESPHome logs for "Trigger characteristic (1960) not found" or similar
- The device may need a fresh battery (CR123A)
- Try power-cycling the HAWKi (remove and reinsert battery)

**Level shows 0% or 100% incorrectly:**
- Verify `tank_height` matches your actual tank configuration
- Distance increases as oil level drops (sensor is at the top)

**Stale readings:**
- Advertisements bring a new reading about once an hour, which is how often the HAWKi measures
- The default `update_interval` of 4 hours also connects to read the cache. Each connection makes the HAWKi measure repeatedly for a few minutes, so shorter intervals cost battery. With advertisements working, `update_interval: never` avoids connections entirely

**Distance shows 99999:**
- This means the radar detected no target (empty tank or sensor not aimed correctly)
- The component will log a warning and skip publishing to avoid bogus HA values
- Check sensor alignment and battery level

## BLE Protocol Reference

| Characteristic | Service | Type | Description |
|---|---|---|---|
| `1960` | `00001923-...` | Notify | Measurement trigger (01->02->05) |
| `2014` | `00002010-...` | Notify | Result: `distance_mid  {mm}/{status}` |
| `1993` | `00001923-...` | Read | Device timestamp: `DD.MM.YYYY HH:MM:SS` (not used by the component) |
| `1962` | `00001923-...` | Read | Cached measurement: `{dist} {n} {ref} {status}` |
| `1969` | `00001923-...` | Notify | Debug log stream (must subscribe for radar to run) |
| `1991` | `00001923-...` | Read | Probably tank dimensions in mm (unconfirmed) |
| Advertisement | manufacturer data | Broadcast | Latest reading time, distance, battery % and firmware ([format](docs/ble-protocol.md#advertisement-data)) |

For the complete BLE characteristic map, see [docs/ble-protocol.md](docs/ble-protocol.md).

## License

MIT License - see [LICENSE](LICENSE).

## Credits

BLE protocol reverse-engineered using nRF Connect on iOS. No authentication is required to communicate with the device.
