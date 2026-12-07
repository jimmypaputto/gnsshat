/* gpsd tab — NMEA forwarding switch, gpsd (TPV, SKY, PPS, TOFF, NMEA) and chrony. */
(function () {
    'use strict';

    const WINDOW_S = 20 * 60;
    const NMEA_LINES = 60;
    const FIX_MODES = { 0: 'Unknown', 1: 'No fix', 2: '2D fix', 3: '3D fix' };
    const FIX_STATUS = {
        2: 'DGPS', 3: 'RTK fixed', 4: 'RTK float', 5: 'Dead reckoning',
        6: 'GNSS + DR', 7: 'Time only', 8: 'Simulated', 9: 'P(Y)',
    };
    const SOURCE_STATES = {
        '*': 'selected', '+': 'combined', '-': 'not-combined',
        'x': 'falseticker', '~': 'too-variable', '?': 'unusable',
    };

    let el = {};
    let viewing = null;
    let forward = null;
    let gpsdDevices = [];
    let gpsdConnected = false;
    let nmea = [];
    let nmeaPaused = false;
    const offsets = { pps: [], toff: [] };
    let charts = [];

    const isVisible = () =>
        window.activeDataTab === 'gpsd' && document.visibilityState !== 'hidden';

    function setText(id, text) {
        const node = el[id] || (el[id] = document.getElementById(id));
        if (node) node.textContent = text;
    }

    function num(value, digits, unit) {
        if (typeof value !== 'number' || !Number.isFinite(value)) return '—';
        return value.toFixed(digits) + (unit ? ' ' + unit : '');
    }

    function fmtNs(ns, signed) {
        if (typeof ns !== 'number' || !Number.isFinite(ns)) return '—';
        const sign = signed ? (ns < 0 ? '−' : '+') : (ns < 0 ? '−' : '');
        const a = Math.abs(ns);
        if (a < 1e3) return `${sign}${a.toFixed(0)} ns`;
        if (a < 1e6) return `${sign}${(a / 1e3).toFixed(a < 1e4 ? 2 : 1)} µs`;
        if (a < 1e9) return `${sign}${(a / 1e6).toFixed(a < 1e7 ? 3 : 1)} ms`;
        return `${sign}${(a / 1e9).toFixed(3)} s`;
    }

    function fmtSeconds(s, signed) {
        return typeof s === 'number' ? fmtNs(s * 1e9, signed) : '—';
    }

    function fmtDuration(s) {
        if (typeof s !== 'number' || !Number.isFinite(s)) return '—';
        if (s < 120) return `${s.toFixed(0)} s`;
        if (s < 7200) return `${(s / 60).toFixed(0)} min`;
        if (s < 172800) return `${(s / 3600).toFixed(1)} h`;
        return `${(s / 86400).toFixed(1)} d`;
    }

    function fmtClock(t) {
        return new Date(t * 1000).toLocaleTimeString([], { hour12: false });
    }

    function showMessage(id, text, kind) {
        const node = document.getElementById(id);
        if (!node) return;
        node.hidden = !text;
        node.textContent = text || '';
        node.className = 'gpsd-message' + (kind ? ' ' + kind : '');
    }

    // ─── Viewing ──────────────────────────────────────────────────────────

    function syncViewing() {
        const want = isVisible();
        if (!socket || !socket.connected || want === viewing) return;
        viewing = want;
        socket.emit('gpsd_view', want, function (reply) {
            if (reply && reply.forward) renderForward(reply.forward);
        });
    }

    // ─── Forwarding ───────────────────────────────────────────────────────

    function renderForward(status) {
        forward = status;
        el.forward.checked = !!status.wanted;
        el.forward.disabled = !status.root;
        setText('gpsd-fwd-device', status.device
            ? (status.pty ? `${status.device} → ${status.pty}` : status.device)
            : 'not forwarding');
        setText('gpsd-fwd-gpsd', status.gpsd || '—');
        if (!status.root) {
            showMessage('gpsd-fwd-message',
                'The app does not run as root, so it cannot create /dev/jimmypaputto/gnss. ' +
                'Start it with sudo to forward NMEA; gpsd and chrony status work without it.', 'warn');
        } else if (status.error) {
            showMessage('gpsd-fwd-message', status.error, 'error');
        } else {
            showMessage('gpsd-fwd-message', '');
        }
        renderDeviceCheck();
    }

    function setForward(enabled) {
        el.forward.disabled = true;
        fetch('/api/gpsd/forward', {
            method: 'POST',
            headers: { 'Content-Type': 'application/json' },
            body: JSON.stringify({ enabled: enabled }),
        })
            .then(r => r.json())
            .then(renderForward)
            .catch(err => {
                showMessage('gpsd-fwd-message', `Request failed: ${err}`, 'error');
                el.forward.checked = !enabled;
                el.forward.disabled = false;
            });
    }

    // ─── gpsd ─────────────────────────────────────────────────────────────

    function renderDeviceCheck() {
        if (!forward || !forward.device || !gpsdConnected) {
            showMessage('gpsd-device-message', '');
            return;
        }
        const known = gpsdDevices.some(d => d.path === forward.device || d.path === forward.pty);
        showMessage('gpsd-device-message', known ? '' :
            `gpsd does not read ${forward.device}: turn the switch off and on to add it, ` +
            'or put it in DEVICES of /etc/default/gpsd and restart gpsd.', 'warn');
    }

    function renderGpsd(info) {
        gpsdConnected = !!info.connected;
        el.status.className = 'ntrip-status-badge ' + (info.connected ? 'connected' : 'error');
        el.status.textContent = info.connected
            ? `Connected — gpsd ${info.version || '?'}`
            : (info.error || 'Not connected');
    }

    function renderDevices(devices) {
        gpsdDevices = devices || [];
        el.devices.replaceChildren();
        const header = document.createElement('tr');
        header.className = 'section-header';
        header.innerHTML = '<td colspan="2">🔌 Devices</td>';
        el.devices.appendChild(header);
        if (!gpsdDevices.length) {
            const row = el.devices.insertRow();
            const cell = row.insertCell();
            cell.colSpan = 2;
            cell.className = 'data-value';
            cell.textContent = gpsdConnected ? 'gpsd has no devices' : '—';
            return;
        }
        for (const d of gpsdDevices) {
            const row = el.devices.insertRow();
            const label = row.insertCell();
            label.className = 'data-label';
            label.textContent = d.path;
            const value = row.insertCell();
            value.className = 'data-value data-value-wrap';
            const active = d.activated && d.activated !== 0;
            const parts = [d.driver || 'no driver yet', active ? 'active' : 'inactive'];
            if (d.bps) parts.push(`${d.bps} 8${d.parity || 'N'}${d.stopbits || 1}`);
            if (d.cycle) parts.push(`cycle ${d.cycle} s`);
            value.textContent = parts.join(' · ');
        }
    }

    function renderTpv(tpv) {
        tpv = tpv || {};
        let fix = FIX_MODES[tpv.mode] || '—';
        if (tpv.mode >= 2 && FIX_STATUS[tpv.status]) fix += ` (${FIX_STATUS[tpv.status]})`;
        setText('gpsd-tpv-mode', fix);
        const [date, time] = tpv.time ? tpv.time.replace('Z', '').split('T') : ['—', null];
        setText('gpsd-tpv-date', date);
        setText('gpsd-tpv-time', time ? `${time.split('.')[0]} UTC` : '—');
        setText('gpsd-tpv-lat', num(tpv.lat, 8, '°'));
        setText('gpsd-tpv-lon', num(tpv.lon, 8, '°'));
        setText('gpsd-tpv-alt-hae', num(tpv.altHAE, 2, 'm'));
        setText('gpsd-tpv-alt-msl', num(tpv.altMSL, 2, 'm'));
        setText('gpsd-tpv-speed', num(tpv.speed, 2, 'm/s'));
        setText('gpsd-tpv-track', num(tpv.track, 1, '°'));
        setText('gpsd-tpv-climb', num(tpv.climb, 2, 'm/s'));
        setText('gpsd-tpv-leap', typeof tpv.leapseconds === 'number' ? String(tpv.leapseconds) : '—');
        setText('gpsd-tpv-eph', num(tpv.eph, 2, 'm'));
        setText('gpsd-tpv-epy', num(tpv.epy, 2, 'm'));
        setText('gpsd-tpv-epx', num(tpv.epx, 2, 'm'));
        setText('gpsd-tpv-epv', num(tpv.epv, 2, 'm'));
        setText('gpsd-tpv-ept', fmtSeconds(tpv.ept));
        setText('gpsd-tpv-eps', num(tpv.eps, 2, 'm/s'));
    }

    function renderSky(sky) {
        sky = sky || {};
        setText('gpsd-sky-sats', typeof sky.nSat === 'number' ? `${sky.uSat ?? '—'} / ${sky.nSat}` : '—');
        const gnss = sky.constellations || {};
        const names = Object.keys(gnss);
        setText('gpsd-sky-gnss', names.length
            ? names.map(n => `${n} ${gnss[n].used}/${gnss[n].seen}`).join(' · ')
            : '—');
        for (const dop of ['hdop', 'vdop', 'pdop', 'tdop', 'gdop']) {
            setText(`gpsd-sky-${dop}`, num(sky[dop], 2));
        }
    }

    function renderTiming(kind, data) {
        setText(`gpsd-${kind}-value`, data ? fmtNs(data.offset_ns, true)
            : (kind === 'pps' ? 'no PPS from gpsd' : 'no TOFF from gpsd'));
        setText(`gpsd-${kind}-device`, data && data.device ? data.device : '');
    }

    function addOffsets(samples, replace) {
        if (replace) {
            offsets.pps = [];
            offsets.toff = [];
        }
        for (const [t, kind, ns] of samples || []) {
            if (offsets[kind]) offsets[kind].push({ t: t, v: ns });
        }
        const now = Date.now() / 1000;
        for (const kind of Object.keys(offsets)) {
            const list = offsets[kind];
            let drop = 0;
            while (drop < list.length && list[drop].t < now - WINDOW_S) drop++;
            if (drop) list.splice(0, drop);
        }
    }

    function addNmea(lines, replace) {
        if (replace) nmea = [];
        nmea.push(...(lines || []));
        if (nmea.length > NMEA_LINES) nmea.splice(0, nmea.length - NMEA_LINES);
        if (nmeaPaused) return;
        el.nmea.textContent = nmea.map(([t, s]) => `${fmtClock(t)}  ${s}`).join('\n');
        el.nmea.scrollTop = el.nmea.scrollHeight;
    }

    // ─── chrony ───────────────────────────────────────────────────────────

    function renderChrony(chrony) {
        if (!chrony) return;
        if (!chrony.available) {
            showMessage('chrony-message', chrony.error || 'chrony not available', 'warn');
            el.sources.replaceChildren();
            return;
        }
        showMessage('chrony-message', '');
        const tr = chrony.tracking;
        if (tr) {
            setText('chrony-ref', tr.ref_name && tr.ref_name !== tr.ref_id
                ? `${tr.ref_name} (${tr.ref_id})` : tr.ref_id);
            setText('chrony-stratum', String(tr.stratum ?? '—'));
            setText('chrony-system-time', typeof tr.system_time_s === 'number'
                ? `${fmtSeconds(Math.abs(tr.system_time_s))} ${tr.system_time_s >= 0 ? 'slow' : 'fast'} of NTP time`
                : '—');
            setText('chrony-offsets', `${fmtSeconds(tr.last_offset_s, true)} / ${fmtSeconds(tr.rms_offset_s)}`);
            setText('chrony-freq', typeof tr.frequency_ppm === 'number'
                ? `${Math.abs(tr.frequency_ppm).toFixed(3)} ppm ${tr.frequency_ppm < 0 ? 'slow' : 'fast'}` +
                  ` / ± ${num(tr.skew_ppm, 3, 'ppm')}`
                : '—');
            setText('chrony-root', `${fmtSeconds(tr.root_delay_s)} / ${fmtSeconds(tr.root_dispersion_s)}`);
            setText('chrony-interval', fmtDuration(tr.update_interval_s));
            setText('chrony-leap', tr.leap_status || '—');
        }

        el.sources.replaceChildren();
        for (const src of chrony.sources || []) {
            const row = el.sources.insertRow();
            row.className = 'chrony-' + (SOURCE_STATES[src.state] || 'unknown');
            const stats = src.stats || {};
            const cells = [
                src.mode + src.state,
                src.name,
                String(src.stratum ?? '—'),
                typeof src.poll === 'number' ? fmtDuration(2 ** src.poll) : '—',
                typeof src.reach === 'number' ? src.reach.toString(8).padStart(3, '0') : '—',
                fmtDuration(src.last_rx_s),
                fmtSeconds(src.adjusted_offset_s, true),
                fmtSeconds(src.error_s),
                fmtSeconds(stats.std_dev_s),
            ];
            for (const text of cells) row.insertCell().textContent = text;
            row.title = `${src.name}: ${(SOURCE_STATES[src.state] || 'unknown').replace('-', ' ')}`;
        }
        if (!(chrony.sources || []).length) {
            const cell = el.sources.insertRow().insertCell();
            cell.colSpan = 9;
            cell.textContent = 'chrony has no sources';
        }
    }

    // ─── Offset charts ────────────────────────────────────────────────────

    function OffsetChart(canvas, kind, colorVar) {
        this.canvas = canvas;
        this.kind = kind;
        this.colorVar = colorVar;
        this.hoverX = null;
        this.tooltip = document.createElement('div');
        this.tooltip.className = 'gpsd-chart-tooltip';
        this.tooltip.hidden = true;
        canvas.parentNode.style.position = 'relative';
        canvas.parentNode.appendChild(this.tooltip);
        canvas.addEventListener('mousemove', e => {
            this.hoverX = e.offsetX;
            this.draw();
        });
        canvas.addEventListener('mouseleave', () => {
            this.hoverX = null;
            this.draw();
        });
    }

    OffsetChart.prototype.draw = function () {
        const canvas = this.canvas;
        const style = getComputedStyle(document.documentElement);
        const color = style.getPropertyValue(this.colorVar).trim() || '#00d9ff';
        const textColor = style.getPropertyValue('--text-secondary').trim() || '#b4b4c8';
        const gridColor = style.getPropertyValue('--border-color').trim() || '#2a2a3e';
        const dpr = window.devicePixelRatio || 1;
        const width = canvas.clientWidth;
        const height = canvas.clientHeight;
        if (!width || !height) return;
        if (canvas.width !== Math.round(width * dpr) || canvas.height !== Math.round(height * dpr)) {
            canvas.width = Math.round(width * dpr);
            canvas.height = Math.round(height * dpr);
        }
        const ctx = canvas.getContext('2d');
        ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
        ctx.clearRect(0, 0, width, height);
        ctx.font = '11px monospace';

        const data = offsets[this.kind];
        const left = 74, right = 8, top = 8, bottom = 18;
        const plotW = width - left - right;
        const plotH = height - top - bottom;
        const now = Date.now() / 1000;
        const t0 = now - WINDOW_S;

        ctx.fillStyle = textColor;
        ctx.textBaseline = 'top';
        ctx.textAlign = 'left';
        ctx.fillText('−20 min', left, height - bottom + 4);
        ctx.textAlign = 'right';
        ctx.fillText('now', width - right, height - bottom + 4);

        if (!data.length) {
            this.tooltip.hidden = true;
            ctx.textAlign = 'center';
            ctx.textBaseline = 'middle';
            ctx.fillText('no samples', left + plotW / 2, top + plotH / 2);
            return;
        }

        let min = Infinity, max = -Infinity;
        for (const p of data) {
            if (p.v < min) min = p.v;
            if (p.v > max) max = p.v;
        }
        if (max - min < 1) {
            min -= 1;
            max += 1;
        }
        const pad = (max - min) * 0.1;
        min -= pad;
        max += pad;
        const x = t => left + (t - t0) / WINDOW_S * plotW;
        const y = v => top + (max - v) / (max - min) * plotH;

        ctx.strokeStyle = gridColor;
        ctx.lineWidth = 1;
        ctx.textAlign = 'right';
        ctx.textBaseline = 'middle';
        for (let i = 0; i <= 2; i++) {
            const v = max - (max - min) * i / 2;
            const yy = Math.round(y(v)) + 0.5;
            ctx.beginPath();
            ctx.moveTo(left, yy);
            ctx.lineTo(width - right, yy);
            ctx.stroke();
            ctx.fillText(fmtNs(v, true), left - 6, yy);
        }
        if (min < 0 && max > 0) {
            ctx.setLineDash([3, 3]);
            ctx.beginPath();
            ctx.moveTo(left, Math.round(y(0)) + 0.5);
            ctx.lineTo(width - right, Math.round(y(0)) + 0.5);
            ctx.stroke();
            ctx.setLineDash([]);
        }

        ctx.strokeStyle = color;
        ctx.lineWidth = 2;
        ctx.lineJoin = 'round';
        ctx.beginPath();
        let prev = null;
        for (const p of data) {
            const px = x(p.t), py = y(p.v);
            if (prev === null || p.t - prev > 5) ctx.moveTo(px, py);
            else ctx.lineTo(px, py);
            prev = p.t;
        }
        ctx.stroke();

        if (this.hoverX === null || this.hoverX < left) {
            this.tooltip.hidden = true;
            return;
        }
        const tHover = t0 + (this.hoverX - left) / plotW * WINDOW_S;
        let best = data[0];
        for (const p of data) {
            if (Math.abs(p.t - tHover) < Math.abs(best.t - tHover)) best = p;
        }
        const bx = x(best.t), by = y(best.v);
        ctx.strokeStyle = textColor;
        ctx.lineWidth = 1;
        ctx.beginPath();
        ctx.moveTo(Math.round(bx) + 0.5, top);
        ctx.lineTo(Math.round(bx) + 0.5, top + plotH);
        ctx.stroke();
        ctx.fillStyle = color;
        ctx.strokeStyle = style.getPropertyValue('--bg-card').trim() || '#16213e';
        ctx.lineWidth = 2;
        ctx.beginPath();
        ctx.arc(bx, by, 4, 0, 2 * Math.PI);
        ctx.fill();
        ctx.stroke();

        this.tooltip.hidden = false;
        this.tooltip.textContent = `${fmtClock(best.t)}  ${fmtNs(best.v, true)}`;
        const tipW = this.tooltip.offsetWidth;
        const tipX = bx + 10 + tipW > width ? bx - 10 - tipW : bx + 10;
        this.tooltip.style.left = `${tipX + this.canvas.offsetLeft}px`;
        this.tooltip.style.top = `${this.canvas.offsetTop + top}px`;
    };

    // ─── Ticks ────────────────────────────────────────────────────────────

    function onTick(p) {
        renderForward(p.forward);
        renderGpsd(p.gpsd || {});
        renderDevices(p.devices);
        renderDeviceCheck();
        renderTpv(p.tpv);
        renderSky(p.sky);
        renderTiming('pps', p.pps);
        renderTiming('toff', p.toff);
        addOffsets(p.offsets, p.history);
        addNmea(p.nmea, p.history);
        renderChrony(p.chrony);
        if (isVisible()) charts.forEach(c => c.draw());
    }

    function init() {
        if (typeof socket === 'undefined' || !socket) {
            setTimeout(init, 100);
            return;
        }
        el = {
            forward: document.getElementById('gpsd-forward'),
            status: document.getElementById('gpsd-status'),
            devices: document.getElementById('gpsd-devices'),
            nmea: document.getElementById('gpsd-nmea'),
            nmeaPause: document.getElementById('gpsd-nmea-pause'),
            sources: document.getElementById('chrony-sources'),
        };
        if (!el.forward) return;

        charts = [
            new OffsetChart(document.getElementById('gpsd-pps-chart'), 'pps', '--accent-green'),
            new OffsetChart(document.getElementById('gpsd-toff-chart'), 'toff', '--accent-cyan'),
        ];

        el.forward.addEventListener('change', () => setForward(el.forward.checked));
        el.nmeaPause.addEventListener('click', () => {
            nmeaPaused = !nmeaPaused;
            el.nmeaPause.textContent = nmeaPaused ? '▶ Resume' : '⏸ Pause';
            if (!nmeaPaused) addNmea([], false);
        });

        socket.on('gpsd_tick', onTick);
        socket.on('connect', () => {
            viewing = null;
            syncViewing();
        });
        socket.on('disconnect', () => {
            viewing = null;
        });

        document.querySelectorAll('.data-tab').forEach(tab => tab.addEventListener('click', () => {
            setTimeout(() => {
                syncViewing();
                if (isVisible()) charts.forEach(c => c.draw());
            });
        }));
        document.addEventListener('visibilitychange', syncViewing);
        window.addEventListener('resize', () => {
            if (isVisible()) charts.forEach(c => c.draw());
        });
        syncViewing();
    }

    if (document.readyState === 'loading') {
        document.addEventListener('DOMContentLoaded', init);
    } else {
        init();
    }
})();
