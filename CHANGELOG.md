# Changelog

## 1.0.0 — 21 December 2026

The first public release of ModFX Pro: a tempo-synced glitch engine into six reorderable, sequenced FX slots, for Windows x64 as VST3 and standalone.

### Included in 1.0.0

- Glitch engine with slicer, repeater, reverser and random-position capture playback; seven knobs, eight repeat-length weights, 16-step trigger pattern, deterministic seeding, MIDI-only triggering and click-guard crossfades.
- Six serial slots across 18 effects (Lowpass, Highpass, Bandpass, Comb, Drive, Bitcrush, Delay, Reverb, Ring Mod, Flanger, Phaser, Tape Stop, Back Spin, Retrigger, Reverser, Stretcher, Gater, Shuffler), each with MIX, two parameters and a 16-step gate.
- Per-slot block sequencer from 1/4 bar to 4 bars, per-bar masks and AUTO MUTATE; drag-to-reorder chain stored in host-automatable parameters.
- Four-way XY MORPH pad with corner snaps, eight scenes, A/B compare, intensity-and-lock randomisers and 32-step undo/redo.
- 79 factory presets in seven categories, searchable browser, user `.mfxp` presets and truthfully reported Custom program.
- Default MIDI CC map, per-parameter learn, program change to factory preset, opt-in MIDI scene recall and MIDI pattern drag-out.
- Three complete themes, remembered 75–200% UI scale, full keyboard focus traversal and accessible value interfaces.
- Output clip guard at -0.3 dBFS, non-finite input scrub and click-free effect-type switching.
- Inno Setup installer with VST3-only, standalone-only, full and custom choices, uninstaller and optional desktop shortcut. The installer embeds and, when needed, installs Microsoft’s Visual C++ 2015-2022 x64 Redistributable.

### Final release pass — 21 December 2026

- Closed the fixed 256-event MIDI buffer in `processBlock`: dense note bursts and their CC 123 / CC 120 releases are now read in place from the host MIDI buffer at their exact sample position. Added two regressions (512 notes with and without release).
- Keyboard edits on effect and timing selectors now create undo snapshots, so Ctrl+Z reverts the selector edit instead of an earlier action. The off-screen keyboard check covers undo and redo of the change (26 pass, 0 fail).
- Launching the standalone a second time now restores and raises its existing window.
- The embedded preset-browser query now settles before a render: its screenshot shows 33 of 79 matches for “delay”, not the unfiltered 79 of 79 from the old capture path.
- Installer now carries Microsoft’s x64 VC++ redistributable and runs it only when absent; failure to install or verify the runtime aborts Setup with a clear message. Fixed the plug-in-only uninstall entry’s missing icon.
- Release packaging fails closed on a missing document or installer, removes any stale Setup before starting, requires the licence and notices, and reads back every SHA-256 it writes.
- Added copyright, product description and product-page URL metadata to the Windows binaries and VST3 manifest.
- Rewrote the README, notices and this changelog for the public release; removed internal working notes and local-path build-cache artifacts. Added banner, social card, 15 real-editor screenshots and the HyperFrames launch film.

### Verification on the final build

- `ModFXTests --tests`: **637 checks, 0 failures**.
- `ModFXSnap.exe … keys`: **26 pass, 0 fail**; visibility hooks isolation passes, contrast audit passes, accessibility smoke reaches 125 handlers (118 titled, 82 with a value interface).
- pluginval v1.0.4 at strictness 10: **SUCCESS** on the rebuilt VST3.
- `--presets`: all 79 factory presets produce sound and stay bounded; quietest MIDI Stutter Kit (0.0355 RMS), loudest Beat Repeat (0.1640 RMS).
- Clean-path and bypass measurements remain bit-exact across 44.1 / 48 / 88.2 / 96 / 192 kHz. Latency remains 0 reported; a Drive slot’s oversampled output is 4 samples late at every tested rate and is not host-compensated.
- A 3-second CPU diagnostic on the build machine: about 1084x realtime clean, 90x for the heavy six-slot mix, 34x for six Drive slots, and 21x for the heavy mix at 192 kHz. These are indicative, not guarantees.

### Known limits

- Windows x64 only. Tested in REAPER 7.86 x64; other VST3 hosts have not been tested. No macOS or Linux builds.
- Drive’s 4-sample oversampling slip is unreported to the host; see the Latency section of the README.
- The Setup, standalone and VST3 are unsigned, so Windows may show an unknown-publisher warning.
- A MIDI program-change burst beyond the queue capacity can drop excess changes; simultaneous MIDI-map writes from two app instances are last-writer-wins.

### Licence

ModFX Pro 1.0.0 is released under the GNU Affero General Public License v3.0 only. See `LICENSE`; third-party components and font licences are in `THIRD-PARTY-NOTICES.md`.

Internal development builds before this date were not published. This entry describes the public 1.0.0 release.
