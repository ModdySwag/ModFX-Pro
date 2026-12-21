#pragma once

#include "DspCore.h"
#include "Params.h"
#include <array>

namespace mfx
{

struct GlitchParams
{
    bool  on = true;
    float mix = 0.5f;          // already scaled by XY Y when XY blend is on
    int   grid = 2;            // index into gridChoices()
    float swing = 0.0f;        // 0..1 (d = swing * 0.5): warps event/slice lengths with the grid
    float minLen = 0.0f;       // normalised 0..1 -> 1..16 sixteenths
    float maxLen = 1.0f;       // normalised 0..1 -> 1..16 sixteenths
    std::array<float, 8> probs { 0.05f, 0.05f, 0.08f, 0.08f, 0.12f, 0.12f, 0.30f, 0.20f };
    float randPos = 0.13f;
    float reverse = 0.3f;
    float repeat = 0.6f;
    float repeatLen = 0.0f;    // normalised 0..1 -> slice length 1..16 sixteenths
    float fire = 0.85f;
    float fade = 0.2f;         // normalised 0..1 -> click guard 0..40 ms
    bool  deterministic = false;
    int   seed = 12345;
    int   mask = 0xAD29;
    bool  midiOnly = false;
};

// ---------------------------------------------------------------------------
// GlitchEngine: tempo-synced slicer / repeater / reverser / random-position
// player reading from a continuous 2.4 s capture of its input.
// The caller splits blocks at every grid boundary so events start on time.
// ---------------------------------------------------------------------------
class GlitchEngine
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        cap.prepare (nextPow2 ((int) (sampleRate * 2.4)));
        reset();
    }

    void reset()
    {
        cap.clear();
        active = false;
        lastStepIdx = std::numeric_limits<int64_t>::min();
        midiArm = false;
        mixSm = 0.0f;
        rngState = 0x1234567u;
        evDone = evSamplesLeft = evLen = evSliceLen = 0;
        evDir = 1;
        evLoop = false;
        evReadPos = evSrcStart = 0.0;
    }

    void noteOn() noexcept { midiArm = true; }
    void allNotesOff() noexcept { midiArm = false; }   // CC 123 / 120: drop a held MIDI arm
    bool isActive() const noexcept { return active; }
    int64_t getLastStepIdx() const noexcept { return lastStepIdx; }

    void process (float* L, float* R, int n, const GlitchParams& gp,
                  double pos16Start, double samplesPer16);

private:
    void tryFire (const GlitchParams& gp, int64_t stepIdx, double samplesPer16, int64_t trigAbs);

    double sr = 48000.0;
    CaptureBuffer cap;
    bool active = false;
    int64_t lastStepIdx = std::numeric_limits<int64_t>::min();
    bool midiArm = false;
    uint32_t rngState = 0x1234567u;
    float mixSm = 0.0f;

    // event state
    int64_t evLen = 0, evDone = 0, evSamplesLeft = 0, evSliceLen = 0;
    double evSrcStart = 0.0, evReadPos = 0.0;
    int evDir = 1;
    bool evLoop = false;
    int64_t evFadeIn = 0, evFadeOut = 0;
};

inline void GlitchEngine::tryFire (const GlitchParams& gp, int64_t stepIdx, double samplesPer16, int64_t trigAbs)
{
    const int cycleStep = (int) (stepIdx & 15);

    Rng dr;
    if (gp.deterministic)
        dr.seed (hash32 ((uint32_t) gp.seed * 2654435761u ^ (uint32_t) cycleStep * 0x9e3779b9u ^ 0xa53c9e1u));
    else
    {
        rngState ^= rngState << 13; rngState ^= rngState >> 17; rngState ^= rngState << 5;
        dr.seed (rngState ^ (uint32_t) gp.seed);
    }

    // 16-step trigger pattern
    if ((((uint32_t) gp.mask >> cycleStep) & 1u) == 0u)
        return;

    if (gp.midiOnly)
    {
        // A MIDI note always fires: g_fire is the probability of the free-running
        // trigger, and rolling it here used to eat half the notes (or all of them
        // at g_fire = 0).
        if (! midiArm)
            return;
        midiArm = false;
    }
    else if (dr.nextFloat() > gp.fire)
        return;

    // ---- length from the repeat-length probabilities ----
    float total = 0.0f;
    for (int k = 0; k < 8; ++k)
        total += std::max (0.0f, gp.probs[(size_t) k]);

    int len16 = 1;
    if (total > 0.0f)
    {
        const float r = dr.nextFloat() * total;
        float acc = 0.0f;
        for (int k = 0; k < 8; ++k)
        {
            acc += std::max (0.0f, gp.probs[(size_t) k]);
            if (r <= acc) { len16 = repeatLen16ths[k]; break; }
        }
    }

    int minS = 1 + (int) std::lround (juce::jlimit (0.0f, 1.0f, gp.minLen) * 15.0f);
    int maxS = 1 + (int) std::lround (juce::jlimit (0.0f, 1.0f, gp.maxLen) * 15.0f);
    if (minS > maxS) std::swap (minS, maxS);
    len16 = juce::jlimit (minS, maxS, len16);

    // Event and slice lengths follow the swung grid: a 1/16 that starts on an odd
    // step lasts (1 + d) sixteenths, one starting on an even step (1 - d), so a
    // swung event ends where the next swung grid line falls instead of running
    // straight past it (which swallowed the following step at high swing).
    const double swD = juce::jlimit (0.0, 0.5, 0.5 * (double) gp.swing);
    const double trigPos16 = (double) stepIdx * gridStepIn16ths (gp.grid);
    auto lenS = [swD, samplesPer16] (double p0, double s16) -> int64_t
    {
        const double real16 = swD > 0.0 ? (swungPos16 (p0 + s16, swD) - swungPos16 (p0, swD)) : s16;
        return (int64_t) std::llround (juce::jmax (0.001, real16) * samplesPer16);
    };
    const int64_t eventLenS = juce::jmax ((int64_t) 16, lenS (trigPos16, (double) len16));

    // ---- behaviour ----
    const bool doRepeat = dr.nextFloat() < gp.repeat;
    const bool rev      = dr.nextFloat() < gp.reverse;
    const bool randPos  = dr.nextFloat() < gp.randPos;
    const int rep16     = 1 + (int) std::lround (juce::jlimit (0.0f, 1.0f, gp.repeatLen) * 15.0f);

    // Absolute position of the trigger sample (the grid line can sit inside the
    // sub-block) - never the end of the block. Only the audio actually captured
    // so far can be looked back into: the ring is zero-filled, so a negative
    // start (first 2.4 s after prepare / reset) used to play mostly silence.
    const int64_t writeEnd = trigAbs;
    if (writeEnd < 16)
        return;

    int64_t sliceS = doRepeat ? lenS (trigPos16, (double) rep16) : eventLenS;
    sliceS = juce::jlimit ((int64_t) 16, eventLenS, sliceS);
    if (sliceS > (int64_t) cap.size - 8) sliceS = (int64_t) cap.size - 8;
    if (sliceS > writeEnd) sliceS = writeEnd;
    if (sliceS < 16) return;

    int64_t srcStart = writeEnd - sliceS;
    if (randPos)
    {
        int64_t span = (int64_t) cap.size - sliceS - 16;
        const int64_t avail = writeEnd - sliceS - 16;
        if (span > avail)
            span = avail;
        if (span > 16)
            srcStart = writeEnd - sliceS - (int64_t) (dr.nextFloat() * (float) span);
    }

    active = true;
    evLen = eventLenS;
    evDone = 0;
    evSamplesLeft = eventLenS;
    evSliceLen = sliceS;
    evSrcStart = (double) srcStart;
    evLoop = doRepeat;
    evDir = rev ? -1 : 1;
    evReadPos = rev ? (double) (srcStart + sliceS - 1) : (double) srcStart;

    const int64_t fadeSamples = (int64_t) (juce::jlimit (0.0f, 1.0f, gp.fade) * 0.040 * sr);
    evFadeIn  = juce::jmin (fadeSamples, eventLenS / 3);
    evFadeOut = juce::jmin (fadeSamples, eventLenS / 3);
}

inline void GlitchEngine::process (float* L, float* R, int n, const GlitchParams& gp,
                                   double pos16Start, double samplesPer16)
{
    for (int i = 0; i < n; ++i)
        cap.push (L[i], R[i]);

    const double grid16 = (double) gridStepIn16ths (gp.grid);
    const int64_t stepIdx = (int64_t) std::floor (pos16Start / grid16 + 1.0e-9);

    if (! gp.on)
        midiArm = false;                    // a stale MIDI arm must not fire later

    if (stepIdx != lastStepIdx)
    {
        lastStepIdx = stepIdx;
        if (gp.on && ! active)
        {
            // The grid line sits `cross16` sixteenths into this sub-block (0 for a
            // split exactly on the line): anchor the capture there, not at the end.
            const double cross16 = (double) stepIdx * grid16 - pos16Start;
            const int trigOff = juce::jlimit (0, juce::jmax (0, n - 1),
                                              (int) std::llround (juce::jmax (0.0, cross16) * samplesPer16));
            tryFire (gp, stepIdx, samplesPer16, cap.writeAbs - (int64_t) n + (int64_t) trigOff);
        }
    }

    // g_on switched off (or GLITCH OFF / a recalled scene) while an event is
    // running: fade it out over ~5 ms instead of letting it run to its (up to
    // one bar) end and block new triggers.
    if (! gp.on && active)
    {
        const int64_t quick = (int64_t) (0.005 * sr);
        if (evFadeOut < quick)
            evFadeOut = quick;
        if (evFadeOut > evSamplesLeft)
            evFadeOut = evSamplesLeft;
        if (evSamplesLeft > evFadeOut)
            evSamplesLeft = evFadeOut;
    }

    const float mixTarget = juce::jlimit (0.0f, 1.0f, gp.mix);
    const float mixCoef = 1.0f - std::exp (-1.0f / (0.004f * (float) sr));

    if (! active)
    {
        mixSm += (mixTarget - mixSm) * 0.05f;
        return;
    }

    const float xfF = (float) juce::jmin (evFadeIn, evSliceLen / 4);

    for (int i = 0; i < n && active; ++i)
    {
        // ---- envelope (click guard) ----
        float env = 1.0f;
        if (evFadeIn > 0 && evDone < evFadeIn)
            env = (float) evDone / (float) evFadeIn;
        if (evFadeOut > 0 && evSamplesLeft <= evFadeOut)
            env = juce::jmin (env, (float) (evSamplesLeft - 1) / (float) evFadeOut);   // last sample = 0

        // ---- read sample with seamless loop crossfade ----
        const double fpos = evReadPos;
        const int64_t i0 = (int64_t) std::floor (fpos);
        const float frac = (float) (fpos - (double) i0);
        float aL, aR;
        cap.read (i0, frac, aL, aR);

        if (evLoop && xfF > 1.0f)
        {
            const double space = evDir > 0 ? (evSrcStart + (double) evSliceLen - evReadPos)
                                           : (evReadPos - evSrcStart);
            if (space < (double) xfF)
            {
                float bL, bR;
                const double bpos = evReadPos - (double) evDir * (double) evSliceLen;
                const int64_t j0 = (int64_t) std::floor (bpos);
                cap.read (j0, (float) (bpos - (double) j0), bL, bR);
                const float t = juce::jlimit (0.0f, 1.0f, 1.0f - (float) (space / (double) xfF));
                aL += (bL - aL) * t;
                aR += (bR - aR) * t;
            }
        }

        evReadPos += (double) evDir;
        if (evLoop)
        {
            if (evDir > 0 && evReadPos >= evSrcStart + (double) evSliceLen)
                evReadPos -= (double) evSliceLen;
            else if (evDir < 0 && evReadPos < evSrcStart)
                evReadPos += (double) evSliceLen;
        }
        else
        {
            if (evDir > 0 && evReadPos >= evSrcStart + (double) evSliceLen)
                evReadPos = evSrcStart + (double) evSliceLen - 1.0;
            else if (evDir < 0 && evReadPos < evSrcStart)
                evReadPos = evSrcStart;
        }

        // ---- mix glitch over dry ----
        mixSm += (mixTarget - mixSm) * mixCoef;
        const float m = env * mixSm;

        L[i] += (aL - L[i]) * m;
        R[i] += (aR - R[i]) * m;

        ++evDone;
        if (--evSamplesLeft <= 0)
            active = false;
    }
}

} // namespace mfx
