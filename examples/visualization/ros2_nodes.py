# Jimmy Paputto 2026
"""GNSS nodes of the ros2 mode: the jp_gnss_hat nodes in the ROS graph, the one
the app shows, and the warnings about name and topic conflicts.

A node is found by the type of its navigation topic, not by its name, and the
topics and services of the node share the prefix of that topic
(/gnss or /gnss/<node_id>). The warnings come from the node's own check of the
ROS graph, published on /diagnostics; a node that does not publish it still
shows up as a navigation topic with several publishers.

Everything here has to be called from the thread that spins the ROS node.
"""

import re
import time

NAVIGATION_TYPE = 'jp_gnss_hat_msgs/msg/Navigation'
NAVIGATION_SUFFIX = '/navigation'
GRAPH_STATUS_SUFFIX = ': ROS graph'   # name of the node's status on /diagnostics
DEFAULT_PREFIX = '/gnss'
DEFAULT_NODE_NAME = 'jp_gnss_hat'

DISCOVERY_PERIOD_S = 2.0
DIAGNOSTIC_MAX_AGE_S = 5.0            # the node publishes it once per second
DIAGNOSTIC_WARN = 1

_NODE_ID = re.compile(r'[A-Za-z][A-Za-z0-9_]*')


def is_valid_node_id(node_id):
    """Empty, or a letter followed by letters, digits and underscores."""
    return node_id == '' or _NODE_ID.fullmatch(node_id) is not None


def prefix_of(node_id):
    """'/gnss' for the empty node_id, else '/gnss/<node_id>'."""
    return f'{DEFAULT_PREFIX}/{node_id}' if node_id else DEFAULT_PREFIX


def node_id_of(prefix):
    """node_id of a prefix, or None when the prefix is not /gnss[/<node_id>]."""
    if prefix == DEFAULT_PREFIX:
        return ''
    if prefix.startswith(DEFAULT_PREFIX + '/'):
        return prefix[len(DEFAULT_PREFIX) + 1:]
    return None


def node_name_of(prefix):
    """The node name that a node with this prefix has by default."""
    node_id = node_id_of(prefix)
    return f'{DEFAULT_NODE_NAME}_{node_id}' if node_id else DEFAULT_NODE_NAME


def _full_name(namespace, name):
    return f'{namespace.rstrip("/")}/{name}'


def _level(level):
    """DiagnosticStatus.level is a byte, which rclpy gives as bytes."""
    return level[0] if isinstance(level, (bytes, bytearray)) else int(level)


class NodeTracker:
    """The GNSS nodes in the graph and the one the app shows.

    `send(state)` gets the state each time it changes.
    """

    def __init__(self, node, prefix, send):
        self._node = node
        self.prefix = prefix
        self._send = send
        self._nodes = []
        self._statuses = {}       # status name -> (time, level, message)
        self._next_discovery = 0.0
        self._last_state = None

    def select(self, prefix):
        self.prefix = prefix
        self._next_discovery = 0.0

    def on_diagnostics(self, msg):
        now = time.monotonic()
        for status in msg.status:
            if status.name.endswith(GRAPH_STATUS_SUFFIX):
                self._statuses[status.name] = (now, _level(status.level), status.message)

    def spin(self):
        now = time.monotonic()
        if now >= self._next_discovery:
            self._next_discovery = now + DISCOVERY_PERIOD_S
            self._nodes = self._discover()
        state = self.state(now)
        if state != self._last_state:
            self._last_state = state
            self._send(state)

    def state(self, now=None):
        if now is None:
            now = time.monotonic()
        return {
            'prefix': self.prefix,
            'node_id': node_id_of(self.prefix),
            'nodes': self._nodes,
            'warning': self._warning(now),
        }

    def _discover(self):
        nodes = []
        for topic, types in self._node.get_topic_names_and_types():
            if NAVIGATION_TYPE not in types or not topic.endswith(NAVIGATION_SUFFIX):
                continue
            publishers = sorted(
                _full_name(info.node_namespace, info.node_name)
                for info in self._node.get_publishers_info_by_topic(topic))
            if not publishers:    # only subscribers, like this app
                continue
            prefix = topic[:-len(NAVIGATION_SUFFIX)]
            nodes.append({
                'prefix': prefix,
                'node_id': node_id_of(prefix),
                'publishers': publishers,
            })
        return sorted(nodes, key=lambda entry: entry['prefix'])

    def _warning(self, now):
        publishers = next((entry['publishers'] for entry in self._nodes
                           if entry['prefix'] == self.prefix), [])
        names = publishers or ['/' + node_name_of(self.prefix)]
        messages = []
        for name in names:
            status = self._statuses.get(name.lstrip('/') + GRAPH_STATUS_SUFFIX)
            if status is None or now - status[0] > DIAGNOSTIC_MAX_AGE_S:
                continue
            if status[1] >= DIAGNOSTIC_WARN and status[2] not in messages:
                messages.append(status[2])
        if messages:
            return '; '.join(messages)
        if len(publishers) > 1:
            return (f'{len(publishers)} nodes publish {self.prefix}{NAVIGATION_SUFFIX}: '
                    + ', '.join(publishers))
        return None
