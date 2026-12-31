# BeatSync 0.8.2 validation

**Experimental release candidate for Digitone II OS 1.12 and Digikit 0.17.3.** The tests used host models, offline browsers and an emulator. The physical instrument and analog signal path still need a rehearsal before live use.

## Quick mute regression

The failure reproduced after hiding BeatSync and pressing **FUNC + 1** in magenta pattern mute mode. OS 1.12 can reapply the stored pattern tempo at the moment the mute changes, even halfway through a bar. BeatSync 0.8.1 treated that write as a manual tempo change and released sync. Green global mutes take a different path.

The test started with a 120 BPM pattern and a 150 BPM external input. Two tracks played the same short sound on quarter notes so a marker remained audible after muting either track. The comparison used actual master attacks and the recorded reference.

| With BeatSync hidden | 0.8.1 | 0.8.2 |
| --- | ---: | ---: |
| Tempo after muting track 1 | 120 BPM | 150.025 BPM |
| Master attacks during 10 reference beats | 8 | 10 |
| Largest absolute offset while track 1 was muted | 176.7 ms | 1.0 ms |

- With 0.8.2, all five attacks after unmuting track 1 and all six with track 2 muted were within 1 ms of the reference. A separate sequence toggled every pattern mute twice. Sections with both programmed tracks muted were excluded from audio scoring.
- The host regression covers 1,024 mute changes across 16 tracks, 16 steps, both directions and both menu states. It also checks pattern changes, the stored tempo, transport, clock source and manual adjustment. In an emulator run, deliberately turning the tempo encoder released sync and the chosen 117 BPM remained after STOP.
- The fix observes the pattern and its mute mask. It does not intercept FUNC or write mute data. It restores the followed rate only for an exact reset to the saved tempo under the conditions described in the [instrument reference](modules/tool/tak/beatsync/README.md#live-clock-protection). Release sync with ↓ before manually setting that same tempo at the instant of a mute or loop boundary.

### Global mute cross-check

Three extra 150 BPM runs toggled track 1 ten times using green global mutes before the single-track tests. Each sampled tempo 760 times with BeatSync hidden. All three retained sync. Strict diagnostic checks flagged the following observations.

- In the first run, the device block counter advanced by one more block than the audio capture counter. The recorded WAV length agreed with the audio counter, and no missing blocks were reported. This run is excluded from the timing result below.
- In the second run, the counters agreed. The master matched all 71 complete reference beats while hidden, within 1.33 ms. After reopening BeatSync, one reading caught the stored 120 BPM at step 1, between two readings of 150.017 BPM. This failed a check requiring every sample to stay within 1 BPM. The write trace shows the normal loop-boundary restore followed by the correction. All 12 complete beats after reopening still matched within 1.33 ms.
- The third run shifted the start time. Two samples with the menu hidden caught the same step 1 write, once during a mute and once after unmuting. In each case the next reading, 38 ms later, was back within 1 BPM of 150. All 71 complete beats in the hidden interval matched the recorded reference within 0.67 ms.

The test distinguishes a momentary OS tempo write from losing clock control and continuing at the saved tempo. BeatSync corrects the former in the UI task. It cannot prevent the OS from issuing that write.

## Recorded master and processing load

With all 16 Wavetable tracks, AutoEQ, Distort and OTT running, the coupled emulator captured 24.58 seconds of stereo master at 48 kHz against a 170 BPM music excerpt. Six pattern mute changes on tracks 1 and 16 were confirmed in the mask. The hidden playback interval covered 12.08 seconds. All 33 complete reference beats in that interval had unique master attacks. Timing used the same 12 ms envelope rise on both signals, with no fitted time shift.

| Measurement | 0.8.2 |
| --- | ---: |
| Absolute attack error, median / 95th percentile / maximum | 4.33 / 7.33 / 9.33 ms |
| Emulated control CPU, average / peak over 46 windows | 68.14% / 69.26% |
| DSP units used per block | 82,500 of 92,796 |
| Free DSP capacity | 10,296 units (11.1%) |
| Missing blocks, clipped samples, traps, guard hits, module faults | 0 |

STOP restored 120 BPM. The next PLAY kept that tempo. CPU estimates come from emulator counters. The DSP figure measures allocated instructions per block.

## Detector and distribution checks

- The host comparison reproduced 189,744 clock events across 223 files and 21,825 events on the continuous two-hour set. Those timelines matched the earlier baseline exactly. This checks for regressions. The earlier accuracy limits still apply, including ten tracks that never reached confirmation.
- All 15 profiles rebuilt byte for byte and passed emulated USB installation, read-back and loading on a disposable card with the other modules present. Separate tests covered an update from 0.8.1 and a migration from 0.8.0 with Shortcuts added to the test card first.
- 69 JavaScript tests passed. The native checks used address and undefined behavior sanitizers. The native and browser clocks matched on 11,496 synthetic events across all profiles. Chromium and WebKit checked the site and standalone player, including stereo, both channel splits, click and snare timing, downloads, backup, consent and disconnect. Audio rendered offline.
- The default All styles + Auto module is 34,628 bytes. SHA-256 is `1cfcac35d01bba185d99a4cbfd0966666db5eb300d3a0df32105d989e79bb7f7`. See the [profile checksums](https://github.com/Cartasiane/BeatSync/blob/main/packages/checksums.json) and [build and test instructions](BUILD.md).

## Earlier versions

### BeatSync 0.8.1 release candidate 2

**Background sync** keeps the same detector and clock controller running when you leave during armed playback. STOP releases sync. Pressing ↓ inside BeatSync returns tempo control without stopping the pattern.

- The coupled OS 1.12 emulator upgraded a disposable card from 0.8.0 with the other modules present. A 120 BPM pattern followed a 150 BPM input. It read 150.025 BPM in Settings, on the main page, on AMP and on return to BeatSync. ↓ restored 120 BPM during playback. STOP then stopped the transport.
- In the host clock model, repeatedly leaving and reopening BeatSync preserved all 189,744 logged quarter events across 223 tracks and all 21,825 events of the continuous two-hour recording compared with the previous foreground build. This checks continuity, not the accuracy of every beat.
- Native tests cover short STOP/PLAY transitions, a canceled queued launch, clock takeover, dropped blocks, stalled input, a full queue, reopening and unloading. A 30-minute 128 BPM run included repeated pattern wraps during background sync.

#### Panel and recovery checks

- FUNC + TEMPO takes the stock Tap Tempo binding only while BeatSync is loaded. Plain TEMPO, direct return with NO, the Settings path and live re-entry from AMP are separate checks.
- Test the 16 temporary light states in the emulated panel, including manual HOLD, SAFE, HALF, Q, help and complete release of the trig overlays. The TEMPO overlay allows the short native red flashes. Final shades depend on the physical panel.
- The live update from 0.8.0 introduces the Shortcuts service. An in-place reload failed with Digikit error −7 in the first rehearsal. The migration now uses unload and load. Only the BeatSync module is cycled.
- The first seconds of a new lock can still involve a noticeable pitch or tempo correction. An early-exit run caught the correction before the clock settled. Listen for the beat and wait for green before mixing in.
- Missing input, the wrong input side, manual or external clock takeover, lost blocks and an audio timeout have explicit regression tests. Inactive TRIG 5 and 6 in Pulse mode consume both key edges.

#### Final candidate

The default 34,204-byte package has SHA-256 `c66f03975e69e7cd97c24a57fe91a8eb98d25824e9515770122dc6a14556bf2b`. The upgrade rehearsal began with 0.8.0 and no Shortcuts file. The disposable card received the matching DN2 service before the module update. TEMPO reported white for listening, light blue when armed, green while locked behind AMP, yellow during manual hold and no BeatSync overlay on exit. These are the intended palette names for the observed codes 0x71, 0x51, 0x21 and 0x41. The module gives priority to short red flashes.

- **Master timing.** A 23.92-second coupled 48 kHz emulator capture included 31 complete beats of a 170 BPM reference after leaving the menu. All 31 had a unique matching master attack. Absolute timing error was 4.33 ms at the median, 6.83 ms at the 95th percentile and 8.33 ms at worst. Both channels were averaged for each signal, using the same 12 ms envelope rise and no fitted time shift.
- **Full load.** All 16 Wavetable tracks and AutoEQ, Distort and OTT ran. The emulated CPU averaged 67.93% and peaked at 69.18% across 46 measurement windows. The DSP allocation was 82,500 of 92,796 units, leaving 11.1%. No missing blocks, clips, traps, guard hits or module faults. STOP restored 120 BPM and the next PLAY stayed at the saved tempo.
- **Library.** The default clock matched the previous build on 223 files, including seven titles with two encodings. 213 files reached confirmation. 186 had at least 95% of subsequent beats within ±30 ms. On the remaining 37, 320 additional profile runs yielded 23 useful per-file suggestions. These also required 80% whole-file coverage from six seconds, no detected release and no loss over one percentage point in whole-file coverage. The other 14 need listening checks. These are retrospective selections on the same recordings. The default algorithm and the evidence for its accuracy have not changed.
- **Release checks.** All 68 JavaScript tests, native checks with address and undefined behavior sanitizers, 11,496 native/browser events and both Chromium and WebKit checks passed. The test instruments and browsers used no physical audio output.

### BeatSync 0.8.0 release candidate 3

**Best use** — start on a clear beat before the transition. Keep a reliable lock running through a break. Check by ear before fading up. A clean passage can still be interpreted at half tempo or on the offbeat. This build is a release candidate for rehearsal on Digitone II OS 1.12 with Digikit 0.17.3. No physical instrument was used to validate the release build.

#### What changed in RC3

The OS 1.12 emulator reports the running cursor sequence 15, 0, 1 on a 16-step track. On the final step, the module now checks whether the transport is running before treating that zero as step 16. This prevents a missed update at the end of the pattern. A stopped transport still releases tempo control.

- With a synthetic 85 BPM kick, the previous build went back to the saved 120 BPM while playing. RC3 measured 84.900–85.075 BPM in all 24 half-second samples of the final 12 seconds. Pressing ↓ restored 120 BPM. Both runs initially followed the pulse at double tempo. Allow the reading to settle before pressing ↑.
- In 90 targeted simulations, including 45 with a saved tempo restored at the bar boundary, unintended releases fell from 70 to zero. The 223-track results were unchanged.
- The 0.8.0 default package has SHA-256 `04d7d5458f23113c0962d2ea39c095967686656cf7dc2ab3213649f49443c131`. The full emulator pass, transitions and installer matrix are being repeated. Use the browser practice and player while these checks run.

#### Real music

The same 223 electronic tracks were processed by 0.7.1 and 0.8.0 in the host clock model. Both use the default broad tempo range. The set includes 147 existing tracks, 54 additions and 22 held-out tracks. The comparison uses independent estimated audio grids. The grids and musical downbeats can be ambiguous. Original recordings and identifying metadata stay outside the release.

| Measurement | 0.7.1 | 0.8.0 |
| --- | ---: | ---: |
| Tracks with eight consecutive aligned, controlled beats | 209 / 223 | 213 / 223 |
| Median time from file start to that confirmation | 12.69 s | 13.94 s |
| Whole-track grid coverage within ±30 ms, from 6 s | 85.51% | 88.34% |
| Within ±30 ms after confirmation | 95.81% | 96.97% |
| Within ±15 ms after confirmation | 92.62% | 94.57% |
| Tracks with at least 95% coverage after confirmation at ±30 ms | 174 | 186 |

A reference beat counts only if there is exactly one sequencer beat in its half-period window and the timing is within the tolerance. Confirmation also requires the clock controller to own eight consecutive qualifying beats. This scoring rule is separate from the on-screen LOCK 3% indicator. Whole-track coverage includes the running sequencer before confirmation. Post-confirmation scores omit unacquired tracks. Percentages average the individual track scores equally.

Ten tracks never met the confirmation rule. The 90th percentile among acquired tracks was about 59 seconds from file start, including intros. On 22 held-out tracks, both versions acquired 20. Their mean post-confirmation coverage at ±30 ms increased from 91.03% to 93.64%. No single timing threshold guarantees a musical match.

#### Long set and restarts

An independent offline analysis fitted periodic attacks near 179.979 BPM to a two-hour electronic set without a supplied grid. The reference uses only the source, with the inferred pulse projected across breaks. It is an estimate. Continuous playback and starting in the middle answer different questions.

- All eight initial sequencer phases in the host model stayed within ±30 ms after confirmation. In Chromium and WebKit, each continuous browser clock placed 21,758 of 21,758 later beats within ±30 ms, with 21,716 within ±15 ms. Confirmation was at 28.46 s.
- In 968 restart trials, 936 reached confirmation and 824 had a clean last 20 seconds. Starting inside a break remains risky.
- On the preceding candidate, two difficult 22-second transitions with more than two minutes of lead-in placed all 66 beats in each window within ±15 ms in the emulator. With a cold start at those points, only 57 and 18 beats respectively were within ±30 ms. A preset with the right BPM range cannot resolve every ambiguous beat.

#### Budget and output

The stress test used 16 Wavetable tracks with AutoEQ, Distort and OTT running. The combined build left 10,296 of 92,796 DSP instructions per audio block free (**11.10%**). BeatSync runs its detector on the control processor. DSP capacity and control CPU load are different measurements.

The peak half-second control CPU estimate was 68.91% with the development modules. This uses changes in emulator idle and instruction counts. It is a proxy for load, excluding host wall time. No missing input blocks, module faults, guard hits, DSP traps or clipped samples were observed. Separate timing takes use one stock synth with zero attack and trigs at 1, 5, 9 and 13 so the master onsets can be identified.

#### Player and installation

- 63 JavaScript tests cover profile integrity, player timing and installation, including rejected card layouts, changed device state, read-back failures and recovery paths.
- The browser and native C clocks matched event for event on 223 full tracks across 15 profiles. That is 3,345 runs and 2,725,382 events. This checks implementation parity. It cannot decide which beat a musician wants.
- Offline audio renders covered 228 excerpts per browser on six real recordings. They checked left/right separation, stereo, the on-beat click, offbeat snare, source continuity and percussion alignment across audio buffer boundaries. Real sound outputs stayed disabled.
- The preceding candidate passed all 15 fresh installations and the update series starting from 0.7.1 on disposable emulator cards. The tests checked bytes after writing, module load, the other four modules and faults.
- The controls were tested in the emulated OS with the preceding candidate, a 150 BPM input and a 120 BPM pattern. Range or speed changes left the transport running, restored 120 BPM and released clock control. Pressing the up arrow brought it back to 150 BPM. The down arrow released it. STOP stopped the pattern. The first NO returned to Settings, the second to the main screen.

## Before performing

1. With monitoring low, send the source to the left input only, then to the right. Confirm the matching meter and input selection. Play the internal pattern with external input silent and check for leakage.
2. Play a short attack on a normal 16-step track 1 at two known tempos. Record the source and the physical outputs together through an appropriate interface. Check the offset, tempo and drift, including a break and a restart.
3. Rehearse with the intended voices, effects and clock routing. Check the device's fault and load counters before relying on it live. Press the down arrow before deliberately taking over tempo control.

See [BUILD.md](BUILD.md) for local checks and [the control reference](modules/tool/tak/beatsync/README.md) for recovery keys.
