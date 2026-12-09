# Jimmy Paputto 2026
"""NTRIP in plain Python: client, caster, server and source table.

Used in ros2 mode, where the gnsshat Python module is usually not installed
(for example in the jp-gnss-hat Docker image). The classes have the methods of
gnsshat.NtripClient, NtripCaster and NtripServer that app.py calls, so the rest
of the app works the same with either of them.
"""

import base64
import binascii
import sys
import time
from collections import Counter, deque


def _native_modules():
    """socket, ssl and threading that really block a thread, also under eventlet.

    The threads below are OS threads. With the modules patched by eventlet they
    would block on its event loop, which runs in another thread.
    """
    import socket
    import ssl
    import threading
    patcher = sys.modules.get('eventlet.patcher')
    if patcher is None or not patcher.is_monkey_patched('socket'):
        return socket, ssl, threading
    patched_socket = socket
    socket = patcher.original('socket')
    sys.modules['socket'] = socket  # ssl.SSLSocket is derived from socket.socket
    try:
        ssl = patcher.original('ssl')
    finally:
        sys.modules['socket'] = patched_socket
    return socket, ssl, patcher.original('threading')


socket, ssl, threading = _native_modules()

ERROR, WARNING, INFO, DEBUG = range(4)  # the same levels as in gnsshat

USER_AGENT = 'NTRIP GnssHat/1.0'
CONNECT_TIMEOUT_S = 5.0
ANSWER_TIMEOUT_S = 10.0   # for a caster's answer and for a rover's request
SEND_TIMEOUT_S = 10.0     # a peer that takes longer is considered dead
POLL_S = 0.5              # how soon a blocked thread notices disconnect()
SILENCE_S = 60.0          # with auto-reconnect: no data for so long means a dead link
MAX_HEAD_BYTES = 16384
MAX_QUEUED_EPOCHS = 30    # waiting to be sent to one peer
ICY_OK = (b'ICY 200 OK\r\n'
          b'Content-Type: gnss/data\r\n'
          b'Cache-Control: no-store\r\n'
          b'\r\n')


class NtripError(RuntimeError):
    """The connection could not be made or was lost; the text says why."""


# ─── RTCM 3 ───────────────────────────────────────────────────────────────

def _crc24q_table():
    table = []
    for byte in range(256):
        crc = byte << 16
        for _ in range(8):
            crc <<= 1
            if crc & 0x1000000:
                crc ^= 0x1864CFB
        table.append(crc)
    return table


_CRC24Q_TABLE = _crc24q_table()


def crc24q(data):
    """CRC-24Q of `data`; 0 for a whole RTCM 3 frame with a correct CRC."""
    crc = 0
    for byte in data:
        crc = ((crc << 8) & 0xFFFFFF) ^ _CRC24Q_TABLE[(crc >> 16) ^ byte]
    return crc


def message_type(frame):
    """RTCM message number of a frame, e.g. 1077."""
    return frame[3] << 4 | frame[4] >> 4 if len(frame) >= 8 else 0


class Rtcm3Parser:
    """Cuts a byte stream into RTCM 3 frames and drops everything else."""

    def __init__(self):
        self._buffer = bytearray()

    def feed(self, data):
        """Add received bytes, return the list of frames completed by them."""
        buf = self._buffer
        buf += data
        frames = []
        pos = 0
        while True:
            pos = buf.find(0xD3, pos)
            if pos < 0:
                pos = len(buf)
                break
            if len(buf) - pos < 3:
                break
            if buf[pos + 1] & 0xFC:  # reserved bits, always 0 in a real frame
                pos += 1
                continue
            end = pos + 3 + ((buf[pos + 1] & 0x03) << 8 | buf[pos + 2]) + 3
            if len(buf) < end:
                break
            frame = bytes(buf[pos:end])
            if crc24q(frame) == 0:
                frames.append(frame)
                pos = end
            else:
                pos += 1
        del buf[:pos]
        return frames


# ─── HTTP ─────────────────────────────────────────────────────────────────

class _Chunks:
    """Decoder of `Transfer-Encoding: chunked`."""

    def __init__(self):
        self._buffer = bytearray()
        self._left = 0  # bytes missing in the current chunk
        self.finished = False

    def feed(self, data):
        buf = self._buffer
        buf += data
        out = bytearray()
        while buf and not self.finished:
            if self._left:
                part = buf[:self._left]
                del buf[:len(part)]
                self._left -= len(part)
                out += part
                continue
            line, eol, rest = buf.partition(b'\n')
            if not eol:
                if len(buf) > 1024:
                    raise NtripError('Malformed answer (chunk size)')
                break
            buf[:] = rest
            line = line.partition(b';')[0].strip()
            if not line:  # the line end that closes each chunk
                continue
            try:
                self._left = int(line, 16)
            except ValueError:
                raise NtripError('Malformed answer (chunk size)') from None
            self.finished = self._left == 0
        return bytes(out)


def _parse_headers(lines):
    headers = {}
    for line in lines:
        name, colon, value = line.decode('latin-1').partition(':')
        if colon:
            headers[name.strip().lower()] = value.strip()
    return headers


def _is_chunked(headers):
    return 'chunked' in headers.get('transfer-encoding', '').lower()


def _recv_before(sock, deadline):
    left = deadline - time.monotonic()
    if left <= 0:
        raise TimeoutError
    sock.settimeout(left)
    return sock.recv(4096)


def _read_answer(sock):
    """Read what a caster answers: (status line, headers, data after them)."""
    deadline = time.monotonic() + ANSWER_TIMEOUT_S
    data = b''
    while b'\r\n\r\n' not in data:
        try:
            part = _recv_before(sock, deadline)
        except TimeoutError:
            raise NtripError('The caster did not answer') from None
        if not part:
            if not data:
                raise NtripError('The caster closed the connection')
            break  # e.g. "ERROR - Bad Password" of NTRIP 1.0
        data += part
        status, eol, rest = data.partition(b'\r\n')
        if eol and status.startswith((b'ICY 200', b'SOURCETABLE')):
            # NTRIP 1.0: there may be no headers and no empty line. Headers, if
            # any, stay in the data, where both parsers skip them.
            return status.decode('latin-1'), {}, rest
        if len(data) > MAX_HEAD_BYTES:
            raise NtripError('The answer does not look like NTRIP')
    head, _, rest = data.partition(b'\r\n\r\n')
    lines = head.split(b'\r\n')
    return lines[0].decode('latin-1').strip(), _parse_headers(lines[1:]), rest


def _is_ok(status):
    parts = status.split()
    return status.startswith('ICY 200') or (
        len(parts) >= 2 and parts[0].startswith('HTTP/') and parts[1] == '200')


def _refusal(status, mountpoint):
    """What an answer other than OK means, in words for the user."""
    code = status.split()[1:2]
    if code == ['401']:
        return 'Authentication failed (401 Unauthorized)'
    if code == ['404'] and mountpoint:
        return f'Mountpoint "{mountpoint}" not found (404)'
    return f'The caster answered: {status}'


def _request(method, host, port, mountpoint, username, password, *headers):
    if not mountpoint.isprintable() or ' ' in mountpoint:
        raise NtripError('The mountpoint name is not valid')
    lines = [f'{method} /{mountpoint} HTTP/1.1',
             f'Host: {host}:{port}',
             'Ntrip-Version: Ntrip/2.0',
             f'User-Agent: {USER_AGENT}']
    if username or password:
        token = base64.b64encode(f'{username}:{password}'.encode()).decode()
        lines.append(f'Authorization: Basic {token}')
    return '\r\n'.join([*lines, *headers, '', '']).encode()


def _reason(error):
    return getattr(error, 'strerror', None) or str(error)


def _connect(host, port, use_tls, verify_peer, timeout):
    try:
        sock = socket.create_connection((host, port), timeout)
    except (socket.gaierror, UnicodeError):
        raise NtripError(f'Cannot resolve hostname: {host}') from None
    except ConnectionRefusedError:
        raise NtripError(f'Connection refused to {host}:{port}') from None
    except (OSError, OverflowError) as e:
        raise NtripError(f'Cannot connect to {host}:{port}: {_reason(e)}') from None
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_KEEPALIVE, 1)
    sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
    if not use_tls:
        return sock
    context = ssl.create_default_context()
    if not verify_peer:
        context.check_hostname = False
        context.verify_mode = ssl.CERT_NONE
    try:
        return context.wrap_socket(sock, server_hostname=host)
    except (OSError, ValueError) as e:  # ssl.SSLError is an OSError
        sock.close()
        reason = getattr(e, 'verify_message', '') or getattr(e, 'reason', '') or e
        raise NtripError(f'TLS handshake with {host}:{port} failed: {reason}') from None


def _shut_down(sock):
    """End a connection, from any thread; the one that owns the socket closes it."""
    try:
        sock.shutdown(socket.SHUT_RDWR)
    except OSError:
        pass


def _hang_up(sock):
    _shut_down(sock)
    sock.close()


def _discard_input(sock):
    """Throw away what the peer sent (e.g. GGA); NtripError when it hung up."""
    sock.setblocking(False)
    try:
        while sock.recv(4096):
            pass
        raise NtripError('The peer closed the connection')
    except (BlockingIOError, ssl.SSLWantReadError, ssl.SSLWantWriteError):
        pass
    finally:
        sock.settimeout(SEND_TIMEOUT_S)


def fetch_sourcetable(host, port=2101, username='', password='', timeout_ms=10000,
                      use_tls=False, verify_peer=True):
    """Return the mountpoints offered by a caster as a list of dicts."""
    timeout = timeout_ms / 1000.0
    sock = _connect(host, port, use_tls, verify_peer, timeout)
    try:
        sock.sendall(_request('GET', host, port, '', username, password,
                              'Accept: */*', 'Connection: close'))
        status, headers, data = _read_answer(sock)
        if not (_is_ok(status) or status.startswith('SOURCETABLE 200')):
            raise NtripError(_refusal(status, ''))
        chunks = _Chunks() if _is_chunked(headers) else None
        table = bytearray()
        deadline = time.monotonic() + timeout
        while True:
            table += chunks.feed(data) if chunks else data
            if b'ENDSOURCETABLE' in table or (chunks and chunks.finished):
                break
            data = _recv_before(sock, deadline)
            if not data:
                break
    except TimeoutError:
        raise NtripError('The caster did not send the whole list') from None
    except OSError as e:
        raise NtripError(f'Connection lost: {_reason(e)}') from None
    finally:
        _hang_up(sock)

    def number(text):
        try:
            return float(text)
        except ValueError:
            return 0.0

    entries = []
    for line in table.decode('utf-8', 'replace').splitlines():
        parts = line.strip().split(';')
        if parts[0] != 'STR' or len(parts) < 4:
            continue
        parts += [''] * (11 - len(parts))
        entries.append({
            'mountpoint': parts[1],
            'identifier': parts[2],
            'format': parts[3],
            'format_details': parts[4],
            'carrier': parts[5],
            'nav_system': parts[6],
            'latitude': number(parts[9]),
            'longitude': number(parts[10]),
        })
    return entries


def make_gga(lat, lon, alt):
    """NMEA GGA sentence that tells the caster where the rover is."""
    def angle(value, width):
        minutes = round(abs(value) * 60.0, 7)
        degrees = int(minutes // 60.0)
        return f'{degrees:0{width}d}{minutes - degrees * 60.0:010.7f}'

    now = time.strftime('%H%M%S', time.gmtime())
    body = (f'GPGGA,{now}.00,'
            f'{angle(lat, 2)},{"N" if lat >= 0 else "S"},'
            f'{angle(lon, 3)},{"E" if lon >= 0 else "W"},'
            f'1,12,1.0,{alt:.2f},M,0.0,M,,')
    checksum = 0
    for byte in body.encode():
        checksum ^= byte
    return f'${body}*{checksum:02X}\r\n'.encode()


# ─── Common parts ─────────────────────────────────────────────────────────

class _Stats:
    """Counters shown in the NTRIP tab."""

    def __init__(self):
        self._lock = threading.Lock()
        self.reset()

    def reset(self):
        with self._lock:
            self._bytes = {'tx': 0, 'rx': 0}
            self._frames = {'tx': 0, 'rx': 0}
            self._types = Counter()
            self._started = None
            self._last_frame = None
            self._intervals = 0
            self._interval_sum = 0.0
            self._interval_max = 0.0

    def start(self):
        with self._lock:
            self._started = time.monotonic()

    def count(self, direction, size, frames):
        now = time.monotonic()
        with self._lock:
            self._bytes[direction] += size
            self._frames[direction] += len(frames)
            self._types.update(map(message_type, frames))
            # As in gnsshat: received frames count one by one, sent ones by epoch
            for _ in frames if direction == 'rx' else frames[:1]:
                if self._last_frame is not None:
                    interval = now - self._last_frame
                    self._intervals += 1
                    self._interval_sum += interval
                    self._interval_max = max(self._interval_max, interval)
                self._last_frame = now

    def get(self):
        now = time.monotonic()

        def since(moment):
            return 0 if moment is None else int((now - moment) * 1000)

        with self._lock:
            return {
                'bytes_tx': self._bytes['tx'],
                'bytes_rx': self._bytes['rx'],
                'frames_tx': self._frames['tx'],
                'frames_rx': self._frames['rx'],
                'uptime_ms': since(self._started),
                'last_frame_age_ms': since(self._last_frame),
                'avg_inter_frame_ms': 1000.0 * self._interval_sum / max(self._intervals, 1),
                'max_inter_frame_ms': 1000.0 * self._interval_max,
                'message_types': dict(self._types),
            }


class _Outbox:
    """Data waiting to be sent to one peer; `put` never blocks."""

    def __init__(self):
        self._items = deque()
        self._ready = threading.Condition()

    def put(self, data):
        """Queue `data`. False, with the oldest item dropped, when it was full."""
        with self._ready:
            fits = len(self._items) < MAX_QUEUED_EPOCHS
            if not fits:
                self._items.popleft()
            self._items.append(data)
            self._ready.notify()
            return fits

    def get(self, timeout):
        """Everything queued, or empty bytes after `timeout` seconds."""
        with self._ready:
            if not self._items:
                self._ready.wait(timeout)
            data = b''.join(self._items)
            self._items.clear()
            return data

    def clear(self):
        with self._ready:
            self._items.clear()


class _Endpoint:
    def __init__(self):
        self._stats = _Stats()
        self._stop = threading.Event()
        self._log_level = WARNING
        self._log_callback = None

    def set_log_level(self, level):
        self._log_level = level

    def set_log_callback(self, callback):
        self._log_callback = callback

    def get_stats(self):
        return self._stats.get()

    def _log(self, level, text):
        callback = self._log_callback
        if callback is not None and level <= self._log_level:
            callback(level, f'[{type(self).__name__}] {text}')

    def _start_thread(self, target, *args):
        thread = threading.Thread(target=target, args=args, daemon=True)
        thread.start()
        return thread


class _Link(_Endpoint):
    """A connection to a remote caster, optionally renewed when it is lost."""

    RETRY_FIRST = False  # keep trying also when the first attempt fails

    def __init__(self, host, port, mountpoint, username='', password=''):
        super().__init__()
        self._host = host
        self._port = port
        self._mountpoint = mountpoint.strip('/')
        self._username = username
        self._password = password
        self._use_tls = False
        self._verify_peer = True
        self._auto_reconnect = False
        self._initial_delay = 1.0
        self._max_delay = 30.0
        self._reconnects = 0
        self._connected = False
        self._sock = None
        self._thread = None

    def set_tls(self, enable, verify_peer=True):
        self._use_tls = enable
        self._verify_peer = verify_peer

    def set_auto_reconnect(self, enable, initial_delay_ms=1000, max_delay_ms=30000):
        self._auto_reconnect = enable
        self._initial_delay = max(initial_delay_ms, 100) / 1000.0
        self._max_delay = max(max_delay_ms, initial_delay_ms, 100) / 1000.0

    def is_connected(self):
        return self._connected

    def reconnect_count(self):
        return self._reconnects

    def connect(self):
        """Connect and start streaming in the background; NtripError on failure."""
        if self._thread is not None:
            raise NtripError('Already connected')
        self._stop.clear()
        self._reconnects = 0
        try:
            opened = self._open()
        except NtripError as e:
            self._log(ERROR, str(e))
            if not (self.RETRY_FIRST and self._auto_reconnect):
                raise
            opened = None
        self._thread = self._start_thread(self._run, opened)
        return True

    def disconnect(self):
        self._stop.set()
        sock = self._sock
        if sock is not None:
            _shut_down(sock)
        if self._thread is not None:
            # A thread that is just connecting ends by itself a bit later
            self._thread.join(timeout=2 * POLL_S)
            self._thread = None
        self._connected = False
        self._stats.reset()

    def _open(self):
        """Connect and send the request: (socket, headers, data after them)."""
        request = self._build_request()
        sock = _connect(self._host, self._port, self._use_tls,
                        self._verify_peer, CONNECT_TIMEOUT_S)
        try:
            sock.sendall(request)
            status, headers, rest = _read_answer(sock)
            if status.startswith('SOURCETABLE') or \
               'sourcetable' in headers.get('content-type', '').lower():
                # How casters say that they do not have such a mountpoint
                raise NtripError(f'Mountpoint "{self._mountpoint}" not found (404)')
            if not _is_ok(status):
                raise NtripError(_refusal(status, self._mountpoint))
        except NtripError:
            _hang_up(sock)
            raise
        except OSError as e:
            _hang_up(sock)
            raise NtripError(f'Connection lost: {_reason(e)}') from None
        self._connected = True
        self._stats.start()
        self._log(INFO, f'Connected to {self._host}:{self._port}/{self._mountpoint}')
        return sock, headers, rest

    def _run(self, opened):
        while not self._stop.is_set():
            if opened is None:
                opened = self._reopen()
                if opened is None:
                    break
            sock, headers, rest = opened
            opened = None
            self._sock = sock
            try:
                self._stream(sock, headers, rest)
            except (NtripError, OSError) as e:
                if not self._stop.is_set():
                    self._log(WARNING, f'Connection lost: {_reason(e)}')
            finally:
                self._connected = False
                self._sock = None
                _hang_up(sock)
            if not self._auto_reconnect:
                return
        if opened is not None:  # disconnect() came right after connecting
            self._connected = False
            _hang_up(opened[0])
        self._log(INFO, 'Disconnected')

    def _reopen(self):
        delay = self._initial_delay
        while not self._stop.is_set():
            self._reconnects += 1
            self._log(INFO, f'Reconnect attempt {self._reconnects} in {delay:g} s')
            if self._stop.wait(delay):
                break
            try:
                return self._open()
            except NtripError as e:
                self._log(WARNING, str(e))
            delay = min(2 * delay, self._max_delay)
        return None

    def _build_request(self):
        raise NotImplementedError

    def _stream(self, sock, headers, rest):
        """Exchange data until disconnect(); NtripError or OSError when lost."""
        raise NotImplementedError


# ─── Client (rover) ───────────────────────────────────────────────────────

class NtripClient(_Link):
    """Receives corrections from a caster."""

    def __init__(self, host, port, mountpoint, username='', password=''):
        super().__init__(host, port, mountpoint, username, password)
        self._frames = deque(maxlen=1000)
        self._gga_interval = 0.0
        self._position = None

    def set_auto_gga(self, interval_ms):
        """Send the position every `interval_ms` (0 = never)."""
        self._gga_interval = interval_ms / 1000.0

    def update_position(self, lat, lon, alt):
        self._position = (lat, lon, alt)

    def receive(self):
        """Frames received since the last call."""
        frames = []
        while self._frames:
            frames.append(self._frames.popleft())
        return frames

    def _build_request(self):
        return _request('GET', self._host, self._port, self._mountpoint,
                        self._username, self._password, 'Accept: */*')

    def _stream(self, sock, headers, rest):
        chunks = _Chunks() if _is_chunked(headers) else None
        parser = Rtcm3Parser()
        last_data = time.monotonic()
        next_gga = last_data  # the first one at once: a VRS caster waits for it
        data = rest
        while not self._stop.is_set():
            now = time.monotonic()
            if data:
                last_data = now
                frames = parser.feed(chunks.feed(data) if chunks else data)
                self._stats.count('rx', len(data), frames)
                self._frames.extend(frames)
                if chunks and chunks.finished:
                    raise NtripError('The caster ended the stream')
            elif self._auto_reconnect and now - last_data > SILENCE_S:
                raise NtripError(f'No data for {SILENCE_S:.0f} s')
            if self._gga_interval and self._position and now >= next_gga:
                next_gga = now + self._gga_interval
                sock.settimeout(SEND_TIMEOUT_S)
                sock.sendall(make_gga(*self._position))
            sock.settimeout(POLL_S)
            try:
                data = sock.recv(8192)
            except TimeoutError:
                data = b''
                continue
            if not data:
                if not self._stop.is_set():
                    raise NtripError('The caster closed the connection')
                break


# ─── Server (base, pushes to a remote caster) ─────────────────────────────

class NtripServer(_Link):
    """Sends the corrections of this base station to a caster."""

    RETRY_FIRST = True

    def __init__(self, host, port, mountpoint, username='', password=''):
        super().__init__(host, port, mountpoint, username, password)
        self._outbox = _Outbox()

    def feed(self, frames):
        """Queue one epoch; on a slow link the oldest ones are dropped."""
        if frames and self._connected:
            self._stats.count('tx', sum(map(len, frames)), frames)
            self._outbox.put(b''.join(frames))

    def _build_request(self):
        return _request('POST', self._host, self._port, self._mountpoint,
                        self._username, self._password, 'Content-Type: gnss/data')

    def _stream(self, sock, headers, rest):
        self._outbox.clear()  # corrections from before a break are useless
        sock.settimeout(SEND_TIMEOUT_S)
        while not self._stop.is_set():
            data = self._outbox.get(POLL_S)
            if data:
                sock.sendall(data)
            if not self._stop.is_set():
                _discard_input(sock)


# ─── Caster ───────────────────────────────────────────────────────────────

class _Peer:
    """A rover or a base station connected to the caster."""

    def __init__(self, sock, name):
        self.sock = sock
        self.name = name
        self.outbox = _Outbox()


class NtripCaster(_Endpoint):
    """Serves one mountpoint.

    Its data comes from feed() or from a base station that connects with POST.
    After the first feed() such stations are refused: frames of two stations
    in one stream would make it useless.
    """

    def __init__(self, host, port, mountpoint, max_clients=10):
        super().__init__()
        self._host = host
        self._port = port
        self._mountpoint = mountpoint.strip('/')
        self._max_clients = max_clients
        self._credentials = None
        self._tls = None
        self._position = (0.0, 0.0)
        self._lock = threading.Lock()
        self._listener = None
        self._threads = []
        self._peers = set()     # every open connection
        self._rovers = set()    # those that receive the stream
        self._source = None     # the base station connected with POST
        self._fed = False       # feed() was used

    @staticmethod
    def is_tls_available():
        return True

    def set_credentials(self, username, password):
        self._credentials = f'{username}:{password}'.encode()

    def set_tls(self, cert_file, key_file):
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        try:
            context.load_cert_chain(cert_file, key_file)
        except (OSError, ValueError):
            return False
        self._tls = context
        return True

    def update_position(self, lat, lon):
        self._position = (lat, lon)

    def client_count(self):
        with self._lock:
            return len(self._rovers)

    def start(self):
        listener = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        try:
            listener.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
            listener.bind((self._host, self._port))
            listener.listen(16)
        except (OSError, OverflowError) as e:
            listener.close()
            raise NtripError(f'Cannot listen on port {self._port}: {_reason(e)}') from None
        listener.settimeout(POLL_S)
        self._listener = listener
        self._stop.clear()
        self._fed = False
        self._stats.start()
        self._threads = [self._start_thread(self._accept)]
        self._log(INFO, f'Listening on {self._host}:{self._port}/{self._mountpoint}')
        return True

    def stop(self):
        self._stop.set()
        with self._lock:
            peers = list(self._peers)
            threads = list(self._threads)
        for peer in peers:
            _shut_down(peer.sock)
        # A connection that is just being opened may need longer, its thread
        # then ends by itself
        deadline = time.monotonic() + 4 * POLL_S
        for thread in threads:
            thread.join(timeout=max(0.0, deadline - time.monotonic()))
        if self._listener is not None:
            self._listener.close()
            self._listener = None
            self._log(INFO, 'Stopped')
        self._stats.reset()

    def feed(self, frames):
        """Send the corrections of one epoch to all rovers."""
        self._fed = True
        with self._lock:
            source = self._source
        if source is not None:
            self._log(WARNING, f'Base station {source.name} dropped: '
                               'the corrections now come from this HAT')
            _shut_down(source.sock)
        self._broadcast(frames)

    def _broadcast(self, frames):
        if not frames:
            return
        data = b''.join(frames)
        self._stats.count('tx', len(data), frames)
        with self._lock:
            rovers = list(self._rovers)
        for rover in rovers:
            if not rover.outbox.put(data):
                self._log(WARNING, f'Rover {rover.name} dropped: too slow')
                _shut_down(rover.sock)

    def _accept(self):
        while not self._stop.is_set():
            try:
                sock, address = self._listener.accept()
            except TimeoutError:
                continue
            except OSError as e:
                if self._stop.wait(POLL_S):
                    break
                self._log(ERROR, f'accept failed: {_reason(e)}')
                continue
            peer = _Peer(sock, f'{address[0]}:{address[1]}')
            with self._lock:
                self._threads = [t for t in self._threads if t.is_alive()]
                # Room for all rovers, a base station and a few refused ones
                busy = len(self._peers) >= self._max_clients + 10
                if not busy:
                    self._peers.add(peer)
                    self._threads.append(self._start_thread(self._serve, peer))
            if busy:
                _hang_up(sock)

    def _serve(self, peer):
        try:
            peer.sock.settimeout(ANSWER_TIMEOUT_S)
            peer.sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
            if self._tls is not None:
                peer.sock = self._tls.wrap_socket(peer.sock, server_side=True)
            request = self._read_request(peer.sock)
            if request is not None and not self._stop.is_set():
                self._answer(peer, *request)
        except ssl.SSLError as e:
            self._log(WARNING, f'{peer.name}: TLS failed: {_reason(e)}')
        except (NtripError, OSError) as e:
            self._log(DEBUG, f'{peer.name}: {_reason(e)}')
        finally:
            _hang_up(peer.sock)
            with self._lock:
                self._peers.discard(peer)

    def _read_request(self, sock):
        """(method, mountpoint, headers, data after them) or None."""
        deadline = time.monotonic() + ANSWER_TIMEOUT_S
        data = b''
        while b'\r\n\r\n' not in data:
            part = _recv_before(sock, deadline)
            if not part or len(data) > MAX_HEAD_BYTES:
                return None
            data += part
        head, _, rest = data.partition(b'\r\n\r\n')
        lines = head.split(b'\r\n')
        words = lines[0].decode('latin-1').split()
        method = words[0] if words else ''
        path = words[1] if len(words) > 1 else '/'
        return method, path.strip('/'), _parse_headers(lines[1:]), rest

    def _answer(self, peer, method, mountpoint, headers, rest):
        if method not in ('GET', 'POST'):
            self._refuse(peer, '405 Method Not Allowed')
        elif method == 'GET' and not mountpoint:
            self._send_sourcetable(peer)
        elif mountpoint != self._mountpoint:
            self._refuse(peer, '404 Not Found')
        elif not self._authorized(headers):
            self._log(WARNING, f'Rejected {peer.name}: wrong user or password')
            self._refuse(peer, '401 Unauthorized',
                         'WWW-Authenticate: Basic realm="NTRIP Caster"')
        elif method == 'GET':
            self._serve_rover(peer)
        else:
            self._serve_source(peer, headers, rest)

    def _authorized(self, headers):
        if self._credentials is None:
            return True
        scheme, _, token = headers.get('authorization', '').partition(' ')
        try:
            given = base64.b64decode(token.strip(), validate=True)
        except binascii.Error:
            return False
        return scheme.lower() == 'basic' and given == self._credentials

    def _refuse(self, peer, status, *headers):
        body = status.partition(' ')[2] + '\r\n'
        peer.sock.sendall('\r\n'.join([
            f'HTTP/1.1 {status}', *headers, 'Content-Type: text/plain',
            f'Content-Length: {len(body)}', 'Connection: close', '', body]).encode())

    def _send_sourcetable(self, peer):
        lat, lon = self._position
        name = self._mountpoint
        body = (f'STR;{name};{name};RTCM 3.3;'
                '1005(31),1077(1),1087(1),1097(1),1127(1),1230(10);'
                f'2;GPS+GLO+GAL+BDS;NONE;POL;{lat:.6f};{lon:.6f};'
                '0;0;GnssHat NEO-F9P;none;N;N;0;\r\n'
                'ENDSOURCETABLE\r\n')
        peer.sock.sendall((
            'SOURCETABLE 200 OK\r\n'
            'Content-Type: gnss/sourcetable\r\n'
            f'Content-Length: {len(body)}\r\n'
            'Connection: close\r\n'
            '\r\n' + body).encode())

    def _serve_rover(self, peer):
        with self._lock:
            full = len(self._rovers) >= self._max_clients
            if not full:
                self._rovers.add(peer)
            count = len(self._rovers)
        if full:
            self._log(WARNING, f'Rejected {peer.name}: already {count} rovers')
            self._refuse(peer, '503 Service Unavailable')
            return
        self._log(INFO, f'Rover {peer.name} connected ({count} in total)')
        try:
            peer.sock.settimeout(SEND_TIMEOUT_S)
            peer.sock.sendall(ICY_OK)
            while not self._stop.is_set():
                data = peer.outbox.get(POLL_S)
                if data:
                    peer.sock.sendall(data)
                _discard_input(peer.sock)
        finally:
            with self._lock:
                self._rovers.discard(peer)
                count = len(self._rovers)
            self._log(INFO, f'Rover {peer.name} disconnected ({count} left)')

    def _serve_source(self, peer, headers, rest):
        with self._lock:
            taken = self._fed or self._source is not None
            if not taken:
                self._source = peer
        if taken:
            self._log(WARNING, f'Rejected base station {peer.name}: '
                               'the mountpoint already has a source')
            self._refuse(peer, '409 Conflict')
            return
        self._log(INFO, f'Base station {peer.name} connected')
        try:
            peer.sock.settimeout(SEND_TIMEOUT_S)
            peer.sock.sendall(ICY_OK)
            chunks = _Chunks() if _is_chunked(headers) else None
            parser = Rtcm3Parser()
            data = rest
            while not self._stop.is_set():
                if data:
                    frames = parser.feed(chunks.feed(data) if chunks else data)
                    self._stats.count('rx', len(data), [])
                    self._broadcast(frames)
                peer.sock.settimeout(POLL_S)
                try:
                    data = peer.sock.recv(8192)
                except TimeoutError:
                    data = b''
                    continue
                if not data:
                    break
        finally:
            with self._lock:
                self._source = None
            self._log(INFO, f'Base station {peer.name} disconnected')
