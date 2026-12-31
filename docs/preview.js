// SPDX-License-Identifier: AGPL-3.0-or-later
// The package choice controls the same C code in the local timing preview.
const Preview = ((encoded) => {
  'use strict';
  const ranges = {
    smart: { label: 'All styles', min: 80, max: 210, value: 4, hint: 'Use this first if the tempo is unknown.' },
    club: {
      label: 'House & electro',
      min: 100,
      max: 155,
      value: 2,
      hint: 'Keeps fast subdivisions out of a club groove.',
    },
    fast: { label: 'Techno & trance', min: 120, max: 180, value: 1, hint: 'For driving kicks above 120 BPM.' },
    wide: { label: 'Breaks & bass', min: 80, max: 180, value: 3, hint: 'Keeps slower pulses in the search.' },
    high: {
      label: 'Hardtek & hardcore',
      min: 160,
      max: 210,
      value: 5,
      hint: 'Try this if a fast track reads at half tempo.',
    },
  };
  const modes = {
    auto: { label: 'Auto', value: 2, hint: 'Follows a steady beat and adjusts when the tempo drifts.' },
    fixed: {
      label: 'Steady',
      value: 0,
      hint: 'For drum machines and fixed tempos. Ignores short speed changes.',
    },
    vinyl: {
      label: 'Vinyl',
      value: 1,
      hint: 'Follows small speed changes more closely. Can react to syncopation.',
    },
  };
  const rate = 6000,
    pageSeconds = 120,
    seconds = 3 * 60 * 60;
  let instance;
  function run(pcm, range, mode) {
    if (
      !(pcm instanceof Int16Array) ||
      pcm.length < rate * 2 ||
      pcm.length > rate * seconds * 2 ||
      !Object.hasOwn(ranges, range) ||
      !Object.hasOwn(modes, mode)
    )
      throw Error('Choose a valid profile and a longer recording.');
    if (!instance) {
      const binary = Uint8Array.from(atob(encoded), (c) => c.charCodeAt(0));
      instance = new WebAssembly.Instance(new WebAssembly.Module(binary)).exports;
    }
    const beats = [];
    const size = rate * pageSeconds * 2;
    for (let i = 0; i + 8 <= pcm.length; i += size) {
      const chunk = pcm.subarray(i, i + size);
      new Int16Array(instance.memory.buffer, instance.samples(), chunk.length).set(chunk);
      const blocks = Math.floor(chunk.length / 8);
      const n = i ? instance.advance(blocks) : instance.simulate(blocks, ranges[range].value, modes[mode].value);
      if (!n && !i) throw Error('No clock data. Try a longer excerpt.');
      const rows = new Int32Array(instance.memory.buffer, instance.output(), n * 8);
      for (let j = 0; j < rows.length; j += 8) {
        beats.push({
          t: rows[j] / 1500,
          bpm: rows[j + 1] / 120,
          owned: !!rows[j + 2],
          centre: rows[j + 3],
          coast: rows[j + 4],
          lock: !!rows[j + 3],
          hold: !!rows[j + 4],
          input: rows[j + 5] / 10,
          error: rows[j + 6],
          target: rows[j + 7] / 120,
        });
      }
    }
    return beats;
  }

  // Deterministic synthetic drum loop. No embedded recordings.
  function demo(bpm) {
    if (!Number.isFinite(bpm) || bpm < 80 || bpm > 210) throw Error('Demo tempo must be between 80 and 210 BPM.');
    const period = 60 / bpm,
      pcm = new Int16Array(2 * rate * 32);
    let seed = 1977;
    for (let j = 0; j < pcm.length / 2; j++) {
      const t = j / rate,
        index = Math.floor(t / period + 1e-8),
        u = t - index * period;
      seed = (1664525 * seed + 1013904223) >>> 0;
      const noise = seed / 2147483648 - 1;
      const hat = (u + period / 2) % period;
      const kick = Math.sin(2 * Math.PI * (55 * u + 3 * (1 - Math.exp(-60 * u)))) * Math.exp(-15 * u);
      const drum = kick * (index % 4 === 0 ? 0.77 : 0.66) + 0.2 * noise * Math.exp(-80 * u);
      const snare = (index % 2 ? 0.15 : 0.05) * noise * Math.exp(-38 * Math.max(0, u));
      const tick = noise * Math.exp(-74 * hat);
      pcm[2 * j] = quantize(drum + snare + 0.18 * tick);
      pcm[2 * j + 1] = quantize(drum + snare + 0.12 * tick);
    }
    return pcm;
  }
  function quantize(sample) {
    return Math.min(32767, Math.max(-32768, Math.round(sample * 32768)));
  }
  function reduce(buffer) {
    if (buffer.sampleRate !== 48000 || buffer.duration < 6 || ![1, 2].includes(buffer.numberOfChannels))
      throw Error('Choose at least six seconds of mono or stereo audio.');
    const l = buffer.getChannelData(0),
      r = buffer.numberOfChannels === 1 ? l : buffer.getChannelData(1);
    const frames = Math.min(48000 * seconds, Math.floor(l.length / 32) * 32);
    const pcm = new Int16Array(frames / 4);
    for (let t = 0; t < frames; t += 8) {
      pcm[t / 4] = quantize(l[t]);
      pcm[t / 4 + 1] = quantize(r[t]);
    }
    return pcm;
  }

  // A two-hour stereo recording would need several GB at the output rate.
  // Read WAV headers once and decode the same short, aligned pages for analysis
  // and playback. One second of padding gives the 48 kHz resampler context at
  // joins. Only the detector-rate stereo samples survive the analysis pass.
  async function wavReader(file) {
    const head = new DataView(await file.slice(0, 65536).arrayBuffer());
    if (head.byteLength < 44 || head.getUint32(0) !== 0x52494646 || head.getUint32(8) !== 0x57415645) return;
    let byteRate, align;
    for (let at = 12; at + 8 <= head.byteLength;) {
      const chunk = head.getUint32(at),
        size = head.getUint32(at + 4, true);
      if (chunk === 0x666d7420 && size >= 16 && at + 24 <= head.byteLength) {
        if (![1, 3, 65534].includes(head.getUint16(at + 8, true))) return;
        const channels = head.getUint16(at + 10, true);
        const sr = head.getUint32(at + 12, true);
        byteRate = head.getUint32(at + 16, true);
        align = head.getUint16(at + 20, true);
        if (
          ![1, 2].includes(channels) ||
          sr < 8000 ||
          sr > 192000 ||
          align < channels ||
          align > 8 ||
          sr * align !== byteRate
        )
          return;
      }
      if (chunk === 0x64617461 && byteRate && align) {
        const offset = at + 8;
        if (!size || offset + size > file.size) throw Error('The WAV file is incomplete. Try another copy.');
        const frames = Math.floor((size / byteRate) * 1500) * 32;
        const duration = frames / 48000;
        const header = new Uint8Array(head.buffer, 0, offset);
        return {
          duration,
          async read(ctx, from, to) {
            const start = Math.max(0, from - 1);
            const begin = offset + start * byteRate;
            const end = offset + Math.min(size, Math.ceil(to + 1) * byteRate);
            const source = await new Blob([header, file.slice(begin, end)]).arrayBuffer();
            const view = new DataView(source);
            view.setUint32(4, source.byteLength - 8, true);
            view.setUint32(at + 4, end - begin, true);
            const decoded = await ctx.decodeAudioData(source);
            const skip = (from - start) * 48000;
            const count = Math.round((to - from) * 48000);
            if (decoded.length < skip + count)
              throw Error('Truncated WAV data. Export a stereo WAV at 48 kHz and try again.');
            if (!skip && decoded.length === count) return decoded;
            const part = ctx.createBuffer(decoded.numberOfChannels, count, 48000);
            for (let c = 0; c < decoded.numberOfChannels; c++)
              decoded.copyFromChannel(part.getChannelData(c), c, skip);
            return part;
          },
        };
      }
      at += 8 + size + (size & 1);
    }
  }
  function measure(buffer) {
    let peak = 0;
    for (let c = 0; c < buffer.numberOfChannels; c++) {
      const data = buffer.getChannelData(c);
      for (let i = 0; i < data.length; i++) peak = Math.max(peak, Math.abs(data[i]));
    }
    if (!Number.isFinite(peak)) throw Error('Invalid sample values. Try another file.');
    return peak;
  }
  function sections(duration) {
    // Forty seconds keeps the playing and prefetched four-channel buffers
    // below 64 MiB combined. Every boundary is also a four-second loop edge.
    const playback = 40;
    const parts = [];
    let from = 0;
    while (from < duration) {
      const to = duration - from < playback + 6 ? duration : from + playback;
      parts.push({ from, to });
      from = to;
    }
    return parts;
  }
  async function decode(file, progress = () => {}) {
    if (!file?.size) throw Error('Choose a file with at least six seconds of music.');
    if (typeof OfflineAudioContext === 'undefined')
      throw Error('This browser cannot decode audio locally. Try desktop Chrome or Edge.');
    const ctx = new OfflineAudioContext(2, 1, 48000);
    const wav = await wavReader(file);
    if (!wav && file.size > 32 * 1024 * 1024)
      throw Error('Choose a standard PCM WAV, or a compressed file under 32 MB.');
    if (wav) {
      const duration = wav.duration;
      if (duration < 6) throw Error('Choose at least six seconds of mono or stereo audio.');
      if (duration > seconds) throw Error('Select a WAV of three hours or less.');
      const pages = sections(duration);
      const pcm = new Int16Array(Math.round(duration * rate * 2));
      let peak = 0,
        audio;
      const readPage = (i) => wav.read(ctx, pages[i].from, pages[i].to);
      for (let i = 0; i < pages.length; i++) {
        progress(pages[i].from, duration);
        const part = await readPage(i);
        peak = Math.max(measure(part), peak);
        pcm.set(reduce(part), pages[i].from * rate * 2);
        if (pages.length === 1) audio = part;
      }
      progress(duration, duration);
      return { pcm, peak, duration, audio, pages, readPage };
    }
    let audio;
    try {
      audio = await ctx.decodeAudioData(await file.arrayBuffer());
    } catch {
      throw Error('Cannot decode this file. Try a WAV or MP3.');
    }
    if (audio.duration > seconds) throw Error('Select up to three hours of audio.');
    const pcm = reduce(audio);
    const duration = audio.duration;
    // Compressed tracks use native decoding. No re-encoding, gain change or
    // second decode when switching tempo profiles.
    const pages = sections(duration);
    function readPage(i) {
      const { from, to } = pages[i];
      const part = ctx.createBuffer(audio.numberOfChannels, Math.round((to - from) * 48000), 48000);
      for (let c = 0; c < audio.numberOfChannels; c++)
        audio.copyFromChannel(part.getChannelData(c), c, from * 48000);
      return part;
    }
    return { pcm, peak: measure(audio), duration, pages, audio: pages.length === 1 ? audio : null, readPage };
  }
  return { ranges, modes, demo, decode, run, rate, seconds, reduce, wavReader, sections };
})(typeof module === 'undefined' ? previewEngine : require('./preview-engine.js'));
if (typeof module !== 'undefined') module.exports = Preview;
