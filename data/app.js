'use strict';

const byId = id => document.getElementById(id);
const control = {
  rpm: ['Engine speed', 0, 12000, 0.25, 'rpm'],
  speed_kmh: ['Road speed', 0, 255, 'any', 'km/h'],
  throttle_pct: ['Throttle', 0, 100, 0.1, '%'],
  accelerator_pct: ['Accelerator', 0, 100, 0.1, '%'],
  engine_load_pct: ['Engine load', 0, 100, 0.1, '%'],
  coolant_c: ['Coolant', -40, 215, 'any', '°C'],
  fuel_pct: ['Fuel', 0, 100, 0.1, '%'],
  oil_temp_c: ['Oil temperature', -40, 215, 'any', '°C'],
  oil_pressure_kpa: ['Oil pressure', 0, 1200, 'any', 'kPa'],
  battery_v: ['Battery voltage', 0, 24, 0.01, 'V'],
  steering_deg: ['Steering angle', -720, 720, 0.1, '°']
};
const switches = {
  parking_lights: 'Parking', low_beam: 'Low beam', high_beam: 'High beam',
  fog_lights: 'Fog', left_turn: 'Left turn', right_turn: 'Right turn', hazards: 'Hazards',
  brake_lights: 'Brake lights', reverse_lights: 'Reverse lights', driver_door: 'Driver door',
  parking_brake: 'Park brake', mil: 'Check engine', abs_warning: 'ABS', traction_warning: 'Traction'
};
const indicatorIcons = {
  parking_lights: ['parking.svg', 'green'], low_beam: ['low-beam.webp', 'green'],
  high_beam: ['high-beam.svg', 'blue'], fog_lights: ['fog.webp', 'green'],
  left_turn: ['turn-left.svg', 'green'], right_turn: ['turn-right.svg', 'green'],
  mil: ['check-engine.png', 'amber'], traction_warning: ['traction.svg', 'amber']
};
const gears = ['Park', 'Reverse', 'Neutral', 'Drive', '1st', '2nd', '3rd', '4th', '5th', '6th'];
const ignition = ['Off', 'ACC', 'Run', 'Start'];
const rates = [33333, 50000, 83333, 100000, 125000, 250000, 500000, 1000000];
const rateLabel = rate => rate === 1000000 ? '1 Mbit/s' : `${rate / 1000} kbit/s`;
const pending = new Map();
const frames = [];
let socket;
let lastMessage = 0;
let state;
let manualState;
let can;
let manualPaused = false;
let commandId = 0;
let settingsDirty = false;
let settingsKey = '';

function node(tag, value) {
  const element = document.createElement(tag);
  if (value !== undefined) element.textContent = value;
  return element;
}

function optionList(select, values) {
  values.forEach(([value, text]) => {
    const option = node('option', text);
    option.value = value;
    select.append(option);
  });
}

function bootControls() {
  const gear = node('select');
  gear.id = 'gear';
  gear.dataset.state = 'gear';
  optionList(gear, gears.map((label, i) => [i, label]));
  makeControl('Transmission', gear);
  Object.entries(control).forEach(([key, spec]) => {
    const input = node('input');
    input.id = key;
    input.type = 'number';
    input.dataset.state = key;
    input.step = spec[3];
    makeControl(spec[0], input);
  });
  Object.entries(switches).forEach(([key, label]) => {
    const wrapper = node('label');
    const input = node('input');
    input.type = 'checkbox';
    input.id = key;
    input.dataset.state = key;
    wrapper.append(input, label);
    byId('toggles').append(wrapper);
    const badge = node('span');
    badge.className = 'telltale';
    badge.id = `lamp-${key}`;
    badge.dataset.lit = 'false';
    badge.title = `${label}: off`;
    badge.setAttribute('role', 'img');
    const icon = indicatorIcons[key];
    if (icon) {
      const symbol = node('span');
      symbol.className = 'instrument-icon';
      symbol.setAttribute('aria-hidden', 'true');
      symbol.style.setProperty('--icon', `url("/icons/${icon[0]}")`);
      badge.dataset.tone = icon[1];
      badge.append(symbol);
    }
    badge.append(node('span', label));
    byId('telltales').append(badge);
  });
  for (let i = 1; i <= 2; i += 1) {
    const strip = node('div');
    strip.className = 'channel';
    const title = node('h3', `CAN ${i} ${i === 1 ? 'Powertrain' : 'Body'}`);
    const info = node('p', 'Waiting for channel status.');
    info.id = `channel-info-${i}`;
    const errors = node('p');
    errors.id = `channel-errors-${i}`;
    strip.append(title, info, errors);
    byId('channels').append(strip);

    const row = node('div');
    row.className = 'channel-edit';
    const label = node('label');
    label.className = 'channel-switch';
    const enabled = node('input');
    enabled.type = 'checkbox';
    enabled.id = `channel-enabled-${i}`;
    label.append(enabled, `Enable CAN ${i}`);
    const select = node('select');
    select.id = `channel-rate-${i}`;
    select.setAttribute('aria-label', `CAN ${i} bitrate`);
    optionList(select, rates.map(rate => [rate, rateLabel(rate)]));
    row.append(label, select);
    byId('channel-controls').append(row);
  }
}

function makeControl(text, input) {
  const label = node('label');
  label.className = 'control';
  const caption = node('span', text);
  caption.id = `caption-${input.id}`;
  label.append(caption, input);
  byId('powertrain').append(label);
}

function showNotice(message, error = false) {
  const notice = byId('notice');
  notice.textContent = message;
  notice.hidden = !message;
  notice.dataset.error = error;
}

function isUs() { return byId('units').value === 'us'; }
const conversion = {
  speed_kmh: { to: v => v / 1.609344, from: v => v * 1.609344, unit: 'mph' },
  coolant_c: { to: v => v * 1.8 + 32, from: v => (v - 32) / 1.8, unit: '°F' },
  oil_temp_c: { to: v => v * 1.8 + 32, from: v => (v - 32) / 1.8, unit: '°F' },
  oil_pressure_kpa: { to: v => v / 6.894757, from: v => v * 6.894757, unit: 'psi' }
};
const display = (key, value) => isUs() && conversion[key] ? conversion[key].to(value) : value;
const formatter = new Intl.NumberFormat(undefined, { maximumFractionDigits: 2 });
const wholeNumber = new Intl.NumberFormat(undefined, { maximumFractionDigits: 0 });

const dialCache = new WeakMap();

function drawDial(id, scales) {
  const canvas = byId(id);
  const ratio = Math.min(3, window.devicePixelRatio || 1);
  const size = Math.round(240 * ratio);
  const signature = JSON.stringify([size, scales]);
  if (dialCache.get(canvas) === signature) return;
  const ctx = canvas.getContext('2d');
  if (!ctx) return;
  dialCache.set(canvas, signature);
  if (canvas.width !== size || canvas.height !== size) {
    canvas.width = size;
    canvas.height = size;
  }
  ctx.setTransform(size / 240, 0, 0, size / 240, 0, 0);
  ctx.clearRect(0, 0, 240, 240);
  scales.forEach(scale => drawScale(ctx, scale));
}

function drawScale(ctx, {
  value, min = 0, max, divisions = 6, x = 120, y = 113, radius = 99,
  start = 145, sweep = 250, labelFactor = 1, compact = false
}) {
  const steps = divisions * (compact ? 3 : 4);
  const angleAt = fraction => (start + fraction * sweep) * Math.PI / 180;
  const point = (angle, r) => [x + Math.cos(angle) * r, y + Math.sin(angle) * r];
  const ray = (angle, inner, outer, color, width) => {
    ctx.lineWidth = width;
    ctx.strokeStyle = color;
    ctx.beginPath();
    ctx.moveTo(...point(angle, inner));
    ctx.lineTo(...point(angle, outer));
    ctx.stroke();
  };

  ctx.font = `700 ${compact ? 12 : 17}px system-ui, sans-serif`;
  ctx.textAlign = 'center';
  ctx.textBaseline = 'middle';
  for (let tick = 0; tick <= steps; tick += 1) {
    const major = tick % (steps / divisions) === 0;
    const fraction = tick / steps;
    const angle = angleAt(fraction);
    ray(angle, radius - (major ? 10 : 5), radius, major ? '#efe9f0' : '#878396', major ? 2 : 1);
    if (major) {
      ctx.fillStyle = '#e7dfea';
      ctx.fillText(Math.round((min + fraction * (max - min)) * labelFactor),
        ...point(angle, radius - (compact ? 20 : 25)));
    }
  }
  if (!Number.isFinite(value)) return;

  const angle = angleAt(Math.max(0, Math.min(1, (value - min) / (max - min))));
  ray(angle, compact ? -8 : -14, radius - 12, '#ff6659', compact ? 2.5 : 3.5);
  ctx.beginPath();
  ctx.fillStyle = '#211e29';
  ctx.strokeStyle = '#8c8298';
  ctx.lineWidth = 1.5;
  ctx.arc(x, y, compact ? 4 : 7, 0, 2 * Math.PI);
  ctx.fill();
  ctx.stroke();
}

function drawCluster(us) {
  const temperature = us ? { min: -40, max: 440, divisions: 4 } : { min: -50, max: 250, divisions: 6 };
  const compact = { x: 68, radius: 45, start: 185, sweep: 170, compact: true };
  const value = key => state ? display(key, state[key]) : undefined;
  drawDial('oil-temp-dial', [{ ...temperature, value: value('oil_temp_c') }]);
  drawDial('speed-dial', [{ value: value('speed_kmh'), max: us ? 160 : 300, divisions: us ? 4 : 6 }]);
  drawDial('rpm-dial', [{ value: value('rpm'), max: 12000, labelFactor: 0.001 }]);
  drawDial('combination-dial', [
    { ...temperature, ...compact, y: 100, divisions: 2, value: value('coolant_c') },
    { ...compact, y: 177, divisions: 2, max: 100, value: value('fuel_pct') }
  ]);
  drawDial('oil-pressure-dial', [{ value: value('oil_pressure_kpa'), max: us ? 180 : 1200 }]);
}

function renderState() {
  const us = isUs();
  byId('speed-unit').textContent = us ? 'mph' : 'km/h';
  byId('pressure-unit').textContent = us ? 'psi' : 'kPa';
  document.querySelectorAll('[data-unit="temperature"]').forEach(el => {
    el.textContent = us ? '°F' : '°C';
  });
  const readings = {
    rpm: 'rpm', speed: 'speed_kmh', fuel: 'fuel_pct', coolant: 'coolant_c',
    'oil-temp': 'oil_temp_c', 'oil-pressure': 'oil_pressure_kpa', battery: 'battery_v',
    load: 'engine_load_pct', accelerator: 'accelerator_pct'
  };
  Object.entries(readings).forEach(([label, key]) => {
    const format = key === 'rpm' ? wholeNumber : formatter;
    byId(`read-${label}`).textContent = state ? format.format(display(key, state[key])) : '—';
  });
  drawCluster(us);
  byId('read-gear').textContent = state ? ['P', 'R', 'N', 'D', '1', '2', '3', '4', '5', '6'][state.gear] : '—';
  byId('read-ignition').textContent = state ? ignition[state.ignition] : '—';
  document.querySelectorAll('[data-ignition]').forEach(button => {
    button.setAttribute('aria-pressed', String(state?.ignition === Number(button.dataset.ignition)));
  });
  Object.entries(control).forEach(([key, spec]) => {
    const input = byId(key);
    byId(`caption-${key}`).textContent = `${spec[0]} (${us && conversion[key] ? conversion[key].unit : spec[4]})`;
    input.min = display(key, spec[1]);
    input.max = display(key, spec[2]);
    input.step = us && conversion[key] ? 'any' : spec[3];
    if (manualState && document.activeElement !== input && !fieldPending(key)) {
      const value = display(key, manualState[key]);
      input.value = Number(value.toFixed(2));
    }
  });
  for (const [key, label] of Object.entries(switches)) {
    const lamp = byId(`lamp-${key}`);
    const lit = Boolean(state?.[key]);
    lamp.dataset.lit = lit;
    lamp.title = `${label}: ${state ? (lit ? 'on' : 'off') : 'unavailable'}`;
    lamp.setAttribute('aria-label', lamp.title);
  }
  if (!manualState) return;
  for (const key of ['gear', 'light_switch']) {
    const input = byId(key);
    if (!fieldPending(key)) input.value = manualState[key];
  }
  for (const key of Object.keys(switches)) {
    if (!fieldPending(key)) byId(key).checked = manualState[key];
  }
}

function fieldPending(key) {
  for (const item of pending.values()) if (item.field === key) return true;
  return false;
}

function setConnected(online) {
  byId('connection').textContent = online ? 'Device connected' : 'Device disconnected';
  byId('connection').dataset.connected = online;
  renderCan(online);
}

function renderCan(online) {
  const armed = byId('armed');
  armed.dataset.active = online && !!can?.armed;
  armed.textContent = !online || !can ? 'Transmission status unknown' :
    can.armed ? 'Transmission armed' : 'Transmission disarmed';
  byId('manual').disabled = !online || !state;
  byId('start').disabled = !online || !can || can.armed || !can.channels.some(channel => channel.enabled);
  byId('net-settings').disabled = !online || !can || can.armed;
  if (!online || !can) return;
  const key = can.channels.map(c => `${c.enabled}:${c.bitrate}`).join('/');
  if (!settingsDirty && key !== settingsKey) {
    can.channels.forEach(channel => {
      byId(`channel-enabled-${channel.channel}`).checked = channel.enabled;
      byId(`channel-rate-${channel.channel}`).value = channel.bitrate;
    });
    settingsKey = key;
  }
  can.channels.forEach(channel => {
    const mode = node('strong', channel.state);
    mode.dataset.state = channel.state;
    byId(`channel-info-${channel.channel}`).replaceChildren(
      mode, ` · ${rateLabel(channel.bitrate)} · TX ${channel.tx} · RX ${channel.rx}`
    );
    byId(`channel-errors-${channel.channel}`).textContent =
      `TEC ${channel.tx_error_counter} · REC ${channel.rx_error_counter} · TX failed ${channel.tx_failed} · TX busy ${channel.tx_busy} · RX overflow ${channel.rx_overflows} · Missed ${channel.deadlines_missed} · Bus-off ${channel.bus_off_events}`;
  });
  byId('monitor-drops').textContent = `Monitor drops ${can.monitor_dropped}`;
}

function renderFrames() {
  const filter = Number(byId('monitor-channel').value);
  const body = byId('frames');
  const rows = document.createDocumentFragment();
  for (const [time, channel, id, flags, dlc, bytes] of frames) {
    if (filter && filter !== channel) continue;
    const row = node('tr');
    const extended = Boolean(flags & 2);
    const values = [
      (time / 1e6).toFixed(3), `CAN ${channel}`, flags & 1 ? 'TX' : 'RX',
      id.toString(16).toUpperCase().padStart(extended ? 8 : 3, '0'),
      extended ? 'Extended' : 'Standard', dlc, flags & 4 ? 'RTR' : bytes.match(/../g)?.join(' ') || '—'
    ];
    values.forEach(value => row.append(node('td', value)));
    rows.append(row);
    if (rows.childElementCount >= 80) break;
  }
  if (!rows.childElementCount) {
    const row = node('tr');
    const cell = node('td', 'No frames for this view.');
    cell.colSpan = 7;
    row.append(cell);
    rows.append(row);
  }
  body.replaceChildren(rows);
}

function connect() {
  socket = new WebSocket(`ws://${location.host}/api/v1/ws`);
  lastMessage = performance.now();
  socket.addEventListener('message', event => {
    let message;
    try { message = JSON.parse(event.data); } catch { return; }
    lastMessage = performance.now();
    if (message.type === 'ack') {
      const request = pending.get(message.id);
      if (request) clearTimeout(request.timer);
      pending.delete(message.id);
      if (message.error) showNotice(message.error, true);
      else if (request?.kind !== 'state.patch') {
        showNotice(message.can?.armed ? 'Simulation started.' : 'Transmission stopped.');
      }
    }
    if (message.state) {
      state = message.state;
      manualState = message.manual || state;
    }
    if (message.can) can = message.can;
    setConnected(true);
    renderState();
    if (!manualPaused && message.frames?.length) {
      frames.unshift(...message.frames.slice().reverse());
      frames.length = Math.min(frames.length, 160);
      renderFrames();
    }
  });
  socket.addEventListener('close', () => {
    let stopPending = false;
    for (const request of pending.values()) {
      clearTimeout(request.timer);
      if (request.kind === 'can.stop') stopPending = true;
    }
    if (pending.size) showNotice('Connection lost before the device confirmed a command.', true);
    pending.clear();
    state = undefined;
    manualState = undefined;
    can = undefined;
    setConnected(false);
    renderState();
    if (stopPending) stopViaRest();
    window.setTimeout(connect, 1500);
  });
  socket.addEventListener('error', () => socket.close());
}

function send(type, fields = {}, field) {
  if (socket?.readyState !== WebSocket.OPEN) {
    showNotice('Reconnect to VehicleLab to send commands.', true);
    return;
  }
  const id = ++commandId;
  const timer = window.setTimeout(() => {
    pending.delete(id);
    showNotice('The device did not confirm the command.', true);
    if (type === 'can.stop') stopViaRest();
  }, 2000);
  pending.set(id, { timer, field, kind: type });
  socket.send(JSON.stringify({ type, id, ...fields }));
}

async function post(path, body) {
  const response = await fetch(`/api/v1/${path}`, {
    method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(body)
  });
  const result = await response.json();
  if (!response.ok) throw new Error(result.error || 'VehicleLab request failed.');
  return result;
}

async function stopViaRest() {
  try {
    can = await post('can/stop', {});
    renderCan(socket?.readyState === WebSocket.OPEN);
    showNotice('Transmission stopped.');
  } catch (error) {
    showNotice(`Stop unconfirmed. ${error.message}`, true);
  }
}

bootControls();
try { byId('units').value = localStorage.getItem('vehiclelab-units') === 'us' ? 'us' : 'metric'; } catch {}
renderState();
connect();
window.setInterval(() => {
  if (socket && socket.readyState <= WebSocket.OPEN && performance.now() - lastMessage > 4000) {
    socket.close();
  }
}, 1000);

byId('manual').addEventListener('change', event => {
  const input = event.target;
  const key = input.dataset.state;
  if (!key) return;
  if (!input.checkValidity() || (input.type === 'number' && input.value === '')) {
    showNotice(`Enter a valid value for ${control[key]?.[0] || key}.`, true);
    input.reportValidity();
    return;
  }
  let value = input.type === 'checkbox' ? input.checked : Number(input.value);
  if (isUs() && conversion[key]) {
    const spec = control[key];
    value = Math.min(spec[2], Math.max(spec[1], conversion[key].from(value)));
  }
  showNotice('');
  send('state.patch', { state: { [key]: value } }, key);
});
byId('ignition').addEventListener('click', event => {
  if (event.target.dataset.ignition !== undefined) {
    send('state.patch', { state: { ignition: Number(event.target.dataset.ignition) } }, 'ignition');
  }
});
byId('start').addEventListener('click', () => send('can.start'));
byId('stop').addEventListener('click', () => {
  if (socket?.readyState === WebSocket.OPEN) send('can.stop');
  else stopViaRest();
});
byId('units').addEventListener('change', event => {
  try { localStorage.setItem('vehiclelab-units', event.target.value); } catch {}
  renderState();
});
byId('settings-form').addEventListener('change', () => { settingsDirty = true; });
byId('settings-form').addEventListener('submit', async event => {
  event.preventDefault();
  const channels = [1, 2].map(i => ({
    enabled: byId(`channel-enabled-${i}`).checked,
    bitrate: Number(byId(`channel-rate-${i}`).value)
  }));
  try {
    await post('config', { channels });
    settingsDirty = false;
    showNotice('CAN settings saved.');
  } catch (error) {
    showNotice(error.message, true);
  }
});
byId('pause').addEventListener('click', event => {
  manualPaused = !manualPaused;
  event.target.setAttribute('aria-pressed', String(manualPaused));
  event.target.textContent = manualPaused ? 'Resume display' : 'Pause display';
});
byId('clear').addEventListener('click', () => { frames.length = 0; renderFrames(); });
byId('monitor-channel').addEventListener('change', renderFrames);
