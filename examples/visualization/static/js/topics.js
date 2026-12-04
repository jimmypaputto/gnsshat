/* Topics tab (ros2 mode) — the list of ROS 2 topics and live messages of one of them. */
(function () {
    'use strict';

    const LIST_PERIOD_MS = 3000;
    const PREVIEW_CHARS = 90;

    let el = null;            // elements of the tab
    let list = null;          // last answer of /api/ros2/topics
    let current = null;       // name of the topic shown
    let tree = null;          // view of its message
    let payload = null;       // last update of it from the server
    let paused = false;
    let asked = null;         // topic the server was last asked for
    let asking = false;

    const active = () => window.activeMapTab === 'topics' && document.visibilityState !== 'hidden';

    function node(tag, className, text) {
        const e = document.createElement(tag);
        if (className) e.className = className;
        if (text !== undefined) e.textContent = text;
        return e;
    }

    // ─── Talking to the server ────────────────────────────────────────────

    // One question at a time, so that a late answer cannot replace a newer one
    function ask() {
        const topic = active() ? current : null;
        if (asking || topic === asked || !socket || !socket.connected) return;
        asking = true;
        asked = topic;
        socket.emit('ros2_topic_view', topic, function (reply) {
            asking = false;
            if (topic !== null && topic === current) {
                if (reply.error) {
                    asked = null;  // tried again with the next refresh of the list
                    showNote(reply.error);
                } else {
                    showDefinition(reply);
                }
            }
            if ((active() ? current : null) !== topic) ask();
        });
    }

    async function refreshList() {
        if (!active()) return;
        try {
            const resp = await fetch('/api/ros2/topics');
            const data = await resp.json();
            if (!resp.ok) throw new Error(data.error);
            list = data;
        } catch (e) {
            list = { error: e.message };
        }
        renderList();
        ask();
    }

    // ─── List of topics ───────────────────────────────────────────────────

    function groups() {
        const wantedText = el.filter.value.trim().toLowerCase();
        const topics = list.topics.filter(t =>
            (t.name + ' ' + t.type).toLowerCase().includes(wantedText));
        const own = list.node ? [
            ['Published by ' + list.node, topics.filter(t => t.published)],
            ['Subscribed by ' + list.node, topics.filter(t => t.subscribed && !t.published)],
        ] : [];
        const others = topics.filter(t => !t.published && !t.subscribed);
        if (!list.node) return [['The GNSS node is not running — topics of other nodes', others]];
        return el.all.checked ? own.concat([['Other topics', others]]) : own;
    }

    function renderList() {
        const scroll = el.list.scrollTop;
        el.list.textContent = '';
        if (list.error) {
            el.list.appendChild(node('p', 'topic-note', list.error));
            return;
        }
        let count = 0;
        for (const [title, topics] of groups()) {
            if (!topics.length) continue;
            el.list.appendChild(node('div', 'topics-group', title));
            for (const topic of topics) {
                count++;
                const button = node('button', 'topics-item');
                button.type = 'button';
                button.dataset.topic = topic.name;
                button.classList.toggle('active', topic.name === current);
                button.classList.toggle('silent', topic.publishers === 0);
                button.title = `publishers: ${topic.publishers}, subscribers: ${topic.subscribers}`;
                button.appendChild(node('span', 'topics-item-name', topic.name));
                button.appendChild(node('span', 'topics-item-type', topic.type));
                button.addEventListener('click', () => choose(topic));
                el.list.appendChild(button);
            }
        }
        if (!count) el.list.appendChild(node('p', 'topic-note', 'No topics.'));
        el.list.scrollTop = scroll;
    }

    function choose(topic) {
        if (topic.name !== current) {
            current = topic.name;
            tree = null;
            payload = null;
            el.name.textContent = topic.name;
            el.type.textContent = topic.type;
            el.stats.textContent = '';
            el.message.textContent = '';
            el.pause.hidden = false;
        }
        setPaused(false);
        for (const item of el.list.querySelectorAll('.topics-item')) {
            item.classList.toggle('active', item.dataset.topic === current);
        }
        ask();
    }

    // ─── Messages ─────────────────────────────────────────────────────────

    function showNote(text) {
        tree = null;
        el.message.textContent = '';
        el.message.appendChild(node('p', 'topic-note', text));
    }

    function showDefinition(reply) {
        if (!tree) {
            el.type.textContent = reply.type;
            tree = fieldViews(reply.definition);
            el.message.textContent = '';
            tree.forEach(view => el.message.appendChild(view.element));
        }
        render();
    }

    function onMessage(data) {
        if (data.topic !== current || paused) return;
        // Updates without a message only carry fresh statistics
        if (data.message === undefined && payload) data.message = payload.message;
        payload = data;
        render();
    }

    function render() {
        if (!payload) return;
        renderStats();
        if (!tree) return;
        if (payload.message) {
            payload.message.forEach((value, i) => tree[i].update(value));
        } else if (payload.message === null) {
            el.stats.textContent += ' · the message could not be decoded';
        }
    }

    function renderStats() {
        const p = payload;
        if (!p.count) {
            el.stats.textContent = 'Waiting for a message…';
            return;
        }
        const parts = [];
        if (p.rate !== null) parts.push(p.rate.toFixed(p.rate < 10 ? 2 : 1) + ' Hz');
        if (p.bandwidth !== null) parts.push(formatBytes(Math.round(p.bandwidth)) + '/s');
        parts.push(formatBytes(p.size) + ' per message');
        parts.push('received ' + p.count.toLocaleString());
        if (p.age >= 2) parts.push('last one ' + formatUptime(p.age * 1000) + ' ago');
        parts.push('QoS: ' + p.qos.join(', ').replace('_', ' '));
        el.stats.textContent = parts.join(' · ');
    }

    function setPaused(value) {
        paused = value;
        el.pause.textContent = paused ? 'Resume' : 'Pause';
        el.pause.classList.toggle('paused', paused);
    }

    // ─── Views of fields ──────────────────────────────────────────────────
    // Each is {element, update(value)}. Updates change texts in place, so the
    // scroll position, the selection and the opened parts stay as they were.

    function fieldViews(fields) {
        return fields.map(field => fieldView(field, field.n));
    }

    function fieldView(field, label) {
        if (field.k === 'message') {
            return field.a ? messageArrayView(field, label) : messageView(field, label);
        }
        return valueView(field, label);
    }

    function setText(element, text) {
        if (element.textContent !== text) element.textContent = text;
    }

    function formatValue(field, value) {
        if (field.k === 'bytes' || field.a) {
            const [length, items] = value;
            const shown = field.k === 'bytes' ? (items ? items.split(' ').length : 0) : items.length;
            const text = field.k === 'bytes' ? items
                : items.map(item => formatScalar(field, item)).join(', ');
            return `[${length}]  ${text}${length > shown ? ` … ${length - shown} more` : ''}`;
        }
        return formatScalar(field, value);
    }

    function formatScalar(field, value) {
        return field.t.startsWith('string') || field.t.startsWith('wstring')
            ? JSON.stringify(value) : String(value);
    }

    function valueView(field, label) {
        const row = node('div', 'topic-field');
        row.appendChild(node('span', 'topic-field-name', label));
        const text = row.appendChild(node('span', 'topic-field-value', '—'));
        row.appendChild(node('span', 'topic-field-type', field.t));
        return { element: row, update: value => setText(text, formatValue(field, value)) };
    }

    // A part that can be opened; fill(body) makes the content on first use
    function foldable(label, type, open, fill) {
        const details = node('details', 'topic-fold');
        const summary = details.appendChild(node('summary'));
        const name = summary.appendChild(node('span', 'topic-field-name', label));
        const preview = summary.appendChild(node('span', 'topic-field-preview'));
        summary.appendChild(node('span', 'topic-field-type', type));
        const body = details.appendChild(node('div', 'topic-fold-body'));
        let filled = false;
        const onOpen = () => {
            if (!details.open) return;
            if (!filled) fill(body);
            filled = true;
        };
        details.addEventListener('toggle', onOpen);
        details.open = open;
        if (open) {
            fill(body);
            filled = true;
        }
        return { details, name, preview };
    }

    function messageView(field, label, open) {
        let views = null;
        let last = null;
        const apply = () => {
            if (views && last) last.forEach((value, i) => views[i].update(value));
        };
        // Short ones like header stay open: there is little to hide
        const short = field.f.every(f => f.k === 'value' && !f.a);
        const fold = foldable(label, field.t, open !== undefined ? open : short, body => {
            views = fieldViews(field.f);
            views.forEach(view => body.appendChild(view.element));
            apply();
        });
        fold.details.addEventListener('toggle', apply);
        return {
            element: fold.details,
            update(value) {
                last = value;
                setText(fold.preview, previewOf(field, value));
                if (fold.details.open) apply();
            },
        };
    }

    function messageArrayView(field, label) {
        const itemField = Object.assign({}, field, { a: false, t: field.t.replace(/\[.*$/, '') });
        let body = null;
        let last = null;
        const views = [];
        const more = node('div', 'topic-note');
        const apply = () => {
            if (!body || !last) return;
            const [length, items] = last;
            while (views.length > items.length) views.pop().element.remove();
            while (views.length < items.length) {
                const view = messageView(itemField, `[${views.length}]`, false);
                views.push(view);
                body.insertBefore(view.element, more);
            }
            items.forEach((item, i) => views[i].update(item));
            setText(more, length > items.length ? `… ${length - items.length} more` : '');
        };
        const fold = foldable(label, field.t, false, b => {
            body = b;
            body.appendChild(more);
            apply();
        });
        fold.details.addEventListener('toggle', apply);
        return {
            element: fold.details,
            update(value) {
                last = value;
                setText(fold.name, `${label} [${value[0]}]`);
                if (fold.details.open) apply();
            },
        };
    }

    // What a closed message says about itself: the time, or its first values
    function previewOf(field, value) {
        if (field.t === 'builtin_interfaces/Time') {
            const date = new Date(value[0] * 1000 + value[1] / 1e6);
            return isNaN(date) ? '' : date.toISOString().replace('T', ' ').replace('Z', ' UTC');
        }
        let text = '';
        for (let i = 0; i < field.f.length && text.length < PREVIEW_CHARS; i++) {
            const f = field.f[i];
            if (f.k !== 'value' || f.a) continue;
            text += (text ? ', ' : '') + f.n + ': ' + formatScalar(f, value[i]);
        }
        return text.length > PREVIEW_CHARS ? text.slice(0, PREVIEW_CHARS) + '…' : text;
    }

    // ─── Start ────────────────────────────────────────────────────────────

    window.addEventListener('DOMContentLoaded', () => {
        const byId = id => document.getElementById(id);
        el = {
            filter: byId('topics-filter'), all: byId('topics-all'), list: byId('topics-list'),
            name: byId('topic-name'), type: byId('topic-type'), pause: byId('topic-pause'),
            stats: byId('topic-stats'), message: byId('topic-message'),
        };
        el.filter.addEventListener('input', () => list && renderList());
        el.all.addEventListener('change', () => list && renderList());
        el.pause.addEventListener('click', () => setPaused(!paused));

        socket.on('ros2_topic_message', onMessage);
        socket.on('connect', ask);
        socket.on('disconnect', () => {
            asking = false;
            asked = null;
        });

        // Opening and leaving the tab: only an open one costs anything
        const onVisibility = () => {
            refreshList();
            ask();
        };
        document.querySelectorAll('.map-tab').forEach(tab => tab.addEventListener('click', onVisibility));
        document.addEventListener('visibilitychange', onVisibility);
        setInterval(refreshList, LIST_PERIOD_MS);
    });
})();
