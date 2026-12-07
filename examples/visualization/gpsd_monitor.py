# Jimmy Paputto 2026
"""gpsd and chrony status of the gpsd tab: a client of the gpsd JSON protocol
(as cgps and gpsmon are) and `chronyc -c`. Neither needs root."""

import json
import math
import os
import sys
from collections import deque

_patcher = None
if 'eventlet' in sys.modules:
    from eventlet import patcher as _patcher
if _patcher is not None and _patcher.is_monkey_patched('socket'):
    socket = _patcher.original('socket')
    subprocess = _patcher.original('subprocess')
    threading = _patcher.original('threading')
    time = _patcher.original('time')
else:
    import socket
    import subprocess
    import threading
    import time

GPSD_HOST = '127.0.0.1'
GPSD_PORT = 2947
GPSD_CONTROL_SOCKET = '/run/gpsd.sock'
GPSD_CONTROL_TIMEOUT_S = 10.0
WATCH = b'?WATCH={"enable":true,"json":true,"nmea":true,"pps":true};\n'

TICK_S = 1.0
RECONNECT_S = 2.0
CHRONY_PERIOD_S = 2.0
CHRONYC_TIMEOUT_S = 2.0

OFFSET_HISTORY = 1200
NMEA_HISTORY = 60
MAX_LINE = 64 * 1024

GNSS_NAMES = {0: 'GPS', 1: 'SBAS', 2: 'Galileo', 3: 'BeiDou', 4: 'IMES',
              5: 'QZSS', 6: 'GLONASS', 7: 'NavIC'}

TPV_FIELDS = ('device', 'mode', 'status', 'time', 'leapseconds', 'lat', 'lon',
              'altHAE', 'altMSL', 'speed', 'track', 'climb',
              'ept', 'epx', 'epy', 'epv', 'eph', 'eps')
SKY_DOPS = ('hdop', 'vdop', 'pdop', 'tdop', 'gdop', 'xdop', 'ydop')
DEVICE_FIELDS = ('path', 'driver', 'subtype', 'activated', 'bps', 'parity',
                 'stopbits', 'cycle', 'native', 'flags')


def _offset_ns(msg):
    """GPS time of the event minus the system time it was seen at."""
    try:
        return ((int(msg['real_sec']) - int(msg['clock_sec'])) * 1_000_000_000
                + int(msg['real_nsec']) - int(msg['clock_nsec']))
    except (KeyError, TypeError, ValueError):
        return None


def _float(text):
    try:
        value = float(text)
    except (TypeError, ValueError):
        return None
    return value if math.isfinite(value) else None


def _int(text, base=10):
    try:
        return int(text, base)
    except (TypeError, ValueError):
        return None


def _chronyc(*args):
    """Rows of `chronyc -c -n <args>`; raises OSError / CalledProcessError."""
    result = subprocess.run(
        ('chronyc', '-c', '-n', *args), capture_output=True, text=True,
        timeout=CHRONYC_TIMEOUT_S, check=True)
    return [line.split(',') for line in result.stdout.splitlines() if line]


def read_chrony():
    """Tracking and sources of chronyd, or why they are not there."""
    try:
        tracking = _chronyc('tracking')
        sources = _chronyc('sources')
        stats = _chronyc('sourcestats')
    except FileNotFoundError:
        return {'available': False, 'error': 'chronyc not installed'}
    except subprocess.TimeoutExpired:
        return {'available': False, 'error': 'chronyc timed out'}
    except subprocess.CalledProcessError as e:
        message = (e.stderr or e.stdout or '').strip() or f'exit code {e.returncode}'
        return {'available': False, 'error': f'chronyc: {message}'}
    except OSError as e:
        return {'available': False, 'error': str(e)}

    result = {'available': True, 'tracking': None, 'sources': []}
    row = tracking[0] if tracking else []
    if len(row) >= 14:
        result['tracking'] = {
            'ref_id': row[0],
            'ref_name': row[1],
            'stratum': _int(row[2]),
            'ref_time': _float(row[3]),
            'system_time_s': _float(row[4]),
            'last_offset_s': _float(row[5]),
            'rms_offset_s': _float(row[6]),
            'frequency_ppm': _float(row[7]),
            'residual_freq_ppm': _float(row[8]),
            'skew_ppm': _float(row[9]),
            'root_delay_s': _float(row[10]),
            'root_dispersion_s': _float(row[11]),
            'update_interval_s': _float(row[12]),
            'leap_status': row[13],
        }

    stats_by_name = {}
    for row in stats:
        if len(row) >= 8:
            stats_by_name[row[0]] = {
                'samples': _int(row[1]),
                'runs': _int(row[2]),
                'span_s': _int(row[3]),
                'frequency_ppm': _float(row[4]),
                'freq_skew_ppm': _float(row[5]),
                'offset_s': _float(row[6]),
                'std_dev_s': _float(row[7]),
            }
    for row in sources:
        if len(row) < 10:
            continue
        result['sources'].append({
            'mode': row[0],
            'state': row[1],
            'name': row[2],
            'stratum': _int(row[3]),
            'poll': _int(row[4]),
            'reach': _int(row[5], 8),
            'last_rx_s': _int(row[6]),
            'adjusted_offset_s': _float(row[7]),
            'measured_offset_s': _float(row[8]),
            'error_s': _float(row[9]),
            'stats': stats_by_name.get(row[2]),
        })
    return result


class GpsdMonitor:
    """Watches gpsd and chrony while somebody looks at them.

    `publish(payload, sids)` sends a tick to the given Socket.IO sessions.
    A session that has just started viewing gets the whole NMEA and offset
    history, the others only what arrived since the previous tick.
    """

    def __init__(self, publish, host=GPSD_HOST, port=GPSD_PORT):
        self._publish = publish
        self._host = host
        self._port = port
        self._lock = threading.Lock()
        self._viewers = set()
        self._primed = set()
        self._thread = None
        self._reset()

    def _reset(self):
        self._sock = None
        self._buffer = b''
        self._next_connect = 0.0
        self._next_chrony = 0.0
        self._gpsd = {'connected': False, 'error': None, 'version': None}
        self._devices = {}
        self._tpv = None
        self._sky = None
        self._pps = None
        self._toff = None
        self._chrony = None
        self._offsets = deque(maxlen=OFFSET_HISTORY)
        self._nmea = deque(maxlen=NMEA_HISTORY)
        self._new_offsets = []
        self._new_nmea = []

    def view(self, sid, on):
        with self._lock:
            if not on:
                self._viewers.discard(sid)
                self._primed.discard(sid)
                return
            self._viewers.add(sid)
            if self._thread is None:
                self._thread = threading.Thread(
                    target=self._run, name='gpsd-monitor', daemon=True)
                self._thread.start()

    def _sessions(self):
        """(new viewers, primed viewers), or None when the thread has to end."""
        with self._lock:
            if not self._viewers:
                self._thread = None
                return None
            fresh = self._viewers - self._primed
            primed = self._viewers & self._primed
            self._primed |= fresh
            return fresh, primed

    def _run(self):
        self._reset()
        try:
            while True:
                deadline = time.monotonic() + TICK_S
                self._read_gpsd(deadline)
                if time.monotonic() >= self._next_chrony:
                    self._next_chrony = time.monotonic() + CHRONY_PERIOD_S
                    self._chrony = read_chrony()
                sessions = self._sessions()
                if sessions is None:
                    return
                self._send(*sessions)
                rest = deadline - time.monotonic()
                if rest > 0 and self._sock is None:
                    time.sleep(rest)
        except Exception as e:
            print(f"gpsd monitor: {e}")
            with self._lock:
                self._thread = None
                self._primed.clear()
        finally:
            self._disconnect(None)

    def _send(self, fresh, primed):
        base = {
            'gpsd': dict(self._gpsd),
            'devices': list(self._devices.values()),
            'tpv': self._tpv,
            'sky': self._sky,
            'pps': self._pps,
            'toff': self._toff,
            'chrony': self._chrony,
        }
        if fresh:
            self._publish(dict(base, history=True, offsets=list(self._offsets),
                               nmea=list(self._nmea)), fresh)
        if primed:
            self._publish(dict(base, history=False, offsets=self._new_offsets,
                               nmea=self._new_nmea), primed)
        self._new_offsets = []
        self._new_nmea = []

    def _connect(self):
        if time.monotonic() < self._next_connect:
            return
        self._next_connect = time.monotonic() + RECONNECT_S
        try:
            sock = socket.create_connection((self._host, self._port), timeout=1.0)
            sock.sendall(WATCH)
        except OSError as e:
            self._gpsd['error'] = (f'gpsd not reachable on {self._host}:{self._port}'
                                   f' ({e.strerror or e})')
            return
        self._sock = sock
        self._buffer = b''
        self._gpsd.update(connected=True, error=None)

    def _disconnect(self, error):
        if self._sock is not None:
            try:
                self._sock.close()
            except OSError:
                pass
        self._sock = None
        self._gpsd.update(connected=False, error=error)
        self._devices = {}

    def _read_gpsd(self, deadline):
        if self._sock is None:
            self._connect()
        while self._sock is not None:
            rest = deadline - time.monotonic()
            if rest <= 0:
                return
            try:
                self._sock.settimeout(rest)
                data = self._sock.recv(65536)
            except socket.timeout:
                return
            except OSError as e:
                self._disconnect(f'gpsd connection lost ({e.strerror or e})')
                return
            if not data:
                self._disconnect('gpsd closed the connection')
                return
            self._buffer += data
            *lines, self._buffer = self._buffer.split(b'\n')
            if len(self._buffer) > MAX_LINE:
                self._buffer = b''
            for line in lines:
                self._handle_line(line.strip())

    def _handle_line(self, raw):
        if not raw:
            return
        text = raw.decode('ascii', 'replace')
        if text[0] in '$!':
            sample = (time.time(), text)
            self._nmea.append(sample)
            self._new_nmea.append(sample)
            return
        if text[0] != '{':
            return
        try:
            msg = json.loads(text)
        except ValueError:
            return
        handler = getattr(self, '_on_' + str(msg.get('class', '')).lower(), None)
        if handler is not None:
            handler(msg)

    def _on_version(self, msg):
        self._gpsd['version'] = msg.get('release')

    def _on_devices(self, msg):
        self._devices = {}
        for device in msg.get('devices') or []:
            self._on_device(device)

    def _on_device(self, msg):
        path = msg.get('path')
        if not path:
            return
        device = self._devices.setdefault(path, {})
        device.update({k: msg[k] for k in DEVICE_FIELDS if k in msg})

    def _on_tpv(self, msg):
        self._tpv = {k: msg[k] for k in TPV_FIELDS if k in msg}

    def _on_sky(self, msg):
        sky = dict(self._sky or {})
        sky.update({k: msg[k] for k in SKY_DOPS if k in msg})
        satellites = msg.get('satellites')
        if satellites is not None:
            per_gnss = {}
            for sat in satellites:
                name = GNSS_NAMES.get(sat.get('gnssid'), 'Other')
                counts = per_gnss.setdefault(name, {'seen': 0, 'used': 0})
                counts['seen'] += 1
                counts['used'] += bool(sat.get('used'))
            sky['constellations'] = per_gnss
            sky['nSat'] = len(satellites)
            sky['uSat'] = sum(c['used'] for c in per_gnss.values())
        for k in ('nSat', 'uSat'):
            if k in msg:
                sky[k] = msg[k]
        self._sky = sky

    def _on_pps(self, msg):
        self._pps = self._timing(msg, 'pps')

    def _on_toff(self, msg):
        self._toff = self._timing(msg, 'toff')

    def _timing(self, msg, kind):
        offset = _offset_ns(msg)
        if offset is None:
            return None
        sample = (int(msg['clock_sec']) + int(msg['clock_nsec']) / 1e9, kind, offset)
        self._offsets.append(sample)
        self._new_offsets.append(sample)
        return {
            'device': msg.get('device'),
            'offset_ns': offset,
            'real_sec': msg.get('real_sec'),
            'precision': msg.get('precision'),
            'qErr': msg.get('qErr'),
        }


def gpsd_control(command, path, control_socket=GPSD_CONTROL_SOCKET):
    """Add ('+') or remove ('-') a device of a running gpsd, as gpsdctl does.

    gpsd frees a device that is missing when it starts and keeps reading the
    old PTY after the forwarder made a new one, so the app adds the device
    again each time it starts forwarding. gpsd answers '+' only after it has
    opened the device, which takes a few seconds. Returns an error, or None.
    """
    if not os.path.exists(control_socket):
        return f'gpsd control socket {control_socket} not found, is gpsd running?'
    try:
        with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as sock:
            sock.settimeout(GPSD_CONTROL_TIMEOUT_S)
            sock.connect(control_socket)
            sock.sendall(f'{command}{path}\n'.encode())
            reply = sock.recv(256).decode('ascii', 'replace').strip()
    except OSError as e:
        return f'gpsd control socket: {e.strerror or e}'
    if '"ACK"' not in reply:
        return f'gpsd refused {command}{path}: {reply or "no reply"}'
    return None


def device_target(path):
    """The PTY a symlink such as /dev/jimmypaputto/gnss points to, or None."""
    try:
        return os.path.realpath(path) if os.path.islink(path) else None
    except OSError:
        return None
