# ModFX Pro

**Glitch engine in. Six FX slots out.**

ModFX Pro is a tempo-synced glitch sequencer in front of six reorderable, sequenced effect slots. It runs as a Windows x64 VST3 plug-in or standalone instrument. Built with JUCE 9.0.4 by Moddy Audio.

[Download v1.0.0](https://github.com/ModdySwag/ModFX-Pro/releases/latest)  ·  [Product page](https://moddys.net/modfx/)  ·  [All Moddys builds](https://moddys.net/moddys-downloads.html#modfx)

![ModFX Pro — teal anodised faceplate, with the glitch engine, six-slot rack and FX sequencer on screen](docs/media/banner.png)

## What it does

- **Glitch engine.** Tempo-synced slicer, repeater, reverser and random-position playback from a rolling capture buffer. Seven knobs, eight repeat-length weights, a 16-step trigger pattern, seeded deterministic mode, MIDI-only triggering and click-guard crossfades.
- **Six serial FX slots, 18 effect types.** Lowpass, Highpass, Bandpass, Comb, Drive, Bitcrush, Delay, Reverb, Ring Mod, Flanger, Phaser, Tape Stop, Back Spin, Retrigger, Reverser, Stretcher, Gater and Shuffler. Each slot has a type, P1, P2, MIX and its own 16-step gate. Drag a slot by its numbered grip to reorder the chain.
- **FX sequencer.** Draw per-slot blocks across one bar; drag ends to stretch, drag the middle to move, click to remove. Loop from 1/4 bar to 4 bars with per-bar masks and AUTO MUTATE.
- **Performance.** Four-way XY MORPH pad with corner snaps, eight recallable scenes, A/B compare, RANDOM ALL / ROLL GLITCH / ROLL FX / ROLL STEPS with intensity and lock controls, and 32-step undo/redo.
- **Tempo and feel.** Shared 16th-note SWING for the glitch engine and sequencer. Free tempo from 30 to 300 BPM when the host transport is stopped; a playing host tempo always wins.
- **MIDI.** Default CC map (CC 1 glitch MIX, CC 74 XY X, CC 71 XY Y, CC 11 OUTPUT), right-click MIDI learn per parameter, program change to factory preset, opt-in MIDI-note scene recall, and pattern drag-out to a `.mid` file.
- **Presets.** 79 curated factory presets in seven categories with search tags and blurbs, a searchable browser (`Ctrl+F`), user presets as `.mfxp` files, and a Custom host program when the sound has been edited.
- **Interface.** One 1160 x 720 design space in three complete finishes: Teal Anodise, Bone & Walnut, and Onyx & Steel. Remembered UI scale from 75% to 200%, full keyboard focus rings, accessible value interfaces, reduced-motion support and a WCAG contrast audit in the snapshot gate.
- **Safety.** Output peak limiter at -0.3 dBFS (on by default, transparent below threshold), non-finite input scrubbing, and click-free ~4 ms crossfades when an effect type changes.

## Screens

All screenshots are pixel-exact renders from the ModFX Pro editor at 125% scale. The complete set is in [`docs/screenshots`](docs/screenshots).

<table>
<tr>
<td width="50%"><img src="docs/screenshots/perform-teal.png" alt="ModFX Pro PERFORM page in Teal Anodise: glitch engine, six-slot rack summary, FX sequencer"></td>
<td width="50%"><img src="docs/screenshots/rack-teal.png" alt="ModFX Pro FX RACK page in Teal Anodise: six effect rows with MIX, TIME and FEEDBACK knobs and live gate strips"></td>
</tr>
<tr>
<td><strong>PERFORM — Teal Anodise.</strong> Glitch engine, rack and FX sequencer on one panel.</td>
<td><strong>FX RACK.</strong> Six serial slots, drag-to-reorder, per-slot gate strip and descriptions.</td>
</tr>
<tr>
<td><img src="docs/screenshots/morph-blend-teal.png" alt="ModFX Pro MORPH page: XY blend at FX plus GLITCH with one of eight scenes selected"></td>
<td><img src="docs/screenshots/preset-browser-teal.png" alt="ModFX Pro preset browser with the search delay applied, showing 33 of 79 presets"></td>
</tr>
<tr>
<td><strong>MORPH.</strong> XY blend at FX + GLITCH, with eight scenes and live X/Y amounts.</td>
<td><strong>PRESET BROWSER.</strong> Searching for “delay” narrows 79 factory presets to 33.</td>
</tr>
<tr>
<td><img src="docs/screenshots/perform-bone.png" alt="ModFX Pro PERFORM page in the Bone and Walnut theme"></td>
<td><img src="docs/screenshots/perform-onyx.png" alt="ModFX Pro PERFORM page in the Onyx and Steel theme"></td>
</tr>
<tr>
<td><strong>Bone &amp; Walnut.</strong> Cream enamel, walnut trim and black bakelite knobs.</td>
<td><strong>Onyx &amp; Steel.</strong> Graphite plate, brushed steel knobs and ice-cyan readouts.</td>
</tr>
</table>

## Quick start

1. Open the [v1.0.0 release](https://github.com/ModdySwag/ModFX-Pro/releases/latest) or the [ModFX Pro page on moddys.net](https://moddys.net/modfx/) and download **`ModFX-Pro-1.0.0-Setup.exe`**.
2. Run it. Choose **Full installation**, **VST3 plug-in only**, **Standalone app only**, or pick components yourself. A desktop shortcut is optional. Setup needs administrator rights because it writes to the standard system plug-in folder.
3. Start the standalone from the desktop or Start menu, or open **ModFX Pro** from your host’s VST3 list. The VST3 bundle is installed at `C:\Program Files\Common Files\VST3\ModFX Pro.vst3`.

Prefer the manual route? Download **`ModFX-Pro-1.0.0-win64.zip`**, extract it, copy `ModFX Pro.vst3` into your VST3 folder, and run `ModFX Pro.exe` from wherever you extracted it. The zip is a manual-install archive, not a system installer.

**Requirements:** Windows 10 or 11, x64. The installer embeds Microsoft’s **Visual C++ 2015-2022 x64 Redistributable** and runs it only when the x64 runtime is missing. If you use the zip on a machine without that runtime, install Microsoft’s `vc_redist.x64.exe` first; the app imports `MSVCP140.dll`, `VCRUNTIME140.dll` and `VCRUNTIME140_1.dll`.

**Signing:** Setup, standalone and VST3 are unsigned. Windows may show “Unknown publisher” / SmartScreen. Download only from the GitHub release or moddys.net and check the SHA-256 below before choosing to run it. Do not disable Windows security to install it.

### Verify the download

Every release ships `SHA256SUMS.txt`, and the release notes and [product page](https://moddys.net/modfx/#verify) print the same hashes. In PowerShell:

```powershell
Get-FileHash .\ModFX-Pro-1.0.0-Setup.exe -Algorithm SHA256
Get-FileHash .\ModFX-Pro-1.0.0-win64.zip -Algorithm SHA256
```

Compare the result with the values on the release page. The checksum list also records the standalone and VST3 binaries inside the archive.

## Compatibility and limits

- **Formats:** Windows x64 VST3 and standalone. Stereo in/out, mono-in to stereo-out, and mono in/out are supported.
- **Tested host:** REAPER 7.86 x64, plus pluginval v1.0.4 at strictness 10. Other VST3 hosts on Windows, macOS and Linux have not been tested. No macOS or Linux builds exist.
- **Latency:** the plug-in reports zero latency. The clean path and bypass are sample-aligned. A slot set to **Drive** runs a 2x oversampled stage whose output is **4 samples late at every sample rate** while the reported latency stays 0. That is 0.083 ms at 48 kHz and is not host-compensated. The other 17 effects are sample-aligned.
- **Bypass:** host bypass is a raw copy. With all processing off (glitch off, all six slots Off), the path is bit-exact at 44.1 / 48 / 88.2 / 96 / 192 kHz in the test harness.
- **Known edges:** MIDI program-change bursts can overrun a small queue; MIDI learn maps are last-writer-wins if two app instances edit the shared settings file at once. The installer is unsigned. There are no expansions, sample packs or preset store in this release.
- **Accessibility:** keyboard focus and screen-reader roles are tested off-screen; 100% is the compact layout, with small controls below 44 px. A larger UI scale increases hit targets, and all three themes pass the contrast gate.

## Controls worth knowing

| Action | How |
| --- | --- |
| Change a knob or bar | Drag; hold Shift for fine control, wheel to step, double-click to reset, right-click to type a value or learn MIDI |
| Move through controls | Tab / Shift+Tab; arrows step a focused control or selector; Home / End jump; Space / Return press |
| Undo / redo | Ctrl+Z / Ctrl+Shift+Z or Ctrl+Y, except while typing in a text field |
| Browse presets | Ctrl+F or menu → Preset → Search presets… |
| Previous / next preset | `[` / `]` in the standalone |
| Switch A/B | B in the standalone, or menu → A/B |
| Open MORPH | M in the standalone |
| Reorder the rack | Drag a slot’s dotted number grip on the FX RACK page |
| Edit a gate | Drag across a gate strip, or focus it, move the white cursor with arrows and press Space to toggle |
| Export MIDI | Drag the DRAG MIDI handle into the DAW, or right-click it → Save MIDI file… |
| Change tempo | Click the BPM readout in the standalone or while the host transport is stopped |

Unmodified single-key shortcuts belong to the standalone. In a host, plain keys stay with the host; Ctrl+Z / Ctrl+Y and the controls’ own keyboard handling still work.

## Privacy and safety

ModFX Pro makes **no network requests**, has no account system, no telemetry, no update checker and no embedded browser or curl. The build sets `JUCE_WEB_BROWSER=0`, `JUCE_USE_CURL=0` and `JUCE_REPORT_APP_USAGE=0`.

- UI preferences, the free tempo and the learned MIDI map live in `%APPDATA%\Moddy Audio\ModFX Pro.settings.ini`.
- User presets live in `%APPDATA%\Moddy Audio\ModFX Pro\Presets\` as plain XML `.mfxp` files.
- Dragging a pattern to MIDI writes a temporary `.mid` under `%TEMP%\ModFX Pro\` and removes it when the drag finishes.
- Non-finite input samples are zeroed before the engine. With the clip guard enabled, peaks are held below -0.3 dBFS. Opening unknown `.mfxp` XML is like opening any other document from an untrusted source; only load preset files you trust.

## Launch film and artwork

[![ModFX Pro launch film](docs/media/film-poster.png)](docs/media/modfx-pro-launch.mp4)

The launch film was authored as a deterministic HTML timeline in [HyperFrames](https://www.hyperframes.dev/) and rendered to 1920 x 1080 MP4. Source lives in [`marketing/modfx-launch`](marketing/modfx-launch). The banner, social card, poster and 15 editor screenshots are in [`docs/media`](docs/media) and [`docs/screenshots`](docs/screenshots).

## Build from source

Prerequisites: Visual Studio 2022 or newer with Desktop C++ and a Windows 10/11 SDK, CMake 3.22 or newer, Git, Python 3 with Pillow for the optional asset tools, and Inno Setup 6 for the installer. The build fetches JUCE 9.0.4 at its pinned tag unless you pass `-DJUCE_PATH=...` to a local checkout.

```powershell
# From the repository root
cmake -S . -B build -G "Visual Studio 18 2026" -A x64
cmake --build build --config Release --parallel 8

# Processor harness and off-screen editor renders
build\ModFXTests_artefacts\Release\ModFXTests.exe --tests
build\ModFXSnap_artefacts\Release\ModFXSnap.exe build\snaps\release 7 1.25 blend
build\ModFXSnap_artefacts\Release\ModFXSnap.exe build\snaps\release 7 1.25 browser
build\ModFXSnap_artefacts\Release\ModFXSnap.exe build\snaps\release 7 1.25 keys

# Zip, Inno Setup installer and SHA256SUMS.txt
python tools\make_dist.py
```

`make_dist.py` fails closed if a required document, the installer or the VC++ redistributable is missing. `make_installer.py` looks for Microsoft’s `vc_redist.x64.exe` under the Visual Studio installation; set `MFX_VCREDIST` to its absolute path if it lives elsewhere. The installer packages it into Setup, and the final SHA-256 list is generated from the built files.

Targets and outputs:

| Target | Purpose |
| --- | --- |
| `ModFX_VST3` | VST3 bundle under `build/ModFX_artefacts/Release/VST3/` |
| `ModFX_Standalone` | Standalone `ModFX Pro.exe` |
| `ModFXTests` | Headless processor harness; supports `--tests`, `--bench [seconds]`, `--presets` |
| `ModFXSnap` | Off-screen editor screenshots, contrast audit, accessibility smoke, keyboard checks and MIDI-map renders |

The release archive also includes `LICENSE`, `THIRD-PARTY-NOTICES.md`, `README.md` and `CHANGELOG.md`. The installer puts those documents in its app folder.

## Verification

Measured on the final rebuilt code on 21 December 2026:

| Gate | Result |
| --- | --- |
| `ModFXTests --tests` | **637 checks, 0 failures** |
| `ModFXSnap … keys` | **26 pass, 0 fail**; hooks isolation and contrast pass |
| pluginval v1.0.4, strictness 10 | **SUCCESS** on the final VST3 |
| Preset render | 79/79 make sound and remain bounded; RMS range 0.0355 to 0.1640 |
| Quick 3-second CPU diagnostic | clean 1084x realtime; heavy six-slot mix 90x; six Drive slots 34x; heavy mix at 192 kHz 21x — indicative only, machine-dependent |

The harness covers parameter layout and round-trip state, bit-exact clean bypass, all 18 effects, glitch determinism, 79 factory presets, user presets, A/B, undo/redo, swing and chain order, scenes, MIDI control/learn/drag-out, sample-rate and block-size changes, oversize blocks, re-prepare continuity, finite output at parameter extremes, latency, and dense MIDI bursts. The final pass added two regressions for 512-note MIDI blocks with a late CC 123 release, and selector-edit undo checks.

## Licence and credits

ModFX Pro is free software: you can redistribute it and/or modify it under the terms of the **GNU Affero General Public License v3.0 only** as published by the Free Software Foundation. See [`LICENSE`](LICENSE). The source is available here; the corresponding source for release binaries is the tagged commit and the attached source archive.

The Windows build uses **JUCE 9.0.4**, dual-licensed under AGPLv3 and a commercial licence. This release is distributed under the AGPLv3 route. JUCE includes the Steinberg VST3 SDK 3.8.0 (MIT) and other compatible third-party components. Fonts are Barlow Condensed and IBM Plex Mono under the SIL Open Font License 1.1. Full notices and links are in [`THIRD-PARTY-NOTICES.md`](THIRD-PARTY-NOTICES.md). The installer embeds Microsoft’s VC++ x64 redistributable and runs it only if required; that Microsoft component is not part of ModFX Pro’s AGPL source.

ModFX Pro is built by Moddy Audio. Product contact: [admin@moddys.net](mailto:admin@moddys.net) or [GitHub issues](https://github.com/ModdySwag/ModFX-Pro/issues).

---

**More from Moddy:** [the whole portfolio — every project and page in one place →](https://moddys.net/portfolio/)
