// SPDX-License-Identifier: AGPL-3.0-or-later
// No web server, network access or physical MIDI port required.
const { test } = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const Device = require('../docs/device.js');
const Transfer = require('../docs/transfer.js');
const SDK = require('../docs/digikit.js');
const Preview = require('../docs/preview.js');
const versions = require('../docs/profiles.js');
const { file, rig } = require('./card-fixture.cjs')(Device, Transfer, SDK);
const path = 'modules/tool/beatsync.dkm';
const original = 'modules/beatsync-dn2.dkm';
const key = 'smart-auto';
const previous = async (version = 0x701) => file({ name: 'tak/beatsync', runtime: 0x1103, version });
const read = (r) => Transfer.review(r, 'dn2', key);
const count = (r) => r.writes.length + r.jobs.length;

test('the default is the exact tested package and the selector maps all 15 combinations', async () => {
  assert.equal(versions[key].sha256, '1cfcac35d01bba185d99a4cbfd0966666db5eb300d3a0df32105d989e79bb7f7');
  assert.equal(Object.keys(versions).length, 15);
  assert.equal(new Set(Object.values(versions).map((v) => v.sha256)).size, 15);
  for (const id of Object.keys(Preview.ranges))
    for (const mode of Object.keys(Preview.modes)) assert.ok(versions[id + '-' + mode]);
  for (const name of ['constructor', '__proto__', 'wrong', 'smart-false', null])
    await assert.rejects(Device.build(name));
  const bytes = await Device.build(key);
  assert.ok(await Device.valid(bytes));
  for (const offset of [0, 8, 16, 55, 128, 159, 160, bytes.length - 1]) {
    const bad = bytes.slice();
    bad[offset] ^= 1;
    assert.equal(await Device.valid(bad), false);
  }
  for (const n of [0, 32, 160, 440]) assert.equal(await Device.valid(bytes.slice(0, n)), false);
});

for (const profile of Object.keys(versions)) {
  test(profile + ' · verification before activation and exact idempotent read-back', async () => {
    const r = await rig(),
      p = await Transfer.review(r, 'dn2', profile),
      expected = await Device.build(profile);
    assert.equal(count(r), 0);
    assert.equal(p.path, path);
    assert.equal(p.previous, undefined);
    assert.ok(!p.same && !p.active);
    assert.equal(p.required, expected.length);
    const old = [...r.files].map(([k, b]) => [k, b.slice()]);
    const progress = [];
    await Transfer.install(r, p, (_, v) => progress.push(v));
    assert.deepEqual(
      progress,
      [...progress].sort((a, b) => a - b),
    );
    assert.equal(progress.at(-1), 1);
    assert.deepEqual(r.writes, [path]);
    assert.deepEqual(r.jobs, []);
    assert.deepEqual(r.files.get(path), expected);
    for (const [k, b] of old) assert.deepEqual(r.files.get(k), b);
    await Transfer.load(r, p);
    const same = await Transfer.review(r, 'dn2', profile);
    assert.ok(same.same && same.active);
    await Transfer.install(r, same);
    await Transfer.load(r, same);
    assert.deepEqual(r.writes, [path]);
    assert.deepEqual(r.jobs, [
      ['load', path],
      ['reload', path],
    ]);
    const [range, tracking] = profile.split('-'),
      r0 = Preview.ranges[range];
    const tempo = range === 'high' ? 190 : range === 'club' ? 128 : 150;
    assert.ok(tempo >= r0.min && tempo <= r0.max);
    const timeline = Preview.run(Preview.demo(tempo), range, tracking);
    assert.ok(timeline.at(-1).lock);
    assert.ok(Math.abs(timeline.at(-1).input - tempo) < 0.6);
  });
}

test('no fallback to a wrong, missing, disconnected or ambiguous USB port', async () => {
  const ports = (names) => new Map(names.map((name, i) => [i, { name, id: i, state: 'connected' }]));
  const names = ['Elektron Digitone II', 'Digitakt II', 'Digitone', 'Unrelated'];
  const a = { sysexEnabled: true, inputs: ports(names), outputs: ports(names) };
  const [match] = Transfer.pairs(a);
  assert.deepEqual(
    Transfer.pairs(a).map((x) => x.label),
    [names[0]],
  );
  a.outputs.get(0).state = 'disconnected';
  assert.deepEqual(Transfer.pairs(a), []);
  a.outputs = ports([...names, names[0]]);
  assert.deepEqual(Transfer.pairs(a), []);
  await assert.rejects(
    Transfer.open(a, match, () => {}),
    /changed/,
  );
  a.sysexEnabled = false;
  assert.throws(() => Transfer.pairs(a), /SysEx/);
});

for (const [label, bad] of Object.entries({
  'Digitakt II': { port: 'dt2' },
  firmware: { fw_id: 'other' },
  runtime: { runtime: 0x1400 },
  'runtime below minimum': { runtime: 0x1102 },
  ABI: { svc_abi: 0 },
  'missing image': { image_id: null },
  'safe mode': { safe_mode: true },
  chunk: { max_chunk: 512 },
  card: { card_state: 0 },
  'read only': { card_read_only: true },
  busy: { upload_open: true },
  space: { free_bytes: 2400 },
  'missing capabilities': { caps: 0 },
}))
  test('refuse ' + label + ' without transfers', async () => {
    const r = await rig();
    Object.assign(r.live, bad);
    await assert.rejects(read(r));
    assert.equal(count(r), 0);
  });

test('previous package is backed up and replaced in place, with no new module path', async () => {
  const r = await rig(),
    old = await previous();
  r.files.set(original, old.slice());
  const p = await read(r);
  assert.equal(p.path, original);
  await Transfer.install(r, p);
  assert.deepEqual(p.previous.bytes, old);
  assert.deepEqual(r.writes, [original]);
  assert.equal(r.files.has(path), false);
});
test('a profile change with the same version replaces the old bytes only after review', async () => {
  const r = await rig(),
    p = await read(r);
  await Transfer.install(r, p);
  const another = await Transfer.review(r, 'dn2', 'high-auto');
  assert.ok(!another.same);
  assert.deepEqual(another.previous.bytes, p.bytes);
  await Transfer.install(r, another);
  assert.deepEqual(r.files.get(path), await Device.build('high-auto'));
});
for (const [name, prepare] of Object.entries({
  probe: async (r) => {
    r.modules = async () => [{ name: 'digikit/probe' }];
  },
  'running without file': async (r) => {
    r.modules = async () => [{ name: 'tak/beatsync', version: 0x800 }];
  },
  duplicate: async (r) => {
    r.files.set(original, await previous());
    r.files.set(path, await previous());
  },
  collision: async (r) => r.files.set(path, await file({ name: 'other/tool' })),
  renamed: async (r) => r.files.set(original, await file({ name: 'other/tool' })),
  'newer module': async (r) => r.files.set(original, await previous(0x803)),
  'corrupt module': async (r) => {
    const b = await previous();
    b[112] ^= 1;
    r.files.set(original, b);
  },
  'missing shortcuts': async (r) => r.files.delete('services/shortcuts.dks'),
  'damaged shortcuts': async (r) => { r.files.get('services/shortcuts.dks')[220] ^= 1; },
  'wrong service': async (r) => r.files.set('services/shortcuts.dks', await file({role:1, name:'core/services/fx'})),
  'missing port': async (r) => r.files.delete('ports/dn2-1.12.dkport'),
  'wrong port': async (r) =>
    r.files.set('ports/dn2-1.12.dkport', await file({ role: 2, name: 'port', fw: '0000000000000000' })),
  'invalid port': async (r) => {
    r.files.get('ports/dn2-1.12.dkport')[250] ^= 1;
  },
  'bad path': async (r) => r.files.set('modules/../other.dkm', await previous()),
  'truncated read': async (r) => {
    r.read = async () => ({ bytes: new Uint8Array(0), size: 256 });
  },
}))
  test('review blocks ' + name, async () => {
    const r = await rig();
    await prepare(r);
    await assert.rejects(read(r));
    assert.equal(count(r), 0);
  });

for (const [name, change] of Object.entries({
  'new card': (r) => {
    r.live.card_sectors++;
  },
  'different image': (r) => {
    r.live.image_id = 'changed';
  },
  'module inventory': (r) => r.files.delete('modules/another.dkm'),
  profile: (_, p) => {
    p.profile = 'fast-auto';
  },
  'package data': (_, p) => {
    p.bytes[300] ^= 1;
  },
  path: (_, p) => {
    p.path = 'modules/another.dkm';
  },
  space: (r) => {
    r.live.free_bytes = 1;
  },
  'active probe': (r) => {
    r.modules = async () => [{ name: 'digikit/probe' }];
  },
}))
  test('recheck prevents writes after change to ' + name, async () => {
    const r = await rig(),
      p = await read(r);
    change(r, p);
    await assert.rejects(Transfer.install(r, p));
    assert.equal(count(r), 0);
  });

test('a read-back difference fails even if the card reports a correct hash', async () => {
  const r = await rig(),
    p = await read(r);
  const actual = r.read;
  r.read = async (...args) => {
    const read = await actual(...args);
    if (args[0] === path) read.bytes[0] ^= 1;
    return read;
  };
  await assert.rejects(Transfer.install(r, p), /different/);
  await assert.rejects(Transfer.load(r, p), /different/);
  assert.deepEqual(r.jobs, []);
});
test('unplugging during a transfer leaves loading disabled', async () => {
  const r = await rig(),
    p = await read(r);
  r.put = async () => {
    throw Error('Disconnected');
  };
  await assert.rejects(Transfer.install(r, p), /Disconnected/);
  assert.equal(count(r), 0);
});
test('installer refuses activation after cable swap, busy response and module fault', async () => {
  const r = await rig(),
    p = await read(r);
  await Transfer.install(r, p);
  r.live.image_id = 'swap';
  await assert.rejects(Transfer.load(r, p));
  assert.equal(r.jobs.length, 0);
  r.live.image_id = 'fixture';
  r.loadAndWait = async () => ({ result: -12 });
  await assert.rejects(Transfer.load(r, p), /busy/);
  r.loadAndWait = async () => {
    r.modules = async () => [{ name: 'tak/beatsync', version: 0x802, faults: 1 }];
    return { result: 0 };
  };
  await assert.rejects(Transfer.load(r, p), /status/);
});
test('tempo sweeps stay in range, silence never locks and profile switches are deterministic', () => {
  const base = Preview.demo(150),
    reference = Preview.run(base, 'smart', 'auto');
  for (const [name, settings] of Object.entries(Preview.ranges)) {
    const silence = Preview.run(new Int16Array((12 * 24000) / 2), name, 'auto');
    assert.ok(silence.every((b) => !b.owned && !b.lock));
    for (const bpm of [
      settings.min,
      settings.min + 1,
      Math.floor((settings.max + settings.min) / 2),
      settings.max - 1,
      settings.max,
    ]) {
      const beats = Preview.run(Preview.demo(bpm), name, 'auto');
      assert.ok(beats.length > 25);
      assert.ok(beats.every((b) => !b.target || (b.target >= settings.min - 2 && b.target <= settings.max + 2)));
    }
  }
  assert.deepEqual(Preview.run(base, 'smart', 'auto'), reference);
  assert.throws(() => Preview.run(base, 'nope', 'auto'));
  assert.throws(() => Preview.run(base, 'smart', 'unknown'));
  assert.throws(() => Preview.demo(-1));
});
test('demo, waveform and clock run entirely offline', () => {
  const wasm = new WebAssembly.Module(Buffer.from(require('../docs/preview-engine.js'), 'base64'));
  assert.deepEqual(WebAssembly.Module.imports(wasm), []);
  for (const file of ['app', 'preview', 'device', 'install', 'transfer']) {
    const code = fs.readFileSync(__dirname + '/../docs/' + file + '.js', 'utf8');
    assert.doesNotMatch(code, /\b(fetch|XMLHttpRequest|WebSocket|getUserMedia|sendBeacon|AudioContext)\b/);
  }
});

test('0.8.1 updates in place with the existing Shortcuts service', async () => {
  const r = await rig();
  const existing = await previous(0x801);
  r.files.set(original, existing);
  await r.loadAndWait(original);
  const p = await read(r);
  await Transfer.install(r, p);
  await Transfer.load(r, p);
  assert.deepEqual(r.jobs, [['load', original], ['reload', original]]);
  assert.deepEqual(r.writes, [original]);
  assert.equal((await r.modules())[0].version, 0x802);
});
test('0.8.0 needs Shortcuts and must load fresh from the original path', async () => {
  const r = await rig();
  r.files.set(original, await previous(0x800));
  await r.loadAndWait(original);
  const p = await read(r);
  await Transfer.install(r, p);
  await Transfer.load(r, p);
  assert.deepEqual(r.jobs, [['load', original], ['unload', original], ['load', original]]);
  assert.deepEqual(r.writes, [original]);
  assert.equal((await r.modules())[0].version, 0x802);
});
test('a changed service or a busy listener prevents migration', async () => {
  const r = await rig();
  r.files.set(original, await previous(0x800));
  await r.loadAndWait(original);
  const p = await read(r);
  await Transfer.install(r, p);
  const b = r.files.get('services/shortcuts.dks');
  b[12] ^= 1;
  await assert.rejects(Transfer.load(r, p), /verify/);
  assert.deepEqual(r.jobs, [['load', original]]);
  b[12] ^= 1;
  r.unloadAndWait = async () => ({ result: -12, unloaded: false });
  await assert.rejects(Transfer.load(r, p), /stop playback/);
  assert.deepEqual(r.jobs, [['load', original]]);
  assert.equal((await r.modules())[0].version, 0x800);
});
