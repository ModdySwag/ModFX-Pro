# ModFX Pro — HyperFrames launch film

Editable source for the 22-second ModFX Pro launch film. The complete project is local and deterministic: GSAP 3.15 is vendored in `assets/vendor`, fonts/images/icon are in `assets`, and the 120 BPM score is synthesized by `tools/make_score.py`.

- `index.html` — root composition; six timed scene hosts and the score track.
- `compositions/s01…s06` — the six scenes. Each is a self-contained `<template>` composition with its timeline under `window.__timelines[...]`.
- `assets/images` — genuine 125% editor renders from the final v1.0.0 build.
- `STORYLINES.md`, `SPEC.md`, `REVIEW.md` — creative options, exact shot list and the final visual review.
- `hyperframes.json`, `meta.json`, `package.json` — HyperFrames scaffold metadata.

## Work on it

Run commands from this folder with the HyperFrames CLI (v0.10.15 was used for the release render). If you have the HyperFrames skill installed, use its launcher; otherwise the `npx hyperframes@0.10.15` equivalents work:

```powershell
# Example using the plugin-cli.mjs launcher from the HyperFrames skill
node "<path-to-hyperframes-skill>\scripts\plugin-cli.mjs" preview --background --no-open
node "<path-to-hyperframes-skill>\scripts\plugin-cli.mjs" check --json
node "<path-to-hyperframes-skill>\scripts\plugin-cli.mjs" snapshot --review
node "<path-to-hyperframes-skill>\scripts\plugin-cli.mjs" render --quality delivery -o ..\..\docs\media\modfx-pro-launch.mp4
```

Studio opens at http://127.0.0.1:3002/#project/modfx-launch while the background preview is running. Stop it with `preview --stop`.

To rebuild the original score, run `python tools\make_score.py` from this folder. The film is 1920×1080 at 30 fps, 22.0 seconds long. The editable source and delivered MP4 are both included in the release and site package.

Film-only dependencies: GSAP 3.15 is vendored for the timeline and remains under GreenSock’s standard no-charge licence (see https://gsap.com/standard-license/). The stills, fonts and score are the same open assets used by the product release.