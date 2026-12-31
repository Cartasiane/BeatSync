// SPDX-License-Identifier: AGPL-3.0-or-later
// The scorer and player are usable without Web MIDI, audio devices or a server.
const { test } = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const Preview = require('../docs/preview.js');
const BeatPlayer = require('../docs/player.js');

const silent = {
  createBuffer(numberOfChannels, length, sampleRate) {
    const data = Array.from({ length: numberOfChannels }, () => new Float32Array(length));
    return {
      numberOfChannels,
      length,
      sampleRate,
      duration: length / sampleRate,
      getChannelData(i) {
        return data[i];
      },
      copyFromChannel(dest, c, from = 0) {
        dest.set(data[c].subarray(from, from + dest.length));
      },
    };
  },
};
function impulses(values) {
  const result = [];
  for (let i = 0; i < values.length; i++) if (values[i] === 1) result.push(i);
  return result;
}
test('the two percussion voices follow the actual irregular timestamps', () => {
  const events = [
    { t: 0.125, owned: false },
    { t: 0.4, owned: true },
    { t: 0.81, owned: true },
    { t: 1.18, owned: true, hold: true },
    { t: 1.55, owned: false },
    { t: 1.85, owned: true },
  ];
  const audio = silent.createBuffer(2, 96000, 48000);
  audio.getChannelData(0).set([0.2, 0.3, -0.4, 1]);
  audio.getChannelData(1).set([0.1, -0.5, 0.3]);
  const out = BeatPlayer.multitrack(silent, audio, events, 0);
  assert.equal(out.numberOfChannels, 4);
  for (const i of [0, 1]) assert.deepEqual(out.getChannelData(i), audio.getChannelData(i));
  assert.deepEqual(impulses(out.getChannelData(2)), [19200, 38880, 56640, 88800]);
  // Neither the unowned pulse, a gap nor the trailing pulse creates a snare.
  assert.deepEqual(impulses(out.getChannelData(3)), [29040, 47760]);
  for (const c of [2, 3]) assert.ok(out.getChannelData(c).every((x) => Math.abs(x) <= 1));
});
test('a join inside a transient preserves the exact waveforms, including the snare tail', () => {
  const audio = silent.createBuffer(1, 96000, 48000);
  audio.getChannelData(0).fill(0.32);
  for (const t of [0.79, 0.97]) {
    const events = [
      { t, owned: true },
      { t: t + 0.36, owned: true },
      { t: t + 0.74, owned: true },
    ];
    const all = BeatPlayer.multitrack(silent, audio, events);
    const half = silent.createBuffer(1, 48000, 48000);
    half.getChannelData(0).fill(0.32);
    const a = BeatPlayer.multitrack(silent, half, events);
    const b = BeatPlayer.multitrack(silent, half, events, 1);
    for (let c = 0; c < 4; c++) {
      assert.deepEqual(a.getChannelData(c), all.getChannelData(c).slice(0, 48000));
      assert.deepEqual(b.getChannelData(c), all.getChannelData(c).slice(48000));
    }
    assert.deepEqual(all.getChannelData(0), all.getChannelData(1));
  }
});
test('the controller does not restart at the 120 s boundary', () => {
  const part = Preview.demo(150);
  const composite = new Int16Array(part.length * 8);
  for (let k = 0; k < 8; k++) composite.set(part, k * part.length);
  const beats = Preview.run(composite, 'smart', 'auto');
  assert.ok(beats.length > 620);
  const full = beats.filter((b) => b.t > 116);
  assert.ok(full.every((b) => b.lock && b.owned && !b.hold));
  for (let i = 1; i < full.length; i++) assert.ok(Math.abs(full[i].t - full[i - 1].t - 0.4) < 0.01);
  assert.deepEqual(Preview.run(part, 'smart', 'auto'), beats.slice(0, Preview.run(part, 'smart', 'auto').length));
});
test('three-hour inputs and short final buffers are partitioned without gaps', () => {
  for (const length of [6, 32, 119.99, 120, 120.003, 125, 126, 240, 242.55, 7282.28, 10800]) {
    const chunks = Preview.sections(length);
    assert.equal(chunks[0].from, 0);
    assert.equal(chunks.at(-1).to, length);
    for (const [i, page] of chunks.entries()) {
      if (i) assert.equal(chunks[i - 1].to, page.from);
      assert.equal(page.from % 4, 0);
      assert.ok(page.to - page.from >= 6);
      assert.ok(page.to - page.from < 46);
    }
  }
});
test('invalid and truncated WAV files cannot cause a full-length allocation', async () => {
  const header = Buffer.alloc(44);
  assert.equal(await Preview.wavReader(new Blob([header])), undefined);
  header.write('RIFF');
  header.write('WAVEfmt ', 8);
  header.writeUInt32LE(16, 16);
  header.writeUInt16LE(1, 20);
  header.writeUInt16LE(2, 22);
  header.writeUInt32LE(44100, 24);
  header.writeUInt32LE(176400, 28);
  header.writeUInt16LE(4, 32);
  header.writeUInt16LE(16, 34);
  header.write('data', 36);
  header.writeUInt32LE(1789251320, 40);
  await assert.rejects(Preview.wavReader(new Blob([header])), /incomplete/);
  header.writeUInt32LE(1, 28);
  assert.equal(await Preview.wavReader(new Blob([header])), undefined);
});
test('no microphone, requests or live output from the player and file-analysis code', () => {
  for (const file of ['player', 'app', 'preview']) {
    const js = fs.readFileSync(__dirname + '/../docs/' + file + '.js', 'utf8');
    assert.doesNotMatch(js, /\b(?:fetch|XMLHttpRequest|WebSocket|getUserMedia|sendBeacon|requestMIDIAccess)\b/);
    if (file !== 'player') assert.doesNotMatch(js, /\b(?:webkit)?AudioContext\b/);
  }
});
