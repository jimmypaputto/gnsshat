# GNSS Real-Time Visualization

A web application for real-time GNSS data visualization from the u-blox NEO-M9N module (Jimmy Paputto GNSS HAT).  
A Flask + Socket.IO server streams navigation data to the browser — runs on Raspberry Pi and is accessible from any device on the local network.

![Stack](res/NazwaStos.svg)

---

## Operating Modes

The application supports **three data source modes**:

| Mode | Description | Requirements |
|------|-------------|--------------|
| `native` | Direct module communication via the GnssHat library (SPI/UART on the HAT header, or USB) | Installed `jimmypaputto` (GnssHat) library |
| `external_tty` | NMEA sentence reading from a serial port (`/dev/jimmypaputto/gnss-nmea`) | `pyserial`, `pynmea2`, connected UART port |
| `ros2` | ROS 2 topic subscription to `/gnss/navigation`, `/gnss/satellites` and `/gnss/rf_spectrum` | ROS 2 environment, `jp_gnss_hat_msgs` package |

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

Direct communication with the GNSS module through the GnssHat library: the HAT
on the header, or a u-blox receiver on USB when there is no HAT. The HAT needs
root privileges (SPI); a USB receiver needs only the `dialout` group.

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

Default port: `/dev/jimmypaputto/gnss-nmea` @ 921600 baud (configurable via `SERIAL_PORT` / `BAUD_RATE` constants in `app.py`), the NMEA device of `jpgnss2gpsd-bridge --nmea` from [gpsd-integration](../gpsd-integration/README.md). The bridge's default device, `/dev/jimmypaputto/gnss`, carries UBX, which this mode does not read.

### ROS 2 Mode

Subscribes to the `navigation`, `satellites` (sky view) and `rf_spectrum` (RF Analyzer) topics of the `jp_gnss_hat` ROS 2 node. Only its interface package `jp_gnss_hat_msgs` (from [ros2-jp-gnss](https://github.com/jimmypaputto/ros2-jp-gnss)) has to be built on the machine running the app.

```bash
# Without node name — topics: /gnss/navigation, /gnss/satellites, /gnss/rf_spectrum
python3 app.py ros2

# With node name (e.g. rover) — topics: /gnss/rover/navigation, ...
python3 app.py ros2 rover

# With node name (e.g. base) — topics: /gnss/base/navigation, ...
python3 app.py ros2 base
```

> **Note:** Before launching, source the ROS 2 workspace:
> ```bash
> source /opt/ros/<distro>/setup.bash
> source ~/ros-ws/install/setup.bash
> python3 app.py ros2 [node_name]
> ```

#### Topic and Service Names in ROS 2 Mode

The optional `node_name` argument picks the node shown at startup; it sets the prefix of the topics and services. `satellites` and `rf_spectrum` take the same prefix as the navigation topic:

| Command | Navigation Topic | get_config Service | set_config Service |
|---------|-----------------|-------------------|-------------------|
| `app.py ros2` | `/gnss/navigation` | `/gnss/get_config` | `/gnss/set_config` |
| `app.py ros2 rover` | `/gnss/rover/navigation` | `/gnss/rover/get_config` | `/gnss/rover/set_config` |
| `app.py ros2 base` | `/gnss/base/navigation` | `/gnss/base/get_config` | `/gnss/base/set_config` |

#### Several GNSS Nodes

The node picker at the top lists every GNSS node in the ROS 2 network, found by the type of its navigation topic (`jp_gnss_hat_msgs/msg/Navigation`), so a node with any `node_id` shows up. Choosing one switches the whole app to it; a running NTRIP client, caster or server is stopped, because it belongs to the RTK role of the node shown before.

A red bar under the header shows the warning that the node publishes on `/diagnostics` when another node has its name or publishes on its topics, `/gps/*` included (two nodes with the same `node_id`, a second base on `/gnss/rtk/corrections`). Without that status from the node, the bar still warns when its navigation topic has several publishers.

**Configuration → ROS 2 → Node ID** renames the node shown through its `set_node_id` service: the node saves the ID to its YAML and restarts under the new name, keeping its configuration, and the app follows it. The node refuses a name that another node already has.

The app's own ROS node is `jp_gnss_hat_viz_<hostname>`, so apps on different machines do not share a name.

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
├── requirements.txt       # Python dependencies
├── res/
│   └── NazwaStos.svg      # Logo
├── static/
│   ├── css/
│   │   └── style.css      # UI styles
│   └── js/
│       ├── map.js         # Relative map, sky view, RF analyzer, app wiring
│       ├── altitude.js    # Altitude tape (vertical one-axis altimeter)
│       └── topics.js      # Topics tab (ros2 mode)
└── templates/
    └── index.html          # HTML template (Jinja2, conditional rendering by mode)
```

---

## System Requirements

- Python 3.10+
- Raspberry Pi with GNSS HAT module (native mode) or any machine with serial port access / ROS 2
- Browser with WebSocket support (any modern browser)
