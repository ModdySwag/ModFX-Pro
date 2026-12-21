#!/usr/bin/env python3
"""Synthesize the original 120 BPM score for the ModFX Pro launch film.
All tones and noise are generated here with numpy; no samples or external audio.
Output: assets/audio/modfx-launch-score.wav (48 kHz stereo PCM16, 22.0 s).
"""
import os, wave
import numpy as np

SR = 48000
DUR = 22.0
N = int(DUR * SR)
TAU = 2.0 * np.pi
rng = np.random.default_rng(1200)
mix = np.zeros((N, 2), dtype=np.float64)

def add(sig, start, gain=1.0, pan=0.0):
    i = int(round(start * SR))
    if i >= N: return
    n = min(len(sig), N - i)
    if n <= 0: return
    l = gain * (1.0 - max(0.0, pan))
    r = gain * (1.0 + min(0.0, pan))
    mix[i:i+n, 0] += sig[:n] * l
    mix[i:i+n, 1] += sig[:n] * r

def kick():
    t = np.arange(int(0.36 * SR)) / SR
    f = 48.0 + 95.0 * np.exp(-t * 34.0)
    phase = TAU * np.cumsum(f) / SR
    body = np.sin(phase) * np.exp(-t * 12.5)
    click = rng.normal(0, 1, len(t)) * np.exp(-t * 700.0) * 0.18
    return body + click

def snare():
    t = np.arange(int(0.24 * SR)) / SR
    n = rng.normal(0, 1, len(t))
    hp = np.diff(n, prepend=0.0)
    body = np.sin(TAU * 186.0 * t) * np.exp(-t * 40.0) * 0.35
    return (hp * 0.55 + body) * np.exp(-t * 23.0)

def hat(open_=False):
    d = 0.16 if open_ else 0.055
    t = np.arange(int(d * SR)) / SR
    n = rng.normal(0, 1, len(t))
    hp = np.diff(np.diff(n, prepend=0.0), prepend=0.0)
    return hp * 0.25 * np.exp(-t * (22.0 if open_ else 88.0))

def saw_note(freq, dur, bright=1.0):
    t = np.arange(int(dur * SR)) / SR
    x = np.zeros(len(t))
    for k in range(1, 10):
        if k * freq > 9000: break
        x += np.sin(TAU * k * freq * t + 0.17 * k) / k * (bright ** (k - 1))
    env = (1.0 - np.exp(-t * 180.0)) * np.exp(-t * 7.0)
    # gentle one-zero low-pass keeps the bass round
    x = 0.72 * x + 0.28 * np.roll(x, 1)
    return x * env

def chord_stab(freqs, dur=0.72):
    t = np.arange(int(dur * SR)) / SR
    x = np.zeros(len(t))
    for j, f in enumerate(freqs):
        for det in (-0.004, 0.004):
            x += np.sin(TAU * f * (1 + det) * t + j * 1.3) * 0.16
        x += np.sin(TAU * 2 * f * t) * 0.035
    env = (1 - np.exp(-t * 350.0)) * np.exp(-t * 8.5)
    return x * env

def riser(dur=0.45):
    t = np.arange(int(dur * SR)) / SR
    n = rng.normal(0, 1, len(t))
    # moving high-pass by differencing; growing envelope into the cut
    x = np.diff(n, prepend=0.0) * (0.2 + 0.8 * (t / dur) ** 2)
    return x * np.sin(np.pi * np.clip(t / dur, 0, 1)) ** 1.4 * 0.35

K = kick()
S = snare()
H = hat(False)
OH = hat(True)

# 44 beats at 120 BPM. Drums run under the hook through the theme section.
for b in range(44):
    tb = b * 0.5
    add(K, tb, 0.85)
    if b % 2 == 1:
        add(S, tb, 0.58)
    for sub in range(2):
        th = tb + sub * 0.25
        add(H, th, 0.32 if sub == 0 else 0.2, pan=-0.18 if sub == 0 else 0.18)
    if b % 4 == 3:
        add(OH, tb + 0.25, 0.36, pan=0.12)

# Bass riff in D minor, two eighth-notes per beat.
riffs = {
    "D2": 73.416, "F2": 87.307, "C2": 65.406, "G2": 97.999, "A2": 110.0, "D3": 146.832,
}
pattern = ["D2","D2","D2","F2","D2","D2","C2","D2","D2","D2","G2","F2","D2","D2","A2","C2"]
for e in range(88):
    if e % 8 == 7: continue
    note = pattern[e % len(pattern)]
    if 36 <= e < 40: note = "D3" if e % 2 == 0 else "A2"
    add(saw_note(riffs[note], 0.235), e * 0.25, 0.38)

# Warm minor-nine stabs answer the kit on the off-beats.
Dm9 = [293.665, 349.228, 440.0, 523.251, 659.255]
Fmaj7 = [174.614, 220.0, 261.626, 329.628, 392.0]
GM = [196.0, 246.942, 293.665, 392.0, 440.0]
for bar in range(11):
    t0 = bar * 2.0
    voic = Dm9 if bar % 4 in (0, 2) else (Fmaj7 if bar % 4 == 1 else GM)
    for off in (0.25, 0.75, 1.25, 1.75):
        if (bar * 4 + int(off * 4)) % 5 == 4: continue
        add(chord_stab(voic, 0.56), t0 + off, 0.22, pan=0.14 if off in (0.25, 1.75) else -0.14)

# High bell/tick motif: sparse, glitch-like, opposite the off-beat stabs.
melody = [1174.66, 0, 880.0, 0, 1046.5, 0, 1318.5, 880.0]
for step in range(88):
    f = melody[step % len(melody)]
    if f == 0: continue
    tt = np.arange(int(0.11 * SR)) / SR
    sig = np.sin(TAU * f * tt) * np.exp(-tt * 35.0) * 0.12
    add(sig, step * 0.25, 0.55, pan=0.35 if step % 2 else -0.35)

# Riser hits into every visual cut and a soft reverse tail into the end card.
for cut in (3.0, 6.0, 10.0, 14.0, 18.0):
    add(riser(0.42), cut - 0.44, 0.72)

# Master: short fades, loudness normalization, peak-safe int16.
mix[:int(0.012 * SR)] *= np.linspace(0, 1, int(0.012 * SR))[:, None]
fade_n = int(1.25 * SR)
mix[-fade_n:] *= np.linspace(1, 0, fade_n)[:, None] ** 1.5
peak = np.max(np.abs(mix))
mix = mix / peak * 0.91
# soft safety limiter just on the hot transients
mix = np.tanh(mix * 1.05) / np.tanh(1.05)
peak2 = np.max(np.abs(mix))
mix = mix / peak2 * 0.88
pcm = (mix * 32767.0).astype("<i2")
out = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "assets", "audio", "modfx-launch-score.wav")
with wave.open(out, "wb") as w:
    w.setnchannels(2); w.setsampwidth(2); w.setframerate(SR); w.writeframes(pcm.tobytes())
print("wrote", out, "frames", len(pcm), "seconds", len(pcm) / SR, "peak", float(np.max(np.abs(mix))))
