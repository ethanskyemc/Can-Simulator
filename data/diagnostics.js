'use strict';

(() => {
  const faults = [
    'P0300 Misfire', 'P0118 Coolant circuit high', 'P0128 Slow warmup', 'P0562 Low voltage',
    'P0171 Lean condition', 'P0420 Catalyst efficiency', 'U0100 ECM dropout', 'U0101 TCM dropout',
    'Missing engine message', 'Delayed engine message', 'Frozen broadcast RPM',
    'Invalid application checksum', 'Incorrect rolling counter', 'Engine message jitter'
  ];
  const monitors = [
    ['Misfire', 'continuous', 1], ['Fuel system', 'continuous', 2], ['Components', 'continuous', 4],
    ['Catalyst', 'other', 1], ['Oxygen sensor', 'other', 32]
  ];
  const pidNames = {
    0x04: 'Engine load', 0x05: 'Coolant', 0x0c: 'Engine speed', 0x0d: 'Road speed',
    0x11: 'Throttle', 0x2f: 'Fuel level', 0x42: 'Module voltage', 0x49: 'Accelerator',
    0x5c: 'Oil temperature'
  };
  const freezeLabels = {
    code: 'Trigger DTC', rpm: 'Engine speed (rpm)', speed_kmh: 'Road speed (km/h)',
    coolant_c: 'Coolant (°C)', fuel_pct: 'Fuel (%)', throttle_pct: 'Throttle (%)',
    oil_temp_c: 'Oil temp (°C)', battery_v: 'Battery (V)'
  };
  const addToggle = (parent, text, id) => {
    const label = node('label');
    const input = node('input');
    input.type = 'checkbox';
    input.id = id;
    label.append(input, text);
    byId(parent).append(label);
    return input;
  };
  const faultInputs = faults.map((label, i) => addToggle('diag-faults', label, `fault-${i}`));
  const readinessInputs = monitors.map(([label], i) => addToggle('diag-readiness', label, `ready-${i}`));
  const hex = (value, width = 2) => value.toString(16).toUpperCase().padStart(width, '0');
  const ecuName = () => byId('diag-ecu').value;
  const logPanel = byId('diag-log-panel');
  let data;
  let visible = false;
  let loading = false;
  let applying = false;
  let revision = 0;
  let optionsDirty = false;
  let dtcKey;
  let pidKey;
  let logKey;

  function diagNotice(message, error = false) {
    const status = byId('diag-status');
    status.textContent = message;
    status.dataset.error = error;
  }

  function pairs(id, items) {
    const rows = items.map(([label, value]) => {
      const row = node('div');
      row.append(node('dt', label), node('dd', value));
      return row;
    });
    byId(id).replaceChildren(...rows);
  }

  function renderMemory(ecu) {
    const key = JSON.stringify([ecu.name, ecu.dtcs, ecu.freeze_frame]);
    if (dtcKey === key) return;
    dtcKey = key;
    const rows = ecu.dtcs.map(item => {
      const flags = ['Stored', 'Pending', 'Permanent'].filter((_, index) => item.flags & (1 << index));
      const row = node('li');
      const label = node('span', `${item.code} · ${flags.join(', ')}`);
      const remove = node('button', 'Remove');
      remove.type = 'button';
      remove.setAttribute('aria-label', `Remove ${item.code}`);
      remove.addEventListener('click', () => apply({ action: 'remove', ecu: ecu.name, code: item.code }));
      row.append(label, remove);
      return row;
    });
    if (!rows.length) rows.push(node('li', 'No trouble codes.'));
    byId('diag-dtcs').replaceChildren(...rows);
    const frame = ecu.freeze_frame;
    pairs('diag-freeze', frame ? Object.entries(freezeLabels).map(([field, label]) => [
      label, typeof frame[field] === 'number' ? formatter.format(frame[field]) : frame[field]
    ]) : [['Status', 'No freeze frame']]);
  }

  function render() {
    byId('diag-controls').disabled = !data || applying;
    if (!data) return;
    const ecu = data.ecus.find(item => item.name === ecuName());
    byId('diag-address').textContent = `CAN ${data.channel} · ${ecu.name} ${hex(ecu.request_id, 3)} → ${hex(ecu.response_id, 3)}`;
    byId('diag-link').value = ecu.link;
    for (const id of ['diag-save', 'diag-vin', 'diag-padded', 'diag-pad']) byId(id).disabled = data.armed;
    byId('diag-options-hint').hidden = !data.armed;
    if (!optionsDirty) {
      byId('diag-vin').value = data.vin;
      byId('diag-padded').checked = data.padding.enabled;
      byId('diag-pad').value = hex(data.padding.byte);
    }
    readinessInputs.forEach((input, i) => {
      const [, group, mask] = monitors[i];
      input.checked = Boolean(data.readiness[`${group}_complete`] & mask);
    });
    faultInputs.forEach((input, i) => { input.checked = Boolean(data.faults & (1 << i)); });
    const currentPidKey = JSON.stringify(data.pids);
    if (pidKey !== currentPidKey) {
      pidKey = currentPidKey;
      pairs('diag-pids', data.pids.map(([pid, ...bytes]) => [
        `${hex(pid)} ${pidNames[pid]}`, bytes.map(byte => hex(byte)).join(' ')
      ]));
    }
    renderMemory(ecu);
  }

  async function get(path) {
    const response = await fetch(`/api/v1/diagnostics${path}`, { cache: 'no-store' });
    if (!response.ok) throw new Error('Diagnostic data unavailable.');
    return response.json();
  }

  async function refresh() {
    if (loading || applying) return;
    if (byId('connection').dataset.connected !== 'true') {
      if (data) {
        data = undefined;
        render();
        diagNotice('Reconnecting to the device.');
      }
      return;
    }
    if (!visible) return;
    const started = revision;
    loading = true;
    try {
      const latest = await get('');
      if (started !== revision) return;
      data = latest;
      const ecu = data.ecus.find(item => item.name === ecuName());
      if (byId('diag-status').dataset.error !== 'true') {
        diagNotice(`${ecu.name} ${ecu.online ? 'responding when armed' : 'offline'} · MIL ${data.mil ? 'on' : 'off'}`);
      }
      render();
      if (!logPanel.open) return;
      const entries = await get('/log');
      const key = JSON.stringify(entries);
      if (key === logKey) return;
      logKey = key;
      const rows = entries.map(([time, name, event, id, bytes]) => {
        const row = node('tr');
        const values = [(time / 1e6).toFixed(3), name, event.replaceAll('_', ' '),
          id ? hex(id, 3) : '—', bytes.map(byte => hex(byte)).join(' ')];
        row.append(...values.map(value => node('td', value)));
        return row;
      });
      if (!rows.length) {
        const row = node('tr');
        const cell = node('td', 'No diagnostic events yet.');
        cell.colSpan = 5;
        row.append(cell);
        rows.push(row);
      }
      byId('diag-log').replaceChildren(...rows);
    } catch (error) {
      diagNotice(error.message, true);
    } finally {
      loading = false;
    }
  }

  async function apply(command) {
    if (applying) return;
    applying = true;
    revision += 1;
    byId('diag-controls').disabled = true;
    try {
      data = await post('diagnostics', command);
      if (command.action === 'options') optionsDirty = false;
      diagNotice('Diagnostic settings updated.');
    } catch (error) {
      diagNotice(error.message, true);
    } finally {
      applying = false;
      render();
    }
  }

  byId('diag-ecu').addEventListener('change', render);
  byId('diag-link').addEventListener('change', event => apply({
    action: 'link', ecu: ecuName(), mode: event.target.value
  }));
  byId('diag-dtc-form').addEventListener('submit', event => {
    event.preventDefault();
    apply({
      action: 'add', ecu: ecuName(), code: byId('diag-code').value.toUpperCase(),
      flags: Number(byId('diag-dtc-type').value)
    });
  });
  byId('diag-clear').addEventListener('click', () => apply({ action: 'clear', ecu: ecuName() }));
  byId('diag-readiness').addEventListener('change', () => {
    const command = { action: 'readiness', continuous: 0, other: 0 };
    readinessInputs.forEach((input, i) => {
      const [, group, mask] = monitors[i];
      if (input.checked) command[group] |= mask;
    });
    apply(command);
  });
  byId('diag-faults').addEventListener('change', event => apply({
    action: 'fault', index: faultInputs.indexOf(event.target), enabled: event.target.checked
  }));
  byId('diag-options').addEventListener('input', () => { optionsDirty = true; });
  byId('diag-options').addEventListener('submit', event => {
    event.preventDefault();
    apply({ action: 'options', vin: byId('diag-vin').value, padded: byId('diag-padded').checked,
      pad_byte: Number.parseInt(byId('diag-pad').value, 16) });
  });
  logPanel.addEventListener('toggle', refresh);
  const observer = new IntersectionObserver(([entry]) => {
    visible = entry.isIntersecting;
    refresh();
  }, { rootMargin: '120px' });
  observer.observe(byId('diagnostics'));
  window.setInterval(refresh, 1000);
})();
