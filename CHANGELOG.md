# Changelog

All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/),
and this project adheres to [Semantic Versioning](https://semver.org/).

## [Unreleased]

### Added
- Support for a NEO-M9N or NEO-F9P on USB, RTK base and rover included. With no
  HAT on the header `create()` opens the one receiver on USB, with the same API.
  Two or more receivers on USB are a fatal error; there is no timepulse interrupt
- `gnsshat-probe --usb` lists the u-blox receivers on USB with their device node,
  `/dev/serial/by-path` alias, model and firmware version
- Visualization app: `native` mode works with a USB receiver

### Fixed
- `uninstall_daemon.sh` left the `jpgnss2gpsd-bridge` binary on the disk, because
  it looked for it in `/usr/local/bin`. It now removes it from
  `/usr/local/bin/jimmypaputto`, where `install_daemon.sh` puts it
- `example-rtk-base.toml` gave 1-25 Hz as the range of `measurement_rate_hz`, but
  `gnsshat-rtk-base` does not start above 7 Hz. The comment now says 1-7
- Visualization app: the CW suppression level was labelled dB, but it is
  a percentage

## [3.0.1] - 2026-12-11

### Added
- Visualization app: `ros2` mode mixed the data of two same-named nodes or two
  `/gps/fix` publishers without notice. The header picks the GNSS node and
  warns from its `/diagnostics`, and the Configuration tab renames the node
  ([#67](https://github.com/jimmypaputto/gnsshat/pull/67))

### Changed
- Visualization app: `ros2` mode lost the sky view and the spectrum with the
  `ros2-jp-gnss` node that moved them out of `Navigation`. The app subscribes
  to the node's `satellites` and `rf_spectrum` topics as well, so it needs a
  node that publishes them
  ([#67](https://github.com/jimmypaputto/gnsshat/pull/67))

### Removed
- Visualization app: the NTRIP client, caster and server offered TLS, which
  did not work. The NTRIP tab no longer shows it, in native and `ros2` mode
  ([#67](https://github.com/jimmypaputto/gnsshat/pull/67))

## [3.0.0] - 2026-12-09

### Added
- Choice of the constellations the receiver uses, in C++
  (`GnssConfig::constellations`), C (`has_constellations`) and Python
  (`constellations`). Not set, it turns on all the systems of the HAT
- Visualization app: `ros2` mode has a Topics tab, which lists the ROS 2
  topics and shows the live messages of the chosen one, and the NTRIP tab of
  native mode. Its NTRIP is plain Python inside the app, which exchanges the
  corrections with the node over `/gnss/rtk/corrections`
- Visualization app: the Configuration tab has a Constellations section, and
  the rate field shows the limit for the HAT and the chosen constellations. In
  `ros2` mode it needs a node whose `GnssConfig` carries the constellations
- The velocity was reported only as ground speed and heading, without its
  north, east and down components. `PositionVelocityTime` now has
  `velocityNorth`, `velocityEast` and `velocityDown` in m/s (C and Python
  `velocity_north`, `velocity_east`, `velocity_down`)
- An RTK rover could not tell how old the corrections in its solution were.
  `lastCorrectionAge` (`ECorrectionAge`; C and Python
  `last_correction_age`) gives the age range that UBX-NAV-PVT reports, and
  `NotAvailable` without corrections
- On the RTK HAT the position had only the 1e-7° and 1 mm resolution of
  UBX-NAV-PVT, coarser than an RTK fix. The library now enables
  UBX-NAV-HPPOSLLH and takes latitude, longitude, altitudes and accuracies
  from it, so `altitude` and `altitudeMSL` are `double` in C++ and C
- An RTK base sent the MSM4 and the MSM7 messages together, twice the data a
  rover needs. `RtkBaseConfig::corrections` picks one set, `ERtkCorrections::Full`
  (MSM7, default) or `Tiny` (MSM4), sent with 1005 and 1230; C, Python and
  `gnsshat-rtk-base` take it as `corrections` of the base
- Base corrections were the newest frame of each message type, so a read
  could mix two epochs and a polling loop could repeat or skip one. Frames now
  form whole epochs by the MSM multiple message bit, and
  `rtk()->base()->waitAndGetFreshCorrections()` (C
  `jp_gnss_rtk_base_wait_and_get_fresh_corrections()`, Python
  `hat.rtk.base.wait_and_get_fresh_corrections()`) waits for the next one
- An application could not tell whether the receiver had resolved and
  confirmed the time and date. `utc.fullyResolved`, `utc.confirmed` and
  `date.confirmed` (C and Python `fully_resolved`, `confirmed`) pass on these
  UBX-NAV-PVT flags, and `valid` still means that the receiver has a value

### Changed
- `BaseConfig` served both the RTK base and the TIME HAT time base, which has
  no corrections to send. `RtkConfig::base` is now `RtkBaseConfig` and
  `TimingConfig::timeBase` is `TimeBaseConfig`; both keep the survey-in or
  fixed position in `mode` (`BaseConfig::Mode`) and only `RtkBaseConfig` has
  `corrections` (in C `jp_gnss_rtk_base_config_t` and
  `jp_gnss_time_base_config_t`)
- `IBase` could not be used through a `const` pointer, although reading the
  corrections does not change the base. `getCorrections()`,
  `waitAndGetFreshCorrections()` and `getRtcm3Frame()` are now `const`
- The enum fields of the Python navigation data, `TimeMark` and `SystemHealth`
  were plain integers, so their name needed a call such as
  `gnsshat.FixType(nav.pvt.fix_type).name`. They now return members of the
  matching `IntEnum` (`nav.pvt.fix_type.name`), which still compare equal to
  integers
- The C and Python RTK calls were made on the HAT, while C++ has them on
  `rtk()->base()` and `rtk()->rover()`. C names now carry the part
  (`jp_gnss_rtk_base_*`, `jp_gnss_rtk_rover_apply_corrections()`, checked with
  `jp_gnss_hat_has_rtk()`, `jp_gnss_rtk_has_base()` and
  `jp_gnss_rtk_has_rover()`), and Python has `hat.rtk.base` and
  `hat.rtk.rover`, `None` when the HAT does not have them
- `start()` rejects a measurement rate above the limit that the u-blox data
  sheet gives for the module and the constellations in use. With all of them
  it is 25 Hz on the L1 HAT, 7 Hz on the RTK HAT and 8 Hz on the TIME HAT
- The constellations are always part of the configuration, so `start()` turns
  on a system that was turned off in the receiver's flash. An RTK base sends
  the RTCM messages only of the constellations it uses
- `checkMeasurementRate()` takes the u-blox module (`EUbloxModule`), the
  constellations and the RTK config besides the rate. The limit depends on all
  of them, so one call checks the whole rule
- `visibleSatellites` (C and Python `visible_satellites`) held the number of
  satellites used in the navigation solution, not of the visible ones. It is
  now `satellitesUsedInFix` (`satellites_used_in_fix`)
- The RTK HAT opened `/dev/ttyAMA0` also without RTK, and a UART that failed
  to open or set up left the library running without it. The UART is now
  opened only with an RTK configuration, and an error there ends the process
  with `std::terminate()`
- The virtual serial port for gpsd was open to every local user, who could
  feed false NMEA to gpsd and chrony. It now belongs to root and the `dialout`
  group with mode 0660, or 0600 where there is no `dialout` group
- NMEA for gpsd had a position, altitude, speed and course without a fix, and
  a time of day without a date, after which gpsd reported a fix after nearly
  every sentence. GGA and RMC now leave those fields empty until the fix, as
  the receiver's own NMEA does, and give the time only with a valid date
- RMC for gpsd ended after the magnetic variation, without the NMEA 4.10
  fields that GSA already follows. It now ends with the positioning mode and
  the navigational status
- NMEA for gpsd gave DOP with one decimal, so the receiver's 99.99 for an
  unknown DOP read 100.0. GGA and GSA now give two decimals, as the receiver's
  own NMEA does
- **Breaking:** gpsd got only NMEA rebuilt from the navigation data, one epoch
  per second and rounded. `startForwardForGpsd()` now forwards the receiver's
  own UBX-NAV-PVT, -EOE, -SAT, -DOP and -HPPOSLLH to `/dev/jimmypaputto/gnss`
  for gpsd's u-blox driver; run gpsd read-only (`gpsd -b`)
- **Breaking:** `startForwardForGpsd()` takes the protocol: `EGpsdProtocol`
  (C `jp_gnss_gpsd_protocol_t`, a new argument of
  `jp_gnss_hat_start_forward_for_gpsd()`; Python `protocol=GpsdProtocol`).
  `Ubx` is the default, and `Nmea` writes NMEA to `/dev/jimmypaputto/gnss-nmea`
- NMEA left out every epoch but the first of each second at measurement rates
  above 1 Hz. The forwarder now writes every epoch
- The gpsd ports claimed 9600 baud, too slow for a crowded sky on a real UART
  even at 1 Hz. They report 921600 baud, enough for NMEA at 25 Hz, which on a
  pty changes only what readers see
- `jpgnss2gpsd-bridge` forwards UBX and takes `--nmea` for NMEA, and
  `configure_gpsd.sh` starts gpsd with `-b`
- `start()` logged every configuration key that differed from the receiver as
  a value mismatch, which looked like an error on a module's first
  configuration. These lines are gone; a failed verification is still logged

### Fixed
- `navigation()` called while an epoch was arriving could return the new
  NAV-PVT and NAV-DOP together with the satellites of the previous epoch.
  Messages now go to a working copy that is published whole on NAV-EOE, and
  MON-RF and MON-SPAN appear with the next epoch
- Right after a start GSA for gpsd could give a 2D or 3D fix while GGA and RMC
  said there was none. The GSA fix type now follows the fix status as well
- GSV for gpsd could carry an azimuth of 360 and satellites below the horizon
  with a negative elevation, outside the NMEA ranges. The azimuth is now 0 to
  359, and satellites below the horizon are left out, as in the receiver's
  own NMEA
- The wait for the restart of the GNSS part of the receiver came only on the
  RTK HAT and not right after the change that needs it. It now follows every
  change of the signal configuration, on all HATs
- Visualization app: the NTRIP status sent the caster password to every
  browser that opened the page. It is now left out of the status and of the
  periodic NTRIP updates
- Visualization app: the NTRIP tab kept showing a lost NtripServer link as
  connected and did not update the caster's client count while it only
  relayed. Both now follow the periodic NTRIP update
- C and Python cut the satellite list at 64 entries without a warning, so
  under a crowded sky the last systems of NAV-SAT, GLONASS first, went missing.
  They now carry all 255 entries that C++ does (`UBLOX_MAX_SATELLITES`,
  `MAX_SATELLITES`), which changes the size of `jp_gnss_navigation_t`
- An RTK rover lost the part of an RTCM frame that did not fit into the UART
  transmit buffer, and the receiver rejected the cut frame. Writes to the UART
  now wait for room in the buffer until the whole frame is sent
- A second `start()` replaced the objects that the running reader thread was
  using, and on the RTK HAT also the `IBase`/`IRover` that the user held. It
  now returns `false` with a message; create a new instance to change the
  configuration
- A false UBX or RTCM 3 header with a bad checksum made the parser skip the
  length it declared, so the real frames inside it were lost. The search now
  resumes one byte after such a header, and an RTCM 3 header with its reserved
  bits set is not taken for a frame
- gpsd starting after the forwarder read a backlog of old epochs kept in the
  pty and could pair them with the wrong PPS edges. The forwarder writes only
  while a reader has the device open and discards what the reader writes, so
  gpsd's configuration commands no longer pile up in the pty either

### Removed
- `getFullCorrections()` and `getTinyCorrections()`, with their C and Python
  counterparts, each returned one set while the base sent both. They are
  replaced by `getCorrections()` (C `jp_gnss_rtk_base_get_corrections()`,
  Python `hat.rtk.base.get_corrections()`), which returns the newest whole
  epoch

## [2.1.0] - 2026-12-03

### Added
- `iTOW` in `PositionVelocityTime` and `DilutionOverPrecision`, and the
  signed `nano` of the UTC time, in C++, C and Python. `iTOW` identifies the
  navigation epoch and `nano` gives the fraction of its second

### Changed
- The new fields change the layout of `PositionVelocityTime`, `UTC`,
  `DilutionOverPrecision` and `Navigation` in C++ and of their C counterparts
  (`jp_gnss_navigation_t` and its members). C and C++ programs built against
  2.0.x must be rebuilt: the library is still `libgnsshat.so.2`, so an old
  program loads it without an error and reads wrong values
- gpsd forwarding sent every epoch while the UTC time was not valid, and its
  NMEA times had whole seconds only. It now sends the first epoch of each
  second, with the time to 1/100 s

### Fixed
- At measurement rates above 1 Hz a `Navigation` could mix two epochs, the new
  UBX-NAV-PVT with the previous satellites and geofencing state, when an
  epoch arrived in two reads. It is now reported on UBX-NAV-EOE, which the
  module sends after each epoch, and only if that epoch's NAV-PVT arrived
- `date.valid` and `utc.valid` were read from each other's bit of the
  UBX-NAV-PVT `valid` field. They now come from validDate and validTime
- Python `wait_and_get_fresh_navigation()` could return a newer epoch than the
  one that ended the wait, and the same epoch again on the next call. The
  epoch is now read right after the wait, before the GIL is taken back
- Python gave negative `elevation`, `ofs_i`, `ofs_q` and `temperature_c` as
  positive numbers on ARM, e.g. 246 for -10, because CPython reads `T_BYTE` as
  plain `char`. These members are now signed 16-bit
  ([#58](https://github.com/jimmypaputto/gnsshat/pull/58))
- NTRIP `fetchSourcetable()` gave 0 as the latitude and the latitude as the
  longitude, in C++, C and Python. It now reads them from the right STR fields
  ([#58](https://github.com/jimmypaputto/gnsshat/pull/58))
- NMEA ZDA had an extra empty field while the date was not valid. It now
  always has three date fields

## [2.0.2] - 2026-12-01

### Changed
- Visualization app: `ros2` mode follows `ros2-jp-gnss` 2.0, whose messages and
  services moved to the `jp_gnss_hat_msgs` package and whose headers carry a
  TF frame instead of the HAT name. The app imports `jp_gnss_hat_msgs` and
  reads the HAT variant from `Navigation.hat_name`
  ([#56](https://github.com/jimmypaputto/gnsshat/pull/56))

## [2.0.1] - 2026-11-26

### Changed
- The receive thread no longer allocates heap memory after `start()`:
  frames are parsed in place and message buffers are sized for the largest
  message up front. The copy returned by `waitAndGetFreshNavigation()` is the
  only allocation left per epoch

### Fixed
- Visualization app: `ros2` mode could not load or send the configuration
  since `jp_gnss_hat` dropped `use_ntrip_rtcm`, and every send reset the
  navigation filters and the RTK base corrections set. It now follows the
  current `jp_gnss_hat` interfaces, shows the RF spectrum and labels RF bands
  the same way as `native` mode
  ([#54](https://github.com/jimmypaputto/gnsshat/pull/54))
- Visualization app: the configuration form sent the Portable dynamic model
  as Stationary, a falling-edge timepulse as rising, a zero pulse width as 0.1
  and geofence confidence "none" as 99.7%. These fields now keep a valid 0 and
  fall back to the default only when empty
  ([#54](https://github.com/jimmypaputto/gnsshat/pull/54))
- Visualization app: failed to start without a terminal on stdin (systemd,
  Docker without a TTY), because Flask-SocketIO refused to run the Werkzeug
  server. The app now allows it explicitly
  ([#54](https://github.com/jimmypaputto/gnsshat/pull/54))
- A UBX header with a corrupted length field could stop the receive thread
  from reading the module for good: once the claimed frame no longer fit the
  8 KB receive buffer, the thread spun at 100% CPU and navigation froze until
  the HAT was restarted. A header claiming a frame over 4 KB, more than any
  message the library reads, is now skipped as a false sync
- A UBX frame was dropped whenever a read ended right after its first byte.
  In `start()` this mostly hit an acknowledgement, so about one start in 50
  waited 5 s and logged "Poll failed for key group", or logged "value
  mismatch: got 0x(empty)" and wrote an unchanged configuration again.
  Navigation messages could be dropped the same way
- `start()` on a receiver whose SPI settings were not configured yet, e.g.
  after a power cycle without `saveToFlash`, waited 5 s in about half of the
  starts and logged "VALSET failed for key group: [0x20640001, ...]". The
  receiver applies new SPI settings while the transfer that carried them is
  still running, which bit-shifts its acknowledgement. Commands now go in a
  transfer of their own size, and the bus stays idle for 10 ms after one
  that changes the SPI settings
- After the receiver rejected a configuration command with UBX-ACK-NAK,
  `start()` still waited out the 5 s acknowledgement timeout, up to three
  times per configuration step. The rejection now ends the wait at once and
  is logged as "Message 0x.. 0x.. rejected by the receiver"
- Navigation fields whose message had not arrived yet, such as the DOP of
  the first epoch, held uninitialised memory instead of zeros

## [2.0.0] - 2026-11-21

### Added
- The C++ waits take an optional `std::stop_token`, which ends only that wait
  and leaves the HAT usable, for worker threads and ROS 2 lifecycle nodes
  ([#48](https://github.com/jimmypaputto/gnsshat/pull/48))
- `shutdown()` (C `jp_gnss_hat_shutdown()`, Python `shutdown()`) stops every
  wait and gpsd forwarding of a HAT for good, so worker loops end and can be
  joined before the HAT is deleted. It is thread-safe but not
  async-signal-safe: call it from a thread waiting in `sigwait()`
  ([#48](https://github.com/jimmypaputto/gnsshat/pull/48))
- `waitForEvent()` (C `jp_gnss_hat_wait_for_event()`) waits for the next epoch,
  time mark or timepulse for at most a given time, for code with work to do
  between waits. The result tells a timeout apart from a wait that is over
  ([#48](https://github.com/jimmypaputto/gnsshat/pull/48))
- Python `GnssHat.close()` and `GnssHat.closed`, so the HAT can be released
  without a `with` block. Leaving a `with` block calls `close()`
  ([#48](https://github.com/jimmypaputto/gnsshat/pull/48))

### Changed
- **Breaking:** `waitAndGetFreshNavigation()` and `waitAndGetFreshTimeMark()`
  return `std::optional` and `timepulse()` returns `bool`, because a stopped
  wait handed back empty data that looked real. They return `std::nullopt` /
  `false` once stopped, and on HATs without the time mark input or with the
  timepulse disabled; the C waits and Python follow with `false` / `None`
  ([#48](https://github.com/jimmypaputto/gnsshat/pull/48))
- `start()` on the RTK HAT now fails when `rtk.mode` is `Rover` and
  `rtk.base` is set, because the base config was silently ignored. Leave
  `rtk.base` unset for a rover
  ([#46](https://github.com/jimmypaputto/gnsshat/pull/46))
- `rtk_get_full_corrections()` / `rtk_get_tiny_corrections()` in Python
  raised `RuntimeError` while the base had no data yet, and the C functions
  returned `NULL` for that case too. They now return `[]` / `count == 0`, and
  fail only when the HAT is not an RTK base
  ([#48](https://github.com/jimmypaputto/gnsshat/pull/48))
- Python `start()` raised `RuntimeError` instead of returning `False` when the
  library rejected the config or startup failed, unlike the C/C++ API. It now
  returns `False`; malformed config dicts still raise `TypeError` / `ValueError`
  ([#48](https://github.com/jimmypaputto/gnsshat/pull/48))
- `jp_gnss_gnss_config_init()` enabled the timepulse while Python left it off
  and `TimepulsePinConfig::active` in C++ had no default. All three now keep
  the timepulse disabled unless it is explicitly activated
  ([#48](https://github.com/jimmypaputto/gnsshat/pull/48))
- Python methods on a closed `GnssHat` now raise `RuntimeError("GnssHat is
  closed")` instead of "GNSS HAT not initialized", and calling `__init__()` on
  an initialized object raises instead of opening the HAT a second time
  ([#48](https://github.com/jimmypaputto/gnsshat/pull/48))

### Fixed
- `start()` threw `Unknown configuration key size` for the navigation filters
  `fixMode`, `pdopMask_x10`, `tdopMask_x10`, `pAccMask_m` and `tAccMask_m`
  (and their C / Python equivalents), because their sizes were missing from
  the UBX-CFG-VALGET key table used to verify the written configuration. The
  table is gone: the value size is now read from the key ID, so a key added
  later cannot hit this again
- `start()` threw `std::runtime_error` when the TX-READY GPIO line could not
  be requested, and other GPIO failures (e.g. a gpiochip that cannot be
  opened) terminated the process, also in `enableTimepulse()`. Both now return
  `false` with the reason on stderr
  ([#52](https://github.com/jimmypaputto/gnsshat/pull/52))
- A UBX frame with a valid checksum but a payload too short for its message
  was read past its end (navigation, RF and geofencing data), and for
  UBX-CFG-VALGET threw out of `start()` or terminated the process from the
  receive thread. Such frames are now dropped
  ([#52](https://github.com/jimmypaputto/gnsshat/pull/52))
- `GnssConfig::rtk` was never validated: `Base` mode without `rtk.base`
  configured the module as a rover, invalid base parameters were accepted and
  `rtk` on the L1 GNSS HAT was ignored. `start()` now rejects these configs
  with a message on stderr and leaves `rtk()` null after a failed start
  ([#46](https://github.com/jimmypaputto/gnsshat/pull/46))
- Projects using gnsshat through `add_subdirectory()` or `FetchContent` could
  not find `<jimmypaputto/...>` headers, or silently took them from a
  system-wide install, unless `BUILD_EXAMPLES` was on. The build tree now
  always provides the installed `include/jimmypaputto` layout
- Building on a Raspberry Pi Compute Module 5 stopped with "Unsupported
  platform", because the platform auto-detection only knew the Raspberry Pi 4
  and 5 model names. A Compute Module 5 is now built as a Raspberry Pi 5
  ([#51](https://github.com/jimmypaputto/gnsshat/pull/51))
- Python `get_gpsd_device_path()` returned `''` instead of the documented
  `None` when gpsd forwarding was not running, because the C wrapper passes an
  empty string. The empty path is now mapped to `None`
  ([#48](https://github.com/jimmypaputto/gnsshat/pull/48))
- Deleting a HAT (`delete`, `jp_gnss_hat_destroy()`) while another thread was
  blocked in `waitAndGetFresh*()`, `timepulse()` or `joinForwardForGpsd()`
  destroyed the object under that thread, and `timepulse()` could not be woken
  at all. Deletion now wakes these calls and waits for them to return
  ([#48](https://github.com/jimmypaputto/gnsshat/pull/48))
- `stopForwardForGpsd()` and status reads could race with
  `joinForwardForGpsd()`. Forwarder ownership is now mutex-protected and
  status uses an atomic flag independent of the join; only one concurrent
  joiner is supported
  ([#48](https://github.com/jimmypaputto/gnsshat/pull/48))
- Leaving a Python `with GnssHat()` block while another thread was blocked in
  `wait_and_get_fresh_*()`, `timepulse()` or `join_forward_for_gpsd()` freed
  the HAT under that thread. `close()` now ends those waits with `None` /
  `False` and waits for running calls before releasing the HAT
  ([#48](https://github.com/jimmypaputto/gnsshat/pull/48))
- The "Unknown HAT" message printed before `IGnssHat::create()` terminates
  the process was lost whenever stdout was not a terminal (systemd, Docker,
  ROS launch), because it was buffered. It now goes to stderr and names the
  detected product
  ([#48](https://github.com/jimmypaputto/gnsshat/pull/48))
- Ctrl+C did not end a Python `wait_and_get_fresh_*()`, `timepulse()` or
  `join_forward_for_gpsd()` until the next event, and never without data,
  because Python signal handlers run only between bytecodes. These calls now
  run them while they wait, so `KeyboardInterrupt` ends them within 100 ms
  ([#48](https://github.com/jimmypaputto/gnsshat/pull/48))
- Python calls that can block, such as `start()` and the resets, held the GIL
  and froze every other Python thread. They now release it
  ([#48](https://github.com/jimmypaputto/gnsshat/pull/48))
- Leaving the `with` block of a Python NTRIP class could hang when a thread was
  logging through a Python callback, because the threads were joined with the
  GIL held. They are now joined without it
  ([#48](https://github.com/jimmypaputto/gnsshat/pull/48))
- `enableTimepulse()` terminated the process when GPIO 5 was taken, e.g. by the
  kernel PPS driver, although it returns `bool` and Python documents a
  `RuntimeError`. It now returns `false`, and Python raises
  ([#48](https://github.com/jimmypaputto/gnsshat/pull/48))
- With `FallingEdgeAtTopOfSecond`, `timepulse()` returned at the end of the
  pulse instead of at the top of the second, because the library always
  listened for the rising edge. It now listens for the edge the configured
  polarity puts at the top of the second
  ([#48](https://github.com/jimmypaputto/gnsshat/pull/48))
- With the timepulse enabled, its interrupt thread kept one CPU core busy,
  because it polled the GPIO line with a zero timeout that returns at once.
  It now blocks on the line for up to 100 ms per wait
  ([#48](https://github.com/jimmypaputto/gnsshat/pull/48))
- A signal handled by the application, e.g. SIGINT or SIGTERM, could run in a
  library thread and interrupt its blocking I/O, which then failed like a
  device error. Threads started by the library now block all asynchronous
  signals, so signals reach only the application's threads
  ([#48](https://github.com/jimmypaputto/gnsshat/pull/48))
- The C and C++ `timepulse-interrupt` examples spun printing "Timepulse not
  enabled", because they never called `enableTimepulse()`. They now enable the
  timepulse interrupt after `start()` and exit if that fails
  ([#47](https://github.com/jimmypaputto/gnsshat/pull/47))
- `examples/python/ntrip_server.py` never configured the receiver and always
  exited with "Failed to connect", because it skipped `start()` and misread
  `NtripServer.connect()`. It now starts the HAT as a base and checks
  `connect()` for an exception instead of its return value
  ([#47](https://github.com/jimmypaputto/gnsshat/pull/47))
- `examples/python/config_from_json.py` could not find `res/config.json` when
  run from outside `examples/python`. Relative paths are now also looked up
  next to the script
  ([#47](https://github.com/jimmypaputto/gnsshat/pull/47))
- `gnsshat-rtk-base.service` only allowed `/dev/gpiochip4`, so on a Pi 4 the
  service had no GPIO access. The unit now allows `char-gpiochip`, which
  covers every Raspberry Pi model and kernel
  ([#47](https://github.com/jimmypaputto/gnsshat/pull/47))
- `gnsshat-rtk-base` silently ran without TLS when `[ntrip.tls]` was enabled
  but the build lacked `NTRIP_TLS_SUPPORT`, the caster certificate was not set
  or could not be loaded. It now exits with code 78 (EX_CONFIG) instead
  ([#47](https://github.com/jimmypaputto/gnsshat/pull/47))

### Removed
- **Breaking:** `enableTimeMarkTrigger()`, `disableTimeMarkTrigger()`,
  `triggerTimeMark()` and `ETimeMarkTriggerEdge`, with their C
  (`jp_gnss_hat_*_time_mark_trigger()`, `jp_gnss_hat_trigger_time_mark()`,
  `jp_gnss_time_mark_trigger_edge_t`) and Python
  (`enable_time_mark_trigger()`, `disable_time_mark_trigger()`,
  `trigger_time_mark()`, `TimeMarkTriggerEdge`) counterparts. They drove
  EXTINT from GPIO 17, but on the TIME HAT EXTINT is an external input that
  is not connected to the Raspberry Pi GPIO. Time marks still come through
  `timeMark()` / `waitAndGetFreshTimeMark()`
  ([#50](https://github.com/jimmypaputto/gnsshat/pull/50))

## [1.2.0] - 2026-10-16

### Added
- gnsshat can be pulled into another CMake project with `add_subdirectory()`
  or `FetchContent`. Paths no longer assume a top-level build, and the install,
  CMake package, pkg-config, ldconfig and `uninstall` rules are skipped then

### Changed
- The CMake package is now `gnsshat` with the imported target
  `gnsshat::gnsshat`, replacing `GnssHat` / `GnssHat::GnssHat`. Breaking for
  CMake consumers only: the library file and the pkg-config name stay `gnsshat`
- `BUILD_TOOLS` now defaults to OFF, because the quick-start build failed
  without `toml11`. Enable the CLI tools with `-DBUILD_TOOLS=ON`

### Fixed
- Navigation notifications fired twice per epoch, because every SPI drain pass
  notified and the module sends its output in two bursts. They now fire only
  after a buffer carrying NAV-PVT is parsed
  ([#42](https://github.com/jimmypaputto/gnsshat/pull/42))
- gpsd bridge forwarded empty NMEA after boot when the GNSS engine came up
  stopped. Startup now ends with a controlled GNSS start (`UBX-CFG-RST` 0x09)
  and the hot-start reset waits 1 s for the receiver
  ([#40](https://github.com/jimmypaputto/gnsshat/issues/40))
- SPI receive loop could stall for a whole epoch and drop buffered data when a
  TX-READY edge was missed during parsing. The drain now ends on the module's
  0xFF idle padding instead of the edge, and resumes at the buffer limit
  instead of discarding the buffer
- NMEA forwarding for gpsd ran on a free-running 1 s timer and drifted against
  the navigation epoch, causing a -1 s chrony step every ~30 minutes. The
  forwarder now waits on the navigation notifier and emits one deduplicated
  sentence set per epoch
  ([#38](https://github.com/jimmypaputto/gnsshat/issues/38))
- `find_package(gnsshat)` failed for TLS builds, because the exported target
  links `OpenSSL::SSL` and `OpenSSL::Crypto`. The package config now calls
  `find_dependency(OpenSSL)`
- A new `IGnssHat` object inherited the previous object's data (geofences,
  MON-VER firmware version, last position, time mark), because receiver data
  lived in a process-wide singleton. Each `IGnssHat` now owns its own data,
  so destroying the object and creating a new one starts clean
  ([#44](https://github.com/jimmypaputto/gnsshat/pull/44))
- The exported include directory was `<includedir>/jimmypaputto`, one level too
  deep for `#include <jimmypaputto/GnssHat.hpp>`. The CMake target and
  `gnsshat.pc` now export `<includedir>`
  ([#33](https://github.com/jimmypaputto/gnsshat/issues/33))
- gpsd could stay inactive after boot, because `jpgnss2gpsd-bridge.service`
  reported itself started before the PTY existed. The unit now stays
  activating until `/dev/jimmypaputto/gnss` is created
  ([#33](https://github.com/jimmypaputto/gnsshat/issues/33))
- gpsd bridge startup messages reached journald only when the process exited,
  with misleading timestamps. The bridge now line-buffers stdout

### Removed
- `GenericSingleton`. Receiver data, decoded UBX messages and startup state
  are now owned by each `IGnssHat` instance
  ([#44](https://github.com/jimmypaputto/gnsshat/pull/44))

## [1.1.0] - 2026-05-06

### Added
- Navigation input filters (experimental)
- NTRIP caster, client, and server with optional TLS
- CLI tools: `gnsshat-info`, `gnsshat-probe`
- `gnsshat-rtk-base` - RTK base station tool with TOML config and a systemd service unit
- Helpers for reading the HAT EEPROM device-tree entries without instantiating `IGnssHat` - JimmyPaputto::Hat namespace
- Many CMake fixes including Version.hpp generation for single version source
- CI workflows for self hosted services including RPI4, RPI5 and x64 machine for more frequent checks

### Changed
- Tests link against shared library instead of recompiling sources
- Visualization app: new **Altitude** tab - one-axis tape altimeter
- Visualization app: Configuration tab gained a **NavigationFilters** section with an Elevation Mask slider (0–60°)
- Visualization app: per-chart light / dark theme toggle
- Visualization app: RF Analyzer no longer flickers "No RF data" when only one of `spectrum` / `rf_blocks` is present in a frame; spectrum x-axis tick density is now width-aware
- Visualization app: Relative Map and Altitude charts support mouse wheel zoom on hover plus +/- zoom buttons next to the range slider; 
- Visualization app: Grid ladder extended down to 1 cm for RTK-grade ranges
- Visualization app: Sky View and RF Analyzer theme toggles moved intoa proper `.map-info` toolbar matching the other tabs

## [1.0.0] - 2026-04-06

Initial release — C++, C, and Python driver library for NEO-M9N, NEO-F10T,
and NEO-F9P GNSS HATs. Includes UBX protocol support, navigation, RTK,
geofencing, time base/mark, timepulse, gpsd forwarding, examples, and a
Flask visualization app.
