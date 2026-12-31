# BeatSync for Digitone II

Follow electronic music through the **INPUT L/R** jacks. BeatSync estimates the beat and adjusts the internal sequencer when you press **↑**. It starts in listen mode and can keep syncing while you edit sounds or mute tracks.

**[Try a song and install BeatSync](https://cartasiane.github.io/BeatSync/)** · [Offline ZIP](https://github.com/Cartasiane/BeatSync/raw/refs/heads/main/BeatSync-0.8.2.zip) · [Instrument reference](modules/tool/tak/beatsync/README.md) · [Test results](VALIDATION.md) · [Build](BUILD.md)

**0.8.2 · Experimental release candidate.** This version fixes a tempo reset when using **FUNC + 1** and other quick pattern mutes after leaving BeatSync. The fix has passed emulator tests. Check it on your own pattern before performing.

## Try it in a browser

1. Press **Play** for a demo, or **Open a song** for a local file. The player starts near the first reliable beat. Rewind to hear the search from the beginning.
2. Listen for the **click on the kick** or a **snare halfway between beats**. Choose **Song L · Beat R** to separate them in headphones. The player simulates a straight 16-step pattern. Your song stays in your browser.
3. Start with **All styles + Auto**. If the tempo reads half or double, choose a narrower range. Use **Compare tempo ranges** for a side-by-side check.

| Tempo range | BPM |
| --- | --- |
| All styles | 80–210 |
| House & electro | 100–155 |
| Techno & trance | 120–180 |
| Breaks & bass | 80–180 |
| Hardtek & hardcore | 160–210 |

**Auto** adapts to tempo drift. **Steady** suits fixed tempos. **Vinyl** follows small speed changes continuously. The range and tracking mode choose one of 15 complete modules. Volume, percussion and headphone routing only affect the preview.

For a long set, use a PCM WAV on desktop. **Jump to** accepts times such as `1:02:20`. **Loop 4s** repeats the visible passage. Seeking preserves the earlier beat history, so a fresh start during a break can behave differently. For sets longer than ten minutes the comparison table uses the first two minutes. The player still follows the full recording.

## Install or update

Requires **Digitone II OS 1.12**, [Digikit](https://github.com/ElekLabs/digikit) **0.17.3** with the matching DN2 port and **Shortcuts 0.11.1** at `services/shortcuts.dks`. The installer checks these before writing. Install the service separately if it is missing.

1. Save your project, lower the volume, stop playback and close BeatSync. Unload Digikit Probe if active. Close other USB transfer tools.
2. Enable USB MIDI and connect one Digitone II. Open the [installer](https://cartasiane.github.io/BeatSync/#send) in desktop Chrome or Edge. Choose **Install via USB → Connect** and allow MIDI with SysEx.
3. Check the instrument and destination. Download the previous module if offered. Choose **Install** or **Replace BeatSync**. Keep the cable connected until verification finishes.
4. Choose **Load now** or **Reload now**. To load automatically on startup, select BeatSync in **Settings → Digikit → Modules** and apply.

The installer writes one BeatSync file. Firmware, project and startup settings stay unchanged. For manual installation, choose **Download .dkm** and use the Digikit uploader. A new install uses `modules/tool/beatsync.dkm`. For updates or rollback, keep the existing path and only one copy of `tak/beatsync` on the card.

## Play on the Digitone II

1. Connect the music to **INPUT L/R**. Use the internal clock. Start with a normal-speed, 16-step track 1 and a clear kick.
2. Hold **FUNC** and tap **TEMPO**. Check the meters and wait for the correct BPM. With a single cable, press **→** once from STEREO for LEFT or **←** for RIGHT.
3. Press **↑** to follow. Press **PLAY** once if the pattern is stopped. Wait for a green TEMPO light and listen for a few bars before fading in.
4. Press **NO** to return to playing. Use **FUNC + a numbered key** to mute a track. Both green global mutes and magenta pattern mutes keep sync running.
5. Reopen with **FUNC + TEMPO**. Press **↓** to return tempo control while the pattern plays. **STOP** ends playback and sync even with the screen closed.

While BeatSync is loaded, **FUNC + TEMPO** replaces Tap Tempo. **TEMPO** alone opens the normal tempo page. You can also open **Settings → BeatSync → YES**. Use **NO** twice to leave through Settings.

| TEMPO between red flashes | Meaning |
| --- | --- |
| White | Listening. Check the BPM before pressing ↑. |
| Blue | Armed or lining up. Press PLAY only when stopped. |
| Green | Locked. Check the kick by ear. |
| Yellow | Holding the last tempo through a break or a manual hold. |
| Purple | Reopen BeatSync and read the warning before re-arming. |

Use the numbered keys **inside BeatSync** for adjustments. **1** cycles tempo ranges and **5** cycles tracking modes. Changing either setting or the input restarts detection. Wait for the right BPM, then press **↑** again. **2 / 3** move the pattern earlier or later by 2 ms. **4** shifts half a beat. **7** holds or resumes tempo. **16** opens the on-device guide.

Start on a clear beat. Sync can drift during breaks, follow a subdivision or lock to the offbeat. A pattern change, manual tempo adjustment or external clock can release control. Reopen BeatSync to read the last message. See [live controls and troubleshooting](https://cartasiane.github.io/BeatSync/#hardware).

## Credits

BeatSync by tak (Cartasiane). The interface and installer adapt [AutoDigiEQ](https://github.com/Cartasiane/AutoDigiEQ). Built with [Digikit by Em D](https://github.com/ElekLabs/digikit). Independent of Elektron and ElekLabs.

[AGPL-3.0-or-later](LICENSE) · [Notices](NOTICE) · [Digikit terms](NOTICE.digikit)
