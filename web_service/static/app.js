/* AirGuard dashboard
 * Nhận dữ liệu realtime qua WebSocket /ws, lịch sử và cài đặt qua REST /api/*.
 */
"use strict";

/* 6 cấp độ – bảng mục 5 sơ đồ khối. PHẢI giữ đồng bộ với common/aq_levels.h. */
const LEVELS = [
  { name: "Tốt",                 color: "#2e9e44" },
  { name: "Trung bình",          color: "#e6b800" },
  { name: "Kém (nhóm nhạy cảm)", color: "#f07f13" },
  { name: "Xấu",                 color: "#d62b2b" },
  { name: "Rất xấu",             color: "#7b3fa0" },
  { name: "Nguy hại",            color: "#7e1f2a" },
];
/* Cận trên của cấp 1..5; vượt cận cuối là cấp 6. */
const BOUNDS = {
  pm25: [9.0, 35.4, 55.4, 125.4, 225.4],
  pm10: [54, 154, 254, 354, 424],
  co2:  [799, 1000, 1500, 2000, 5000],
};
const METRICS = [
  { key: "pm25", label: "PM2.5", unit: "µg/m³" },
  { key: "pm10", label: "PM10",  unit: "µg/m³" },
  { key: "co2",  label: "CO₂",   unit: "ppm" },
  { key: "temp", label: "Nhiệt độ", unit: "°C" },
  { key: "rh",   label: "Độ ẩm", unit: "%RH" },
];
const PROFILE_VI = {
  binh_thuong: "Bình thường", tre_em: "Trẻ em / phụ nữ mang thai",
  nguoi_cao_tuoi: "Người cao tuổi", hen_suyen: "Hen suyễn / dị ứng", phong_hoc: "Phòng làm việc / lớp học",
};

const $ = (id) => document.getElementById(id);
const esc = (s) => String(s ?? "").replace(/[&<>"']/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[c]));
const state = { raw: null, forecast: null, sys: {}, ota: null };

function levelOf(key, v) {
  const b = BOUNDS[key];
  if (!b || typeof v !== "number") return -1;
  const i = b.findIndex((x) => v <= x);
  return i === -1 ? 5 : i;
}
function rhLabel(v) { return v < 40 ? "Khô" : v > 60 ? "Ẩm" : "Dễ chịu"; }

/* ---------- Tổng quan ---------- */
function renderCards() {
  const d = state.raw || {};
  $("cards").innerHTML = METRICS.map((m) => {
    const v = d[m.key];
    const lv = levelOf(m.key, v);
    const color = lv >= 0 ? LEVELS[lv].color : "#9aa7b4";
    const note = lv >= 0 ? LEVELS[lv].name : m.key === "rh" && typeof v === "number" ? rhLabel(v) : "";
    return `<div class="card" style="border-top-color:${color}">
      <div class="k">${m.label}</div>
      <div class="v">${typeof v === "number" ? v.toFixed(m.key === "co2" ? 0 : 1) : "–"} <span class="u">${m.unit}</span></div>
      <div class="lv" style="color:${color}">${esc(note)}</div></div>`;
  }).join("");
}
function renderState(s) {
  const lv = Math.min(Math.max((s.level | 0) - 1, 0), 5);
  $("banner").style.background = LEVELS[lv].color;
  $("lvName").textContent = `Cấp ${lv + 1} · ${s.level_name || LEVELS[lv].name}`;
  $("lvAlert").textContent = `Cảnh báo: ${s.alert || "—"}`;
}
function renderForecast() {
  const f = state.forecast;
  if (!f) return;
  const h = f.horizon_min || [30, 60];
  const pct = (x) => (typeof x === "number" ? Math.round(x * 100) + "%" : "–");
  $("forecast").innerHTML = `<table><tr><th>Chỉ số</th>${h.map((m) => `<th>+${m} phút</th>`).join("")}<th>Khả năng vượt ngưỡng</th></tr>
    <tr><td>PM2.5</td>${(f.pm25 || []).map((v) => `<td>${v}</td>`).join("")}<td>${pct(f.p_exceed?.pm25)}</td></tr>
    <tr><td>CO₂</td>${(f.co2 || []).map((v) => `<td>${v}</td>`).join("")}<td>${pct(f.p_exceed?.co2)}</td></tr></table>
    <div class="muted">Model: ${esc(f.model)} · ${esc(f.ts)}</div>`;
}
function renderServices() {
  const sv = Object.entries(state.sys).map(([k, v]) =>
    `<span class="pill ${v === "online" ? "ok" : "bad"}" style="background:#eef2f6;color:#152d43">${esc(k)}</span>`).join(" ");
  const o = state.ota ? ` · Model: <b>${esc(state.ota.version || state.ota.model || "?")}</b> (${esc(state.ota.result || state.ota.status || "")})` : "";
  $("services").innerHTML = (sv || "Chưa có dịch vụ nào báo trạng thái") + o;
}

/* ---------- Biểu đồ ---------- */
const pad = (n) => String(n).padStart(2, "0");
/* "YYYY-MM-DDTHH:MM" theo giờ máy (cùng dạng ts trong SQLite, không đổi sang UTC). */
const localMinute = (d) => `${d.getFullYear()}-${pad(d.getMonth() + 1)}-${pad(d.getDate())}T${pad(d.getHours())}:${pad(d.getMinutes())}`;
let chart;
async function loadHistory() {
  const metric = $("metric").value, hours = $("hours").value;
  $("histInfo").textContent = "Đang tải…";
  try {
    const r = await fetch(`/api/history?metric=${metric}&hours=${hours}`);
    const j = await r.json();
    if (!r.ok) throw new Error(j.error || r.status);
    const pts = j.points.map(([t, v]) => ({ x: t, y: v }));
    const fc = [];
    const f = state.forecast;
    if (f && Array.isArray(f[metric]) && pts.length) {
      const last = new Date(pts[pts.length - 1].x);
      fc.push(pts[pts.length - 1]);
      (f.horizon_min || [30, 60]).forEach((m, i) => {
        const t = new Date(last.getTime() + m * 60000);
        fc.push({ x: localMinute(t), y: f[metric][i] });
      });
    }
    drawChart(pts, fc, metric);
    $("histInfo").textContent = `${pts.length} điểm`;
  } catch (e) {
    $("histInfo").textContent = "Không tải được lịch sử: " + e.message;
  }
}
function drawChart(pts, fc, metric) {
  const label = METRICS.find((m) => m.key === metric)?.label || metric;
  const labels = [...pts.map((p) => p.x), ...fc.slice(1).map((p) => p.x)];
  const toSeries = (arr) => labels.map((l) => { const p = arr.find((q) => q.x === l); return p ? p.y : null; });
  const data = {
    labels: labels.map((l) => l.replace("T", " ").slice(5)),
    datasets: [
      { label, data: toSeries(pts), borderColor: "#003466", pointRadius: 0, borderWidth: 2, spanGaps: true },
      { label: "Dự báo", data: toSeries(fc), borderColor: "#c01f32", borderDash: [6, 4], pointRadius: 3, borderWidth: 2, spanGaps: true },
    ],
  };
  if (chart) { chart.data = data; chart.update(); return; }
  chart = new Chart($("chart"), {
    type: "line", data,
    options: { animation: false, maintainAspectRatio: false, scales: { x: { ticks: { maxTicksLimit: 8 } } } },
  });
}

/* ---------- Sự kiện bất thường ---------- */
async function loadEvents() {
  const r = await fetch("/api/anomalies?limit=50");
  const j = await r.json();
  if (!j.events?.length) return;
  $("events").innerHTML = j.events.map((e) => `<tr>
    <td>${esc(e.ts.replace("T", " ").slice(0, 16))}</td>
    <td><b>${esc(e.cause_vi || e.cause)}</b><div class="muted">${esc(e.cause)} · score ${e.score.toFixed(2)}</div></td>
    <td>${e.evidence.map(esc).join("<br>")}</td>
    <td>${Math.round(e.confidence * 100)}%</td>
    <td class="fb"><button data-id="${e.id}" data-ok="1" class="${e.feedback === true ? "on" : ""}">Đúng</button>
        <button data-id="${e.id}" data-ok="0" class="${e.feedback === false ? "on" : ""}">Sai</button></td></tr>`).join("");
}
$("events").addEventListener("click", async (ev) => {
  const b = ev.target.closest("button[data-id]");
  if (!b) return;
  await fetch("/api/anomalies/feedback", {
    method: "POST", headers: { "Content-Type": "application/json" },
    body: JSON.stringify({ id: +b.dataset.id, correct: b.dataset.ok === "1" }),
  });
  loadEvents();
});

/* ---------- Cài đặt ---------- */
async function loadProfile() {
  const j = await (await fetch("/api/profile")).json();
  $("profile").innerHTML = j.allowed.map((p) => `<option value="${p}" ${p === j.profile ? "selected" : ""}>${PROFILE_VI[p] || p}</option>`).join("");
}
$("saveProfile").onclick = async () => {
  const r = await fetch("/api/profile", { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify({ profile: $("profile").value }) });
  const j = await r.json();
  $("profileMsg").textContent = r.ok ? `Đã publish aq/config/profile = ${j.profile}` : `Lỗi: ${j.error}`;
};
$("otaCheck").onclick = async () => {
  const r = await fetch("/api/ota/check", { method: "POST" });
  $("otaMsg").textContent = r.ok ? "Đã gửi lệnh tới ota_agent (aq/ota/cmd)" : "Không gửi được lệnh";
};

/* ---------- WebSocket realtime ---------- */
function log(topic, data) {
  const el = $("log");
  const line = document.createElement("div");
  line.textContent = `${new Date().toLocaleTimeString()}  ${topic}  ${JSON.stringify(data)}`;
  el.prepend(line);
  while (el.childNodes.length > 60) el.lastChild.remove();
}
function onMessage(topic, data) {
  log(topic, data);
  if (topic === "aq/sensor/raw" || (topic === "aq/sensor/minute" && !state.raw)) { state.raw = data; renderCards(); }
  else if (topic === "aq/state") renderState(data);
  else if (topic === "aq/forecast") {
    const first = !state.forecast;
    state.forecast = data; renderForecast();
    if (first && $("bieu-do").classList.contains("active")) loadHistory();
  }
  else if (topic === "aq/anomaly") loadEvents();
  else if (topic === "aq/ota/status") { state.ota = data; renderServices(); }
  else if (topic === "aq/config/profile" && $("profile").value !== data.profile) loadProfile();
  else if (topic.startsWith("aq/sys/")) { state.sys[topic.slice(7)] = data.status; renderServices(); }
}
/* Dự phòng: khi WebSocket mất (mạng chặn WS, web khởi động lại...), hỏi
 * GET /api/latest mỗi 3 s; chỉ xử lý topic có nội dung mới. Có WS lại thì dừng. */
let poll = null;
const seen = {};
async function pollLatest() {
  try {
    const j = await (await fetch("/api/latest")).json();
    for (const [t, d] of Object.entries(j.topics)) {
      const k = JSON.stringify(d);
      if (seen[t] !== k) { seen[t] = k; onMessage(t, d); }
    }
  } catch (_) {}
}
function startPoll() {
  if (poll) return;
  $("ws").textContent = "HTTP dự phòng";
  pollLatest(); poll = setInterval(pollLatest, 3000);
}
function stopPoll() {
  if (poll) { clearInterval(poll); poll = null; }
  $("ws").textContent = "WebSocket";
}
let backoff = 1000;
function connect() {
  const ws = new WebSocket(`${location.protocol === "https:" ? "wss" : "ws"}://${location.host}/ws`);
  ws.onopen = () => { $("ws").className = "pill ok"; backoff = 1000; stopPoll(); };
  ws.onclose = () => { $("ws").className = "pill bad"; startPoll(); setTimeout(connect, backoff); backoff = Math.min(backoff * 2, 15000); };
  ws.onmessage = (ev) => { try { const m = JSON.parse(ev.data); onMessage(m.topic, m.data); } catch (_) {} };
}
async function health() {
  try { const j = await (await fetch("/api/health")).json(); $("broker").className = "pill " + (j.broker ? "ok" : "bad"); }
  catch (_) { $("broker").className = "pill bad"; }
}

/* ---------- Tabs ---------- */
function showTab(tab) {
  const b = document.querySelector(`nav button[data-tab="${tab}"]`);
  if (!b) return;
  document.querySelectorAll("nav button, section").forEach((x) => x.classList.remove("active"));
  b.classList.add("active");
  $(tab).classList.add("active");
  if (tab === "bieu-do") loadHistory();
  if (tab === "bat-thuong") loadEvents();
}
document.querySelectorAll("nav button").forEach((b) => (b.onclick = () => { history.replaceState(null, "", "#" + b.dataset.tab); showTab(b.dataset.tab); }));
$("metric").onchange = loadHistory;
$("hours").onchange = loadHistory;

renderCards();
loadProfile();
loadEvents();
health();
setInterval(health, 5000);
connect();
if (location.hash) showTab(location.hash.slice(1));
