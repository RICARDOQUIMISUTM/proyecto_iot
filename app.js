// ---------- Configuración ----------
const SUPABASE_URL = 'https://egbaolwwhrclewgmhmuw.supabase.co';
const SUPABASE_PUBLISHABLE_KEY = 'sb_publishable_DZNlqVPShr4Nob_7H5xg5Q_UoqitU60';
const db = supabase.createClient(SUPABASE_URL, SUPABASE_PUBLISHABLE_KEY);

const NODE_IDS = [1, 2, 3, 4];
const LINE_COLORS = ['#6fb1e0', '#74c493', '#e8c660', '#e48cb0'];
const OFFLINE_MIN = 5;      // minutos sin datos = sin conexión
const REFRESH_MS = 15000;   // intervalo de actualización
const ROW_LIMIT = 400;      // lecturas que se cargan

let allData = [];
const charts = {};

// ---------- Utilidades ----------
const avg = a => a.length ? a.reduce((x, y) => x + y, 0) / a.length : null;
const fmt = (v, d = 1) => v === null || v === undefined ? '--' : Number(v).toFixed(d);
const soilState = p => p < 30 ? 'Seco' : p < 60 ? 'Óptimo' : 'Húmedo';
const time = r => new Date(r.created_at).toLocaleTimeString();
const $ = id => document.getElementById(id);

function currentPage() {
  const h = location.hash.slice(1);
  return h === 'general' || /^nodo-[1-4]$/.test(h) ? h : 'general';
}

// ---------- Gráficos ----------
const lineStyle = (label, data, color) => ({
  label, data, borderColor: color, backgroundColor: color,
  borderWidth: 2.5, pointRadius: 0, spanGaps: true, tension: 0.35
});

function upsertChart(key, canvasId, labels, datasets, yOpts) {
  if (charts[key]) {
    charts[key].data.labels = labels;
    charts[key].data.datasets = datasets;
    charts[key].update();
    return;
  }
  charts[key] = new Chart($(canvasId), {
    type: 'line',
    data: { labels, datasets },
    options: {
      responsive: true,
      maintainAspectRatio: false, // el alto lo controla el contenedor (.chart-box)
      interaction: { mode: 'index', intersect: false },
      plugins: { legend: { labels: { usePointStyle: true, boxWidth: 8 } } },
      scales: {
        y: Object.assign({ grid: { color: 'rgba(150,160,180,.2)' } }, yOpts),
        x: { ticks: { maxTicksLimit: window.innerWidth < 680 ? 4 : 8, maxRotation: 0 }, grid: { display: false } }
      }
    }
  });
}

// ---------- Página general ----------
function renderGeneral() {
  const latest = {};
  for (const r of allData) if (!latest[r.node_id]) latest[r.node_id] = r;
  const rows = NODE_IDS.map(id => latest[id]).filter(Boolean);
  const now = Date.now();
  const active = rows.filter(r => (now - new Date(r.created_at)) / 60000 < OFFLINE_MIN).length;
  const soilAvg = avg(rows.map(r => r.soil_moisture));
  const temps = rows.filter(r => r.temperature !== null).map(r => r.temperature);
  const hums = rows.filter(r => r.air_humidity !== null).map(r => r.air_humidity);
  const lastTs = rows.length ? new Date(Math.max(...rows.map(r => new Date(r.created_at)))) : null;

  $('summary').innerHTML = `
    <div class="stat"><div class="lbl">Nodos activos</div><div class="num">${active}/4</div><div class="hint">Con datos en los últimos ${OFFLINE_MIN} min</div></div>
    <div class="stat"><div class="lbl">Humedad del suelo (promedio)</div><div class="num">${fmt(soilAvg)}%</div><div class="hint">${soilAvg === null ? 'Sin datos' : soilState(soilAvg)}</div></div>
    <div class="stat"><div class="lbl">Temperatura (promedio)</div><div class="num">${fmt(avg(temps))} °C</div><div class="hint">${temps.length} nodo(s) con sensor</div></div>
    <div class="stat"><div class="lbl">Humedad del aire (promedio)</div><div class="num">${fmt(avg(hums))}%</div><div class="hint">${hums.length} nodo(s) con sensor</div></div>
    <div class="stat"><div class="lbl">Última lectura</div><div class="num small">${lastTs ? lastTs.toLocaleTimeString() : '--'}</div><div class="hint">${lastTs ? lastTs.toLocaleDateString() : 'Sin datos'}</div></div>`;

  const ordered = [...allData].reverse();
  upsertChart('soil', 'soilChart', ordered.map(time),
    NODE_IDS.map((id, i) => lineStyle(`Nodo ${id}`, ordered.map(r => r.node_id === id ? r.soil_moisture : null), LINE_COLORS[i])),
    { min: 0, max: 100, title: { display: true, text: 'Humedad suelo (%)' } });
}

// ---------- Página de nodo ----------
function renderNode(id) {
  const mine = allData.filter(r => r.node_id === id); // más reciente primero
  const hero = $('nodeHero');

  if (!mine.length) {
    hero.innerHTML = `<div class="hero n${id}"><div><strong>Nodo ${id}</strong><div class="empty">Aún no hay lecturas de este nodo.</div></div></div>`;
    $('envBlock').hidden = true;
    return;
  }

  const r = mine[0];
  const online = (Date.now() - new Date(r.created_at)) / 60000 < OFFLINE_MIN;
  const pct = Math.max(0, Math.min(100, r.soil_moisture));
  const soils = mine.map(x => x.soil_moisture);
  const hasEnv = mine.some(x => x.temperature !== null);

  hero.innerHTML = `
    <div class="hero n${id}">
      <div>
        <span class="badge">${online ? soilState(pct) : 'Sin conexión'}</span>
        <div class="big">${fmt(r.soil_moisture)}<small>%</small></div>
        <div class="cap">Humedad del suelo · Nodo ${id}</div>
        <div class="bar"><i style="width:${pct}%"></i></div>
        <div class="cap">Actualizado: ${time(r)}</div>
      </div>
      <div class="metrics">
        <div class="metric"><span>Lectura ADC</span><b>${r.soil_raw}</b></div>
        <div class="metric"><span>Temperatura</span><b>${r.temperature !== null ? fmt(r.temperature) + ' °C' : '--'}</b></div>
        <div class="metric"><span>Humedad aire</span><b>${r.air_humidity !== null ? fmt(r.air_humidity) + '%' : '--'}</b></div>
        <div class="metric"><span>Suelo promedio</span><b>${fmt(avg(soils))}%</b></div>
        <div class="metric"><span>Suelo mínimo</span><b>${fmt(Math.min(...soils))}%</b></div>
        <div class="metric"><span>Suelo máximo</span><b>${fmt(Math.max(...soils))}%</b></div>
      </div>
    </div>`;

  const ordered = [...mine].reverse();
  const labels = ordered.map(time);
  upsertChart('nodeSoil', 'nodeSoilChart', labels,
    [lineStyle(`Nodo ${id}`, ordered.map(x => x.soil_moisture), LINE_COLORS[id - 1])],
    { min: 0, max: 100, title: { display: true, text: 'Humedad suelo (%)' } });

  $('envBlock').hidden = !hasEnv;
  if (hasEnv) {
    upsertChart('nodeEnv', 'nodeEnvChart', labels, [
      lineStyle('Temperatura (°C)', ordered.map(x => x.temperature), '#e8a07a'),
      lineStyle('Humedad aire (%)', ordered.map(x => x.air_humidity), '#8fb8e8')
    ], {});
  }
}

// ---------- Rutas ----------
function route() {
  const p = currentPage();
  document.querySelectorAll('#nav a').forEach(a => a.classList.toggle('active', a.dataset.p === p));
  const isNode = p !== 'general';
  $('page-general').hidden = isNode;
  $('page-nodo').hidden = !isNode;

  if (isNode) {
    // al cambiar de nodo se recrean los gráficos de nodo
    ['nodeSoil', 'nodeEnv'].forEach(k => { if (charts[k]) { charts[k].destroy(); delete charts[k]; } });
    renderNode(Number(p.split('-')[1]));
  } else {
    renderGeneral();
  }
}

// ---------- Datos ----------
function setStatus(ok, msg) {
  $('dot').className = 'dot' + (ok ? '' : ' off');
  $('status').textContent = msg;
}

async function refreshDashboard() {
  const { data, error } = await db
    .from('lecturas_ambientales')
    .select('*')
    .order('created_at', { ascending: false })
    .limit(ROW_LIMIT);

  if (error) {
    console.error(error);
    setStatus(false, 'Error de conexión');
    return;
  }
  allData = data;
  setStatus(true, 'En vivo · actualiza cada ' + REFRESH_MS / 1000 + ' s');
  route();
}

// ---------- Inicio ----------
window.addEventListener('hashchange', route);
route();
refreshDashboard();
setInterval(refreshDashboard, REFRESH_MS);