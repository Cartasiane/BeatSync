// SPDX-License-Identifier: AGPL-3.0-or-later
// One source per section carries L, R, click and snare on the same audio frames.
const BeatPlayer = (() => {
  'use strict';

  function songBuffer(ctx, pcm, rate) {
    // The synthetic loop is generated at the detector rate. Upsample that
    // exact signal so the low-rate demo also plays on WebKit.
    const frames = pcm.length / 2;
    const out = ctx.createBuffer(2, frames * 2, rate * 2);
    for (let c = 0; c < 2; ++c) {
      const data = out.getChannelData(c);
      for (let j = 0; j < frames; ++j) {
        const a = pcm[2 * j + c];
        const b = pcm[2 * ((j + 1) % frames) + c];
        data[2 * j] = a / 32768;
        data[2 * j + 1] = (a + b) / 65536;
      }
    }
    return out;
  }

  // Both 12 kHz and 48 kHz have integral frames per sequencer block.
  // Preserve drift, missed beats and holdovers. No BPM grid or phase correction.
  function cueTime(events, index, snare) {
    const hit = events[index];
    if (!hit.owned) return null;
    if (!snare) return hit.t;
    const next = events[index + 1];
    return next?.owned ? (hit.t + next.t) / 2 : null;
  }
  function multitrack(ctx, song, events, base = 0) {
    const sr = song.sampleRate;
    // Two independent mono voices. The routing matrix selects one without
    // restarting playback, even when the tempo changes inside a loop.
    const out = ctx.createBuffer(4, song.length, sr);
    song.copyFromChannel(out.getChannelData(0), 0);
    song.copyFromChannel(out.getChannelData(1), song.numberOfChannels === 1 ? 0 : 1);
    const data = out.getChannelData(2);
    const offbeats = out.getChannelData(3);
    const tick = new Float32Array(Math.floor(sr * 0.052));
    for (let i = 0; i < tick.length; ++i) {
      const u = i / sr;
      const transient = Math.cos(2 * Math.PI * 2330 * u) * Math.exp(-u * 230);
      const body = Math.cos(2 * Math.PI * 1300 * u) * Math.exp(-u * 93);
      tick[i] = (0.35 * transient + 0.65 * body) * Math.min(1, (tick.length - i) / (sr * 0.006));
    }
    // Original, zero-attack synthetic snare with a pitched shell and noise wires.
    const snare = new Float32Array(Math.round(sr * 0.16));
    let seed = 5149,
      last = 0,
      damped = 0;
    for (let i = 0; i < snare.length; ++i) {
      const t = i / sr;
      seed = (Math.imul(seed, 1664525) + 1013904223) >>> 0;
      const noise = seed / 2147483648 - 1;
      damped += (noise - damped) * Math.min(1, 20000 / sr);
      const wires = (damped - 0.36 * last) * Math.exp(-23 * t);
      last = damped;
      const shell =
        Math.cos(2 * Math.PI * (181 * t + 0.77 * (1 - Math.exp(-100 * t)))) * Math.exp(-33 * t) +
        0.48 * Math.cos(2 * Math.PI * 327 * t) * Math.exp(-41 * t);
      snare[i] = 0.97 * Math.tanh(0.9 * shell + 1.22 * wires) * Math.min(1, (snare.length - i) / (sr * 0.01));
    }
    snare[0] = 1;
    function add(channel, sound, time) {
      if (time === null) return;
      const frame = Math.round((time - base) * sr);
      if (frame >= channel.length || frame + sound.length <= 0) return;
      channel.set(sound.subarray(Math.max(0, -frame), channel.length - frame), Math.max(frame, 0));
    }
    for (let i = 0; i < events.length; ++i) {
      add(data, tick, cueTime(events, i, false));
      add(offbeats, snare, cueTime(events, i, true));
    }
    return out;
  }

  function schedule(ctx, destination, audio, at, start, loop, levels) {
    const round = (t) => Math.round(t * audio.sampleRate) / audio.sampleRate;
    const offset = round(start);
    const node = ctx.createBufferSource();
    const split = ctx.createChannelSplitter(4);
    const music = ctx.createChannelMerger(2);
    const gains = [ctx.createGain(), ctx.createGain()];
    node.buffer = audio;
    if (loop) {
      node.loop = true;
      node.loopStart = round(loop.from);
      node.loopEnd = round(loop.to);
    }
    node.connect(split);
    split.connect(music, 0, 0);
    split.connect(music, 1, 1);
    music.connect(gains[0]);
    function stop() {
      node.onended = null;
      for (const gain of gains) {
        gain.gain.cancelScheduledValues(ctx.currentTime);
        gain.gain.setTargetAtTime(0, ctx.currentTime, 0.001);
      }
      node.stop(ctx.currentTime + 0.006);
    }
    const routing = [];
    function gate(input, output, channel, enabled) {
      const control = ctx.createGain();
      input.connect(control);
      control.connect(output, 0, channel);
      routing.push([control.gain, enabled]);
    }
    function route(signal, isSong) {
      // Explicit speaker downmix preserves both channels of a stereo song
      // in split mode. Stereo mode leaves the original panorama intact.
      gate(signal, destination, 0, (v) => v.route === 'stereo');
      const mono = ctx.createGain(),
        merge = ctx.createChannelMerger(2);
      mono.channelCount = 1;
      mono.channelCountMode = 'explicit';
      mono.channelInterpretation = 'speakers';
      signal.connect(mono);
      gate(mono, merge, 0, (v) => v.route === (isSong ? 'lr' : 'rl'));
      gate(mono, merge, 1, (v) => v.route === (isSong ? 'rl' : 'lr'));
      merge.connect(destination);
    }
    function setLevels(v, initial = false) {
      function assign(param, value) {
        if (initial) param.value = value;
        else param.setTargetAtTime(value, ctx.currentTime, 0.005);
      }
      assign(gains[0].gain, v.music);
      assign(gains[1].gain, v.beat);
      for (const [param, test] of routing) assign(param, +test(v));
    }
    route(gains[0], true);
    for (let j = 0; j < 2; ++j) {
      const voice = ctx.createGain();
      split.connect(voice, j + 2);
      voice.connect(gains[1]);
      routing.push([voice.gain, (v) => v.voice === (j ? 'snare' : 'click')]);
    }
    route(gains[1], false);
    setLevels(levels, true);
    node.start(at, offset);
    return {
      song: node,
      stop,
      setLevels,
      position() {
        const value = offset + Math.max(0, ctx.currentTime - at);
        if (loop && value >= loop.to) return loop.from + ((value - loop.from) % (loop.to - loop.from));
        return Math.min(audio.duration, value);
      },
    };
  }

  function create(onUpdate, onError) {
    let context, track, beats, graph, queued, loop, pages;
    const cache = new Map();
    let cursor = 0,
      active = false,
      token = 0,
      animation = 0;
    let music = 0.8,
      metronome = 0.85,
      route = 'stereo',
      voice = 'click';
    // Reserve headroom even for decoded lossy files with samples above unity.
    const levels = () => ({
      music: (0.59 * music) / Math.max(1, track?.peak || 1),
      beat: 0.35 * metronome,
      route,
      voice,
    });
    const here = () => (graph ? graph.base + graph.position() : cursor);
    function update() {
      cancelAnimationFrame(animation);
      onUpdate(here(), active, loop);
      if (active) animation = requestAnimationFrame(update);
    }
    function halt() {
      ++token;
      cursor = here();
      active = false;
      graph?.stop();
      queued?.stop();
      graph = queued = null;
    }
    function pause() {
      halt();
      update();
    }
    function prepare(i) {
      if (cache.has(i)) return cache.get(i);
      const page = pages[i],
        selected = track,
        ctx = context,
        rows = beats;
      // AudioBuffer is independent of the graph. Reuse just the current
      // and upcoming page for seeks and repeated four-second comparisons.
      const ready = (async () => {
        const song =
          selected.audio ||
          (selected.readPage ? await selected.readPage(i) : songBuffer(ctx, selected.pcm, selected.rate));
        const audio = multitrack(ctx, song, rows, page.from);
        return { audio, base: page.from, index: i };
      })();
      if (cache.size >= 2) cache.delete(cache.keys().next().value);
      cache.set(i, ready);
      ready.catch(() => {
        if (cache.get(i) === ready) cache.delete(i);
      });
      return ready;
    }
    function startPage(page, at, start, id) {
      const base = page.base;
      const repeat = loop && { from: loop.from - base, to: loop.to - base };
      const item = schedule(context, context.destination, page.audio, at, start - base, repeat, levels());
      item.base = base;
      item.index = page.index;
      item.end =
        at + page.audio.duration - Math.round((start - base) * page.audio.sampleRate) / page.audio.sampleRate;
      item.song.onended = () => {
        if (id !== token || graph !== item) return;
        if (queued) {
          graph = queued;
          queued = null;
          queueNext(id);
        } else {
          const finished = item.index === pages.length - 1;
          halt();
          cursor = pages[item.index].to;
          if (!finished) onError('The next section is still loading. Press Play to continue.');
        }
        update();
      };
      return item;
    }
    // Queue the next pair against the same audio timeline, without using
    // wall time or a UI repaint to trigger playback at a section boundary.
    async function queueNext(id) {
      const current = graph;
      if (loop || current.index + 1 >= pages.length) return;
      try {
        const next = await prepare(current.index + 1);
        if (id !== token || graph !== current) return;
        if (context.currentTime >= current.end) return;
        queued = startPage(next, current.end, next.base, id);
      } catch (e) {
        if (id === token && graph === current)
          onError('Could not read the next section. Reopen your file to retry.');
      }
    }
    async function scheduleCurrent(id) {
      if (cursor >= track.duration - 1 / 12000) cursor = 0;
      if (loop && (cursor < loop.from || cursor >= loop.to)) cursor = loop.from;
      const i = pages.findIndex((p) => cursor < p.to);
      const page = await prepare(i);
      if (id !== token) return;
      if (!loop && i + 1 < pages.length && pages[i].to - cursor < 3) await prepare(i + 1);
      if (id !== token) return;
      graph = startPage(page, context.currentTime + 0.024, cursor, id);
      await queueNext(id);
    }
    async function play() {
      if (!track || active) return;
      const id = ++token;
      active = true;
      update();
      try {
        if (!context || context.state === 'closed') {
          const Context = window.AudioContext || window.webkitAudioContext;
          if (!Context) throw Error('Web Audio is unavailable. Try a current Chrome, Edge or Safari tab.');
          context = new Context({ latencyHint: 'interactive' });
        }
        if (context.state !== 'running') await context.resume();
        if (id !== token) return;
        if (context.state !== 'running') throw Error('Audio is paused by the browser. Press Play to retry.');
        await scheduleCurrent(id);
        update();
      } catch (e) {
        if (id !== token) return;
        pause();
        onError(e.message || 'The browser could not start playback. Try pressing Play again.');
      }
    }
    function seek(at, repeat = loop) {
      if (!track) return;
      const wasPlaying = active;
      halt();
      loop = repeat;
      cursor = Math.min(track.duration, Math.max(0, at));
      if (wasPlaying && cursor < track.duration) play();
      else update();
    }
    function load(next, events, at) {
      const changed = next !== track;
      const wasPlaying = active;
      halt();
      if (changed || at != null) loop = null;
      cache.clear();
      track = next;
      pages = next.pages || [{ from: 0, to: next.duration }];
      beats = events;
      cursor = Math.min(at ?? cursor, track.duration);
      if (wasPlaying && cursor < track.duration) play();
      else update();
    }
    function close() {
      pause();
      cache.clear();
      context?.close().catch(() => {});
      context = null;
    }
    return {
      load,
      seek,
      play,
      pause,
      close,
      here,
      get active() {
        return active;
      },
      get loop() {
        return loop;
      },
      mix(songLevel, clickLevel, channels, sound) {
        music = songLevel;
        metronome = clickLevel;
        route = channels;
        voice = sound;
        graph?.setLevels(levels());
        queued?.setLevels(levels());
      },
    };
  }
  return { create, multitrack, songBuffer, schedule, cueTime };
})();
if (typeof module !== 'undefined') module.exports = BeatPlayer;
