# Jimmy Paputto 2026
"""Topic viewer of the ros2 mode: the list of topics and the messages of one of them.

Everything here has to be called from the thread that spins the ROS node.
"""

import importlib
import math
import re
import time
from collections import deque

from rclpy.qos import DurabilityPolicy, QoSProfile, ReliabilityPolicy
from rclpy.serialization import deserialize_message

# Long data is cut before it goes to the browser
MAX_ITEMS = 100     # of one array
MAX_BYTES = 256     # of one byte array
MAX_TEXT = 1000     # characters of one string
MAX_VALUES = 4000   # values in the arrays of one message

LIST_MAX_AGE_S = 1.0
SEND_PERIOD_S = 0.25    # shortest time between two messages sent to a browser
STATS_PERIOD_S = 1.0    # rate, age etc. are sent also when there are no messages
QOS_CHECK_PERIOD_S = 2.0
RATE_WINDOW_S = 10.0


# ─── Message types ────────────────────────────────────────────────────────

# rclpy names types as in IDL; people know them from .msg files
_MSG_NAMES = {'boolean': 'bool', 'octet': 'byte', 'float': 'float32', 'double': 'float64'}


def _split_type(type_name):
    """'sequence<uint8, 5>' -> ('uint8', '[<=5]'), 'double[9]' -> ('double', '[9]'),
    'double' -> ('double', '')."""
    match = re.fullmatch(r'sequence<(.+?)(?:, (\d+))?>', type_name)
    if match:
        return match[1], f'[<={match[2]}]' if match[2] else '[]'
    match = re.fullmatch(r'(.+)\[(\d+)\]', type_name)
    if match:
        return match[1], f'[{match[2]}]'
    return type_name, ''


def message_class(type_name):
    """Class of 'package/msg/Name', or 'package/Name' as types of fields are written."""
    package, *_, name = type_name.split('/')
    return getattr(importlib.import_module(f'{package}.msg'), name)


def describe(cls):
    """Definition of a message: a list of its fields.

    Each has n (name), t (type), a (it is an array), k (kind: 'value', 'bytes'
    or 'message') and, for a message, f (its fields).
    """
    fields = []
    for name, type_name in cls.get_fields_and_field_types().items():
        element, suffix = _split_type(type_name)
        field = {'n': name, 't': _MSG_NAMES.get(element, element) + suffix,
                 'a': bool(suffix), 'k': 'value'}
        if '/' in element:
            field['k'] = 'message'
            field['f'] = describe(message_class(element))
        elif suffix and element in ('uint8', 'octet'):
            field['k'] = 'bytes'
        fields.append(field)
    return fields


class _Converter:
    """Turns a message into lists that JSON can carry.

    A message becomes the list of its values in the order of describe(), an
    array [length, values] and a byte array [length, hex string], where the
    values or bytes may be cut.
    """

    def __init__(self):
        self._left = MAX_VALUES

    def message(self, msg):
        return [self._field(getattr(msg, name), type_name)
                for name, type_name in msg.get_fields_and_field_types().items()]

    def _field(self, value, type_name):
        element, suffix = _split_type(type_name)
        if not suffix:
            return self._value(value, element)
        if element in ('uint8', 'octet'):
            data = b''.join(value) if element == 'octet' else bytes(value)
            return [len(data), data[:MAX_BYTES].hex(' ')]
        values = []
        for item in value[:MAX_ITEMS]:
            if self._left <= 0:
                break
            self._left -= len(item.get_fields_and_field_types()) if '/' in element else 1
            values.append(self._value(item, element))
        return [len(value), values]

    def _value(self, value, type_name):
        if '/' in type_name:
            return self.message(value)
        if isinstance(value, bytes):  # octet
            return value.hex()
        if isinstance(value, str):
            return value if len(value) <= MAX_TEXT else value[:MAX_TEXT] + '…'
        if type_name == 'boolean':
            return bool(value)
        if type_name in ('float', 'double'):
            value = float(value)
            if not math.isfinite(value):
                return str(value)  # JSON has no NaN and infinity
            # float32 is converted to 64 bits: without the digits made up by that
            return float(f'{value:.7g}') if type_name == 'float' else value
        value = int(value)
        return value if abs(value) < 2 ** 53 else str(value)  # JS numbers end there


# ─── Viewer ───────────────────────────────────────────────────────────────

class _View:
    """A subscription to a topic that somebody looks at."""

    def __init__(self, node, topic, type_name):
        self._node = node
        self.topic = topic
        self.type_name = type_name
        self.viewers = set()
        self._cls = message_class(type_name)
        self.definition = describe(self._cls)
        self._subscription = None
        self._qos = None
        self._next_qos_check = 0.0
        self._count = 0
        self._recent = deque(maxlen=2000)  # (time, size) of the messages received lately
        self._last = None                  # the newest message, serialized
        self._last_time = None
        self.unsent = False
        self._next_message = 0.0
        self._next_stats = 0.0

    def close(self):
        if self._subscription is not None:
            self._node.destroy_subscription(self._subscription)
            self._subscription = None

    def spin(self, now):
        """What to send to the viewers now, or None."""
        if now >= self._next_qos_check:
            self._next_qos_check = now + QOS_CHECK_PERIOD_S
            self._follow_publishers()
        if self.unsent and now >= self._next_message:
            self.unsent = False
            payload = self._stats(now)
            payload['message'] = self._convert()
            # A message that is expensive to show is shown less often
            cost = time.monotonic() - now
            self._next_message = now + max(SEND_PERIOD_S, 10 * cost)
        elif now >= self._next_stats:
            payload = self._stats(now)
        else:
            return None
        self._next_stats = now + STATS_PERIOD_S
        return payload

    def _follow_publishers(self):
        """Subscribe with the strongest QoS that all publishers of the topic offer."""
        infos = self._node.get_publishers_info_by_topic(self.topic)
        qos = QoSProfile(depth=10, reliability=ReliabilityPolicy.BEST_EFFORT,
                         durability=DurabilityPolicy.VOLATILE)
        if infos and all(i.qos_profile.reliability == ReliabilityPolicy.RELIABLE
                         for i in infos):
            qos.reliability = ReliabilityPolicy.RELIABLE
        if infos and all(i.qos_profile.durability == DurabilityPolicy.TRANSIENT_LOCAL
                         for i in infos):
            qos.durability = DurabilityPolicy.TRANSIENT_LOCAL
        key = (qos.reliability, qos.durability)
        if key != self._qos:
            self.close()
            self._subscription = self._node.create_subscription(
                self._cls, self.topic, self._on_message, qos, raw=True)
            self._qos = key

    def _on_message(self, data):
        now = time.monotonic()
        self._count += 1
        self._recent.append((now, len(data)))
        self._last = data
        self._last_time = now
        self.unsent = True

    def _convert(self):
        try:
            return _Converter().message(deserialize_message(self._last, self._cls))
        except Exception as e:
            print(f'Topic viewer: {self.topic}: {e}')
            return None

    def _stats(self, now):
        recent = self._recent
        # At least two, to tell the rate of slow topics
        while len(recent) > 2 and now - recent[0][0] > RATE_WINDOW_S:
            recent.popleft()
        rate = bandwidth = None
        span = recent[-1][0] - recent[0][0] if recent else 0.0
        if span > 0.0:
            rate = (len(recent) - 1) / span
            bandwidth = (sum(size for _, size in recent) - recent[0][1]) / span
        return {
            'topic': self.topic,
            'count': self._count,
            'rate': rate,
            'bandwidth': bandwidth,
            'size': len(self._last) if self._last is not None else None,
            'age': now - self._last_time if self._last_time is not None else None,
            'qos': [str(policy.name).lower() for policy in self._qos],
        }


class TopicViewer:
    """Lists the topics of the ROS network and shows messages of chosen ones.

    Each browser tab (`sid`) looks at one topic at most. `send(payload, sid)`
    delivers the messages to it.
    """

    def __init__(self, node, navigation_topic, default_node_name, send):
        self._node = node
        self._navigation_topic = navigation_topic
        self._default_node = (default_node_name, '/')
        self._send = send
        self._views = {}        # topic -> _View
        self._topics = {}       # sid -> topic
        self._list = None
        self._list_time = 0.0

    def follow(self, navigation_topic, default_node_name):
        """Mark the topics of another GNSS node from now on."""
        self._navigation_topic = navigation_topic
        self._default_node = (default_node_name, '/')
        self._list = None

    def list_topics(self):
        """Topics, with the part that the GNSS node has in each of them."""
        now = time.monotonic()
        if self._list is None or now - self._list_time >= LIST_MAX_AGE_S:
            self._list = self._make_list()
            self._list_time = now
        return self._list

    def view(self, sid, topic):
        """Show messages of `topic` to `sid`; returns its type and definition."""
        self.leave(sid)
        view = self._views.get(topic)
        if view is None:
            types = dict(self._node.get_topic_names_and_types()).get(topic)
            if not types:
                return {'error': f'There is no topic {topic}'}
            try:
                view = _View(self._node, topic, types[0])
            except (ImportError, AttributeError):
                return {'error': f'The message type {types[0]} is not installed on the '
                                 'machine that runs this application'}
            self._views[topic] = view
        view.viewers.add(sid)
        view.unsent = view._last is not None
        self._topics[sid] = topic
        return {'type': view.type_name, 'definition': view.definition}

    def leave(self, sid):
        topic = self._topics.pop(sid, None)
        view = self._views.get(topic)
        if view is not None:
            view.viewers.discard(sid)
            if not view.viewers:
                view.close()
                del self._views[topic]

    def spin(self):
        """Send what is due; called after every turn of the ROS node."""
        for view in list(self._views.values()):
            payload = view.spin(time.monotonic())
            if payload is not None:
                for sid in view.viewers:
                    self._send(payload, sid)

    def _make_list(self):
        node = self._node
        gnss_node, published, subscribed = self._gnss_node()
        topics = []
        for name, types in sorted(node.get_topic_names_and_types()):
            if '/_' in name:  # hidden: internals of actions and the like
                continue
            topics.append({
                'name': name,
                'type': types[0],
                'publishers': node.count_publishers(name),
                'subscribers': node.count_subscribers(name),
                'published': name in published,
                'subscribed': name in subscribed,
            })
        return {'node': gnss_node, 'topics': topics}

    def _gnss_node(self):
        """(full name or None, topics it publishes, topics it subscribes to)."""
        name, namespace = self._default_node
        for info in self._node.get_publishers_info_by_topic(self._navigation_topic):
            if not info.node_name.startswith('_NODE_'):  # unknown, just discovered
                name, namespace = info.node_name, info.node_namespace
                break
        try:
            published = self._node.get_publisher_names_and_types_by_node(name, namespace)
            subscribed = self._node.get_subscriber_names_and_types_by_node(name, namespace)
        except RuntimeError:  # there is no such node
            return None, set(), set()
        return (f'{namespace.rstrip("/")}/{name}',
                {topic for topic, _ in published}, {topic for topic, _ in subscribed})
