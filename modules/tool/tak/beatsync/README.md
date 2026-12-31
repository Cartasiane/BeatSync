# BeatSync 0.8.2 for Digitone II OS 1.12

Requires Digikit 0.17.3 and the DN2 Shortcuts 0.11.1 service
in `services/shortcuts.dks`. Hold **FUNC** and tap **TEMPO**. Alternatively, press the **Settings** gear, scroll down
to **BeatSync** and press **YES**. The tool
starts in listen mode. Leave digikit/probe unloaded because the tools share
an audio callback. The default search covers 80–210 BPM. Input defaults to
stereo and quantized playback defaults to OFF.

Use the internal clock and a normal-speed, 16-step track 1. The phase
display assumes quarter notes on steps 1, 5, 9 and 13.
UP arms clock control. In Q OFF, PLAY goes straight to the stock sequencer.
When the cursor moves and a reliable beat is present, FOLLOW adjusts tempo
once per quarter. DOWN releases control. STOP also reaches the stock
sequencer.

### Read the panel

**FUNC + TEMPO** opens BeatSync from the synth. While the module is loaded this replaces Tap Tempo. TEMPO by itself still opens the normal tempo page.

| TEMPO between the red beat flashes | Meaning |
| --- | --- |
| White | Listening. Check the displayed BPM, then press ↑. |
| Light blue | Armed or aligning. Press PLAY only if stopped. |
| Green | Locked. In LIVE, tempo protection is active and at least three consecutive phase readings agree within 20 ms. |
| Yellow | HOLD or AUTO HOLD. Press 7 to release manual hold. Automatic hold waits for the beat. |
| Purple | Check the status line for a clock, input stream or cue warning. |

The 16 numbered keys show active settings or adjustments in green, actions in white and inactive or unavailable options in the dark. For example, **4** shows half-beat shift, **7** manual hold, **11** safe mode, **13** quantization and **14** live tracking. Press **16** for the guide. The normal pattern lights return when you leave. TEMPO keeps showing status during background sync.

If the input is silent, the display says **NO INPUT**. **LEFT ONLY** or **RIGHT ONLY** means there is audio on the other side. Switch with ← or →. After an unexpected release, reopen BeatSync to see the last reason. **AUDIO GAP** and **AUDIO TIMEOUT** mean the audio stream was interrupted. **EXTERNAL CLOCK**, **TEMPO CHANGED** or **SYNC LOST** mean BeatSync gave up timing control. Check the source, then use ↑ to retry or ↓ to dismiss. The reason is kept in memory only.

## Leave the screen and keep playing

Once the pattern is playing and you see FOLLOW or LOCK 3%, press **NO**
to hide BeatSync. Press **NO** again only if Settings is still open. All sound pages and
performance keys are available. The same detector, audio callback and
clock controller keep running. Use **FUNC + TEMPO** to
check the live phase or press **↓** to release sync without stopping.

Only an explicit NO during armed playback keeps the listener running.
Closing while stopped cancels any queued PLAY and disarms. Quantization
returns to OFF. STOP outside the tool releases sync through the transport
state, including a stop observed between UI ticks. A fresh PLAY after STOP
runs normally until you re-arm. A manual clock change, external clock
takeover, lost audio callback, queue overflow or module unload also ends
the background session. A musical break still uses the existing hold logic.
The module does not intercept panel keys while hidden.

## Quick check before a set

Start listening while the beat is clear. Let the input tempo settle, arm with
UP and check that the selected range matches the music. For a fast track
that locks at half tempo, press TRIG 1 five times from the default range
to reach 160–210, then arm again. Use Q BEAT to wait for the next beat
when stopped. With Q OFF, start while muted and check P4 and the sound
before bringing up the volume. P4 measures agreement with the estimated
beat. It cannot tell whether that beat is the kick or an offbeat.

For a break, leave an established lock running. Starting inside a break or
a sparse pickup can land on the wrong subdivision, even with eight seconds
of lead-in. If the clock stays on the offbeat after the kick returns, use
TRIG 4 to flip it. Use TRIG 10 to request a fresh phase estimate. Use
DOWN before a manual tempo change or an intentional change of track.

## On stage

**TRIG 1** means a single press on the key numbered **1**, at the left
of the top row of eight. The separate **TRIG** key beside **SYN** opens
the parameter page. These shortcuts apply only inside BeatSync.

| Key | Action |
| --- | --- |
| LEFT / RIGHT | Select stereo, left or right. Both input meters stay visible. |
| TRIG 1 | Cycle 80–210, 120–180, 100–155, 80–180, PULSE and 160–210. Try 160–210 if a fast track shows 99 or 100 BPM. |
| 2 / 3 | Advance or delay the output by 2 ms per press, within ±188 ms. |
| 4 | Toggle a half-beat phase offset. |
| 5 | Cycle tracking through Auto (AUTO), Vinyl (VIN) and Steady (FIX). MOVE appears when Auto is tracking drift. |
| 6 | Tap the desired beat once. This replaces both the manual trim and half-beat setting. |
| 7 | HOLD while following. Freeze the filtered tempo in LIVE. In STD, freeze the detected tempo or the current clock under SAFE. Press again to resume. |
| 8 / 9 | Nudge down / up for one quarter by requesting −2% / +2% of nominal speed at the next correction. |
| 10 | RELOCK requests a new phase from the next accepted fit within two seconds. Keeps tempo and clears HOLD and the bar anchor. |
| 11 | SAFE limits the phase correction and the change from the last clock setting to 2% per quarter. Initial tempo at a quantized start is set directly. |
| 12 | ALIGN assigns beat one to the nearest adjusted beat. A star marks manual alignment. This labels the input grid without seeking a running pattern. |
| 13 | Cycle Q OFF, Q BEAT and Q BAR. A change cancels a pending start. |
| 14 | Before arming, switch LIVE protection on or off. STD selects the previous behaviour. |
| 15 | In LIVE with a moving cursor and fresh input, discard the old lock and acquire a new tempo. Clears HOLD and the bar anchor. |
| 16 | Show or hide the key guide. |
| YES | Clear the estimate and manual offsets and release follow. |
| NO | Hide during armed playback. Otherwise close and disarm. Resets quantization to OFF. |

Changing the input, range or tracking restarts detection and releases tempo
control. A running pattern continues at its previous saved tempo. Wait for
the BPM to settle, then press the **up arrow** to follow again. Press PLAY
only when stopped. For example, the input can read 150 BPM while the
pattern is playing at 120 BPM. Check the bottom line for FOLLOW or LOCK 3%.
PULSE keeps the isolated-kick detector and manual bar labelling. Speed,
tap, automatic bar analysis and RELOCK use the music detector. The T value
scores consistency of the input tempo, even when that tempo is rejected.
P0–P4 counts consecutive quarters within 20 ms of the estimated phase,
saturating at four. P? means no current measurement and P~ indicates STD.
BAR ? means insufficient evidence for a downbeat. BAR * marks manual alignment. The upper marker follows the input. The signed
value by Q is the estimated phase error from track 1, including a nominal
pipeline adjustment. Positive means the sequencer is late. HOLD can ride
through a silent source while the cursor is moving. A missing audio link,
queue overflow, external clock or manual tempo change still cancels it.

## LIVE clock protection

Music modes default to LIVE. Use TRIG 14 before UP to select STD instead.
The first clock setting can change the tempo immediately. Set a similar
pattern tempo in advance or enable SAFE with TRIG 11. SAFE also limits
acquisition to 2% per quarter except for an explicit quantized start.
In LIVE, subsequent changes are limited to 1/12 per quarter during acquisition.
LOCK 3% appears after at least 12 consistent quarters (20 below 119 BPM)
and supporting attacks, or 24 quarters with a strong stable fit at 119 BPM
or more. Once locked, both the incoming tempo and the clock target must
stay within 3% of the fixed reference. Changes are limited to 2% per quarter.

AUTO HOLD follows the filtered musical tempo when input fades, the fit ages
or the new grid conflicts with a lock. The left BPM value is the held target.
IN shows a competing detected tempo if available. Two new compatible fits
with attacks normally resume tracking. KICK RETURN indicates that two
nearby attacks with rising bass agree within 6 ms. This allows bounded
phase correction while the broad fit rebuilds. Manual HOLD, trim and flip
take priority over this shortcut.

LIVE checks for dynamics and repeated onsets before allowing an initial
fit. A low-level input with no estimate after four seconds can get up to
24 dB of extra sensitivity inside the detector. The analog gain, meters
and audio path stay unchanged. A louder signal reduces the boost. Select
STD before arming to bypass the new input and clock protection.

Before LOCK, four aligned quarters let LIVE remember the recent applied
tempo through short interruptions. A low-confidence offbeat at the same
tempo then needs stronger evidence before it can replace that grid.

After a kick anchor, LIVE learns the fractional clock rate from accepted
quarters. After 48 well-supported quarters or 192 accepted quarters,
a correction over 16 ms or one BPM requires six distinct compatible fits
and corroborating attacks or speed. A short history after silence cannot
override the held speed. An early phase choice can change after four new fits before
the anchor or eight strong consistent fits once anchored. At strong lock
automatic subdivision correction requires a near half-beat offset. After 192 accepted quarters, correct the subdivision manually.
The 3% limit always uses the original lock tempo.

The normal 16-step cursor reports 15, 0, 1 at the loop boundary on OS 1.12.
BeatSync treats zero as step 16 when the transport is running and as idle
when stopped. The Digitone can restore the stored tempo when the pattern
wraps or when you change a magenta pattern mute on any step.

Starting with 0.8.2, BeatSync checks for a change to the 16-bit pattern
mute mask in the UI task, including during background sync. It checks
that the active pattern and stored tempo are unchanged, the transport is
running and it still owns the internal clock. Only a reset to the exact
saved tempo can trigger a correction. A mute held down cannot authorize a
later correction. The stock buttons and mute state remain under OS control.

BeatSync measures how long the saved tempo was present and spreads the
timing correction over three quarters within the usual speed limits.
HOLD and manual nudges take priority. A deliberate return to exactly
the saved tempo during the same mute change or at the loop boundary can
look identical to a reset. Press DOWN before adjusting the tempo manually.

TRIG 10 requests a fresh phase. TRIG 4 switches the eighth, TRIG 6 taps the beat.
TRIG 15 accepts a new tempo search, so check the incoming pulse first.
HOLD (7) keeps manual control until released. DOWN restores the old tempo.
A stopped cursor, queue failure or missing audio blocks still disarm.
The lock can preserve a wrong first estimate. Monitor the beat before use.

## Latency calibration

Record the unprocessed input click on the left and a simultaneous isolated
master hit on the right at a known tempo. Set AMP attack to zero, use short
notes, disable input monitoring in the master and record both on one clock.
Start with zero trim. Measure several dozen beats after settling. Advance
a consistently late master with TRIG 2, delay an early master with TRIG 3.
Each press changes the offset by 2 ms. Repeat the capture to verify. The
phase displayed by the module estimates sequencer timing, without access
to the analog output. The offline calibration utility accompanies the tests.

## Starting on a beat or bar

When stopped, wait for a reliable tempo, press UP, select Q BEAT or Q BAR
with TRIG 13, then press PLAY. For Q BAR, wait for BAR 1–4 or press TRIG 12
on the desired first beat. If the display shows BAR ?, the automatic
estimate has insufficient evidence. Four equal kicks often give no usable
bar information. A clear accent can also be a snare or a fill. Use ALIGN
if the proposed bar is wrong. Changing the subdivision or trimming moves
the timing of the output. Use ALIGN again if needed.

While waiting, a second PLAY cancels the request. STOP, DOWN, YES, exit,
lost signal and a control change also cancel. The tool never queues an
indefinite start. A missing grid rejects a quantized PLAY. When paused
or already playing, stock PLAY behavior applies. The view never stops or
seeks the sequencer itself. Stock transport can send MIDI to connected gear.

## Integration limits

The SDK lacks public clock and transport setters. BeatSync verifies the
OS 1.12 tempo routine and checks the start routine separately. Stock
TransportView calls the start routine at 0x400d806a with a single word
argument. BeatSync calls it with zero, only on a requested launch from
stop. It reads both transport words at 0x42c5b994 and 0x42c5b918 and leaves
all writes to the firmware. Clock writes and beat analysis run in the UI task. The
audio interrupt copies samples and the cursor, and counts blocks spent at
the saved tempo during a loop or mute reset. The UI schedules one cue
22 audio blocks ahead of the target and drops a request over 40 blocks
late relative to that deadline. Real device timing still needs testing.

On release, BeatSync restores the saved tempo only when the internal clock
still matches the last value it wrote. Changing patterns, nonstandard track scale, swing,
microtiming and unusual track lengths can invalidate the phase estimate.

A row of the DSP reply holds 28 signed 24-bit big-endian channels. The firmware
copies 84 bytes per row to byte 56 of the 140-byte USB stream frame. In OS
1.12 the copy loop is at 0x4000322a–0x4000328c. The Digitone II entry in
[Overwitch](https://github.com/dagargo/overwitch/blob/master/res/devices.json#L822-L1027)
places Input L and Input R at bytes 134 and 137. Subtracting 56 and dividing by
three gives channels **26 and 27** (zero based). See also
[Digikit’s reply analysis](https://github.com/ElekLabs/digikit/blob/main/docs/findings/88-dn2-reply-ownership.md)
and [Waverider’s idle measurements](https://github.com/angellinares/dn2_firmware_explore/blob/main/docs/waverider-pages34.md#L204).
This establishes the stream mapping. Signal availability in normal USB MIDI mode
and the physical input routing still need a hardware check.

## Detection

The interrupt samples four frames per 32-sample block and queues the high
16 bits of each channel. The interrupt performs no correlation. For music, the
UI task extracts bass, mid-band and high-frequency change envelopes at 100 Hz and
updates 31 or fewer lags per block in a 6.4 s rolling correlation sum.
The smart range starts scanning at one second with 651 candidates and up
to 75 phase bins in 750 blocks. The other music ranges start at two seconds.
A strong two-band fit can qualify on the second smart scan. The extended
search weights the central range and compares a half-time candidate with
its double using bass evidence at odd lags. Sustained tempo evidence can
override the small deadband on a stable source. The automatic 4/4 estimator
scores four possible positions from bass, onset and mid-band changes. It
requires at least 12 beats and two agreeing bar comparisons. Leading digital
silence does not shift the frame boundaries. The normal scan tests six
beat multiples. For a weak initial fit, a third correlation measures
positive changes of level and high-frequency energy over up to eight
multiples. Three agreeing scans can seed the tempo. This fallback can
start in the first 6.5 seconds and yields to normal tracking by 10 seconds.

The UI also checks short waveform repeats during initial acquisition.
A compact shape index proposes delays. The detector verifies each delay
with sample differences and locates the edit boundary. Two distinct
odd-length groups of eighth notes must agree on one tempo and phase.
This helps with some chopped loops. It cannot resolve an arbitrary
arrangement or a shifted reference grid. It uses the mono sum of the
selected channels, so opposite-polarity stereo can hide such repeats.
The main detector still measures the channels separately.

For phase, BeatSync
subtracts the two low-pass stages to isolate the pitched kick attack. It folds
up to 16 beats and compares the attack, later bass and opposite eighth notes.
With a clear upper-band pulse it can refine tempo by interpolating the
sixth correlation peak. When the opposite eighth has a stronger click, a
coherent broadband rise near the selected kick can delay the phase estimate
by 9–16 ms before smoothing. This correction is automatic in music modes.
TRIG 2 and 3 still apply an independent manual trim.

An additional 2 ms onset history compares consecutive 4 ms slices. At
each local update the detector searches within 48 ms of five predicted
beats, with a proximity weight, then fits an equally spaced line allowing
one outlier. In OFF mode the fit can refine phase by up to 27 ms only
when its speed agrees within 0.8 BPM. The broad search determines tempo.
In AUTO or ON a consistent trend can override rate and phase temporarily.
A local estimate expires after two seconds without a fresh fit. The broad
search runs independently and retains its normal silence and loss limits.
All tempo and phase estimation runs in the UI task.

A start with strong treble and very little bass can produce a provisional
phase. The detector can follow the hats and revise the subdivision on a
single scan. When a strong kick returns, the nearby peak must retain 93%
of the global score to take priority during reacquisition. During the
first eight seconds, if a provisional lock has regained substantial bass
without a high correlation score, allow the strongest phase to take over. The sequencer
still slews to the new phase. The first returning kick can be misaligned.
After eight aligned updates in normal tracking, a peak within three 10 ms bins of the expected
phase wins if it scores at least 70% of the global maximum. A large move
requires 22 consistent scans when stable and six while settling.
A provisional phase or an early fit can move after a single scan.
Once the output is within one BPM and 26 ms, small phase errors make
smaller tempo changes. Manual trim and flip retain the normal response.
TRIG 4
still lets the player choose the other eighth manually. The live display stops claiming a fresh clock after one second without an accepted fit. A break can coast up to eight
seconds after the last fit. The input estimate clears after about two seconds of silence. LIVE
retains the clock independently while the cursor keeps moving.
The score measures consistency. Loud offbeats,
noise, weak passages and subdivisions can still mislead the detector.

In PULSE mode the UI task estimates the cycle of steady
bass separately on each side and subtracts the previous cycle to reveal attacks.
It compares regular, half-time and double-time interpretations of up to 18
onsets. Consistent alternating accents help select the stronger beat. When
identical pulses could represent either 80 or 160 BPM, the audible 80 BPM
pulse wins. Bar identification in PULSE requires ALIGN.

In PULSE, the C value is a 0–100 grid consistency score. New
estimates need at least 75. Timing errors, mismatched recent hits and missing
beats reduce the score. Five aligned hits usually suffice. Four closely
aligned hits spanning six beat intervals can qualify on a sparse pattern.
The pulse estimate covers 80–180 BPM. It coasts with decaying confidence, then
clears after four seconds without a match. Missing data or a queue overflow
resets the detector. Complex bass lines, subdivisions and aliasing from
subsampling can still cause errors. No SHARC code or FX slot is used.
ColdFire execution time on physical hardware still needs measurement.

## Offline checks

From the BeatSync source root, set SDK to a prepared Digikit checkout and
run `bash checks/run.sh`. See [BUILD.md](../../../../BUILD.md) for the full
toolchain, profile builds and optional coupled emulator.

The phase regression checks an inverted stereo pitch sweep against a loud
offbeat hi-hat and bass at five tempos, with and without a quiet lead-in.
Six more cases check a nine-second kick dropout at 144, 160 and 176 BPM,
both starting with hats alone and losing the kick after lock. The cold
start cases allow four seconds from kick return for recovery.
A turntable test integrates variable playback speed analytically and compares
tracking with VINYL on and off. The tap test checks every block of a beat
over 26 periods, including the half-beat wrap. The tests check tempo at 3.5 seconds, two compatible waveform repeats,
an incompatible edit, and the reduced correction near lock.
The host test drives the registered callbacks with synthetic 1.12 replies.
It covers polarity, the two inputs, missing kicks, offbeat hats, tempo
changes, confidence decay, a sustained 49 Hz note, alternating bass hits,
irregular hits, silence, missing blocks, queue overflow, closing and unloading.
It also covers tempo ownership, pattern wraps, quick mutes on all 16 tracks,
manual override, incompatible firmware, loss of clock and a 30-minute
simulated sequencer run. The separate emulator rehearsal checks mute and
unmute during background sync. The recorded master results are in
[VALIDATION.md](../../../../VALIDATION.md). The default module is in
`packages/beatsync-dn2.dkm` in the BeatSync release.

## Hardware validation still needed

With monitoring at a safe level, keep the sequencer stopped and send a steady
kick to L only, then R only. Check that only the corresponding meter rises and
that selecting the opposite side prevents lock. Repeat with the external source
silent and the internal pattern playing to check for mix leakage. Test 120 and
128 BPM and an intentional dropout. Check module faults and CPU timing while
playing 16 voices with AutoEQ, Distort and OTT before enabling clock control.
