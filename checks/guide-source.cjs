// SPDX-License-Identifier: AGPL-3.0-or-later
// A deterministic 150 BPM loop for the optional emulator practice test.
// Write 48 kHz stereo S16LE only to a local file. This never opens an audio device.
const fs = require('node:fs');
const { demo } = require('../docs/preview.js');
const loop = demo(150);
const pcm = Buffer.alloc(loop.length * 16);
for (let i = 0; i < loop.length; i += 2) {
  for (let k = 0; k < 8; k++) {
    pcm.writeInt16LE(loop[i], 16 * i + k * 4);
    pcm.writeInt16LE(loop[i + 1], 16 * i + k * 4 + 2);
  }
}
fs.writeFileSync(process.argv[2], Buffer.concat(Array(5).fill(pcm)), { flag: 'wx' });
