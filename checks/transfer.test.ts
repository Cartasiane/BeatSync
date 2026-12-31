// Adapted from AutoDigiEQ, AGPL-3.0-or-later. This test uses only the emulator.
import { createRequire } from 'node:module';
import { word, waitClock, viewStackFacts, readTopMenuItems } from '@digi/test-support';
import { emulatorRead } from '@digi/test-support/device';
import { portAnchorAddress } from '@digi/regression/runtime/device-data.ts';
import { pollEmulated } from '@digi/regression/runtime/waits.ts';
import { EmuUsbTransport } from '@digi/dk-session';

import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { runtimeRig } from '@digi/regression/device/runtime-rig.ts';
import { buildCard } from '@digi/regression/runtime/card-store.ts';
import { expectRuntimeBoot } from '@digi/regression/runtime-boot.ts';
import { expect, test } from 'vitest';

test('DN2 browser session installs, verifies and loads on a disposable Digikit card', async () => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'beatsync-card-'));
  const services = process.env.BS_MODULES!;
  const extras = ['wavetable', 'autoeq', 'distort', 'ott'].map((id) => ({
    name: 'modules/' + (id === 'wavetable' ? 'machine' : 'fx') + '/' + id + '.dkm',
    file: path.join(services, id + '-dn2.dkm'),
  }));
  const old = process.env.BS_OLD_DKM;
  const addKeys = !!(old && process.env.BS_ADD_SHORTCUTS);
  const moduleName = old && !addKeys ? 'modules/beatsync-dn2.dkm' : 'modules/tool/beatsync.dkm';
  if (old) extras.push({ name: moduleName, file: old });
  let rt;
  try {
    const card = await buildCard('dn2', {
      dir,
      modules: [
        { name: 'ports/dn2-1.12.dkport', file: path.join(services, 'dn2-1.12.dkport') },
        ...['fx', 'machines', 'samples', 'shortcuts'].filter(id => !addKeys || id !== 'shortcuts').map((id) => ({
          name: 'services/' + id + '.dks',
          file: path.join(services, id + '.dks'),
        })),
        ...extras,
      ],
      selection: extras.map((m) => m.name),
    });
    rt = await runtimeRig('dn2', 'BeatSync', {
      lifecycle: 'fresh',
      fresh: true,
      image: { kind: 'daemon', patchSet: 'sample-tracks' },
      dsp: 'sharc',
      safety: { policy: 'off' },
      cards: { cardImage: async () => card },
    }).runtime();
    await expectRuntimeBoot(rt);

    const { session } = rt;
    const require = createRequire(import.meta.url);
    const base = path.join(process.env.BS_ROOT!, 'docs');
    const Transfer = require(path.join(base, 'transfer.js'));
    const wire = new EmuUsbTransport((method, params) => session.client.call(method, params));
    const name = 'Elektron Digitone II';
    const input = { id: 'in', name, state: 'connected', onmidimessage: null as any };
    const output = {
      id: 'out',
      name,
      state: 'connected',
      send: async (msg: Uint8Array) => {
        await wire.send(msg);
        const data = await wire.recv(4000);
        if (data) input.onmidimessage?.({ data });
      },
    };
    const access = {
      sysexEnabled: true,
      inputs: new Map([['in', input]]),
      outputs: new Map([['out', output]]),
    };
    const pair = Transfer.pairs(access)[0];
    const connection = await Transfer.open(access, pair, () => {
      throw Error('Unexpected disconnect');
    });
    const s = connection.session;
    const profiles = require(path.join(base, 'profiles.js'));
    try {
      const previous = await s.modules();
      expect(previous).toHaveLength(old ? 5 : 4);
      expect((await session.status()).audio.sink_connected).toBe(false);
      console.log(
        'Before upload',
        previous.map((m) => m.name),
        JSON.stringify(await s.info()).slice(0, 580),
      );
      const anchor = (name: string) => portAnchorAddress('dn2', session.options.firmware, name);
      const worker = await word(session, anchor('cf.rtos.value.bgworker.cell'));
      await pollEmulated(
        session,
        () => word(session, worker + 0x18),
        (w) => w === anchor('cf.rtos.value.bgworker.tcb'),
        { emulatedMs: 30000, message: 'The emulated instrument is idle' },
      );
      const keys = process.env.BS_PROFILES?.split(',') || Object.keys(profiles);
      let previousBytes = old ? fs.readFileSync(old) : undefined;
      const captures = process.env.BS_CAPTURES;
      const tap = (key: string) => rt.ui.tap(key, { holdMs: 40, until: { drained: true } });
      const read = emulatorRead(session);
      if (captures) fs.mkdirSync(captures, { recursive: true });
      const lesson = process.env.BS_PRACTICE;
      if (lesson) {
        // Only a disposable card in the external-input emulator. No MIDI port.
        expect(keys).toEqual(['smart-auto']);
        expect(process.env.BS_RAW).toBeTruthy();
        fs.mkdirSync(lesson, { recursive: true });
      }
      if (addKeys) {
        // Test-only preparation on the disposable card. The website only
        // checks the service and never installs system files.
        await expect(Transfer.review(s, pair.device, keys[0])).rejects.toThrow(/Shortcuts/);
        const dks = new Uint8Array(fs.readFileSync(path.join(services, 'shortcuts.dks')));
        await s.put('services/shortcuts.dks', dks);
        await Transfer.checkCopy(s, 'services/shortcuts.dks', dks);
      }
      for (const [i, k] of keys.entries()) {
        const plan = await Transfer.review(s, pair.device, k);
        expect(plan.path).toBe(moduleName);
        expect(plan.active).toBe(!!previousBytes);
        expect(plan.same).toBe(false);
        if (previousBytes) expect(Buffer.from(plan.previous.bytes)).toEqual(previousBytes);
        else expect(plan.previous).toBeUndefined();
        previousBytes = Buffer.from(profiles[k].bytes, 'base64');
        expect(Buffer.from(plan.bytes)).toEqual(previousBytes);
        const progress: number[] = [];
        await Transfer.install(s, plan, (_: string, x: number) => progress.push(x));
        expect(progress.at(-1)).toBe(1);
        const identical = await Transfer.review(s, pair.device, k);
        expect(identical.same).toBe(true);
        expect(identical.required).toBe(0);
        if (!i) await Transfer.install(s, identical);
        await Transfer.load(s, plan);
        const loaded = await s.modules();
        expect(loaded.map((m) => m.name).sort()).toEqual(
          [...new Set([...previous.map((m) => m.name), 'tak/beatsync'])].sort(),
        );
        expect(loaded.every((m) => !m.faults && !m.guard_off)).toBe(true);
        expect(loaded.flatMap((m) => m.effects).filter((f) => f.running)).toHaveLength(3);
        if (lesson) {
          const rowsByKey: { name: string; bpm: number; step: number; running: number }[] = [];
          const cycle = async (label: string, ms: number) => {
            // Observe the complete step cycle. Cursor 0 also occurs while
            // the sequencer runs. Only the transport words indicate stop.
            const output: number[][] = [];
            for (let j = 0; j < ms; j += 20) {
              await waitClock(rt.clock, 20);
              output.push(
                await Promise.all(
                  [0x4664bf48, 0x402a132c, 0x42c5b964, 0x42c5b994, 0x42c5b918].map((p) => word(session, p)),
                ),
              );
            }
            fs.writeFileSync(path.join(lesson, label + '.json'), JSON.stringify(output));
            for (const row of output) expect(row[3] | row[4]).toBeTruthy();
            expect(new Set(output.map((row) => row[2] >>> 24)).size).toBe(16);
          };
          const view = async (name: string, delay = 220) => {
            await waitClock(rt.clock, delay);
            const status = await session.status();
            expect(status.audio.sink_connected).toBe(false);
            expect(status.audio.dsp_tiers.traps).toBe(0);
            await session.expectNoFault(name);
            const bpm = (await word(session, 0x402a132c)) / 120;
            const step = (await word(session, 0x42c5b964)) >>> 24;
            const running = (await word(session, 0x42c5b994)) | (await word(session, 0x42c5b918));
            const moving = /^[0][4-8]-/.test(name);
            expect(!!running).toBe(moving);
            if (!moving) expect(step).toBe(0);
            rowsByKey.push({ name, bpm, step, running });
            fs.writeFileSync(path.join(lesson, name + '.png'), await session.framePng());
            fs.writeFileSync(path.join(lesson, 'steps.json'), JSON.stringify(rowsByKey, null, 2));
            console.log('Practice', name, bpm, step, running);
            return bpm;
          };
          const openShortcut = () => rt.ui.tap('TEMPO', { held: 'FUNC', holdMs: 40, until: { drained: true } });
          const leds = async (base: number) => {
            const words = await Promise.all([0,4,8,12,16].map(i => word(session, (base & ~3) + i)));
            return words.flatMap(v => [v >>> 24, (v >>> 16) & 255, (v >>> 8) & 255, v & 255])
              .slice(base & 3, (base & 3) + 16);
          };
          const tempoLed = async (label: string, expected: number) => {
            // The stock red flash has priority on the beat.
            const samples: number[] = [];
            for (let i = 0; i < 10; ++i) {
              const active = (await word(session, 0x466b8494)) >>> 24;
              const raw = ((await word(session, 0x466b845c)) >>> 8) & 255;
              samples.push(active ? raw : 0);
              if (samples.at(-1) === expected) break;
              await waitClock(rt.clock, 25);
            }
            console.log('tempo light', label, samples);
            expect(samples).toContain(expected);
          };
          const grid = async (label: string, visible: boolean) => {
            const active = await leds(0x466b848c + 25);
            const colors = await leds(0x466b8456 + 25);
            console.log('trigs', label, active.join(''), colors.join(','));
            expect(active).toEqual(Array(16).fill(visible ? 1 : 0));
            return colors;
          };
          await tap('RECORD');
          for (const step of [1, 5, 9, 13]) await tap('TRIG ' + step);
          await tap('RECORD');
          const initial = await view('00-stopped');
          await tap('TEMPO');
          expect(await view('00-normal-tempo')).toBe(initial);
          await tap('NO');
          await openShortcut();
          expect(await view('00-shortcut')).toBe(initial);
          await tempoLed('listening', 0x71);
          const defaults = await grid('open',true);
          expect(defaults.slice(0,5)).toEqual([0x71,0x71,0x71,1,0x71]);
          expect(defaults.slice(12)).toEqual([1,0x21,1,0x71]);
          for (const n of [4,11,13,16]) await tap('TRIG '+n);
          await view('00-help');
          const toggles = await grid('options',true);
          for (const n of [4,11,13,16]) expect(toggles[n-1]).toBe(0x21);
          for (const n of [4,11,16]) await tap('TRIG '+n);
          await tap('NO');
          expect(await view('00-return')).toBe(initial);
          await grid('closed',false);
          await tap('SETTINGS');
          await view('01-settings');
          const rows = await readTopMenuItems(read, viewStackFacts('dn2')!);
          expect(rows).toBeGreaterThan(0);
          for (let n = 1; n < rows; ++n) await tap('DOWN');
          await view('01-selected');
          await tap('YES');
          await view('02-listening');
          expect(await view('02-bpm', 5000)).toBe(initial);
          await tap('UP');
          expect(await view('03-up')).toBe(initial);
          await tempoLed('armed', 0x51);
          await tap('PLAY');
          await view('04-play', 1800);
          expect(Math.abs((await view('04-lock', 7800)) - 150)).toBeLessThan(2);
          await tap('TRIG 1');
          expect(await view('05-range')).toBe(initial);
          await tap('TRIG 5');
          expect(await view('06-tracking')).toBe(initial);
          await cycle('released-clock', 5000);
          await view('06-bpm', 200);
          await tap('UP');
          await view('07-up', 1400);
          expect(Math.abs((await view('07-lock', 8600)) - 150)).toBeLessThan(2);
          // Leave both pages, use the stock synth controls for complete
          // pattern cycles, then re-enter without UP or another PLAY.
          await tap('NO');
          expect(Math.abs((await view('07-hidden')) - 150)).toBeLessThan(2);
          await tap('NO');
          expect(Math.abs((await view('07-home')) - 150)).toBeLessThan(2);
          // Quick mute follows the most recently selected mute scope.
          // Global mute alone doesn't reproduce the stored-tempo write.
          await rt.ui.hold('FUNC', true, { drained: true });
          await tap('TRK');
          await waitClock(rt.clock, 65);
          await tap('TRK');
          await rt.ui.hold('FUNC', false, { drained: true });
          await waitClock(rt.clock, 100);
          const chord = (key: string) =>
            rt.ui.tap(key, { held: 'FUNC', holdMs: 50, until: { drained: true } });
          await chord('TRK');
          await waitClock(rt.clock, 150);
          const mutes = async () => (await word(session, 0x4058f888)) >>> 16;
          expect(await mutes()).toBe(0);
          for (const track of [1, 16]) {
            for (const muted of [true, false]) {
              // Avoid step 1, where loop recovery alone could mask the bug.
              let ready = false;
              for (let i = 0; i < 48; i++) {
                const step = (await word(session, 0x42c5b964)) >>> 24;
                if (step >= 4 && step <= 11) {
                  ready = true;
                  break;
                }
                await waitClock(rt.clock, 40);
              }
              expect(ready).toBe(true);
              await chord('TRIG ' + track);
              expect(await mutes()).toBe(muted ? 1 << (track - 1) : 0);
              const tag = '07-' + (muted ? 'mute-' : 'unmute-') + track;
              expect(Math.abs((await view(tag, 450)) - 150)).toBeLessThan(2);
              await tempoLed(tag, 0x21);
            }
          }
          await tap('AMP');
          await view('07-amp');
          await grid('background',false);
          await cycle('follow-clock', 4000);
          await tempoLed('locked behind AMP', 0x21);
          await openShortcut();
          expect(Math.abs((await view('07-resume')) - 150)).toBeLessThan(2);
          await grid('reopen',true);
          await tap('TRIG 7');
          await view('07-hold');
          await tempoLed('hold', 0x41);
          expect((await grid('hold',true))[6]).toBe(0x21);
          await tap('TRIG 7');
          await tap('DOWN');
          expect(await view('08-down')).toBe(initial);
          await tap('STOP');
          expect(await view('09-stop')).toBe(initial);
          await tap('NO');
          await view('10-exit');
          await grid('exit',false);
          await tempoLed('normal', 0);
        }
        const slow = process.env.BS_SLOW;
        if (slow) {
          // 85 BPM puts one quarter above the stale-cursor timeout. A valid
          // wrap through raw cursor 0 must not silently disarm the clock.
          expect(keys).toEqual(['smart-auto']);
          expect(process.env.BS_RAW).toBeTruthy();
          fs.mkdirSync(slow, { recursive: true });
          const tempo = async () => (await word(session, 0x402a132c)) / 120;
          const initial = await tempo();
          expect(initial).toBe(120);
          await tap('RECORD');
          for (const step of [1, 5, 9, 13]) await tap('TRIG ' + step);
          await tap('RECORD');
          await tap('SETTINGS');
          await waitClock(rt.clock, 250);
          const rows = await readTopMenuItems(read, viewStackFacts('dn2')!);
          expect(rows).toBeGreaterThan(0);
          for (let n = 1; n < rows; ++n) await tap('DOWN');
          await tap('YES');
          await waitClock(rt.clock, 6800);
          await tap('UP');
          await tap('PLAY');
          const states = [];
          for (let frame = 1; frame <= 76; ++frame) {
            await waitClock(rt.clock, 500);
            const status = await session.status();
            expect(status.audio.sink_connected).toBe(false);
            expect(status.audio.dsp_tiers.traps).toBe(0);
            await session.expectNoFault('Slow clock');
            const step = (await word(session, 0x42c5b964)) >>> 24;
            const running = (await word(session, 0x42c5b994)) | (await word(session, 0x42c5b918));
            expect(running).toBeTruthy();
            const bpm = await tempo();
            states.push({ seconds: frame / 2, step, bpm });
            fs.writeFileSync(path.join(slow, 'slow.json'), JSON.stringify(states, null, 2));
          }
          fs.writeFileSync(path.join(slow, 'lock.png'), await session.framePng());
          await tap('DOWN');
          await waitClock(rt.clock, 300);
          expect(await tempo()).toBe(initial);
          await tap('STOP');
          expect(states.some((s) => s.step === 0)).toBe(true);
          for (const s of states.slice(-24)) expect(Math.abs(s.bpm - 85)).toBeLessThan(1);
        }
        if (captures) {
          await tap('SETTINGS');
          await waitClock(rt.clock, 250);
          const rows = await readTopMenuItems(read, viewStackFacts('dn2')!);
          expect(rows).toBeGreaterThan(0);
          for (let n = 1; n < rows; ++n) await tap('DOWN');
          await tap('YES');
          await waitClock(rt.clock, 400);
          fs.writeFileSync(path.join(captures, k + '.png'), await session.framePng());
          if (i === 0) {
            await tap('TRIG 16');
            await waitClock(rt.clock, 120);
            fs.writeFileSync(path.join(captures, 'help.png'), await session.framePng());
            await tap('TRIG 16');
          }
          if (k === 'smart-auto') {
            // Check the exact key order in the website's profile exercise.
            // The PULSE page is a sixth range. It has no music tracker.
            const cycle = path.join(captures, 'keys');
            fs.mkdirSync(cycle, { recursive: true });
            const save = async (id: string) => {
              await waitClock(rt.clock, 150);
              fs.writeFileSync(path.join(cycle, id + '.png'), await session.framePng());
            };
            for (const r of ['smart', 'fast', 'club', 'wide', 'pulse', 'high']) {
              if (r === 'pulse') await save(r);
              else
                for (const m of ['auto', 'vinyl', 'fixed']) {
                  await save(r + '-' + m);
                  await tap('TRIG 5');
                }
              await tap('TRIG 1');
            }
            await save('wrapped');
            await tap('RIGHT');
            await save('left-input');
            await tap('RIGHT');
            await save('right-input');
            await tap('LEFT');
            await tap('LEFT');
            await save('stereo-input');
            await tap('LEFT');
            await save('right-from-stereo');
            await tap('RIGHT');
            await save('back-to-stereo');
            if (!process.env.BS_RAW) {
              const screen = (id: string) => fs.readFileSync(path.join(cycle, id + '.png'));
              for (const id of ['wrapped', 'stereo-input', 'back-to-stereo'])
                expect(screen(id)).toEqual(screen('smart-auto'));
              expect(screen('left-input')).not.toEqual(screen('right-input'));
              expect(screen('right-from-stereo')).toEqual(screen('right-input'));
            }
          }
          await tap('NO');
          await waitClock(rt.clock, 150);
          await tap('NO');
          await waitClock(rt.clock, 200);
        }
        const status = await session.status();
        expect(status.audio.sink_connected).toBe(false);
        expect(status.audio.dsp_tiers.traps).toBe(0);
        await session.expectNoFault('BeatSync ' + k);
        console.log('Verified profile on a disposable DN2 card', k, plan.bytes.length);
      }
      if (captures && keys.includes('smart-auto') && !process.env.BS_RAW) {
        for (const key of keys) {
          const installed = fs.readFileSync(path.join(captures, key + '.png'));
          const selected = fs.readFileSync(path.join(captures, 'keys', key + '.png'));
          expect(installed).toEqual(selected);
        }
      }
    } finally {
      await connection.close();
    }
  } finally {
    await rt?.close();
    fs.rmSync(dir, { recursive: true, force: true });
  }
});
