# Gnsshat Library

| Branch | Debian | Pi 4 | Pi 5 |
|--------|--------|------|------|
| `master` | [![Debian CI](https://img.shields.io/github/actions/workflow/status/jimmypaputto/gnssHat/generic-ci.yml?branch=master&event=push&label=Debian%20CI&logo=debian)](https://github.com/jimmypaputto/gnssHat/actions/workflows/generic-ci.yml) | [![Pi 4 CI](https://img.shields.io/github/actions/workflow/status/jimmypaputto/gnssHat/pi4-ci.yml?branch=master&event=push&label=Pi%204%20CI&logo=raspberrypi)](https://github.com/jimmypaputto/gnssHat/actions/workflows/pi4-ci.yml) | [![Pi 5 CI](https://img.shields.io/github/actions/workflow/status/jimmypaputto/gnssHat/pi5-ci.yml?branch=master&event=push&label=Pi%205%20CI&logo=raspberrypi)](https://github.com/jimmypaputto/gnssHat/actions/workflows/pi5-ci.yml) |
| `develop` | [![Debian CI](https://img.shields.io/github/actions/workflow/status/jimmypaputto/gnssHat/generic-ci.yml?branch=develop&event=push&label=Debian%20CI&logo=debian)](https://github.com/jimmypaputto/gnssHat/actions/workflows/generic-ci.yml) | [![Pi 4 CI](https://img.shields.io/github/actions/workflow/status/jimmypaputto/gnssHat/pi4-ci.yml?branch=develop&event=push&label=Pi%204%20CI&logo=raspberrypi)](https://github.com/jimmypaputto/gnssHat/actions/workflows/pi4-ci.yml) | [![Pi 5 CI](https://img.shields.io/github/actions/workflow/status/jimmypaputto/gnssHat/pi5-ci.yml?branch=develop&event=push&label=Pi%205%20CI&logo=raspberrypi)](https://github.com/jimmypaputto/gnssHat/actions/workflows/pi5-ci.yml) |

Driver library for Jimmy Paputto GNSS HATs on Raspberry Pi. Handles the full u-blox UBX protocol and provides a high-level API in C++, C and Python. Buy our HATs at [jimmypaputto.com](https://jimmypaputto.com) - if you have custom u-blox hardware, most of the code will still be useful.

## Web Application

![GNSS web application](res/apka-webowa-C-teaser.gif)

The library ships with a ready-to-run **real-time web dashboard** (Flask + Socket.IO). Run it on the Raspberry Pi and open it from any device on your network - phone, laptop, tablet - no extra software needed:

- **Relative map & altitude tape** - centimeter-grade position and altitude offsets from a reference point, with grid down to 1 cm on RTK fixed.
- **Terrain map** - live position on OpenStreetMap.
- **Sky view** - polar satellite plot color-coded by constellation (GPS, Galileo, GLONASS, BeiDou, SBAS, QZSS) plus a tracked-satellite table.
- **RF analyzer** - live spectrum (MON-SPAN) with jamming, AGC and noise indicators (MON-RF).
- **Navigation panel & config editor** - full fix data and live module reconfiguration straight from the browser.
- **Three data sources** - the GnssHat library directly (SPI, UART or USB), a serial NMEA port, or ROS 2 topics.

> **More info:** see the [visualization README](examples/visualization/README.md) for setup, operating modes and a full feature list.

## Supported Hardware

The library auto-detects the HAT variant via `/proc/device-tree/hat/product`.

| HAT | u-blox Module | Interface | USB | RTK | Time Base | Time Mark | Geofencing |
|-----|---------------|-----------|-----|-----|-----------|-----------|------------|
| L1 GNSS HAT | NEO-M9N | SPI | Yes | -- | -- | -- | Up to 4 zones |
| L1/L5 GNSS TIME HAT | NEO-F10T | UART | -- | -- | Survey-In / Fixed Position | External EXTINT input | -- |
| L1/L5 GNSS RTK HAT | NEO-F9P | SPI + UART | Yes | Base & Rover | -- | -- | Up to 4 zones |

### USB-attached receivers

When no HAT is on the header, `IGnssHat::create()` looks for a NEO-M9N or
NEO-F9P on USB and uses it with the same API, RTK base and rover included. The
model is read from UBX-MON-VER. With two or more u-blox receivers on USB
`create()` stops with a fatal error, because it cannot tell which one to use.

| Feature | Over USB |
|---------|----------|
| Navigation, RTK, geofencing, gpsd forwarding | Yes |
| Timepulse interrupt (`timepulse()`) | No, it needs GPIO 5 of the HAT header |
| Hot and cold start | Yes, as a GNSS-only `UBX-CFG-RST`; the saved configuration is reloaded |

Unplugging the receiver ends the process. USB needs no root, only the `dialout`
group. `gnsshat-probe --usb` lists the receivers on USB with their model.

### Leo Rover: running with ROS 2

On a Leo Rover the receiver sits on USB. The released
[ros2-jp-gnss](https://github.com/jimmypaputto/ros2-jp-gnss) image does not
have USB support yet, so build the image on the rover's Raspberry Pi against
this branch.

1. Install Docker: [Install Docker Engine on Debian](https://docs.docker.com/engine/install/debian/).
2. Clone both repositories into the same directory:

   ```bash
   git clone -b feature/usb-leo-rover https://github.com/jimmypaputto/gnsshat.git
   git clone https://github.com/jimmypaputto/ros2-jp-gnss.git
   ```

3. Create the node config:

   ```bash
   cd ros2-jp-gnss/docker
   mkdir config
   cp ../jp_gnss_hat/config/gnss_config.yaml config/
   ```

4. Build the image from the local `gnsshat` and start it:

   ```bash
   sudo docker compose -f compose.yaml -f compose.dev.yaml up -d
   ```

   The first build compiles `gnsshat` and the node and takes a while. On a Pi
   with 1 GB or 2 GB of RAM the build can run out of memory: add a few GB of
   swap before you start.

5. Check that the node found the receiver:

   ```bash
   sudo docker compose logs -f gnss
   ```

   Expected: `Detected HAT: u-blox USB GNSS RTK receiver` and no `FATAL`. Then:

   ```bash
   sudo docker compose exec gnss /entrypoint.sh bash
   ros2 topic hz /gnss/navigation
   ```

   The web visualization runs on `http://<pi>:5000`.

The container uses the host network. To reach the rover's other ROS 2 nodes,
set `ROS_DOMAIN_ID` in `ros2-jp-gnss/docker/.env` to the rover's domain and run
step 4 again. The configuration is in `docker/config/gnss_config.yaml`; after
editing it run `sudo docker compose restart gnss`. To update, run
`git -C gnsshat pull` and step 4 again.

## Installation

### Dependencies

```sh
sudo apt-get install build-essential cmake libgpiod-dev
```

For Python bindings you also need:

```sh
sudo apt-get install python3-dev
```

For CLI tools (`gnsshat-rtk-base`) you also need **toml11** (TOML config parser):

```sh
# If packaged on your distro:
sudo apt-get install libtoml11-dev

# Or install from source:
git clone https://github.com/ToruNiina/toml11.git -b v4.2.0
cd toml11
cmake -B build
sudo cmake --install build
```

### Build & install

```sh
git clone https://github.com/jimmypaputto/gnsshat.git
cd gnsshat
mkdir -p build && cd build
cmake .. -DBUILD_PYTHON=ON -DBUILD_EXAMPLES=ON
make -j$(nproc)
sudo make install
```

> `make -j$(nproc)` builds in parallel using all cores
> If you run low on RAM, lower it (e.g. `make -j2`).

| Flag | Default | Description |
|------|---------|-------------|
| `BUILD_PYTHON` | OFF | Build and install the Python CPython extension module |
| `BUILD_EXAMPLES` | OFF | Build all C and C++ examples. Binaries are symlinked into `examples/bin/` for convenience |
| `BUILD_TOOLS` | OFF | Build CLI tools (`gnsshat-info`, `gnsshat-probe`, `gnsshat-rtk-base`). Requires toml11 |
| `BUILD_TESTS` | OFF | Build unit tests (requires GTest). Run with `ctest`. Tests that need a real HAT are skipped unless `GNSSHAT_HW_TESTS=1` is set |

All flags are optional.

### Using gnsshat from CMake

**Installed library.** `sudo make install` installs a CMake package and a pkg-config file, both named `gnsshat`:

```cmake
find_package(gnsshat CONFIG REQUIRED)
target_link_libraries(app PRIVATE gnsshat::gnsshat)
```

```sh
g++ -std=c++20 app.cpp $(pkg-config --cflags --libs gnsshat)
```

Include the headers as `<jimmypaputto/GnssHat.hpp>` (C++20) or `<jimmypaputto/GnssHat.h>` (C). The package version uses `SameMajorVersion` compatibility: `find_package(gnsshat X.Y CONFIG REQUIRED)` accepts any later release with the same major version.

**Subproject.** With `add_subdirectory()` or `FetchContent`, link the plain `gnsshat` target. gnsshat then disables its install rules, pkg-config file and `uninstall` target. Pin a release tag rather than a branch:

```cmake
include(FetchContent)
FetchContent_Declare(gnsshat
    GIT_REPOSITORY https://github.com/jimmypaputto/gnsshat.git
    GIT_TAG        vX.Y.Z  # a release tag
)
FetchContent_MakeAvailable(gnsshat)

target_link_libraries(app PRIVATE gnsshat)
```

The build tree provides the installed `jimmypaputto/` include layout, so `#include <jimmypaputto/...>` works without installing gnsshat. Releases up to `v1.2.0` do not have this yet: there the headers resolve only with `BUILD_EXAMPLES=ON` or, silently, from a system-wide install.

### Build/First run troubleshooting

```sh
[UART] Failed to open UART device /dev/ttyAMA0
open: No such file or directory
```
It likely means that UART on the rpi is disabled/busy or configured differently, and the process ends there. You might want to enable it for development use via raspi-config if you're using hat that requires it: the TIME HAT always, the RTK HAT only with an RTK configuration.

```sh
src/common/GpioInterruptLine.cpp:162:9: error: ‘gpiod_edge_event_buffer_free’ was not declared in this scope; did you mean ‘gpiod_edge_event_buffer’?
```
The library was compiled for a different libgpiod API (v1 or v2) than the installed `libgpiod-dev`. CMake detects the version on its own (it looks for the v2-only `gpiod_line_settings_new()` and prints `Using libgpiod v1 API` or `Using libgpiod v2 API`), but stores the result in `CMakeCache.txt`. After installing or switching `libgpiod-dev`, delete the build directory and configure again:
```sh
rm -rf build && mkdir build && cd build
cmake .. # plus your -D flags
```
Passing `-DLIBGPIOD_VERSION=1` or `=2` has no effect.

## Quick Start

### C++

```cpp
#include <csignal>
#include <cstdio>
#include <memory>
#include <thread>
#include <jimmypaputto/GnssHat.hpp>

using namespace JimmyPaputto;

// Ctrl+C / SIGTERM call hat.shutdown(), which ends the wait loop in main.
std::thread signalsHandler(IGnssHat& hat)
{
    sigset_t signals;
    sigemptyset(&signals);
    sigaddset(&signals, SIGINT);
    sigaddset(&signals, SIGTERM);

    // Blocks the signals in main; the new thread inherits the mask.
    // Library threads block them on their own.
    pthread_sigmask(SIG_BLOCK, &signals, nullptr);

    return std::thread([&hat, signals] {
        int s;
        sigwait(&signals, &s);
        hat.shutdown();
    });
}

auto main() -> int
{
    std::unique_ptr<IGnssHat> hat(IGnssHat::create());
    hat->softResetUbloxSom_HotStart();

    GnssConfig config {
        .measurementRate_Hz = 1,
        .dynamicModel = EDynamicModel::Stationary,
        .timepulsePinConfig = TimepulsePinConfig {
            .active = true,
            .fixedPulse = { .frequency = 1, .pulseWidth = 0.1f },
            .pulseWhenNoFix = std::nullopt,
            .polarity = ETimepulsePinPolarity::RisingEdgeAtTopOfSecond
        },
        .geofencing = std::nullopt,
        .rtk = std::nullopt,
        .timing = std::nullopt
    };

    if (!hat->start(config))
    {
        printf("Failed to start GNSS\n");
        return -1;
    }

    auto signalsInterrupt = signalsHandler(*hat);

    while (const auto nav = hat->waitAndGetFreshNavigation())
    {
        printf("%.6f, %.6f  alt=%.1fm  sats=%d\n",
            nav->pvt.latitude, nav->pvt.longitude,
            nav->pvt.altitude, nav->pvt.satellitesUsedInFix);
    }

    signalsInterrupt.join();
    return 0;  // the destructor stops and releases everything
}
```

### Python

```python
from jimmypaputto import gnsshat

config = {
    'measurement_rate_hz': 1,
    'dynamic_model': gnsshat.DynamicModel.PORTABLE,
    'timepulse_pin_config': {
        'active': True,
        'fixed_pulse': { 'frequency': 1, 'pulse_width': 0.1 },
        'polarity': gnsshat.TimepulsePolarity.RISING_EDGE
    },
    'geofencing': None
}

try:
    with gnsshat.GnssHat() as hat:
        hat.soft_reset_hot_start()
        if not hat.start(config):
            print("Failed to start GNSS")
            exit(1)

        while (nav := hat.wait_and_get_fresh_navigation()) is not None:
            print(nav)
except KeyboardInterrupt:
    print("Exiting...")
```

### C

```c
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <jimmypaputto/GnssHat.h>

static sigset_t signals;  /* SIGINT and SIGTERM */

/* Ctrl+C / SIGTERM call jp_gnss_hat_shutdown(), which ends the loop in main. */
static void* signals_handler(void* hat)
{
    int received;
    sigwait(&signals, &received);
    jp_gnss_hat_shutdown(hat);
    return NULL;
}

int main(void)
{
    jp_gnss_hat_t* hat = jp_gnss_hat_create();
    jp_gnss_hat_soft_reset_hot_start(hat);

    jp_gnss_gnss_config_t config;
    jp_gnss_gnss_config_init(&config);
    config.measurement_rate_hz = 1;
    config.dynamic_model = JP_GNSS_DYNAMIC_MODEL_STATIONARY;
    config.timepulse_pin_config.active = true;
    config.timepulse_pin_config.fixed_pulse.frequency = 1;
    config.timepulse_pin_config.fixed_pulse.pulse_width = 0.1f;
    config.timepulse_pin_config.polarity = JP_GNSS_TIMEPULSE_POLARITY_RISING_EDGE;

    if (!jp_gnss_hat_start(hat, &config))
    {
        printf("Failed to start GNSS\n");
        jp_gnss_hat_destroy(hat);
        return -1;
    }

    sigemptyset(&signals);
    sigaddset(&signals, SIGINT);
    sigaddset(&signals, SIGTERM);
    /* Blocks the signals in main; the new thread inherits the mask.
     * Library threads block them on their own. */
    pthread_sigmask(SIG_BLOCK, &signals, NULL);
    pthread_t signals_interrupt;
    pthread_create(&signals_interrupt, NULL, signals_handler, hat);

    jp_gnss_navigation_t nav;
    while (jp_gnss_hat_wait_and_get_fresh_navigation(hat, &nav))
    {
        printf("%.6f, %.6f  alt=%.1fm  sats=%d\n",
            nav.pvt.latitude, nav.pvt.longitude,
            nav.pvt.altitude, nav.pvt.satellites_used_in_fix);
    }

    pthread_join(signals_interrupt, NULL);
    jp_gnss_hat_destroy(hat);
    return 0;
}
```

## API Overview

### C++ (IGnssHat)

Include `<jimmypaputto/GnssHat.hpp>`, namespace `JimmyPaputto`.

| Method | Description |
|--------|-------------|
| `IGnssHat::create()` | Factory -- opens the HAT on the header, or the u-blox receiver on USB when there is no HAT; terminates the process when it finds neither, or several on USB |
| `start(config)` | Configure the u-blox module and start data acquisition. Once per instance: a second call returns `false`, so create a new instance to change the configuration |
| `name()` | HAT name (e.g. `"L1 GNSS HAT"`) |
| `waitAndGetFreshNavigation(stop = {})` | Block until new data arrives; `std::nullopt` once the wait is stopped (see below) |
| `navigation()` | Return last known `Navigation` immediately |
| `softResetUbloxSom_HotStart()` | Soft reset (keeps ephemeris/almanac) |
| `hardResetUbloxSom_ColdStart()` | Full cold reset (clears stored data) |
| `rtk()` | RTK interface (`IRtk*`, non-null only on RTK HAT) |
| `enableTimepulse()` / `disableTimepulse()` | Enable/disable timepulse GPIO (pin 5) |
| `timepulse(stop = {})` | Block until next timepulse; `false` when not enabled or stopped |
| `timeMark()` | Return last `TimeMark` or `std::nullopt` (non-blocking) |
| `waitAndGetFreshTimeMark(stop = {})` | Block until new TimeMark event arrives; `std::nullopt` without a time mark input or once stopped |
| `startForwardForGpsd(protocol = EGpsdProtocol::Ubx)` / `stopForwardForGpsd()` | Forwarding to a virtual serial port for gpsd: the receiver's UBX messages on `/dev/jimmypaputto/gnss`, or NMEA on `/dev/jimmypaputto/gnss-nmea` |
| `joinForwardForGpsd()` | Block until forwarding is stopped (`stopForwardForGpsd()`, `shutdown()`, destruction) |
| `getGpsdDevicePath()` | Virtual serial port path (for gpsd config), empty while forwarding is off |
| `waitForEvent(event, timeout)` | Block until the next `EHatEvent` for at most `timeout`; `EWaitResult` says `Ready`, `Timeout` or `Stopped`. For code with work to do between waits; read the data with `navigation()` / `timeMark()` / `rtk()->base()->getCorrections()` |
| `shutdown()` | Stop every wait and gpsd forwarding of this instance for good; thread-safe, not async-signal-safe |

A wait is stopped in three ways, and a loop on it then ends:

- **`shutdown()`** — for the whole program: ends every wait and `joinForwardForGpsd()` of the instance for good, so all loops on it end, and `start()` fails from then on (create a new instance to start again). It releases nothing: join the threads that use the HAT, then delete it. Thread-safe, but not async-signal-safe: call it from a normal thread (e.g. one waiting in `sigwait()`), not from a signal handler.
- **`std::stop_token`** — for worker threads: pass the token of a `std::jthread`, so that destroying or stopping the thread ends its wait. It ends only that wait, so the instance can be used again (e.g. ROS 2 lifecycle deactivate/activate).
- **Destruction** — deleting an `IGnssHat` stops all waits and `joinForwardForGpsd()` and waits until the blocked calls have returned. No thread may start a new call once deletion has begun.

```cpp
std::unique_ptr<IGnssHat> hat(IGnssHat::create());
hat->start(config);
std::jthread worker([&hat](std::stop_token stop) {
    while (const auto nav = hat->waitAndGetFreshNavigation(stop))
        publish(*nav);
});
// declared after `hat`: the worker is stopped and joined first
```

The library never installs signal handlers and never uses signals internally. Its internal threads block all asynchronous signals, so signals are delivered only to application threads. `shutdown()` is thread-safe; call it from a normal thread (e.g. one waiting in `sigwait()`), not from a signal handler. The C and C++ examples show the pattern: `main` blocks SIGINT and SIGTERM before starting any thread, a dedicated thread takes them with `sigwait()` and calls `shutdown()`, and `main` keeps waiting for data until the waits return `std::nullopt` / `false`. In Python none of this is needed: signal handlers run during the waits, so Ctrl+C simply raises `KeyboardInterrupt` (see [python/README.md](python/README.md#ctrlc-and-signals)).

Only one thread may call `joinForwardForGpsd()` at a time on a given instance
(the same rule applies to C and Python). Another thread may stop forwarding or
read its device path while the join is waiting. A join does not request a stop;
repeated joins without restarting forwarding return immediately.

Utility functions in `JimmyPaputto::Utils`: `eFixQuality2string()`, `jammingState2string()`, `utcTimeFromGnss_ISO8601()`, etc.

HAT detection helpers in `JimmyPaputto::Hat`: `detectProduct()` (returns the HAT product name from the device-tree EEPROM without instantiating `IGnssHat`) and `readEepromField(field)` (generic EEPROM field reader).

### C

Include `<jimmypaputto/GnssHat.h>`. All functions are prefixed with `jp_gnss_hat_` (lifecycle/navigation), `jp_gnss_rtk_base_` / `jp_gnss_rtk_rover_` (the C++ `rtk()->base()` / `rtk()->rover()`; `jp_gnss_rtk_has_base()` and `jp_gnss_rtk_has_rover()` tell which one the HAT has) or `jp_gnss_` (config helpers, string converters). See the C example above and the header for the full list.

### Python

`from jimmypaputto import gnsshat`. Config is passed as a plain `dict`. Navigation is returned as nested Python objects with `__repr__`/`__str__`. All enums are available as `IntEnum` (e.g. `gnsshat.DynamicModel.PORTABLE`). See [python/README.md](python/README.md) for the full Python API reference.

## Configuration

`GnssConfig` (C++: struct, Python: dict, C: `jp_gnss_gnss_config_t`) has the following fields:

| Field | Type | Description |
|-------|------|-------------|
| `measurementRate_Hz` | `uint16_t` | GNSS measurement rate, 1--25 Hz. The limit depends on the HAT and the constellations, see [Measurement rate limits](#measurement-rate-limits) |
| `dynamicModel` | `EDynamicModel` | Receiver motion model (Portable, Stationary, Pedestrian, Automotive, Sea, Airborne1G/2G/4G, Wrist, Bike, Mower, Escooter) |
| `timepulsePinConfig` | `TimepulsePinConfig` | Time pulse output on GPIO 5: enable/disable, frequency, pulse width (0.0--0.99), polarity, optional separate pulse config when no fix |
| `geofencing` | `optional` | Up to 4 geofences (lat, lon, radius), confidence level (0--5 sigma), optional PIO pin polarity. **Not supported on TIME HAT** |
| `rtk` | `optional` | RTK mode (Base or Rover). Base supports Survey-In or Fixed Position (ECEF/LLA); its `corrections` picks the RTCM3 set the base sends: `ERtkCorrections::Full` (MSM7, default) or `Tiny` (MSM4). **Only for RTK HAT** |
| `timing` | `optional` | Timing configuration for TIME HAT. Contains `enableTimeMark` (bool, enable UBX-TIM-TM2) and optional `timeBase` (Survey-In or Fixed Position for improved time accuracy). **Only for TIME HAT** |
| `constellations` | `optional` | Satellite systems the receiver uses: `gps`, `galileo`, `beidou`, `glonass`, `qzss`, `sbas` (bools, all `true` by default). Not set: all the systems of the HAT. See [Constellations](#constellations) |

### Constellations

```cpp
// C++ -- without BeiDou and GLONASS
config.constellations = GnssConfig::Constellations {
    .beidou = false,
    .glonass = false
};
```

```c
// C -- jp_gnss_gnss_config_init() leaves every system on
config.has_constellations = true;
config.constellations.beidou = false;
config.constellations.glonass = false;
```

```python
# Python -- a system that is not named stays on
config['constellations'] = {'beidou': False, 'glonass': False}
```

- At least one of GPS, Galileo, BeiDou and GLONASS must be on
- QZSS and SBAS need GPS, so turn them off together with it
- The TIME HAT has no GLONASS: leave `constellations` not set, or set `glonass` to `false`
- An RTK base sends the RTCM messages only of the constellations it uses
- When the choice changes, the receiver restarts its GNSS part: `start()` takes about half a second longer and the fix is lost for a moment

### Measurement rate limits

`start()` rejects a rate above the one in the u-blox data sheet:

| Constellations | L1 HAT (NEO-M9N) | L1/L5 RTK HAT (NEO-F9P) | L1/L5 TIME HAT (NEO-F10T) |
|----------------|------------------|-------------------------|---------------------------|
| All of the HAT | 25 Hz | 7 Hz | 8 Hz |
| GPS + Galileo + BeiDou | 25 Hz | 8 Hz | 8 Hz |
| GPS + Galileo | 25 Hz | 14 Hz | 8 Hz |
| GPS + BeiDou | 25 Hz | 11 Hz (10 Hz with `rtk`) | 8 Hz |
| GPS + GLONASS | 25 Hz | 20 Hz (15 Hz with `rtk`) | -- |
| GPS | 25 Hz | 25 Hz | 10 Hz |

QZSS and SBAS do not change the limit. A combination that is not in the table has the limit of the first row, e.g. Galileo + BeiDou on the RTK HAT: 7 Hz.

## Navigation Data

`Navigation` contains everything the receiver reports:

| Field | Source UBX Message | Contents |
|-------|-------------------|----------|
| `pvt` | UBX-NAV-PVT (+ UBX-NAV-HPPOSLLH on the RTK HAT) | Epoch GPS time of week (`iTOW`), fix quality/status/type, latitude, longitude, altitude (ellipsoid & MSL), velocity north/east/down, speed, heading, accuracy estimates, number of satellites used in the fix, UTC time (with the signed `nano` fraction) & date, age of the last RTK correction (NEO-F9P only) |
| `dop` | UBX-NAV-DOP | Geometric, position, time, vertical, horizontal, northing, easting DOP |
| `satellites` | UBX-NAV-SAT | Per-satellite info (up to 255): constellation, SV ID, C/N0, elevation, azimuth, signal quality, health, used-in-fix flag |
| `rfBlocks` | UBX-MON-RF | Per-RF-band (up to 2): jamming state, antenna status/power, noise, AGC, I/Q imbalance |
| `geofencing` | UBX-NAV-GEOFENCE | Combined and per-fence state (Unknown/Inside/Outside), geofence config readback |

A fresh `Navigation` is reported once the receiver has sent every message of the epoch (it ends each epoch with UBX-NAV-EOE). Until then `navigation()` returns the previous whole epoch, never a mix of two. `rfBlocks` and `rfBlocksSpectrumData` (UBX-MON-RF, UBX-MON-SPAN) are not part of an epoch and appear with the epoch that follows them.

On the RTK HAT, latitude, longitude, both altitudes and the horizontal and vertical accuracy come from UBX-NAV-HPPOSLLH of the same epoch, with a resolution of 1e-9° and 0.1 mm. When that message is missing or marks the position invalid, the UBX-NAV-PVT values (1e-7°, 1 mm) stay. `altitude` and `altitudeMSL` are `double`.

`pvt.date.valid` and `pvt.utc.valid` say that the receiver has a date and a time of day (UBX-NAV-PVT `validDate`, `validTime`). How far to trust them is up to the application: `utc.fullyResolved` is true when no ambiguity of whole seconds is left, and `utc.confirmed` and `date.confirmed` when a second, independent source has confirmed the value. Confirmation can take many minutes or not come at all, and both stay false on a receiver that does not report it (UBX-NAV-PVT `confirmedAvai`). Right after a cold start an unconfirmed date can be wrong.

`pvt.lastCorrectionAge` is the age of the last correction applied, in the ranges u-blox reports (`ECorrectionAge`). Without corrections it is `ECorrectionAge::NotAvailable`.

Full field documentation is in the C++ headers: [`Navigation.hpp`](src/ublox/Navigation.hpp), [`PositionVelocityTime.hpp`](src/ublox/PositionVelocityTime.hpp), [`DilutionOverPrecision.hpp`](src/ublox/DilutionOverPrecision.hpp), [`SatelliteInfo.hpp`](src/ublox/SatelliteInfo.hpp), [`RFBlock.hpp`](src/ublox/RFBlock.hpp), [`Geofencing.hpp`](src/ublox/Geofencing.hpp).

`TimeMark` (UBX-TIM-TM2) is a separate data stream, not part of `Navigation`. Access it via `timeMark()` or `waitAndGetFreshTimeMark()`. See [`TimeMark.hpp`](src/ublox/TimeMark.hpp).

## Features

### RTK (L1/L5 RTK HAT only)

The RTK HAT (NEO-F9P) supports centimeter-level positioning. Access RTK functionality via `hat->rtk()`:

**Base station** - configure Survey-In (auto-determine position) or Fixed Position (known ECEF/LLA coordinates), then retrieve RTCM3 corrections:

```cpp
const IBase* base = hat->rtk()->base();
while (const auto corrections = base->waitAndGetFreshCorrections())  // each epoch
    caster.feed(*corrections);
auto corrections = base->getCorrections();  // newest epoch, no wait
auto frame = base->getRtcm3Frame(1077);     // newest frame of one type
```

`RtkBaseConfig::corrections` decides what the base sends: `ERtkCorrections::Full` (default) enables the MSM7 messages (1077, 1087, 1097, 1127) and `ERtkCorrections::Tiny` the MSM4 messages (1074, 1084, 1094, 1124), each only for the constellations in use, always together with 1005 (base position) and, with GLONASS, 1230. The corrections come as whole epochs: the receiver marks the last MSM message of an epoch (multiple message bit 0), and the epoch is handed out with the 1005 and 1230 frames that arrived with it. `getCorrections()` returns the newest complete epoch; a newer one replaces it, older epochs are not kept. `waitAndGetFreshCorrections(stop = {})` blocks until the next epoch and is stopped like the waits of `IGnssHat` (`std::nullopt`).

**Rover** - inject corrections received from a base station:

```cpp
hat->rtk()->rover()->applyCorrections(corrections);
```

See the RTK examples in `examples/cpp/rtk/` and `examples/python/rtk_base.py` / `rtk_rover.py` for complete base+rover setups including NTRIP client usage.

### Time Base (L1/L5 TIME HAT only)

The TIME HAT (NEO-F10T) supports a time base mode that improves time accuracy by entering a TimeOnlyFix. This works similarly to an RTK base station -- the receiver first determines (or is given) a precise position, then uses that knowledge to focus entirely on time solution.

Two modes are available:

- **Survey-In** - the module auto-determines its position over a configurable observation period and accuracy threshold
- **Fixed Position** - provide known coordinates (ECEF or LLA) directly, skipping the survey phase

```cpp
// C++ Survey-In example
GnssConfig config {
    .measurementRate_Hz = 1,
    .dynamicModel = EDynamicModel::Stationary,
    .timepulsePinConfig = { .active = true, .fixedPulse = { 1, 0.1 },
        .pulseWhenNoFix = std::nullopt,
        .polarity = ETimepulsePinPolarity::RisingEdgeAtTopOfSecond },
    .geofencing = std::nullopt,
    .rtk = std::nullopt,
    .timing = TimingConfig {
        .enableTimeMark = false,
        .timeBase = TimeBaseConfig {
            .mode = BaseConfig::SurveyIn {
                .minimumObservationTime_s = 120,
                .requiredPositionAccuracy_m = 50.0
            }
        }
    }
};
```

See the TimeBase examples in `examples/cpp/time-base/`, `examples/c/time-base/` and `examples/python/time_base.py`.

### TimeMark (L1/L5 TIME HAT only)

Precise event timestamping via the UBX-TIM-TM2 message. The receiver detects rising and falling edges on the HAT's external EXTINT input and timestamps them with nanosecond accuracy using GNSS time. EXTINT is not connected to the Raspberry Pi GPIO: the trigger signal comes from your own hardware.

Enable with `enableTimeMark = true` in config, then read events with `waitAndGetFreshTimeMark()` (blocking) or `timeMark()` (polling).

Each `TimeMark` contains: rising/falling edge TOW (ms + sub-ms ns), week number, event count, accuracy estimate (ns), time base (Receiver/GNSS/UTC), and edge detection flags.

```cpp
// C++ -- enable and read time marks
GnssConfig config {
    .measurementRate_Hz = 1,
    .dynamicModel = EDynamicModel::Stationary,
    .timepulsePinConfig = { .active = true, .fixedPulse = { 1, 0.1 },
        .pulseWhenNoFix = std::nullopt,
        .polarity = ETimepulsePinPolarity::RisingEdgeAtTopOfSecond },
    .geofencing = std::nullopt,
    .rtk = std::nullopt,
    .timing = TimingConfig {
        .enableTimeMark = true,
        .timeBase = std::nullopt
    }
};

hat->start(config);

// Blocks until an edge arrives on the external EXTINT input
if (const auto tm = hat->waitAndGetFreshTimeMark())
    printf("rising TOW: %u ms + %u ns, accuracy: %u ns\n",
        tm->towRising_ms, tm->towSubRising_ns, tm->accuracyEstimate_ns);
```

See the TimeMark examples in `examples/cpp/time-mark/`, `examples/c/time-mark/` and `examples/python/time_mark.py`.

### Geofencing

Configure up to 4 circular geofences (lat, lon, radius). The receiver reports per-fence and combined Inside/Outside/Unknown state. Supports PIO pin output for hardware signaling (drives LED and relay on HAT). Not available on the TIME HAT.

### Timepulse

The u-blox module outputs a configurable pulse signal on GPIO 5. Use `enableTimepulse()` and `timepulse()` to synchronize your application to PPS. **Do not use `enableTimepulse()` when gpsd/pps is managing the same GPIO pin.**

### GPSD Integration

The library can forward the receiver's own UBX messages to a virtual serial port for gpsd, which decodes them with its u-blox driver as if the receiver were wired to it. Call `startForwardForGpsd()` to create `/dev/jimmypaputto/gnss`, then point gpsd at the path returned by `getGpsdDevicePath()` and run it read-only (`gpsd -b`). Every epoch carries UBX-NAV-PVT, -NAV-EOE, -NAV-DOP and, where the HAT outputs them, -NAV-SAT and -NAV-HPPOSLLH; [examples/gpsd-integration](examples/gpsd-integration/README.md#what-gpsd-receives) explains the choice, with sources in gpsd's code. Like a serial port, the TTY belongs to root and the `dialout` group with mode 0660 (0600 where there is no `dialout` group), so gpsd reads it as a member of `dialout`. It is raw 8N1 at 921600 baud and carries data only while a reader has it open, so a reader never starts with a backlog of old epochs. The TIME HAT can also be used directly with gpsd via UART (`/dev/ttyAMA0`).

`startForwardForGpsd(EGpsdProtocol::Nmea)` writes NMEA sentences (GGA, RMC, GSA, GSV, GST, ZDA) built from the navigation data to `/dev/jimmypaputto/gnss-nmea` instead, every epoch, for readers that cannot decode UBX; gpsd gets more from UBX. As in the receiver's own NMEA, GGA and RMC have empty position, altitude, speed and course fields until the fix (GGA quality 0). The time fields stay empty until both `utc.valid` and `date.valid`, because gpsd cannot use a time of day without a date. RMC follows NMEA 4.10, with the positioning mode and the navigational status at the end. One protocol runs at a time.

**USB shortcut (L1 HAT & RTK HAT):** The L1 GNSS HAT and L1/L5 RTK HAT have an exposed USB port connected directly to the u-blox module. Plug a USB cable from the HAT to the Raspberry Pi and the module appears as `/dev/ttyACM0` - gpsd can read it directly without the bridge daemon or the library. This is the simplest way to get gpsd running on these two HATs.

See [`examples/gpsd-integration/`](examples/gpsd-integration/) for a ready-to-use systemd daemon, USB setup, and configuration scripts.

### Time Server

A complete guide for setting up a PPS-disciplined time server using chrony + gpsd is available in [`examples/time-server/`](examples/time-server/).

### RTK Base Station service

The `gnsshat-rtk-base` CLI tool ([`tools/gnsshat-rtk-base.cpp`](tools/gnsshat-rtk-base.cpp)) runs a full RTK base station with a local NTRIP caster or a remote NTRIP server. It takes a TOML config file (see [`tools/example-rtk-base.toml`](tools/example-rtk-base.toml)) with CLI overrides. Install as a systemd service with:

```bash
sudo tools/scripts/install-rtk-base-service.sh
sudo systemctl start gnsshat-rtk-base
journalctl -u gnsshat-rtk-base -f
```

## Examples

| Directory | Language | Description |
|-----------|----------|-------------|
| `examples/cpp/print-navigation` | C++ | Print position, speed, time, fix info |
| `examples/cpp/print-satellites` | C++ | Per-satellite table with signal quality |
| `examples/cpp/geofencing` | C++ | Configure and monitor geofences |
| `examples/cpp/jamming-detector` | C++ | RF interference monitoring |
| `examples/cpp/timepulse-interrupt` | C++ | Timepulse synchronization |
| `examples/cpp/hot-start` | C++ | Cold vs hot start timing benchmark |
| `examples/cpp/rtk` | C++ | RTK base station and rover |
| `examples/cpp/time-base` | C++ | Time base mode for improved time accuracy |
| `examples/cpp/time-mark` | C++ | EXTINT time mark event timestamping |
| `examples/c/` | C | Same set of examples using the C API |
| `examples/python/` | Python | Same set + JSON config loader + NTRIP server/rover ([README](examples/python/README.md)) |
| `examples/gpsd-integration/` | C++ | Systemd daemon for gpsd bridging ([README](examples/gpsd-integration/README.md)) |
| `examples/time-server/` | -- | PPS time server setup guide ([README](examples/time-server/README.md)) |
| `examples/visualization/` | Python/JS | Flask web app with live maps, skyview, and config editor ([README](examples/visualization/README.md)) |

## Architecture

The library is multi-threaded. All navigation data access is mutex-protected, so any number of threads can call `navigation()` concurrently. Each epoch, however, wakes only one waiting thread: a fresh-data notification is consumed by the call that receives it, so threads blocked in `waitAndGetFreshNavigation()` (or `waitForEvent()`) at the same time split the epochs between them. Let one thread wait for fresh data and have the others read `navigation()`. The same holds for `waitAndGetFreshTimeMark()`, `waitAndGetFreshCorrections()` and `timepulse()`. gpsd forwarding does not take epochs from your thread. Thread safety covers the operations documented above, not arbitrary concurrent configuration or lifecycle changes. The data flow is event-driven (GPIO interrupts on SPI HATs, epoll on the UART HAT and on USB receivers) with no busy-wait loops.

| HAT | Threads | Data Flow |
|-----|---------|-----------|
| L1 (SPI) | Up to 5 | TxReady interrupt (GPIO 17) wakes SPI reader, parser updates navigation, notifies your thread |
| L1/L5 TIME (UART) | Up to 4 | epoll on UART, parser updates navigation, notifies your thread |
| L1/L5 RTK (SPI+UART) | Up to 6 | Same as L1 for navigation + dedicated UART thread for RTCM3 corrections (UART opened only with an RTK configuration) |
| USB receiver | Up to 4 | epoll on USB, parser updates navigation, notifies your thread; RTCM3 shares the same link |

Optional threads: timepulse interrupt (GPIO 5), gpsd forwarder (UBX or NMEA).

## Project Structure

```
gnsshat/
├── src/
│   ├── GnssHat.hpp / .cpp          C++ API and implementation
│   ├── GnssHat.h / GnssHat_C.cpp   C API wrapper
│   ├── ublox/                       UBX protocol, drivers, parsers, data structures
│   ├── gpsd/                        gpsd forwarding: virtual serial port, UBX and NMEA
│   ├── ntrip/                       NTRIP caster, client and server
│   └── common/                      GPIO, synchronization, utilities
├── python/                          Python CPython extension module
├── examples/                        C, C++, Python examples + Visualization + GPSD + TimeServer
│   └── bin/                         Symlinks to C++ binaries (created by BUILD_EXAMPLES)
└── scripts/                         Build and dependency scripts
```

## License

MIT License -- see [LICENSE](LICENSE).
