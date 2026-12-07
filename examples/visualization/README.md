# GNSS Real-Time Visualization

A web application for real-time GNSS data visualization from the u-blox NEO-M9N module (Jimmy Paputto GNSS HAT).  
A Flask + Socket.IO server streams navigation data to the browser — runs on Raspberry Pi and is accessible from any device on the local network.

![Stack](res/NazwaStos.svg)

---

## Operating Modes

The application supports **three data source modes**:

| Mode | Description | Requirements |
|------|-------------|--------------|
| `native` | Direct module communication via the GnssHat library (SPI) | Installed `jimmypaputto` (GnssHat) library |
| `external_tty` | NMEA sentence reading from a serial port (`/dev/jimmypaputto/gnss`) | `pyserial`, `pynmea2`, connected UART port |
| `ros2` | ROS 2 topic subscription to `/gnss/navigation` | ROS 2 environment, `jp_gnss_hat_msgs` package |

---

## Getting Started

### Install Dependencies

```bash
cd examples/visualization
python3 -m venv --system-site-packages venv
source venv/bin/activate
pip install -r requirements.txt
```

### Native Mode (default)

Direct communication with the GNSS module through the GnssHat library. Requires root privileges (SPI).

```bash
python3 app.py
# or explicitly:
python3 app.py native
```

### External TTY Mode

Reads raw NMEA sentences from a serial port. Useful when the module is exposed as a TTY device.

```bash
python3 app.py external_tty
```

Default port: `/dev/jimmypaputto/gnss` @ 9600 baud (configurable via `SERIAL_PORT` / `BAUD_RATE` constants in `app.py`).

### ROS 2 Mode

Subscribes to the navigation topic from the `jp_gnss_hat` ROS 2 node. Only its interface package `jp_gnss_hat_msgs` (from [ros2-jp-gnss](https://github.com/jimmypaputto/ros2-jp-gnss)) has to be built on the machine running the app.

```bash
# Without node name — topic: /gnss/navigation
python3 app.py ros2

# With node name (e.g. rover) — topic: /gnss/rover/navigation
python3 app.py ros2 rover

# With node name (e.g. base) — topic: /gnss/base/navigation
python3 app.py ros2 base
```

> **Note:** Before launching, source the ROS 2 workspace:
> ```bash
> source /opt/ros/<distro>/setup.bash
> source ~/ros-ws/install/setup.bash
> python3 app.py ros2 [node_name]
> ```

#### Topic and Service Names in ROS 2 Mode

The optional `node_name` argument affects the topic and configuration service prefixes:

| Command | Navigation Topic | get_config Service | set_config Service |
|---------|-----------------|-------------------|-------------------|
| `app.py ros2` | `/gnss/navigation` | `/gnss/get_config` | `/gnss/set_config` |
| `app.py ros2 rover` | `/gnss/rover/navigation` | `/gnss/rover/get_config` | `/gnss/rover/set_config` |
| `app.py ros2 base` | `/gnss/base/navigation` | `/gnss/base/get_config` | `/gnss/base/set_config` |

This allows simultaneous monitoring of multiple nodes (e.g. base and rover in an RTK setup) — each in its own application instance.

---

## Accessing the Interface

After startup, the server listens on port **5000**:

- From the Raspberry Pi: **http://localhost:5000**
- From the local network: **http://\<raspberry-pi-ip\>:5000**

---

## Interface Features

### Maps (tabs)

| Tab | Description |
|-----|-------------|
| **Relative Map** | Canvas map — current position relative to a reference point (offset in meters N/E). Adjustable range (0.05 m – 30 m) with mouse-wheel zoom on hover and +/- buttons; grid auto-adapts from 1 cm (RTK fixed) up to 5 m. |
| **Altitude** | One-axis vertical tape altimeter showing Δ altitude relative to a reference. MSL / WGS84 source toggle (origin is preserved across conversions). Same zoom controls and 1 cm grid as the Relative Map, up to ±100 m. |
| **Terrain Map** | OpenStreetMap (Leaflet) — real-time position on a terrain map. |
| **Sky View** | Polar sky plot with satellites (elevation/azimuth), color-coded by constellation (GPS, Galileo, GLONASS, BeiDou, SBAS, QZSS). Includes a table of tracked satellites. Available in `native` and `ros2` modes. |
| **RF Analyzer** | Live spectrum (MON-SPAN) plus RF status (MON-RF): jamming, AGC, noise per band. Available in `native` and `ros2` modes. |
| **Topics** | The ROS 2 topics: first those the GNSS node publishes and subscribes to, the others after ticking *Topics of other nodes too*. A click shows the newest message of the topic as a tree of fields (up to 4 updates a second) with its rate, size and QoS; long arrays are cut. The message type has to be installed on the machine that runs the app. Available in `ros2` mode only. |

Every chart has a light / dark theme toggle (🌙 / ☀️) in its toolbar; the
choice is persisted per-chart in `localStorage`. Dark is the default.

### Navigation Data Panel

- **Time & Date** — UTC time and date from the receiver
- **Fix Information** — fix quality (2D/3D/RTK Fixed/RTK Float/DGPS), status, type, satellite count
- **Position** — latitude/longitude, MSL and WGS84 altitude
- **Velocity** — ground speed, heading
- **Accuracy** — horizontal, vertical, speed, and heading accuracy *(native/ros2)*
- **Dilution of Precision** — GDOP, PDOP, HDOP, VDOP, TDOP, NDOP, EDOP *(native/ros2)*
- **Geofencing** — status and number of active geofences *(native/ros2)*
- **RF / Antenna** — band (L1/L2), jamming state, antenna status, AGC, noise *(native/ros2)*

### Module Configuration (native / ros2)

The **Configuration** tab allows reading and changing the GNSS module configuration live:

- **Measurement Rate** — measurement frequency; the form shows the highest rate the HAT allows with the chosen constellations, see [Measurement rate limits](../../README.md#measurement-rate-limits)
- **Constellations** — GPS, Galileo, BeiDou, GLONASS (not on the TIME HAT), QZSS and SBAS; all of them on sends `null`, the library default. In `ros2` mode the section shows only when the node's `GnssConfig` has the constellations
- **Dynamic Model** — dynamic model (Stationary, Pedestrian, Automotive, Sea, Airborne, Bike, E-Scooter, …)
- **Timepulse Pin** — PPS pulse configuration (frequency, pulse width, polarity, no-fix mode)
- **Geofencing** — define geofence zones (lat/lon/radius, confidence level)
- **RTK** — RTK mode (Base/Rover), base configuration (Survey-In or Fixed Position ECEF/LLA); in `ros2` mode also the corrections set the base publishes (Full MSM7 / Tiny MSM4)
- **ROS 2** — ROS-specific options: publish standard topics, save to the node's YAML *(ros2 only)*. The node's own NTRIP is set only in its YAML (`rtk.ntrip`); the NTRIP tab below is the app's own

Buttons:
- **📥 Load Config** — reads the current configuration from the module/node
- **🚀 Send Config** — sends a new configuration (with a progress bar)

### NTRIP (RTK HAT, native / ros2)

The **NTRIP** tab follows the RTK mode set in the Configuration tab:

- **Rover** — NTRIP client: receives corrections from a caster and passes them to the receiver. It can list the caster's mountpoints and sends the position (GGA) to it
- **Base** — NTRIP caster, which serves the base's corrections or relays a base station that connects to it, and NTRIP server, which pushes the corrections to a remote caster

In `ros2` mode the app runs NTRIP itself (`ntrip.py`, plain Python) and exchanges the corrections with the node over `/gnss/rtk/corrections`. The client publishes what it receives and the rover node applies it; the caster and the server send what the base node publishes, once a second after the base has its position. Do not use it together with the node's own NTRIP (`rtk.ntrip` in its YAML): the rover would get corrections from two sources. The tab warns when another node publishes on that topic.

Passwords are never sent back to the browser, so after reloading the page type them in again before you reconnect.

### gpsd (native, experimental)

The **gpsd** tab is experimental: it may change or behave unexpectedly. It turns NMEA forwarding for gpsd on and off and shows what gpsd and chrony make of it:

- **Start forward NMEA for gpsd** — `start_forward_for_gpsd()` on the app's HAT: `/dev/jimmypaputto/gnss` gets GGA, RMC, GSA, GSV, GST and ZDA once a second, as from `jpgnss2gpsd-bridge`. Creating the device needs root, so the switch works only when the app runs with `sudo`. It is off after start, and it comes back after **Send Config**, which creates a new HAT object. Each start adds the device to a running gpsd through its control socket (`/run/gpsd.sock`, as `gpsdctl add` does): gpsd frees a device that is missing when it starts and keeps reading the old PTY after the forwarder made a new one
- **gpsd** — read from gpsd on `127.0.0.1:2947` as `cgps` and `gpsmon` read it: devices, TPV (fix, time, position, 95% errors), SKY (satellites used and seen, DOP), the last NMEA sentences gpsd received, and the offsets of PPS and of the NMEA time (TOFF) against the system clock over the last 20 minutes
- **chrony** — `chronyc tracking`, `sources` and `sourcestats`

The app does not configure or start gpsd. Start gpsd yourself, see [gpsd-integration](../gpsd-integration/README.md#configure-gpsd); started after forwarding, it reads the device only from `DEVICES` in `/etc/default/gpsd` or after the switch is turned off and on. The tab warns when gpsd does not read the device. Do not install the gpsd override from `configure_gpsd.sh` here: it makes gpsd start `jpgnss2gpsd-bridge`, which would take the HAT from the app. gpsd and chrony are read only while the tab is open.

### Other

- **Reset Origin** — resets the reference point to the current position (button in the status bar)
- Real-time updates via **WebSocket** (Socket.IO)

---

## File Structure

```
Visualization/
├── app.py                 # Flask server + data source logic
├── ntrip.py               # NTRIP client, caster and server of ros2 mode (plain Python)
├── ros2_topics.py         # Topics tab: topic list and messages (ros2 mode)
├── gpsd_monitor.py        # gpsd tab: gpsd JSON client and chronyc (native mode)
├── requirements.txt       # Python dependencies
├── res/
│   └── NazwaStos.svg      # Logo
├── static/
│   ├── css/
│   │   └── style.css      # UI styles
│   └── js/
│       ├── map.js         # Relative map, sky view, RF analyzer, app wiring
│       ├── altitude.js    # Altitude tape (vertical one-axis altimeter)
│       ├── gpsd.js        # gpsd tab (native mode)
│       └── topics.js      # Topics tab (ros2 mode)
└── templates/
    └── index.html          # HTML template (Jinja2, conditional rendering by mode)
```

---

## System Requirements

- Python 3.10+
- Raspberry Pi with GNSS HAT module (native mode) or any machine with serial port access / ROS 2
- Browser with WebSocket support (any modern browser)
