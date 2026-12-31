// SPDX-License-Identifier: AGPL-3.0-or-later
// Adapted from AutoDigiEQ for BeatSync. Derived from digikit by Em D.
// https://github.com/ElekLabs/digikit
// DN2 only. Firmware, services, existing startup lists and other modules are never written.
const Transfer = ((dk, device) => {
  'use strict';
  const target = 'modules/tool/beatsync.dkm';
  function check(ok, message) {
    if (!ok) throw Error(message);
  }
  function pairs(access) {
    check(access.sysexEnabled !== false, 'Allow MIDI with SysEx in the site permissions, then reconnect.');
    const ports = dk.listPorts(access);
    const connected = (p) => p.state !== 'disconnected';
    const key = (p) => (p.name || '').trim().toLowerCase().replace(/\s+/g, ' ');
    const result = [];
    for (const input of ports.inputs.filter(connected)) {
      const name = key(input);
      const model = /\b(digitone)\s*(?:ii|2)\b/i.exec(name);
      if (!model) continue;
      const same = (p) => connected(p) && key(p) === name;
      const matching = ports.outputs.filter(same);
      if (matching.length !== 1 || ports.inputs.filter(same).length !== 1) continue;
      result.push({
        input,
        output: matching[0],
        device: 'dn2',
        label: input.name,
      });
    }
    return result;
  }
  async function open(access, pair, lost) {
    check(
      pairs(access).some((x) => x.input === pair.input && x.output === pair.output),
      'MIDI ports changed. Reconnect and choose the instrument again.',
    );
    let transport;
    try {
      transport = await dk.WebMidiTransport.open(pair.input, pair.output, access, lost);
      // Writes must be whole 512-byte sectors, except the final chunk. Reads are capped at 768.
      const session = new dk.DkSession(transport, { chunk: 1024, depth: 1, timeoutMs: 4500, retries: 1 });
      return {
        session,
        async close() {
          session.cancelPending();
          await transport.close();
        },
      };
    } catch (error) {
      await Promise.allSettled([pair.input.close?.(), pair.output.close?.()]);
      throw error;
    }
  }

  function identify(info, expected) {
    check(
      info.port === 'dn2' && expected === 'dn2' && info.fw_id === '7e5b8a733d4ab1fd',
      'Select a Digitone II with OS 1.12 and Digikit.',
    );
    check(
      info.runtime === 0x1103 && info.svc_abi === 0xcf051f24,
      'This build was tested on Digikit 0.17.3. Your installation has a different runtime or service interface.',
    );
    check(
      info.image_id &&
        info.max_chunk >= 1024 &&
        ['READ', 'VERIFY', 'FOLDERS', 'FILEHASH', 'MODULES', 'MODULE_SECTIONS'].every((c) => dk.hasCap(info, c)),
      'This device cannot verify a USB installation.',
    );
    check(!info.safe_mode, 'Resolve the Digikit safe mode warning first.');
    check(
      !info.card_read_only && [1, 2].includes(info.card_state),
      'Check that the card is available and writable.',
    );
    check(!info.upload_open, 'Finish the current transfer before connecting.');
    return {
      device: 'dn2',
      instrument: 'Digitone II · OS 1.12',
      runtime: dk.fmtVersion(info.runtime),
      identity: [info.port, info.runtime, info.fw_id, info.svc_abi, info.image_id, info.card_sectors].join('/'),
    };
  }
  function providers() {
    return [
      { path: 'ports/dn2-1.12.dkport', kind: 'port' },
      { path: 'services/shortcuts.dks', kind: 'shortcuts' },
    ];
  }
  async function readFile(session, path, size) {
    check(Number.isInteger(size) && size >= 160 && size <= 256 * 1024, 'Unexpected BeatSync file size.');
    const data = new Uint8Array(size);
    for (let at = 0; at < size;) {
      const part = await session.read(path, at, Math.min(768, size - at));
      check(
        part.size === size && part.bytes.length > 0 && part.bytes.length <= size - at,
        'Incomplete module read. Reconnect and try again.',
      );
      data.set(part.bytes, at);
      at += part.bytes.length;
    }
    return data;
  }
  async function verify(session, path, expected) {
    check(
      (await session.verify(path)) === expected,
      'The card did not verify ' + path + '. Leave BeatSync unloaded and reconnect to check the file.',
    );
  }
  async function checkCopy(session, path, bytes) {
    await verify(session, path, dk.fileHashHex(bytes));
    const actual = await readFile(session, path, bytes.length);
    check(
      device.equal(actual, bytes),
      'The module read from the instrument is different. Do not load it. Reconnect to verify.',
    );
  }

  async function inventory(session) {
    const files = [...(await session.list('modules/')), ...(await session.list('ports/')), ...(await session.list('services/'))];
    const snapshot = JSON.stringify(files.map((f) => [f.path, f.size, f.hash]).sort());
    return { files, snapshot };
  }
  async function activeModule(session) {
    const mods = await session.modules();
    check(
      !mods.some((m) => m.name === 'digikit/probe'),
      'Unload Digikit Probe first. It uses the same audio callback as BeatSync.',
    );
    const matches = mods.filter((m) => m.name === 'tak/beatsync');
    check(matches.length < 2, 'Multiple instances of BeatSync are running.');
    return matches[0];
  }
  async function review(session, expected, profile) {
    const info = await session.info();
    const id = identify(info, expected);
    const bytes = await device.build(profile),
      next = device.header(bytes);
    check(dk.runtimeAccepts(info.runtime, next.runtime), 'The module does not match this runtime.');
    const { files, snapshot } = await inventory(session);
    const dep = providers()[0],
      ports = files.filter((f) => f.path.toLowerCase() === dep.path);
    check(
      ports.length === 1 && ports[0].path === dep.path,
      'Install the matching Digikit DN2 port before BeatSync.',
    );
    const port = ports[0],
      binary = await readFile(session, port.path, port.size),
      header = device.header(binary);
    check(
      header?.role === 2 &&
        header.name === 'port' &&
        device.hex(binary.subarray(192, 200)) === info.fw_id &&
        (await device.valid(binary)) &&
        dk.fileHashHex(binary) === port.hash,
      'The Digikit port failed its integrity check. Check the card.',
    );
    await verify(session, port.path, port.hash);
    const shortcutPath = providers()[1].path;
    const services = files.filter((f) => f.path.toLowerCase() === shortcutPath);
    check(services.length === 1 && services[0].path === shortcutPath,
      'Install Digikit Shortcuts for Digitone II in services/shortcuts.dks first. No files were changed.');
    const shortcuts = await readFile(session, shortcutPath, services[0].size);
    const sh = device.header(shortcuts);
    check(sh?.role === 1 && sh.name === 'core/services/shortcuts' && sh.abi === info.svc_abi &&
      sh.version === 0x0b01 && dk.runtimeAccepts(info.runtime, sh.runtime) &&
      await device.valid(shortcuts) && dk.fileHashHex(shortcuts) === services[0].hash,
      'Check the Digikit Shortcuts service. This version requires the matching DN2 service 0.11.1.');
    await verify(session, shortcutPath, services[0].hash);
    let previous;
    for (const f of files.filter((x) => x.path.startsWith('modules/') && /\.dkm$/i.test(x.path))) {
      const h = device.header(await session.header(f.path));
      const owned = h?.name === 'tak/beatsync' && h.role === 0;
      check(
        owned || !(f.path.toLowerCase() === target || /\/(?:tak-)?beatsync(?:-[a-z0-9.-]+)?\.dkm$/i.test(f.path)),
        'An unrelated or unreadable file occupies a BeatSync path. Move it before installing.',
      );
      if (!owned) continue;
      check(!f.path.includes('/./') && !f.path.includes('/../'), 'Unexpected BeatSync card path.');
      check(!previous, 'Multiple copies of BeatSync are on this card. Keep one copy and retry.');
      check(
        h.size === f.size && /^modules\/(?:[\w.-]+\/)*[\w.-]+\.dkm$/i.test(f.path) && !f.path.includes('..'),
        'Unexpected BeatSync path or file size.',
      );
      check(
        h.version <= next.version,
        'The instrument has a newer BeatSync version. This installer will not downgrade it.',
      );
      const data = await readFile(session, f.path, f.size);
      check(
        (await device.valid(data)) &&
          dk.fileHashHex(data) === f.hash &&
          device.header(data)?.name === 'tak/beatsync' &&
          device.header(data).role === 0 &&
          device.header(data).version === h.version,
        'Existing BeatSync failed its integrity check. The original has been left in place.',
      );
      await verify(session, f.path, f.hash);
      previous = { bytes: data, version: dk.fmtVersion(h.version), path: f.path };
    }

    const active = await activeModule(session);
    check(
      !active || (previous && active.version <= next.version),
      'The running BeatSync module has no matching file or is newer. Check the Modules menu.',
    );
    const path = previous?.path || target;
    const same = Boolean(previous && device.equal(previous.bytes, bytes));
    const required = same ? 0 : bytes.length;
    check(info.free_bytes >= required, 'There is not enough free space on the card.');
    return {
      ...id,
      profile,
      bytes,
      snapshot,
      shortcutsHash: services[0].hash,
      path,
      previous,
      same,
      required,
      active: Boolean(active),
      activeVersion: active?.version,
      version: dk.fmtVersion(next.version),
    };
  }
  async function install(session, plan, progress = () => {}) {
    progress('Rechecking the instrument', 0);
    const now = await review(session, plan.device, plan.profile);
    check(
      ['identity', 'snapshot', 'path', 'same', 'required', 'active', 'activeVersion'].every(
        (key) => now[key] === plan[key],
      ) &&
        device.equal(now.bytes, plan.bytes) &&
        (!now.previous || device.equal(now.previous.bytes, plan.previous.bytes)),
      'The instrument, profile or files changed. Reconnect to review them again.',
    );
    if (!now.same)
      await session.put(now.path, now.bytes, (sent) =>
        progress('Sending BeatSync', (0.9 * sent) / now.bytes.length),
      );
    progress('Checking the saved file', 0.92);
    await checkCopy(session, now.path, now.bytes);
    progress('File verified', 1);
  }
  async function load(session, plan) {
    const info = await session.info();
    check(
      identify(info, plan.device).identity === plan.identity,
      'The instrument changed. Reconnect to review it.',
    );
    const bytes = await device.build(plan.profile);
    check(
      device.equal(bytes, plan.bytes) && plan.path === (plan.previous?.path || target),
      'The selection changed.',
    );
    await checkCopy(session, plan.path, bytes);
    // The card can change between review and activation. Verify the
    // dependency again before taking down an existing listener.
    await verify(session, providers()[1].path, plan.shortcutsHash);
    const active = await activeModule(session);
    check(
      Boolean(active) === plan.active && active?.version === plan.activeVersion,
      'The running module changed. Reconnect.',
    );
    check(dk.hasCap(info, active ? 'RELOAD' : 'LIVE'), 'Use Settings → Digikit → Modules to load BeatSync.');
    // 0.8.1 introduces a dependency. Digikit checks reload imports against
    // already running services. A fresh load discovers Shortcuts on the card.
    const migrate = active && active.version < 0x0801;
    if (migrate) {
      check(dk.hasCap(info, 'LIVE'), 'Load the updated BeatSync from the Modules menu.');
      const stop = await session.unloadAndWait(plan.path);
      check(stop.result === 0 && stop.unloaded,
        'Close BeatSync and stop playback before activating the update.');
    }
    const result = active && !migrate ? await session.reloadAndWait(plan.path) : await session.loadAndWait(plan.path);
    check(result.result !== -12, 'Digikit is busy. Wait for startup or other transfers to finish.');
    check(
      result.result === 0,
      'Digikit could not activate BeatSync (code ' + result.result + '). Check the Modules menu.',
    );
    const live = await activeModule(session);
    check(
      live && live.version === device.header(bytes).version && !live.faults && !live.guard_off,
      'The file was verified. Check module status on the Digitone II before use.',
    );
  }
  return { pairs, open, identify, providers, review, install, load, checkCopy };
})(...(typeof module === 'undefined' ? [Digikit, Device] : [require('./digikit.js'), require('./device.js')]));
if (typeof module !== 'undefined') module.exports = Transfer;
