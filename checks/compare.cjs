// SPDX-License-Identifier: AGPL-3.0-or-later
// stdin = interleaved s16le stereo, 6000 frames/s sampled every eighth input frame.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const { execFileSync } = require('node:child_process');
const preview = require('../docs/preview.js');
const raw = require('../docs/preview-engine.js');
const instance = new WebAssembly.Instance(new WebAssembly.Module(Buffer.from(raw, 'base64'))).exports;
const original = fs.readFileSync(0);
const bytes = original.subarray(0, Math.min(120 * 24000, original.length - (original.length % 16)));
assert(bytes.length > 24000);
new Uint8Array(instance.memory.buffer, instance.samples(), bytes.length).set(bytes);
const results = {};
for (const [id, r] of Object.entries(preview.ranges)) {
  for (const [name, m] of Object.entries(preview.modes)) {
    const key = id + '-' + name;
    const native = execFileSync(process.argv[2], [String(r.value), String(m.value)], {
      input: bytes,
      encoding: 'utf8',
      timeout: 20000,
    });
    const n = instance.simulate(bytes.length / 16, r.value, m.value);
    const actual = new Int32Array(instance.memory.buffer, instance.output(), n * 8);
    const rows = native
      .trim()
      .split('\n')
      .map((s) => s.split(',').map(Number));
    assert.equal(n, rows.length, key);
    for (let i = 0; i < rows.length; i++)
      for (let j = 0; j < 8; j++)
        assert.equal(actual[i * 8 + j], rows[i][j], key + ' event ' + i + ' field ' + j);
    results[key] = rows;
  }
}
process.stdout.write(JSON.stringify(results));
