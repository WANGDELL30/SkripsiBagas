const mode = document.body.dataset.mode;
const state = { range: "15m", history: [], status: null, relayChanges: [] };
const durations = { "15m": 900000, "1h": 3600000, "24h": 86400000 };
const minSpan = 10000;
const chartView = { start: 0, end: 0, frozenEnd: null, sample: null, anchor: null, request: 0, loading: false, navigating: false };
const chartFields = {
  soilChart: ["soil_percent", "%"], lightChart: ["light_lux", "lx"],
  voltageChart: ["pump_voltage_v", "V"], currentChart: ["pump_current_a", "A"],
  powerChart: ["pump_power_w", "W"]
};
const chartClock = new Intl.DateTimeFormat("id-ID", {
  timeZone: "Asia/Jakarta", hour: "2-digit", minute: "2-digit", second: "2-digit"
});
const chartNumber = new Intl.NumberFormat("id-ID", {maximumFractionDigits: 8});
const colors = { navy: "#17324D", teal: "#168A80", yellow: "#D99A16", red: "#C84B4B", grid: "#DCE6E3", muted: "#607487" };

const $ = (id) => document.getElementById(id);
const formatValue = (value, digits = 2) => value === null || value === undefined ? "—" : Number(value).toFixed(digits);
const escapeHtml = (value) => String(value).replace(/[&<>'"]/g, c => ({"&":"&amp;","<":"&lt;",">":"&gt;","'":"&#39;",'"':"&quot;"}[c]));

async function api(url, options = {}) {
  const response = await fetch(url, { cache: "no-store", ...options });
  const type = response.headers.get("content-type") || "";
  const body = type.includes("json") ? await response.json() : await response.text();
  if (!response.ok) throw new Error(body.error || `HTTP ${response.status}`);
  return body;
}

function localTime(iso, withDate = false) {
  if (!iso) return "Belum ada data";
  return new Intl.DateTimeFormat("id-ID", {
    timeZone: "Asia/Jakarta", day: withDate ? "2-digit" : undefined,
    month: withDate ? "short" : undefined, hour: "2-digit", minute: "2-digit", second: "2-digit"
  }).format(new Date(iso)) + " WIB";
}

function updateClock() {
  $("clock").textContent = new Intl.DateTimeFormat("id-ID", {
    timeZone: "Asia/Jakarta", hour: "2-digit", minute: "2-digit", second: "2-digit"
  }).format(new Date()) + " WIB";
}

function statusText(connection) {
  if (mode === "demo") return ["Simulasi berjalan", "good"];
  const map = {
    terhubung: ["ESP32 terhubung", "good"], menghubungkan: ["Menghubungkan ESP32…", "warn"],
    terlambat: ["ESP32 terputus / data terlambat", "error"], error: ["Koneksi serial bermasalah", "error"],
    belum_terhubung: ["ESP32 belum terhubung", "warn"]
  };
  return map[connection.state] || [connection.state || "Tidak diketahui", "warn"];
}

function renderStatus(data) {
  state.status = data;
  const [label, cls] = statusText(data.connection);
  $("connectionLabel").textContent = label;
  $("connectionDetail").textContent = data.connection.detail || "—";
  $("connectionDot").className = `status-dot ${cls}`;
  $("lastUpdate").textContent = localTime(data.last_received_at, true);

  const s = data.latest;
  $("relay2Command").hidden = s?.relay2_on == null;
  $("relay2Command").textContent = s?.relay2_on ? "R2 ON" : "R2 OFF";
  $("lightLux").textContent = formatValue(s?.light_lux, 2);
  $("lightStatus").textContent = s?.bh1750_ok === false ? "Sensor tidak terbaca"
    : s?.light_lux != null ? "Cahaya terukur" : "Data cahaya belum tersedia";
  const unavailable = "data tidak tersedia";
  $("soilPercent").textContent = s ? formatValue(s.soil_percent, 1) : "—";
  $("soilAdc").textContent = s && s.soil_adc !== null ? s.soil_adc : unavailable;
  $("relayCommand").textContent = s && s.relay_command ? s.relay_command : unavailable;
  $("relayCommand").style.color = s && s.relay_command === "ON" ? colors.teal : colors.navy;
  $("voltage").textContent = s ? formatValue(s.pump_voltage_v, 3) : "—";
  $("current").textContent = s ? formatValue(s.pump_current_a, 3) : "—";
  $("power").textContent = s ? formatValue(s.pump_power_w, 2) : "—";
  $("soilQuality").textContent = !s ? "tidak tersedia" : s.soil_ok === false ? "gagal" : s.soil_ok === true ? "terbaca" : "belum diketahui";
  $("inaStatus").textContent = data.ina219_status.replaceAll("_", " ");
  renderEvents(data.events || []);
}

function renderEvents(events) {
  const container = $("eventList");
  if (!events.length) {
    container.innerHTML = '<p class="empty-state">Belum ada kejadian.</p>';
    return;
  }
  container.innerHTML = events.map(event => `
    <article class="event-item ${escapeHtml(event.level)}">
      <span class="event-marker"></span>
      <div><h3>${escapeHtml(event.message)}</h3><p><strong>Penyebab:</strong> ${escapeHtml(event.cause)}</p><p><strong>Langkah cek:</strong> ${escapeHtml(event.action)}</p></div>
      <time>${escapeHtml(localTime(event.occurred_at, true))}</time>
    </article>`).join("");
}

function niceBounds(values, referenceLines = []) {
  const all = values.filter(Number.isFinite).concat(referenceLines);
  if (!all.length) return [0, 1];
  let min = Math.min(...all), max = Math.max(...all);
  if (min === max) { min -= Math.abs(min || 1) * .1; max += Math.abs(max || 1) * .1; }
  const pad = (max - min) * .12;
  return [min - pad, max + pad];
}

function drawChart(canvas, rows, key, options = {}) {
  const rect = canvas.getBoundingClientRect();
  const dpr = window.devicePixelRatio || 1;
  canvas.width = Math.max(1, Math.round(rect.width * dpr));
  canvas.height = Math.max(1, Math.round(rect.height * dpr));
  const ctx = canvas.getContext("2d");
  ctx.scale(dpr, dpr);
  const w = canvas.width / dpr, h = canvas.height / dpr;
  const pad = { left: 48, right: 14, top: 14, bottom: 30 };
  const pw = w - pad.left - pad.right, ph = h - pad.top - pad.bottom;
  ctx.clearRect(0, 0, w, h);

  const points = rows.filter(r => r[key] !== null && r[key] !== undefined).map(r => ({ x: r.epoch_ms, y: Number(r[key]) }));
  const references = options.references || [];
  const [minY, maxY] = niceBounds(points.map(p => p.y), references.map(r => r.value));
  const maxX = chartView.end || Date.now();
  const minX = chartView.start || maxX - durations[state.range];
  const x = value => pad.left + ((value - minX) / Math.max(1, maxX - minX)) * pw;
  const y = value => pad.top + (1 - (value - minY) / Math.max(.0001, maxY - minY)) * ph;

  ctx.font = "11px Segoe UI, Arial";
  ctx.textAlign = "right";
  ctx.textBaseline = "middle";
  for (let i = 0; i <= 4; i++) {
    const value = minY + (maxY - minY) * i / 4;
    const yy = y(value);
    ctx.strokeStyle = colors.grid; ctx.lineWidth = 1;
    ctx.beginPath(); ctx.moveTo(pad.left, yy); ctx.lineTo(w - pad.right, yy); ctx.stroke();
    ctx.fillStyle = colors.muted; ctx.fillText(value.toFixed(options.decimals ?? 1), pad.left - 7, yy);
  }
  references.forEach(ref => {
    const yy = y(ref.value);
    ctx.setLineDash([5, 4]); ctx.strokeStyle = ref.color || colors.yellow;
    ctx.beginPath(); ctx.moveTo(pad.left, yy); ctx.lineTo(w - pad.right, yy); ctx.stroke();
    ctx.setLineDash([]); ctx.textAlign = "left"; ctx.fillStyle = ref.color || colors.yellow;
    ctx.fillText(ref.label, pad.left + 5, yy - 8); ctx.textAlign = "right";
  });
  ctx.textBaseline = "top";
  [0, .5, 1].forEach(f => {
    const epoch = minX + (maxX - minX) * f;
    ctx.textAlign = f === 0 ? "left" : f === 1 ? "right" : "center";
    ctx.fillStyle = colors.muted;
    ctx.fillText(chartClock.format(epoch), x(epoch), h - 20);
  });

  const selected = chartView.sample;
  if (canvas.id === "currentChart") {
    ctx.save();
    for (const event of state.relayChanges) {
      const xx = x(event.epoch_ms);
      const on = event.command === "ON";
      ctx.strokeStyle = on ? "#0F6D66" : colors.navy;
      ctx.setLineDash(on ? [] : [4, 3]);
      ctx.globalAlpha = .65;
      ctx.beginPath(); ctx.moveTo(xx, pad.top); ctx.lineTo(xx, pad.top + ph); ctx.stroke();
    }
    ctx.restore();
  }
  const reading = canvas.nextElementSibling;
  const unit = chartFields[canvas.id][1];
  const selectedRow = selected == null ? null : rows.find(row => row.epoch_ms === selected);
  reading.textContent = selectedRow ? chartClock.format(selected) + " WIB · " +
    (selectedRow[key] == null ? "Data tidak tersedia" : chartNumber.format(selectedRow[key]) + " " + unit) : "";
  if (canvas.id === "currentChart" && selectedRow?.relay_command) {
    reading.textContent += " · R1 " + selectedRow.relay_command;
  }
  if (!points.length) {
    ctx.textAlign = "center"; ctx.textBaseline = "middle"; ctx.fillStyle = colors.muted;
    ctx.fillText("Belum ada data pada rentang ini", pad.left + pw / 2, pad.top + ph / 2);
    return;
  }
  ctx.strokeStyle = options.color || colors.teal; ctx.lineWidth = 2.2; ctx.lineJoin = "round";
  ctx.beginPath();
  let continuous = false;
  for (const row of rows) {
    if (row[key] == null) { continuous = false; continue; }
    const xx = x(row.epoch_ms), yy = y(row[key]);
    if (continuous) ctx.lineTo(xx, yy);
    else ctx.moveTo(xx, yy);
    continuous = true;
  }
  ctx.stroke();
  if (selectedRow) {
    const xx = x(selected);
    ctx.strokeStyle = colors.muted; ctx.lineWidth = 1; ctx.setLineDash([3, 4]);
    ctx.beginPath(); ctx.moveTo(xx, pad.top); ctx.lineTo(xx, pad.top + ph); ctx.stroke(); ctx.setLineDash([]);
    if (selectedRow[key] != null) {
      ctx.fillStyle = colors.navy; ctx.beginPath(); ctx.arc(xx, y(selectedRow[key]), 4, 0, 2 * Math.PI); ctx.fill();
    }
  }
  if (points.length === 1) { ctx.fillStyle = options.color || colors.teal; ctx.beginPath(); ctx.arc(x(points[0].x), y(points[0].y), 3, 0, Math.PI * 2); ctx.fill(); }
}

function drawAllCharts() {
  const dualRelay = state.history.at(-1)?.relay2_on != null;
  const thresholds = dualRelay ? [{ value: 80, label: "R1 ON <80% · OFF ≥80%", color: colors.teal }] : [
    { value: 79, label: "ON <79%", color: colors.yellow }, { value: 80, label: "OFF ≥80%", color: colors.teal }
  ];
  drawChart($("soilChart"), state.history, "soil_percent", { decimals: 1, references: thresholds });
  drawChart($("lightChart"), state.history, "light_lux", { decimals: 1, color: colors.teal });
  drawChart($("voltageChart"), state.history, "pump_voltage_v", { decimals: 2, color: colors.navy });
  drawChart($("currentChart"), state.history, "pump_current_a", { decimals: 3, color: colors.teal });
  drawChart($("powerChart"), state.history, "pump_power_w", { decimals: 2, color: colors.yellow });
}

async function refreshStatus() {
  try { renderStatus(await api("/api/status")); }
  catch (error) {
    $("lightLux").textContent = "—";
    $("lightStatus").textContent = "Data langsung tidak tersedia";
    $("connectionLabel").textContent = "Backend lokal tidak merespons";
    $("connectionDetail").textContent = error.message;
    $("connectionDot").className = "status-dot error";
  }
}

function updateChartControls() {
  const v = chartView;
  const span = v.end - v.start;
  const live = v.frozenEnd === null;
  $("zoomIn").disabled = v.navigating || !state.history.length || span <= minSpan;
  $("zoomOut").disabled = v.navigating || span >= durations[state.range] || !span;
  $("earlier").disabled = v.navigating || live || v.start <= v.frozenEnd - durations[state.range];
  $("later").disabled = v.navigating || live || v.end >= v.frozenEnd;
  $("resumeChart").disabled = v.navigating || live;
  if (v.navigating || !v.end) {
    $("chartWindow").textContent = "Memuat riwayat…";
    return;
  }
  $("chartWindow").textContent = (live ? "Live" : "Riwayat") + " · " +
    chartClock.format(v.start) + " – " + chartClock.format(v.end) + " WIB";
}

function displayAnalysis(data) {
  state.relayChanges = data?.relay_changes ?? [];
  const total = data?.relay_change_count ?? 0;
  const shown = state.relayChanges.length;
  $("relayCount").textContent = !data ? "Menunggu riwayat" : total === 0
    ? "Belum ada perubahan R1 yang tercatat dalam rentang ini"
    : shown < total ? `Waktu perubahan R1 · ${shown} terbaru dari ${total} (perbesar untuk detail)`
    : `Waktu perubahan R1 · ${total} tercatat`;
  const items = [...state.relayChanges].reverse().map(event => {
    const item = document.createElement("li");
    item.textContent = localTime(event.epoch_ms, true) + " · R1 " + event.command;
    return item;
  });
  $("relayTimes").replaceChildren(...items);
  for (const row of document.querySelectorAll(".range-stats [data-metric]")) {
    const stats = data?.statistics?.[row.dataset.metric];
    ["min", "avg", "max", "count"].forEach((key, i) => {
      row.cells[i + 1].textContent = stats?.[key] == null ? "—" : chartNumber.format(stats[key]);
    });
  }
}

function nearestSample(target) {
  return state.history.reduce((best, row) => !best ||
    Math.abs(row.epoch_ms - target) < Math.abs(best.epoch_ms - target) ? row : best, null);
}

async function refreshHistory(target = null) {
  if (!target && chartView.loading) return;
  const version = ++chartView.request;
  const view = target ?? chartView;
  const range = target?.range ?? state.range;
  const params = new URLSearchParams({range});
  if (view.frozenEnd !== null) {
    params.set("start_ms", view.start);
    params.set("end_ms", view.end);
  }
  chartView.loading = true;
  chartView.navigating = !!target;
  updateChartControls();
  try {
    const data = await api("/api/history?" + params);
    if (version !== chartView.request) return;
    if (target) {
      state.range = range;
      chartView.frozenEnd = target.frozenEnd;
      chartView.anchor = target.anchor;
      chartView.sample = target.sample;
      document.querySelectorAll(".range-button").forEach(button =>
        button.classList.toggle("active", button.dataset.range === range));
    }
    state.history = data.samples;
    displayAnalysis(data);
    chartView.start = data.start_ms; chartView.end = data.end_ms;
    if (chartView.sample != null) chartView.sample = nearestSample(chartView.sample)?.epoch_ms ?? null;
    drawAllCharts();
  } catch (error) {
    if (version === chartView.request) {
      chartView.navigating = false;
      updateChartControls();
      $("chartWindow").textContent = "Riwayat gagal dimuat. Pilih rentang untuk mencoba lagi.";
    }
    return;
  } finally {
    if (version === chartView.request) {
      chartView.loading = false;
      chartView.navigating = false;
    }
  }
  updateChartControls();
}

function showInterval(span, center, anchor = null) {
  const v = chartView;
  if (!v.end || v.navigating) return;
  const frozenEnd = v.frozenEnd ?? v.end;
  const start = Math.round(Math.max(frozenEnd - durations[state.range], Math.min(center - span / 2, frozenEnd - span)));
  const end = start + span;
  const sample = v.sample >= start && v.sample <= end ? v.sample : null;
  return refreshHistory({start, end, frozenEnd, sample, anchor});
}

function zoom(factor) {
  const span = Math.round(Math.min(durations[state.range], Math.max(minSpan, (chartView.end - chartView.start) * factor)));
  const center = (chartView.start + chartView.end) / 2;
  const defaultRow = chartView.frozenEnd === null ? state.history.at(-1) : nearestSample(center);
  const focus = chartView.anchor ?? chartView.sample ?? defaultRow?.epoch_ms;
  return showInterval(span, focus ?? center, focus);
}

function resumeCharts(range = state.range) {
  return refreshHistory({range, frozenEnd: null, sample: null, anchor: null});
}

function selectSample(row) {
  if (!row || chartView.navigating) return;
  ++chartView.request;
  chartView.loading = false;
  chartView.frozenEnd ??= chartView.end;
  chartView.sample = row.epoch_ms;
  chartView.anchor = row.epoch_ms;
  updateChartControls(); drawAllCharts();
}

for (const id of Object.keys(chartFields)) {
  const canvas = $(id);
  const label = canvas.previousElementSibling.textContent;
  const reading = document.createElement("output");
  reading.className = "chart-reading";
  reading.id = id + "Reading";
  canvas.after(reading);
  canvas.tabIndex = 0;
  canvas.setAttribute("aria-label", label + ", pilih sampel dengan panah kiri atau kanan");
  canvas.setAttribute("aria-describedby", reading.id);
  canvas.addEventListener("click", event => {
    const rect = canvas.getBoundingClientRect();
    const fraction = Math.max(0, Math.min(1, (event.clientX - rect.left - 48) / (rect.width - 62)));
    selectSample(nearestSample(chartView.start + fraction * (chartView.end - chartView.start)));
  });
  canvas.addEventListener("keydown", event => {
    if (!["ArrowLeft", "ArrowRight"].includes(event.key) || !state.history.length) return;
    event.preventDefault();
    const last = state.history.length - 1;
    const index = state.history.findIndex(row => row.epoch_ms === chartView.sample);
    const next = index < 0 ? (event.key === "ArrowLeft" ? last : 0) : index + (event.key === "ArrowLeft" ? -1 : 1);
    selectSample(state.history[Math.min(last, Math.max(0, next))]);
  });
}

$("zoomIn").onclick = () => zoom(0.5);
$("zoomOut").onclick = () => zoom(2);
$("earlier").onclick = () => showInterval(chartView.end - chartView.start, chartView.start);
$("later").onclick = () => showInterval(chartView.end - chartView.start, chartView.end);
$("resumeChart").onclick = () => resumeCharts();

async function loadPorts() {
  if (mode === "demo") return;
  const select = $("portSelect");
  try {
    const data = await api("/api/ports");
    select.innerHTML = '<option value="">Pilih COM port</option>' + data.ports.map(p => `<option value="${escapeHtml(p.device)}">${escapeHtml(p.device)} — ${escapeHtml(p.description)}</option>`).join("");
    if (data.selected) select.value = data.selected;
  } catch (error) { select.innerHTML = '<option value="">Gagal memuat port</option>'; }
}

$("refreshPorts")?.addEventListener("click", loadPorts);
$("connectPort")?.addEventListener("click", async () => {
  const selected = $("portSelect").value;
  if (!selected) return;
  try {
    await api("/api/serial/connect", { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify({ port: selected }) });
    await refreshStatus();
  } catch (error) { alert(error.message); }
});

document.querySelectorAll(".range-button").forEach(button =>
  button.addEventListener("click", () => resumeCharts(button.dataset.range)));

$("saveWeather").addEventListener("click", async () => {
  const message = $("actionMessage");
  try {
    await api("/api/weather", { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify({ condition: $("weatherSelect").value, note: $("weatherNote").value }) });
    message.textContent = "Penanda cuaca manual tersimpan."; $("weatherNote").value = ""; await refreshStatus();
  } catch (error) { message.textContent = error.message; }
});

let resizeTimer;
window.addEventListener("resize", () => { clearTimeout(resizeTimer); resizeTimer = setTimeout(drawAllCharts, 120); });
updateClock(); setInterval(updateClock, 1000);
loadPorts(); refreshStatus(); refreshHistory();
setInterval(refreshStatus, 1000);
setInterval(() => { if (chartView.frozenEnd === null) refreshHistory(); }, 5000);

