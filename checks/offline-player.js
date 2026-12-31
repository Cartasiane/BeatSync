// SPDX-License-Identifier: AGPL-3.0-or-later
// Init script for browser tests. Override both user-output constructors BEFORE
// any page code runs. Playback and mix auditing have only in-memory destinations.
(() => {
  const virtual = (window.testAudio = {
    contexts: [],
    attempts: 0,
    denied: false,
    defer: false,
    rate: 48000,
    seconds: 6,
    get current() {
      return this.contexts.at(-1);
    },
    trace(start = -1) {
      const c = this.current;
      return c.stems.slice(start).map(({ node, start, stop }) => ({
        when: start?.[0],
        offset: start?.[1],
        loop: node.loop,
        from: node.loopStart,
        to: node.loopEnd,
        duration: node.buffer.duration,
        stop,
      }));
    },
    capture() {
      const run = Preview.run;
      const read = Preview.decode;
      Preview.decode = async (...args) => {
        const track = await read(...args);
        this.track = track;
        this.peak = track.peak;
        return track;
      };
      Preview.run = (...args) => {
        const result = run(...args);
        this.predicted = result;
        return result;
      };
    },
    async render(base = 0) {
      const ctx = this.current;
      if (!ctx || ![1, 2].includes(ctx.stems.length)) throw Error('Expected one source per page');
      const scene = this.trace(0);
      const [first] = scene;
      const duration = first.duration + (scene[1]?.duration || 0);
      const original = ctx.stems[0].node.buffer;
      // No reads or copies of a source while the offline engine is running.
      const mixed = await ctx.offline.startRendering();
      if (original.numberOfChannels !== 4) throw Error('Expected L/R and two independent rhythm channels');
      const snare = document.getElementById('offbeat').getAttribute('aria-pressed') === 'true';
      const route = document.getElementById('channels').value;
      const stem = original.getChannelData(snare ? 3 : 2);
      const predicted = this.predicted
        ?.map((b, i, list) => {
          if (!b.owned) return null;
          if (!snare) return b;
          const next = list[i + 1];
          return next?.owned ? { t: b.t + (next.t - b.t) / 2 } : null;
        })
        .filter((b) => b && b.t >= base && b.t < base + duration)
        .map((b) => ({ t: b.t - base }));
      if (predicted) {
        const pageBeats = predicted.filter((b) => b.t < original.duration);
        for (const b of pageBeats)
          if (stem[Math.round(b.t * original.sampleRate)] < 0.95) throw Error('Missing click at ' + b.t);
        let peaks = 0;
        for (let i = 0; i < stem.length; ++i) if (stem[i] > 0.99) peaks++;
        if (peaks !== pageBeats.length) throw Error('Click count changed ' + peaks + ' vs ' + predicted.length);
      }
      const sr = ctx.offline.sampleRate;
      let ref;
      let expectedWet = null;
      if (sr === original.sampleRate && !first.loop) {
        // Check every output sample against the original song and the two
        // synthetic channels in memory, independently of Web Audio timing.
        ref = ctx.offline.createBuffer(2, mixed.length, sr);
        expectedWet = new Float32Array(mixed.length);
        for (let i = 0; i < scene.length; i++) {
          const record = scene[i],
            pos = Math.round(record.when * sr),
            offset = Math.round(record.offset * sr);
          const src = ctx.stems[i].node.buffer;
          if (
            i &&
            (offset !== 0 || Math.abs(record.when - first.when - first.duration + first.offset) > 0.000001)
          )
            throw Error('Incorrect join');
          if (pos >= mixed.length) continue;
          const n = Math.min(mixed.length - pos, src.length - offset);
          for (let j = 0; j < 2; j++)
            src.copyFromChannel(ref.getChannelData(j).subarray(pos, pos + n), j, offset);
          src.copyFromChannel(expectedWet.subarray(pos, pos + n), snare ? 3 : 2, offset);
        }
      } else {
        const clean = new OfflineAudioContext(2, ctx.offline.length, sr);
        const source = clean.createBufferSource();
        function stereoCopy(buffer) {
          const out = clean.createBuffer(2, buffer.length, buffer.sampleRate);
          for (let channel = 0; channel < 2; channel++)
            buffer.copyFromChannel(out.getChannelData(channel), channel);
          return out;
        }
        source.buffer = stereoCopy(original);
        source.loop = first.loop;
        source.loopStart = first.from;
        source.loopEnd = first.to;
        source.connect(clean.destination);
        source.start(first.when, first.offset);
        if (scene.length === 2) {
          const extra = clean.createBufferSource();
          if (
            scene[1].offset !== 0 ||
            Math.abs(scene[1].when - first.when - first.duration + first.offset) > 0.000001
          )
            throw Error('Bad join');
          extra.buffer = stereoCopy(ctx.stems[1].node.buffer);
          extra.connect(clean.destination);
          extra.start(scene[1].when, 0);
        }
        // Render the reference in a second pass. Sharing a mutable AudioBuffer
        // between simultaneous render threads can make the comparison unreliable.
        ref = await clean.startRendering();
      }
      const l = mixed.getChannelData(0),
        r = mixed.getChannelData(1);
      const a = ref.getChannelData(0),
        b = ref.getChannelData(1);
      const gain =
        (0.59 * Number(document.getElementById('songLevel').value)) / 100 / Math.max(1, this.peak || 1);
      const debug = [];
      let maxSampleError = 0,
        firstError = -1,
        badFrames = 0;
      const wetGain =
        document.getElementById('click').getAttribute('aria-pressed') === 'true'
          ? +document.getElementById('beatLevel').value * 0.0035
          : 0;
      let power = 0,
        diff = 0,
        max = 0,
        bad = 0,
        energy = 0;
      let last = -sr,
        delta = 0;
      let mismatches = 0,
        compared = 0,
        maxDiff = 0;
      if (this.track && !first.loop && sr === 48000) {
        const clamp = (x) => Math.max(-32768, Math.min(32767, Math.round(x * 32768)));
        const data = this.track.pcm;
        const relative = Math.round((first.offset + base - first.when) * sr);
        for (let t = Math.round(first.when * sr); t < l.length; t++) {
          if ((t + relative) % 8) continue;
          const ix = (t + relative) / 4;
          if (ix >= data.length) break;
          const err = Math.max(Math.abs(clamp(a[t]) - data[ix]), Math.abs(clamp(b[t]) - data[ix + 1]));
          maxDiff = Math.max(maxDiff, err);
          if (err > 1) ++mismatches;
          ++compared;
        }
      }
      const attacks = [];
      for (let i = 0; i < l.length; ++i) {
        const mixedSong = 0.5 * (a[i] + b[i]) * gain;
        const left = route === 'lr' ? r[i] : route === 'rl' ? l[i] : l[i] - a[i] * gain;
        const difference =
          route === 'lr' ? l[i] - mixedSong : route === 'rl' ? r[i] - mixedSong : left - (r[i] - b[i] * gain);
        if (expectedWet) {
          const e = Math.max(Math.abs(difference), Math.abs(left - expectedWet[i] * wetGain));
          maxSampleError = Math.max(e, maxSampleError);
          if (e > 0.00001) {
            if (firstError < 0) firstError = i;
            badFrames++;
          }
        }
        power += a[i] * a[i] + b[i] * b[i];
        energy += l[i] * l[i] + r[i] * r[i];
        diff += left * left;
        max = Math.max(max, Math.abs(l[i]), Math.abs(r[i]));
        delta = Math.max(delta, Math.abs(difference));
        if (
          Math.abs(difference) > 0.05 &&
          (!debug.length || i - debug[debug.length - 1][0] > 30000) &&
          debug.length < 8
        )
          debug.push([i, ...[l[i], r[i], a[i] * gain, b[i] * gain, difference].map((x) => +x.toFixed(4))]);
        if (!Number.isFinite(diff + power + max)) bad++;
        if (Math.abs(left) > 0.055 && i - last > sr * (snare ? 0.17 : 0.075)) {
          attacks.push(i / sr);
          last = i;
        }
      }
      const expected = [];
      if (predicted) {
        let from = first.offset,
          when = first.when;
        do {
          const until = first.loop ? first.to : duration;
          for (const event of predicted)
            if (
              Math.round(event.t * sr) >= Math.round(from * sr) &&
              Math.round(event.t * sr) < Math.round(until * sr) &&
              Math.round((when + event.t - from) * sr) < Math.round((mixed.duration - 0.0005) * sr)
            )
              expected.push(when + event.t - from);
          when += until - from;
          from = first.from;
        } while (first.loop && when < mixed.duration);
      }
      const errors = expected.map((t) => Math.min(...attacks.map((s) => Math.abs(s - t))) * 1000);
      // A resampled impulse exactly at the end can cross threshold a few
      // samples before the cut. Apply the same half-ms margin to both sides.
      const inside = (t) =>
        Math.round(t * sr) >= Math.round((first.when + 0.06) * sr) &&
        Math.round(t * sr) < Math.round((mixed.duration - 0.0005) * sr);
      const observed = attacks.filter(inside);
      const estimated = expected.filter(inside);
      return {
        sr,
        debug,
        stereo: this.track?.audio?.numberOfChannels ?? 2,
        mismatches,
        maxSampleError,
        firstError,
        badFrames,
        compared,
        maxDiff,
        offset: first.offset,
        when: first.when,
        signal: Math.sqrt(power / (2 * l.length)),
        out: Math.sqrt(energy / (2 * l.length)),
        delta,
        beat: Math.sqrt(diff / l.length),
        peak: max,
        bad,
        first: attacks[0],
        expected: estimated.length,
        hits: observed.length,
        misses: errors.filter((e) => e > 1).length,
        maxMs: errors.length ? Math.max(...errors) : 0,
        sample: attacks.slice(0, 3),
        target: expected.slice(0, 3),
      };
    },
  });
  class NoOutput {
    constructor() {
      virtual.attempts++;
      if (virtual.denied) throw Error('Playback disabled for this test');
      this.offline = new OfflineAudioContext(2, Math.round(virtual.seconds * virtual.rate), virtual.rate);
      this.currentTime = 0;
      this.state = 'suspended';
      this.stems = [];
      this.destination = this.offline.destination;
      virtual.contexts.push(this);
    }
    async resume() {
      if (virtual.defer) await new Promise((r) => (virtual.unlock = r));
      if (this.state !== 'closed') this.state = 'running';
    }
    async close() {
      this.state = 'closed';
    }
    createBuffer(...args) {
      return this.offline.createBuffer(...args);
    }
    createGain() {
      return this.offline.createGain();
    }
    createChannelMerger(n) {
      return this.offline.createChannelMerger(n);
    }
    createChannelSplitter(n) {
      return this.offline.createChannelSplitter(n);
    }
    createBufferSource() {
      const node = this.offline.createBufferSource(),
        row = { node };
      const start = node.start.bind(node),
        stop = node.stop.bind(node);
      node.start = (...args) => {
        row.start = args;
        start(...args);
      };
      node.stop = (...args) => {
        row.stop = args;
        stop(...args);
      };
      this.stems.push(row);
      return node;
    }
  }
  for (const key of ['AudioContext', 'webkitAudioContext'])
    Object.defineProperty(window, key, { configurable: false, writable: false, value: NoOutput });
  Object.defineProperty(navigator, 'requestMIDIAccess', { value: undefined, configurable: true });
})();
