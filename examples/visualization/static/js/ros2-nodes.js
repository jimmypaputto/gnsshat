/* GNSS nodes (ros2 mode) — the node picker and the conflict warning in the
   header, and renaming the node in the Configuration tab. */

(function () {
    'use strict';

    const NODE_ID = /^([A-Za-z][A-Za-z0-9_]*)?$/;

    let el = {};
    let state = null;       // last ros2_graph from the server
    let rendered = null;    // what the picker shows now, to rebuild it only on change

    function nodeName(nodeId) {
        return nodeId ? `jp_gnss_hat_${nodeId}` : 'jp_gnss_hat';
    }

    function optionLabel(entry) {
        const names = entry.publishers.map(name => name.replace(/^\//, ''));
        const label = names[0] || nodeName(entry.node_id);
        return names.length > 1 ? `⚠ ${label} (${names.length} nodes)` : label;
    }

    function renderPicker() {
        const key = JSON.stringify([state.prefix, state.nodes]);
        if (key === rendered) return;
        rendered = key;

        el.select.replaceChildren();
        let found = false;
        for (const entry of state.nodes) {
            const option = new Option(optionLabel(entry), entry.prefix);
            option.title = `${entry.prefix}/…`;
            option.selected = entry.prefix === state.prefix;
            found = found || option.selected;
            el.select.add(option);
        }
        if (!found) {
            const option = new Option(`${nodeName(state.node_id)} (offline)`, state.prefix);
            option.selected = true;
            el.select.add(option);
        }
        el.select.classList.toggle('offline', !found);
    }

    function render() {
        if (!state) return;
        renderPicker();

        el.select.classList.toggle('conflict', !!state.warning);
        el.warning.hidden = !state.warning;
        el.warning.textContent = state.warning ? `⚠ ${state.warning}` : '';

        if (el.nodeId && document.activeElement !== el.nodeId && !el.nodeId.dataset.edited) {
            el.nodeId.value = state.node_id || '';
        }
    }

    function onGraph(newState) {
        state = newState;
        render();
    }

    async function selectNode() {
        const prefix = el.select.value;
        if (!state || prefix === state.prefix) return;
        el.select.disabled = true;
        try {
            const resp = await fetch('/api/ros2/nodes', {
                method: 'POST',
                headers: { 'Content-Type': 'application/json' },
                body: JSON.stringify({ prefix }),
            });
            if (!resp.ok) {
                const err = await resp.json().catch(() => ({}));
                throw new Error(err.error || resp.statusText);
            }
            // Maps, charts and the configuration all belong to the node shown
            location.reload();
        } catch (e) {
            alert(`Cannot show ${prefix}: ${e.message}`);
            rendered = null;
            el.select.disabled = false;
            render();
        }
    }

    async function rename() {
        const nodeId = el.nodeId.value.trim();
        if (!NODE_ID.test(nodeId)) {
            showConfigStatus('Node ID: a letter followed by letters, digits and underscores, or nothing', true);
            return;
        }
        if (state && nodeId === (state.node_id || '')) {
            showConfigStatus('The node already has this ID', false);
            return;
        }
        const question = `Rename the node to ${nodeName(nodeId)}?\n\n`
            + `It restarts with its topics under /gnss${nodeId ? '/' + nodeId : ''}/ `
            + 'and keeps its configuration. Nodes that use the old names lose it.';
        if (!confirm(question)) return;

        el.rename.disabled = true;
        try {
            const resp = await fetch('/api/ros2/node_id', {
                method: 'POST',
                headers: { 'Content-Type': 'application/json' },
                body: JSON.stringify({ node_id: nodeId }),
            });
            const reply = await resp.json().catch(() => ({}));
            if (!resp.ok) throw new Error(reply.error || resp.statusText);
            delete el.nodeId.dataset.edited;
            showConfigStatus(`${reply.message} — reloading`, false);
            setTimeout(() => location.reload(), 3000);
        } catch (e) {
            showConfigStatus(`Rename failed: ${e.message}`, true);
            el.rename.disabled = false;
        }
    }

    window.addEventListener('DOMContentLoaded', () => {
        const byId = id => document.getElementById(id);
        el = {
            select: byId('ros2-node-select'), warning: byId('ros2-graph-warning'),
            nodeId: byId('cfg-ros2-node-id'), rename: byId('cfg-ros2-rename-btn'),
        };
        el.select.addEventListener('change', selectNode);
        if (el.nodeId) {
            el.nodeId.addEventListener('input', () => { el.nodeId.dataset.edited = '1'; });
            el.rename.addEventListener('click', rename);
        }

        socket.on('ros2_graph', onGraph);
        fetch('/api/ros2/nodes')
            .then(resp => (resp.ok ? resp.json() : null))
            .then(reply => { if (reply && !state) onGraph(reply); })
            .catch(() => {});
    });
})();
