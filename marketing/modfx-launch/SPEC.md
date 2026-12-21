# ModFX Pro — launch film specification

**Chosen storyline:** The Faceplate Takes Over. **Deliverable:** 22.0 s, 1920 × 1080, 30 fps, H.264 MP4 with stereo AAC score. **Purpose:** launch a showcase film for the public v1.0.0 release and the moddys.net product page. **No voiceover, no paid assets.**

## One idea
ModFX Pro is a glitch engine feeding six sequenced, reorderable FX slots. The film makes the instrument physical: real editor screenshots are staged like the faceplate itself, with one warm bone-paper interruption for the name. The thing to remember: *glitch engine in, six FX slots out.*

## Source of truth
- All screenshots are pixel-exact `ModFXSnap` renders of the v1.0.0 editor at 125% scale: teal PERFORM and FX RACK, teal MORPH with XY BLEND on at FX + GLITCH, and PERFORM in Bone & Walnut and Onyx & Steel.
- Icon is the repository’s shipping icon. Fonts are the five OFL font files embedded in the plug-in.
- Claims and numbers on screen: 18 effect types, 79 presets, 103 controls, six serial slots, each with a 16-step gate, 4-way XY pad, eight scenes. These come from `README.md` and `Source/dsp/Params.h` / `Presets.h`.
- All copy is product UI copy or factual feature copy from the docs. The film does not fake a click, fake an audio reaction, or mock an unavailable screen. Highlights and the moving playhead-like accents are graphic emphasis over real stills, not claimed live captures.

## Visual system
- **Grounds:** anodised teal gradient (#0b3032 → #031012) with fine brushed lines for metal scenes; warm bone paper (#e8dcc2 → #d9c9a8) for the reveal. Dark scenes use cream #f4ecd8, amber #ffb454, aqua #5be3ca and muted teal #8bbbb0. The paper scene uses deep teal #092a2c and burnt brass #a8530d.
- **Type:** Barlow Condensed Bold/SemiBold for display and statements; IBM Plex Mono SemiBold/Medium for labels, numbers and footer metadata.
- **Signature device:** real screen framed by thin brass rule, offset 8px housing ring and an amber LED. No glass cards, pill fetish, floating skew or 3D tilt.
- **Start frames:** every beat cut enters with real readable content mid-gesture (partial title wipe or the already recognizable screenshot and/or mark). Frame 0 is GLITCH over the real PERFORM screen, never black.
- **BANNED by default and kept out:** dark empty void with tiny centred UI, glow particles, generic blurred gradient orbs, cream-serif-mono editorial template, sequential fade-up on every layer, three equal feature cards, fake interactions, continued drifting after landing.

## Shot list (frame-exact at 30 fps)

| # | File | Global time | Local | Frames | Job and exact on-screen copy | Motion |
|---|---|---|---|---|---|---|
| 01 | compositions/s01-glitch.html | 0.0–3.0 | 0–3 | 0–89 | **GLITCH / ENGINE IN.** Kicker MODDY AUDIO / MODEL MFP-01; TEMPO-SYNCED / SIX FX SLOTS OUT; VST3 + STANDALONE · WINDOWS x64 · v1.0.0. Real teal PERFORM shot. | Screenshot arrives from right 135px to 0 in 0.55s; GLITCH lands from -150 and does a 4-step 15px jitter; ENGINE IN lands at 0.18s; rule draws; slow 1.8% push begins 0.68s. |
| 02 | compositions/s02-reveal.html | 3.0–6.0 | 0–3 | 90–179 | Bone-paper panel. **MODFX PRO** in 330px display, hairline rules, GLITCH ENGINE IN. SIX FX SLOTS OUT., TEMPO-SYNCED / 18 EFFECTS / 79 PRESETS / 103 CONTROLS, VST3 + STANDALONE, WINDOWS x64 / 2026, v1.0.0 stamp. | MODFX PRO clip-wipes open 0.04–0.72s; brass segmented rule draws; amber certification chip rotates in; subline rises; slow 1.8% push. |
| 03 | compositions/s03-rack.html | 6.0–10.0 | 0–4 | 180–299 | **SIX SLOTS. / EIGHTEEN EFFECTS.** Note: Reorder the chain. Every slot has its own 16-step gate. 18 EFFECT TYPES / ONE CHAIN. Real teal FX RACK shot. | Titles clip/slide in 0–0.56s; screenshot rises from y+90, scale 1.045→1; amber outline focuses row 1 from 1.12s and breathes; camera pushes 3.6% toward upper rows. |
| 04 | compositions/s04-morph.html | 10.0–14.0 | 0–4 | 300–419 | **MORPH / IT.** One XY pad. Eight scenes. Blend glitch against FX. X → FX AMOUNT, Y ↑ GLITCH AMOUNT; 4-WAY PAD / SCENES 1–8 / A/B. Real teal MORPH blend shot. | Screenshot arrives from x+150; MORPH clip wipe; IT. rises; X/Y bars fill to full; brass focus rings land on the real puck at 1.05s and pulse outward twice; slow 2.5% push. |
| 05 | compositions/s05-themes.html | 14.0–18.0 | 0–4 | 420–539 | **THREE FINISHES. / ONE MACHINE.** Kicker 04 / THREE COMPLETE THEMES. Real PERFORM shots swap. Labels: TEAL ANODISE, BONE &amp; WALNUT, ONYX &amp; STEEL. The three colour bars and the real screens carry the finish detail; short labels keep each name comfortably readable for its hold. Audit typography was raised to at least 28px for all reading labels. | Headline clip/slide first 0.52s; teal fades 1.16–1.26s; bone enters 1.27–1.41s and fades 2.50–2.60s; onyx enters 2.62–2.76s and holds to 4.0s; each theme settles from 1.035 scale; onyx finishes with a 1.8% push from 3.15s. Theme layers never overlap as visible text. |
| 06 | compositions/s06-endcard.html | 18.0–22.0 | 0–4 | 540–659 | Shipping icon mark. **MODFX PRO**. GLITCH ENGINE IN. SIX FX SLOTS OUT. Amber CTA: DOWNLOAD v1.0.0 / MODDYS.NET/MODFX. VST3 + STANDALONE / WINDOWS x64 / 79 PRESETS. MODDY AUDIO / MODEL MFP-01 / 2026. | Icon rotates -24° and scales 0.55→1 with back overshoot in 0.54s; halo expands then breathes; wordmark clip-wipes 0.20–0.82s; tagline rises at 0.57s; rule at 0.69s; CTA scales 0.84→1 at 0.86–1.28s; CTA held 2.72s. |

## Sound
Original synthesized score, 120 BPM, 22.0s, 48kHz stereo PCM; see `tools/make_score.py`. Kick on every beat with snares on 2 and 4, 16th hat pattern, D-minor sub-bass riff, minor-nine off-beat stabs, high tick motif, and filtering risers ending at 3, 6, 10, 14 and 18s. Rendered RMS is steady, peaks normalised to 0.88, 1.25s fade to silence. Root `<audio id="modfx-score">` carries it at 0.9 gain.

## Acceptance gates
- `hyperframes check --json`: no errors; every warning weighed. Layout and contrast audits must run (not 0 samples).
- Midpoint snapshots for every scene and key transition frames read as pixels; no clipped titles, no overlaid labels, no tiny-on-void composition.
- Rendered MP4: 1920×1080, 30fps, 22.0s, H.264 + AAC, non-silent, decoded frames at 0.3, 2.0, 3.6, 5.0, 7.0, 9.3, 11.0, 12.3, 15.0, 16.4, 17.4, 19.0, 21.5 match the storyboard.
- No network assets at render time; GSAP, fonts, screenshots, icon, score and ALL scene assets are local.
- Source stays editable: root hosts one scene per sub-composition; each scene is HTML/CSS/GSAP inside `<template>`; copy, colours and images are plain editable markup.