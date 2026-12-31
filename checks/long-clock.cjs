// SPDX-License-Identifier: AGPL-3.0-or-later
// Usage: node checks/long-clock.cjs /path/to/preview-host [optional-s16le-6k-stereo.pcm]
const assert = require('node:assert/strict');
const fs = require('node:fs');
const { execFileSync } = require('node:child_process');
const Preview = require('../docs/preview.js');
const json = process.argv[3] === '--stdin-json';
const results = {};
const raw = json
  ? fs.readFileSync(0)
  : process.argv[3]
    ? fs.readFileSync(process.argv[3])
    : Buffer.concat(
        [150, 150, 150, 150, 150, 150, 150, 150, 150].map((bpm) => Buffer.from(Preview.demo(bpm).buffer)),
      );
const pcm = new Int16Array(raw.buffer, raw.byteOffset, raw.byteLength / 2);
let total = 0;
for (const [id, r] of Object.entries(Preview.ranges)) {
  for (const [key, m] of Object.entries(Preview.modes)) {
    const output = Preview.run(pcm, id, key);
    const native = execFileSync(process.argv[2], [r.value + '', m.value + ''], {
      input: raw,
      encoding: 'utf8',
      maxBuffer: 4 * 1024 * 1024,
      timeout: 240000,
    });
    const rows = native.trim().split('\n');
    assert.equal(output.length, rows.length);
    output.forEach((e, i) => {
      const a = [
        Math.round(e.t * 1500),
        Math.round(e.bpm * 120),
        +e.owned,
        e.centre,
        e.coast,
        Math.round(e.input * 10),
        e.error,
        Math.round(e.target * 120),
      ];
      const b = rows[i].split(',').map(Number);
      assert.equal(a[0], b[0], id + '/' + key + ' hit ' + i);
      assert.deepEqual(a, b, id + '/' + key + ' hit ' + i);
    });
    total += output.length;
    if (json) results[id + '-' + key] = rows.map((row) => row.split(',').map(Number));
    else console.log(id, key, output.length, 'events matched');
  }
}
if (json) process.stdout.write(JSON.stringify(results));
else console.log(total, 'verified at', pcm.length / 12000, 'seconds');
