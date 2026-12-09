# JP GNSS to GPSD Bridge

Two ways to forward GNSS data to gpsd:

1. **`jpgnss2gpsd-bridge`** — standalone systemd daemon, runs in background
2. **`gpsd-interactive`** — example of embedding gpsd forwarding in your own application

Both create the virtual serial port `/dev/jimmypaputto/gnss`, which carries the
receiver's own UBX messages. gpsd decodes them with its native u-blox driver, as
if the receiver were wired straight to it.

> **Prerequisite:** both binaries link against `libgnsshat`, so the main project must be
> built **and installed** first (`sudo make install`) - see
> [Installation](../../README.md#installation) in the main README. Without it `cmake ..`
> fails with `Could not find a package configuration file provided by "gnsshat"` and
> `make` fails with `jimmypaputto/GnssHat.hpp: No such file or directory`.

L1 GNSS HAT and L1/L5 RTK HAT use SPI — gpsd can't read SPI directly. The library reads the receiver over SPI and passes its UBX messages to a virtual serial device that gpsd understands.

The L1/L5 TIME HAT uses UART (`/dev/ttyAMA0`) so gpsd can talk to it directly. The bridge still works with TIME HAT and simplifies the setup.

> **USB shortcut (L1 HAT & RTK HAT only):** The L1 GNSS HAT and L1/L5 RTK HAT have an exposed USB port connected directly to the u-blox module. Plug a USB cable from the HAT to your Raspberry Pi (or any host) and the module appears as `/dev/ttyACM0` (CDC-ACM serial device). gpsd can read this device directly - no bridge daemon and no library needed. See **Option C** below.

## What gpsd receives

Every navigation epoch, the forwarder writes these UBX messages unchanged, in
the order the receiver sent them:

| Message | What gpsd takes from it | Output by |
|---|---|---|
| UBX-NAV-PVT | Fix mode and status (RTK float/fixed included), position, altitude, speed, track, accuracy estimates, and the UTC time that gpsd passes to chrony/ntpd and uses to number the PPS edges | all HATs |
| UBX-NAV-EOE | End of the epoch: gpsd reports the epoch (`TPV`, `SKY`) when it arrives | all HATs |
| UBX-NAV-SAT | Satellites in view and in use (`SKY`) | L1, RTK |
| UBX-NAV-DOP | GDOP, PDOP, HDOP, VDOP, TDOP | all HATs |
| UBX-NAV-HPPOSLLH | Position and its accuracy at 0.1 mm resolution | RTK |

NAV-PVT and NAV-EOE are what position and time need; NAV-SAT and NAV-DOP fill
the sky view. The rest of the receiver's output (MON-RF, MON-SPAN, MON-SYS,
NAV-GEOFENCE, TIM-TM2) is for the library and gpsd gets none of it.

What gpsd does not get:

- **Firmware version** (UBX-MON-VER): the library polls it once, at startup,
  so gpsd lists the device as `u-blox` with an empty `subtype`.
- **Leap seconds** (UBX-NAV-TIMEGPS, UBX-NAV-TIMELS): `TPV` has no
  `leapseconds`, and gpsd cannot announce an upcoming leap second. Time itself
  is unaffected - NAV-PVT carries UTC.
- **ECEF coordinates and per-signal data** (UBX-NAV-POSECEF, -VELECEF, -SIG):
  `TPV` has no `ecef*` fields and `SKY` no signal IDs.

### Sources

The set follows what gpsd 3.25 (Debian 13 / Raspberry Pi OS trixie) decodes,
in [drivers/driver_ubx.c](https://gitlab.com/gpsd/gpsd/-/blob/release-3.25/drivers/driver_ubx.c):

- `ubx_msg_nav_pvt()` - sets mode, status, position, speed, track and the
  accuracy estimates, and, when the `validDate` and `validTime` flags are set,
  the time with `NTPTIME_IS`, which makes it eligible for NTP and PPS
- `ubx_parse()` - ends an epoch on the last message before the iTOW changes
  (`new ender`) and reports it there (`REPORT_IS`); with NAV-EOE in the stream
  that is NAV-EOE
- `ubx_msg_nav_sat()`, `ubx_msg_nav_dop()`, `ubx_msg_nav_hpposllh()` - sky
  view, DOPs, high-precision position
- `ubx_mode()` - the messages gpsd enables when it configures a u-blox itself:
  the four above plus NAV-POSECEF, NAV-VELECEF, NAV-SIG, NAV-TIMEGPS and
  NAV-TIMELS, which the HATs do not output
- `ubx_write()`, `ubx_event_hook()` - with `-b` gpsd writes nothing

Time and PPS: [gpsd/gpsd.c](https://gitlab.com/gpsd/gpsd/-/blob/release-3.25/gpsd/gpsd.c)
passes time to NTP after `NTPTIME_IS` and more than `NTP_MIN_FIXES` fixes,
`report_hook()` in [gpsd/timehint.c](https://gitlab.com/gpsd/gpsd/-/blob/release-3.25/gpsd/timehint.c)
holds PPS to the same conditions, and
[gpsd/ppsthread.c](https://gitlab.com/gpsd/gpsd/-/blob/release-3.25/gpsd/ppsthread.c)
numbers a PPS edge as the second of the last fix plus one. The port:
in [gpsd/serial.c](https://gitlab.com/gpsd/gpsd/-/blob/release-3.25/gpsd/serial.c)
`gpsd_serial_open()` opens it read-only with `-b` and keeps the speed set on
it, and `gpsd_next_hunt_setting()` tries other speeds only while no packet
syncs. Options: [gpsd(8)](https://gpsd.io/gpsd.html) (`-b`, `-n`).

### gpsd in read-only mode

Run gpsd with `-b`: the library alone configures the receiver, and gpsd would
otherwise send its own configuration (UBX-CFG-PRT, -MSG, ...) to a receiver it
believes it owns. The forwarder throws away anything written to the device, so
without `-b` nothing breaks, but nothing reaches the receiver either.

### The virtual serial port

- Raw 8N1 at 921600 baud. A pseudo-terminal moves data at memory speed
  whatever its speed setting, so the speed is only what readers see. It is one
  at which a real UART would carry either stream at 25 Hz with 90 satellites
  in view: an epoch is then about 1.3 KB of UBX or 2.1 KB of NMEA, 53 KB/s of
  NMEA where 921600 baud carries 92 KB/s.
- Data flows only while a reader has the device open. Epochs with no reader
  are dropped instead of queued, so gpsd starting later never gets a backlog
  of old epochs, which it would pair with the wrong PPS edges.
- One reader at a time: whatever gpsd reads, another reader does not get.

### NMEA (not recommended)

`EGpsdProtocol::Nmea` (`jpgnss2gpsd-bridge --nmea`) writes NMEA 4.10 sentences
(GGA, GSA, GSV, GST, RMC, ZDA) built from the navigation data to
`/dev/jimmypaputto/gnss-nmea` instead. It exists for readers that cannot
decode UBX. Every epoch goes out, as with UBX. For gpsd prefer UBX: NMEA
rounds the position to 0.00001 arc minutes, has no accuracy estimates beyond
GST, and gpsd has to infer the end of each epoch from changing timestamps.

## Embedded forwarding (gpsd-interactive)

`gpsd-interactive` (source: [src/GpsdInteractive.cpp](src/GpsdInteractive.cpp)) is an example — adapt the same mechanism in your own code. Your application can forward to gpsd while doing its own work at the same time. The forwarding runs in a background thread — no collisions with navigation reads.

```cpp
std::unique_ptr<IGnssHat> ubxHat(IGnssHat::create());
ubxHat->start(config);

// Start forwarding UBX in background (EGpsdProtocol::Ubx is the default)
ubxHat->startForwardForGpsd();
printf("gpsd device: %s\n", ubxHat->getGpsdDevicePath().c_str());

// Blocks SIGINT/SIGTERM in main and starts a thread that takes them with
// sigwait() and calls ubxHat->shutdown() (see GpsdInteractive.cpp)
auto signalsInterrupt = signalsHandler(*ubxHat);

// Your app keeps running — navigation and gpsd work simultaneously
while (const auto nav = ubxHat->waitAndGetFreshNavigation())
{
    // use *nav...
}

// Ctrl+C ends the loop
signalsInterrupt.join();
// the destructor stops the forwarder
```

The library never handles signals itself, so the example owns Ctrl+C and
`systemctl stop`. `shutdown()` is thread-safe but not async-signal-safe, which is
why it runs in the `sigwait()` thread and not in a signal handler.

Build and run:

```bash
cd examples/gpsd-integration
mkdir -p build && cd build
cmake .. && make -j$(nproc)
sudo ./gpsd-interactive
```

Then in another terminal, with gpsd installed ([below](#configure-gpsd)) and
its system service stopped:

```bash
sudo gpsd -N -b /dev/jimmypaputto/gnss &
cgps
```

The device carries binary UBX, so `cat` shows nothing readable; `gpsmon
/dev/jimmypaputto/gnss` decodes it without gpsd. Its u-blox screen shows the
satellites (NAV-SAT), TOFF, PPS and the raw frames, but leaves the NAV and DOP
windows empty: gpsmon fills the NAV window only from UBX-NAV-SOL, which u-blox 9
and 10 receivers no longer have, and never redraws the DOP window
([monitor_ubx.c](https://gitlab.com/gpsd/gpsd/-/blob/release-3.25/gpsmon/monitor_ubx.c)).
Position, time and DOPs are in `cgps` and `gpspipe -w`.

Key API calls:
- `startForwardForGpsd(protocol = EGpsdProtocol::Ubx)` — creates the virtual
  serial port and starts forwarding to it: UBX on `/dev/jimmypaputto/gnss`, or
  NMEA on `/dev/jimmypaputto/gnss-nmea`. One protocol at a time; switching
  needs a stop first
- `getGpsdDevicePath()` — returns path to virtual device (`/dev/jimmypaputto/gnss`)
- `stopForwardForGpsd()` — stops forwarding, removes virtual device
- `shutdown()` — stops all waits and forwarding for good; the daemon calls it
  from its `sigwait()` thread on Ctrl+C / SIGTERM
- `joinForwardForGpsd()` — blocks until forwarding is stopped: by
  `stopForwardForGpsd()`, by `shutdown()`, or by destroying the HAT. Cleanup
  does not need it — the destructor stops the forwarder and removes the
  virtual device

Use only one joiner at a time per HAT. Another thread may stop forwarding or
read the device path while the join is waiting. The join itself does not stop
forwarding; calling it again after it has returned is harmless unless
forwarding has been restarted.

## Daemon (jpgnss2gpsd-bridge)

## How it works

```
GNSS HAT (SPI/UART) → jpgnss2gpsd-bridge → /dev/jimmypaputto/gnss → gpsd
```

The daemon:
- Auto-detects HAT type via `/proc/device-tree/hat/product`
- Starts the GNSS module with 1 Hz measurement rate
- Creates `/dev/jimmypaputto/gnss` virtual serial port (921600 baud, 8N1)
- Forwards the UBX messages gpsd needs ([What gpsd receives](#what-gpsd-receives)),
  every epoch; with `--nmea` it writes NMEA to `/dev/jimmypaputto/gnss-nmea`
  instead
- Runs as systemd service, restarts on failure

## Build

```bash
cd examples/gpsd-integration
mkdir -p build && cd build
cmake ..
make -j$(nproc)
sudo make install
```

## Install

```bash
cd examples/gpsd-integration
sudo ./scripts/install_daemon.sh
```

Or manually:

```bash
cd examples/gpsd-integration/build
sudo make install
sudo systemctl daemon-reload
sudo systemctl enable jpgnss2gpsd-bridge
sudo systemctl start jpgnss2gpsd-bridge
```

Installs to `/usr/local/bin/jimmypaputto/jpgnss2gpsd-bridge`.

Verify:

```bash
ls /dev/jimmypaputto/gnss
sudo systemctl status jpgnss2gpsd-bridge

# Reading the port directly requires gpsd to be stopped - it is a single-reader
# PTY, so gpsd would steal the bytes. gpsmon decodes the UBX stream itself
sudo systemctl stop gpsd.socket gpsd
sudo gpsmon /dev/jimmypaputto/gnss
```

## Optional: PPS support

All three HATs output a PPS (Pulse Per Second) signal on **GPIO 5**. If you want gpsd to use PPS for precise timing, enable the kernel PPS driver first:

Add to `/boot/firmware/config.txt`:

```
dtoverlay=pps-gpio,gpiopin=5
```

Reboot, then verify:

```bash
sudo apt install pps-tools
sudo dmesg | grep pps
ls /dev/pps0
sudo ppstest /dev/pps0
```

> **Note:** Kernel PPS (`/dev/pps0`) and the library's `IGnssHat::timepulse()` callback both use GPIO 5 — they cannot run at the same time.

If you skip this step, gpsd works fine without PPS — you just won't get sub-microsecond timing. For a full PPS + chrony time server setup, see [../time-server/README.md](../time-server/README.md).

## Configure gpsd

### Option A: With bridge (L1 HAT, RTK HAT or TIME HAT)

```bash
sudo apt install gpsd gpsd-clients
```

Auto-configure (and skip rest to **Verify**):

```bash
sudo ./scripts/configure_gpsd.sh              # without PPS
sudo ./scripts/configure_gpsd.sh --with-pps   # with PPS (adds /dev/pps0 to DEVICES)
```

Or manually — without PPS:

```bash
sudo tee /etc/default/gpsd > /dev/null <<EOF
DEVICES="/dev/jimmypaputto/gnss"
GPSD_OPTIONS="-n -b"
USBAUTO="false"
START_DAEMON="true"
GPSD_SOCKET="/var/run/gpsd.sock"
EOF
```

With PPS:

```bash
sudo tee /etc/default/gpsd > /dev/null <<EOF
DEVICES="/dev/jimmypaputto/gnss /dev/pps0"
GPSD_OPTIONS="-n -b"
USBAUTO="false"
START_DAEMON="true"
GPSD_SOCKET="/var/run/gpsd.sock"
EOF
```

Then make gpsd depend on the bridge:

```bash
sudo mkdir -p /etc/systemd/system/gpsd.service.d

sudo tee /etc/systemd/system/gpsd.service.d/override.conf > /dev/null <<EOF
[Unit]
Requires=jpgnss2gpsd-bridge.service
After=jpgnss2gpsd-bridge.service
ConditionPathExists=/dev/jimmypaputto/gnss

[Service]
Restart=always
RestartSec=5
EOF

sudo systemctl daemon-reload
sudo systemctl enable gpsd
sudo systemctl start gpsd
```

### Option B: Direct UART (TIME HAT only, no bridge needed)

Disable serial console and enable hardware UART:

```bash
sudo raspi-config nonint do_serial_hw 0
sudo raspi-config nonint do_serial_cons 1
sudo reboot
```

After reboot, set baud rate:

```bash
sudo stty -F /dev/ttyAMA0 115200
```

Without PPS:

```bash
sudo apt install gpsd gpsd-clients

sudo tee /etc/default/gpsd > /dev/null <<EOF
DEVICES="/dev/ttyAMA0"
GPSD_OPTIONS="-n"
USBAUTO="false"
START_DAEMON="true"
GPSD_SOCKET="/var/run/gpsd.sock"
EOF

sudo systemctl daemon-reload
sudo systemctl enable gpsd
sudo systemctl start gpsd
```

With PPS:

```bash
sudo apt install gpsd gpsd-clients

sudo tee /etc/default/gpsd > /dev/null <<EOF
DEVICES="/dev/ttyAMA0 /dev/pps0"
GPSD_OPTIONS="-n"
USBAUTO="false"
START_DAEMON="true"
GPSD_SOCKET="/var/run/gpsd.sock"
EOF

sudo systemctl daemon-reload
sudo systemctl enable gpsd
sudo systemctl start gpsd
```

No systemd override needed - gpsd reads UART directly, skip bridge install entirely.

### Option C: Direct USB (L1 HAT & RTK HAT only, no bridge needed)

The L1 GNSS HAT (NEO-M9N) and L1/L5 RTK HAT (NEO-F9P) have a USB port connected directly to the u-blox module. Connect a USB cable from the HAT to the Raspberry Pi (or any other host). The module enumerates as a CDC-ACM serial device — typically `/dev/ttyACM0`.

No bridge daemon, no library installation, and no SPI configuration required. The u-blox module outputs NMEA on USB by default.

Verify the device appeared:

```bash
ls /dev/ttyACM*
# expected: /dev/ttyACM0
```

Configure gpsd:

```bash
sudo tee /etc/default/gpsd > /dev/null <<EOF
DEVICES="/dev/ttyACM0"
GPSD_OPTIONS="-n"
USBAUTO="false"
START_DAEMON="true"
GPSD_SOCKET="/var/run/gpsd.sock"
EOF
```

With PPS:

```bash
sudo tee /etc/default/gpsd > /dev/null <<EOF
DEVICES="/dev/ttyACM0 /dev/pps0"
GPSD_OPTIONS="-n"
USBAUTO="false"
START_DAEMON="true"
GPSD_SOCKET="/var/run/gpsd.sock"
EOF
```

Start gpsd:

```bash
sudo systemctl daemon-reload
sudo systemctl enable gpsd
sudo systemctl start gpsd
```

No systemd override needed - gpsd reads USB serial directly, skip bridge install entirely.

> **Note:** When using USB, the u-blox module communicates with gpsd independently from the library. You can use both simultaneously - the library talks over SPI while gpsd reads USB - but keep in mind that configuration changes made by the library (measurement rate, dynamic model, etc.) will affect the NMEA output on USB as well.

## Verify

```bash
cgps
gpsmon
```

## Service control

```bash
sudo systemctl start jpgnss2gpsd-bridge
sudo systemctl stop jpgnss2gpsd-bridge
sudo systemctl restart jpgnss2gpsd-bridge
sudo systemctl status jpgnss2gpsd-bridge
sudo journalctl -u jpgnss2gpsd-bridge -f
```

## Configuration scripts

Helper scripts in `scripts/`:

| Script | Description |
|--------|-------------|
| `install_daemon.sh` | install bridge as systemd service |
| `uninstall_daemon.sh` | Remove bridge service and binary |
| `configure_gpsd.sh` | Auto-configure gpsd (add `--with-pps` for PPS) |

## Time server

Once gpsd is running, you can set up a PPS-disciplined time server with sub-microsecond accuracy. See [../time-server/README.md](../time-server/README.md) for the full setup guide.

## Uninstall

### Bridge daemon

```bash
sudo ./scripts/uninstall_daemon.sh
```

Or manually:

```bash
sudo systemctl stop jpgnss2gpsd-bridge
sudo systemctl disable jpgnss2gpsd-bridge
sudo rm /etc/systemd/system/jpgnss2gpsd-bridge.service
sudo rm /usr/local/bin/jimmypaputto/jpgnss2gpsd-bridge
sudo systemctl daemon-reload
```

### gpsd

```bash
sudo systemctl stop gpsd
sudo systemctl disable gpsd
sudo rm -rf /etc/systemd/system/gpsd.service.d
sudo rm /etc/default/gpsd
sudo apt remove --purge gpsd gpsd-clients
sudo systemctl daemon-reload
```

### PPS

Remove PPS overlay from `/boot/firmware/config.txt`:

```bash
sudo sed -i '/dtoverlay=pps-gpio,gpiopin=5/d' /boot/firmware/config.txt
sudo apt remove --purge pps-tools
sudo reboot
```

## Troubleshooting

**Bridge won't start:**
```bash
sudo journalctl -u jpgnss2gpsd-bridge -f
# Common cause: HAT not detected — check /proc/device-tree/hat/product
```

**No `/dev/jimmypaputto/gnss`:**
```bash
sudo systemctl status jpgnss2gpsd-bridge
# Restart if needed
sudo systemctl restart jpgnss2gpsd-bridge
```

**gpsd shows no data:**
```bash
# Check bridge output first - stop gpsd, it holds the virtual port open and
# consumes the stream, so nothing else would see it while gpsd runs
sudo systemctl stop gpsd.socket gpsd
sudo gpsmon /dev/jimmypaputto/gnss
# If gpsmon shows NAV-PVT/NAV-SAT but cgps is empty — check the device path
# in /etc/default/gpsd
```

**Debug gpsd in foreground:**
```bash
# Stop running instance first, then start manually with debug output
sudo systemctl stop gpsd.socket gpsd
sudo gpsd -N -b -D4 /dev/jimmypaputto/gnss
# Expect "identified as type u-blox" and, every epoch, "UBX: cycle end x0161"
# (NAV-EOE)
```
