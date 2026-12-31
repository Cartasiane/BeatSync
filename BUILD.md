# Build and verify BeatSync

The site is plain HTML, CSS and JavaScript. It includes a freestanding WebAssembly build of the BeatSync detector and clock controller and 15 complete Digitone II modules. The source of the bundled Digikit browser transport is in `docs/digikit.js.map`. See [NOTICE](NOTICE) and [NOTICE.digikit](NOTICE.digikit). There is no network dependency at runtime.

## Offline packages

Run these commands from the source root, including after extracting `docs/BeatSync-source.zip`. Use Python 3.9 or newer and Node.js 24. No SDK, physical device or audio output is required for these steps.

```sh
python3 tools/package.py
bash checks/run.sh
```

- Open `BeatSync.html` directly for the self-contained player and installer.
- Use the complete `docs/` directory as the static website. It can be served locally with `python3 -m http.server --bind 127.0.0.1 --directory docs 8000`. Visit [the local site](http://127.0.0.1:8000). Web MIDI needs a supported secure context and permission for SysEx.
- `packages/beatsync-dn2.dkm` is the default All styles + Auto profile. `packages/checksums.json` lists all 15 hashes and the generated files.
- `BeatSync-0.8.2.zip` contains the release. The source ZIP uses an explicit list. It excludes recordings, caches, emulator binaries, proprietary firmware and generated archives.

The packager verifies the embedded modules, writes deterministic ZIP entries and embeds one copy of each download in the offline file. Run `python3 tools/package.py --check` to compare existing artifacts byte for byte with a rebuild. Different compression libraries can produce different archive hashes.

## Rebuild the detector and device modules

The build uses the Digikit 0.17.3 toolchain. Set `SDK` to the absolute path of a prepared [Digikit](https://github.com/ElekLabs/digikit) checkout. The test environment used SDK base revision `108eab88a6ebadfbbe83468d265c1e5674af74b8`, local DN2 OS 1.12 support, its ColdFire compiler, Patchkit at `$SDK/dist/patchkit/patchkit`, the SDK headers and the SDK runtime manifests. Install dependencies as documented by Digikit. Firmware and SDK build outputs are separate prerequisites.

For WebAssembly use a Clang with the wasm32 target and wasm-ld. The reference tools were Clang 22.1.5 and LLD 21.1.3. Set `WASM_CC` and `WASM_LD` if needed. For profiles use Python 3.11+ with tomllib in the SDK tool environment.

```sh
export SDK=/absolute/path/to/digikit
bash tools/build_preview.sh --check
mise -C "$SDK" exec -- python3.12 "$PWD/tools/build_profiles.py" --check
bash checks/run.sh
```

With SDK set, the checks also compile the native test harness with AddressSanitizer and UndefinedBehaviorSanitizer. The native tests include 1,024 changes of the pattern mute mask across all tracks and steps, with the menu open and closed. The clock tests compare native and WebAssembly builds on the same synthetic input for 288 seconds across all profiles. To compare another recording, pass the host executable and a local stereo signed 16-bit little-endian PCM file at 6,000 frames per second to `node checks/long-clock.cjs`. For detector parity take every eighth frame from the 48 kHz stereo source, with no additional filtering.

For intentional source changes, omit `--check` on the two build scripts. The profile builder compiles temporary copies with different initial values. It verifies the SDK module header and the entire file digest. Before accepting a new default build, review the module, rerun conformance and emulator tests and update the reference hash in the build script. Update version and validation records for the new release. Run the packager last.

## Browser checks

Install Playwright for Python and its Chromium and WebKit browser builds. The checks replace the live Web Audio constructor before loading the site. Audio graphs are rendered to memory with OfflineAudioContext. Web MIDI uses a simulated connection. These checks never require a connected instrument.

```sh
python3 checks/browser.py
python3 checks/browser.py --single
```

Set `BS_RESULTS` to a directory for screenshots. The tests cover layouts from 320 to 1440 pixels wide, keyboard controls, local playback, direct links to the reference, all 15 profile downloads, USB review, backup, disconnect and explicit consent. They check the audio graph at 44.1 and 48 kHz, including left/right splits and the offbeat snare.

## Optional coupled emulator

This is a separate SDK integration check. Supply an authorized DN2 1.12 emulator environment with SDK test dependencies, an offline daemon and compatible built modules. The directory named by `BS_MODULES` must contain `dn2-1.12.dkport`, the services `fx.dks`, `machines.dks`, `samples.dks` and `shortcuts.dks`, and the module files `wavetable-dn2.dkm`, `autoeq-dn2.dkm`, `distort-dn2.dkm` and `ott-dn2.dkm`.

```sh
export BS_MODULES=/absolute/path/to/module-builds
export DIGI_EMUD_DN2=/absolute/path/to/digi-emud
BS_CAPTURES="$PWD/screens" bash checks/emulator.sh
```

Use `BS_OLD_DKM` to start with an older BeatSync module on the disposable card. `BS_PROFILES` can restrict the test to a comma-separated list such as `smart-auto,high-fixed`. The test checks emulated USB transfers, byte verification, module load, FX and faults. Set `BS_ADD_SHORTCUTS=1` with a 0.8.0 `BS_OLD_DKM` to rehearse adding the missing service to a disposable card. Digikit discovers new services on a fresh load. The installer unloads the older BeatSync and loads the replacement. Updates from 0.8.1 use reload. With screenshots enabled it also walks the range, speed and input controls.

The optional clock rehearsal requires a daemon configured for simulated external L/R. The local test daemon supplies 32 stereo S16LE frames per block to the input channels and accepts a `BS_RAW` filename. A stock daemon without that fixture cannot run this part. Use a new scratch directory and the same environment as above.

```sh
work="$(mktemp -d)"
node checks/guide-source.cjs "$work/guide.raw"
BS_RAW="$work/guide.raw" BS_PROFILES=smart-auto BS_PRACTICE="$work/controls" bash checks/emulator.sh
```

This check operates the emulated instrument with a generated 150 BPM input. It enables pattern mutes, closes BeatSync during playback and uses FUNC with tracks 1 and 16. It checks that the actual mute bits change while the followed tempo holds away from the loop boundary. It captures the display, sequencer tempo, transport state and step number after each action, including plain TEMPO, FUNC + TEMPO, the sixteen trig LEDs, exit through Settings, the AMP page, shortcut re-entry, HOLD and a running release with ↓. It also samples the TEMPO overlay and allows the normal red beat flash. The physical Digitone II is never contacted.

Run the slow wrap regression with the same daemon and Python with NumPy installed.

```sh
python3 checks/slow-source.py "$work/slow.raw"
BS_RAW="$work/slow.raw" BS_PROFILES=smart-auto BS_SLOW="$work/slow" bash checks/emulator.sh
```

The fixture starts a 120 BPM pattern with a synthetic 85 BPM input. It samples the tempo and running state twice a second for 38 seconds. It requires the last 24 readings to remain within 1 BPM of the source, verifies a live zero cursor and checks that ↓ restores the original tempo. Without a simulated input, the profile capture test also compares the screen after each installation with the screen reached by pressing the numbered keys.
