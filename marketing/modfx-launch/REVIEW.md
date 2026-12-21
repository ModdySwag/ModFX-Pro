# ModFX Pro launch film — review

**Reviewed:** 21 December 2026. **Project:** `marketing/modfx-launch`. **Deliverable:** `docs/media/modfx-pro-launch.mp4`.

## Gates

- `hyperframes check`: **ok, 0 errors, 0 warnings**. Layout, contrast, craft and audio audits all enabled and passing. Earlier warnings (three repeated-fromTo baseline warnings, one 4.44:1 contrast pair, sub-28px microtype and short theme-descriptor holds) were fixed before render.
- `hyperframes snapshot --review`: 12 beat frames, 5 seam strips and the phone-width strip captured from the reviewed source; each moment read as pixels.
- `hyperframes snapshot --at 0,3.0,3.1,6.0,10.0,14.0,18.0,18.1`: cut frames read at full resolution. The first render review caught a blank frame 0 (title and screenshot off-stage), translucent overly blank cut frames at 6s, 10s and 14s, and the MORPH focus ring drawn ~200px below the real puck. All were corrected and re-read.
- `hyperframes preview --background --no-open`: runs at http://127.0.0.1:3002/#project/modfx-launch (HTTP 200 verified). This is the editable HyperFrames desktop-app/Studio preview; no mock-up interface was used.
- Final render: `hyperframes render --quality delivery`, exit 0. **13,651,895 bytes, 22.000s, 1920×1080, 30fps, H.264 yuv420p, AAC stereo 48kHz.** Video bitrate 4.76 Mb/s.
- Audio measured from the final MP4: mean volume −19.3 dB, max volume −1.4 dB. Original 120 BPM stereo score, 1.25s fade to silence.
- Eight frames decoded from the final MP4 at 0.1, 2.0, 4.5, 8.2, 12.1, 16.0, 20.5 and 21.9 s; contact sheet read. First frame is dense and on-message. End card is fully held for the final 2.7 seconds. All three themes confirmed in decoded output.

## Shots as seen

1. **0–3 s — glitch hook.** GLITCH/ENGINE IN. over the real teal PERFORM screen; amber offset type and glitch jitter establish the product in the first 100 ms.
2. **3–6 s — title reveal on bone paper.** Huge dark-teal/burnt-brass MODFX PRO wordmark wipes open; the segmented rule draws; product facts settle underneath.
3. **6–10 s — FX rack.** “SIX SLOTS. EIGHTEEN EFFECTS.” lands over the actual six-row FX RACK. Amber outline frames row 1 (the real Delay slot) and breathes; camera pushes gently in.
4. **10–14 s — XY MORPH.** “MORPH IT.” next to the real blend-on MORPH screen. An amber ring and halo land on the actual puck at FX + GLITCH; the X and Y amount bars fill. The second pulse expands and fades.
5. **14–18 s — three finishes.** “THREE FINISHES. ONE MACHINE.” The real PERFORM UI settles in Teal Anodise, cuts on beat to Bone & Walnut, then to Onyx & Steel. Each theme name holds with its image.
6. **18–22 s — end card.** Shipping brass-knob mark straightens and lands with overshoot; MODFX PRO wipes in; amber download CTA, URL, formats and maker line establish the final hold.

## Unresolved

None blocking. The lower 46–124px of the RACK and theme screenshots is deliberately cropped by the cinematic frame; those intentional image overflow regions are marked with `data-layout-allow-overflow`, and every caption, claim and key control remains fully visible. All screenshots are genuine off-screen renders of the app; no interactive recording is claimed. The beats describe real feature facts, and decorative highlights are never presented as live user input.