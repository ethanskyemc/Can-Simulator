const assert = require('node:assert/strict');
const fs = require('node:fs');
const http = require('node:http');
const path = require('node:path');
const os = require('node:os');
const { chromium } = require('playwright-core');
const { WebSocketServer } = require('ws');
const data = path.resolve(__dirname, '../data');
const fixture = {
  ignition: 0, gear: 0, rpm: 0, speed_kmh: 0, throttle_pct: 0, accelerator_pct: 0,
  engine_load_pct: 0, coolant_c: 22, oil_temp_c: 22, oil_pressure_kpa: 0, fuel_pct: 70,
  battery_v: 12.6, steering_deg: 0, light_switch: 0, parking_lights: false, low_beam: false,
  high_beam: false, fog_lights: false, left_turn: false, right_turn: false, hazards: false,
  brake_lights: false, reverse_lights: false, parking_brake: false, driver_door: false,
  mil: false, abs_warning: false, traction_warning: false
};
const can = { armed: false, monitor_dropped: 0, channels: [1, 2].map(channel => ({
  channel, state: 'listen', bitrate: channel === 1 ? 500000 : 125000, enabled: true,
  tx: 0, rx: 0, tx_error_counter: 0, rx_error_counter: 0, tx_failed: 0, tx_busy: 0,
  rx_overflows: 0, deadlines_missed: 0, bus_off_events: 0
})) };
function arm(armed) {
  can.armed = armed;
  for (const chan of can.channels) chan.state = chan.enabled ? (armed ? 'active' : 'listen') : 'off';
}
const diag = {
  vin: 'VLABENCH9S0000001', channel: 1, faults: 0, mil: false,
  padding: { enabled: true, byte: 0 },
  readiness: { continuous_complete: 0, other_complete: 0 },
  ecus: ['ECM', 'TCM'].map((name, i) => ({
    name, request_id: 0x7e0 + i, response_id: 0x7e8 + i, link: 'online',
    online: true, dtcs: [], freeze_frame: null
  })),
  pids: [[0x0c, 0x2e, 0xe0]]
};
const effective = () => ({ ...fixture, coolant_c: diag.faults & 2 ? -40 : fixture.coolant_c });
function diagnosticCommand(command) {
  const ecu = diag.ecus.find(item => item.name === command.ecu);
  if (command.action === 'add') {
    ecu.dtcs.push({ code: command.code, flags: command.flags });
    if (command.flags & 1 && !ecu.freeze_frame) ecu.freeze_frame = { ...effective(), code: command.code };
  } else if (command.action === 'clear') {
    ecu.dtcs = ecu.dtcs.filter(item => item.flags & 4);
    ecu.freeze_frame = null;
  } else if (command.action === 'link') {
    ecu.link = command.mode;
    ecu.online = command.mode !== 'offline';
  } else if (command.action === 'readiness') {
    diag.readiness = { continuous_complete: command.continuous, other_complete: command.other };
  } else if (command.action === 'fault') {
    diag.faults = command.enabled ? diag.faults | (1 << command.index) : diag.faults & ~(1 << command.index);
  } else if (command.action === 'options') {
    diag.vin = command.vin;
    diag.padding = { enabled: command.padded, byte: command.pad_byte };
  }
}
const diagnosticStatus = () => ({ ...diag, armed: can.armed });
const server = http.createServer(async (request, response) => {
  if (request.method === 'GET' && request.url.startsWith('/api/v1/diagnostics')) {
    response.setHeader('Content-Type', 'application/json');
    response.end(JSON.stringify(request.url.endsWith('/log')
      ? [[250000, 'ECM', 'response', 0x7e8, [4, 0x41, 0x0c, 0x2e, 0xe0]]]
      : diagnosticStatus()));
    return;
  }
  if (request.method === 'POST') {
    let text = '';
    for await (const chunk of request) text += chunk;
    const json = JSON.parse(text);
    if (request.url.endsWith('/diagnostics')) {
      diagnosticCommand(json);
      response.setHeader('Content-Type', 'application/json');
      response.end(JSON.stringify(diagnosticStatus()));
      return;
    }
    if (request.url.endsWith('/config')) {
      json.channels.forEach((cfg, i) => Object.assign(can.channels[i], cfg));
      arm(false);
    } else if (request.url.endsWith('/stop')) arm(false);
    response.setHeader('Content-Type', 'application/json');
    response.end(JSON.stringify(can));
    return;
  }
  const url = request.url === '/' ? '/index.html' : request.url;
  const file = path.join(data, url);
  if (!fs.existsSync(file)) return response.writeHead(404).end();
  response.setHeader('Content-Type', ({
    '.html': 'text/html', '.js': 'application/javascript', '.css': 'text/css',
    '.svg': 'image/svg+xml', '.png': 'image/png', '.webp': 'image/webp'
  })[path.extname(file)] || 'text/plain');
  fs.createReadStream(file).pipe(response);
});
const ws = new WebSocketServer({ server, path: '/api/v1/ws' });
ws.on('connection', client => {
  client.on('message', text => {
    const cmd = JSON.parse(text);
    if (cmd.type === 'state.patch') Object.assign(fixture, cmd.state);
    if (cmd.type === 'can.start') arm(true);
    if (cmd.type === 'can.stop') arm(false);
    client.send(JSON.stringify({ type: 'ack', id: cmd.id, state: effective(), manual: fixture, can }));
  });
});
let tick = 0;
const stream = setInterval(() => {
  const frames = [];
  if (can.armed) {
    frames.push([++tick * 100000, 1, 256, 1, 8, 'E02E320000000041']);
    frames.push([tick * 100000, 2, 512, 1, 8, '0000000000000000']);
    for (const ch of can.channels) ch.tx++;
  }
  for (const client of ws.clients) client.send(JSON.stringify({ type: 'update', state: effective(), manual: fixture, can, frames }));
}, 100);
(async () => {
  await new Promise(resolve => server.listen(0, '127.0.0.1', resolve));
  const browser = await chromium.launch({
    executablePath: process.env.VEHICLELAB_CHROME,
    headless: true
  });
  try {
    const page = await browser.newPage({ viewport: { width: 1440, height: 1050 } });
    const errors = [];
    page.on('pageerror', error => errors.push(error));
    page.on('response', response => {
      if (response.url().includes('/icons/') && !response.ok()) errors.push(response.url());
    });
    await page.goto(`http://127.0.0.1:${server.address().port}/`);
    await page.getByText('Device connected').waitFor();
    assert.equal(await page.locator('#armed').textContent(), 'Transmission disarmed');
    assert.equal(await page.locator('.gauges canvas:visible').count(), 5);
    const ordering = await page.locator('.gauges .dial').evaluateAll(dials =>
      dials.map(dial => dial.getBoundingClientRect().left)
    );
    assert.deepEqual(ordering, [...ordering].sort((a, b) => a - b));
    for (const [id, value] of Object.entries({rpm: 3000, speed_kmh: 100, coolant_c: 90, fuel_pct: 50, throttle_pct: 25})) {
      await page.locator('#' + id).fill(String(value));
      await page.locator('#' + id).press('Tab');
      await new Promise(resolve => setTimeout(resolve, 30));
      assert.equal(fixture[id], value);
    }
    await page.locator('[data-ignition="2"]').click();
    await page.locator('#gear').selectOption('3');
    await page.locator('#high_beam').check();
    await page.waitForFunction(() => document.querySelector('#lamp-high_beam').dataset.lit === 'true');
    await page.locator('#units').selectOption('us');
    await page.waitForFunction(() => document.querySelector('#speed-unit').textContent === 'mph');
    assert.equal(await page.locator('#read-speed').textContent(), '62.14');
    await page.locator('#speed_kmh').fill('65');
    await page.locator('#speed_kmh').press('Tab');
    await page.waitForFunction(() => document.querySelector('#read-speed').textContent === '65');
    assert.ok(Math.abs(fixture.speed_kmh - 104.60736) < 0.0001);
    await page.locator('#start').click();
    await page.getByText('Transmission armed', { exact: true }).waitFor();
    await page.getByRole('cell', { name: '100', exact: true }).first().waitFor();
    await page.locator('#monitor-channel').selectOption('2');
    assert.equal(await page.getByRole('cell', { name: '100', exact: true }).count(), 0);
    await page.getByRole('cell', { name: '200', exact: true }).first().waitFor();
    await page.locator('#pause').click();
    const paused = await page.locator('#frames').innerText();
    await new Promise(resolve => setTimeout(resolve, 300));
    assert.equal(await page.locator('#frames').innerText(), paused);
    await page.locator('#pause').click();
    await page.locator('#monitor-channel').selectOption('0');
    if (process.env.VEHICLELAB_SCREENSHOTS) {
      await page.screenshot({ path: path.join(os.tmpdir(), 'vehiclelab-desktop.png'), fullPage: true });
    }
    await page.locator('#stop').click();
    await page.getByText('Transmission disarmed', { exact: true }).waitFor();
    await page.locator('#diagnostics').scrollIntoViewIfNeeded();
    await page.locator('#diag-vin').waitFor();
    await page.waitForFunction(() => document.querySelector('#diag-vin').value === 'VLABENCH9S0000001');
    await page.locator('#diag-code').fill('P0300');
    await page.getByRole('button', { name: 'Add DTC' }).click();
    await page.getByText('P0300 · Stored', { exact: true }).waitFor();
    await page.getByText('Freeze frame', { exact: true }).click();
    await page.locator('#diag-freeze').getByText('P0300', { exact: true }).waitFor();
    await page.locator('#diag-code').fill('P0118');
    await page.locator('#diag-dtc-type').selectOption('4');
    await page.getByRole('button', { name: 'Add DTC' }).click();
    await page.getByText('P0118 · Permanent', { exact: true }).waitFor();
    await page.getByRole('button', { name: 'Clear stored and pending' }).click();
    await page.getByText('P0300 · Stored', { exact: true }).waitFor({ state: 'detached' });
    await page.getByText('P0118 · Permanent', { exact: true }).waitFor();
    await page.locator('#diag-ecu').selectOption('TCM');
    await page.locator('#diag-link').selectOption('offline');
    await page.waitForFunction(() => !document.querySelector('#diag-controls').disabled);
    assert.equal(diag.ecus[1].link, 'offline');
    await page.locator('#ready-3').check();
    await page.waitForFunction(() => !document.querySelector('#diag-controls').disabled);
    assert.equal(diag.readiness.other_complete, 1);
    await page.getByText('Fault injection', { exact: true }).click();
    await page.locator('#fault-1').check();
    await page.waitForFunction(() => document.querySelector('#read-coolant').textContent === '-40');
    assert.equal(await page.locator('#coolant_c').inputValue(), '194');
    await page.locator('#fault-1').uncheck();
    await page.waitForFunction(() => document.querySelector('#read-coolant').textContent === '194');
    await page.locator('#diag-pad').fill('AA');
    await page.locator('#diag-save').click();
    await page.waitForFunction(() => !document.querySelector('#diag-controls').disabled);
    assert.equal(diag.padding.byte, 0xaa);
    await page.getByText('Diagnostic CAN log', { exact: true }).click();
    await page.getByRole('cell', { name: '04 41 0C 2E E0', exact: true }).waitFor();
    await page.locator('#channel-rate-2').selectOption('250000');
    await page.getByRole('button', { name: 'Save CAN settings' }).click();
    await page.getByText('CAN settings saved.', { exact: true }).waitFor();
    assert.equal(can.channels[1].bitrate, 250000);
    await page.setViewportSize({ width: 390, height: 844 });
    const dimensions = await page.evaluate(() => [document.documentElement.scrollWidth, innerWidth]);
    assert.deepEqual(dimensions, [390, 390]);
    assert.equal(await page.locator('.gauges canvas:visible').count(), 5);
    assert.ok(await page.locator('.dial-tach').evaluate(
      dial => dial.getBoundingClientRect().top < document.querySelector('.dial-oil-temp').getBoundingClientRect().top
    ));
    if (process.env.VEHICLELAB_SCREENSHOTS) {
      await page.screenshot({ path: path.join(os.tmpdir(), 'vehiclelab-mobile.png'), fullPage: true });
    }
    for (const client of ws.clients) client.terminate();
    await page.getByText('Device disconnected', { exact: true }).waitFor();
    await page.getByText('Device connected', { exact: true }).waitFor();
    assert.deepEqual(errors, []);
    console.log('Browser mock passed: five gauges, icons, manual and effective state, diagnostics, CAN monitor, mobile, reconnect');
  } finally {
    await browser.close();
  }
})().catch(error => {
  console.error(error);
  process.exitCode = 1;
}).finally(() => {
  clearInterval(stream);
  for (const client of ws.clients) client.terminate();
  ws.close();
  server.close();
});
