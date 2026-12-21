#include "Effects.h"

namespace mfx
{

const int FxSlot::Fdn::baseMs[FxSlot::Fdn::kLines] = { 29, 37, 43, 53, 61, 71, 83, 97 };

// ---------------------------------------------------------------------------
// FDN reverb
// ---------------------------------------------------------------------------
void FxSlot::Fdn::prepare (double srate)
{
    for (int i = 0; i < kLines; ++i)
    {
        const int mx = nextPow2 ((int) (baseMs[i] * srate / 1000.0 * 2.0) + 8);
        maxLen[i] = mx;
        line[i].assign ((size_t) mx, 0.0f);
        wp[i] = 0;
        lp[i] = 0.0f;
        len[i] = juce::jlimit (8, mx - 2, (int) (baseMs[i] * srate / 1000.0));
        g[i] = 0.5f;
    }

    static const double diffLens[2][2] = { { 257.0, 113.0 }, { 211.0, 151.0 } };
    for (int ch = 0; ch < 2; ++ch)
        for (int j = 0; j < 2; ++j)
        {
            diff[ch][j].prepare ((int) (diffLens[ch][j] * srate / 48000.0) + 1);
            diff[ch][j].g = 0.58f;
        }

    lastSize = lastDamp = -1.0f;
}

void FxSlot::Fdn::reset()
{
    for (int i = 0; i < kLines; ++i)
    {
        std::fill (line[i].begin(), line[i].end(), 0.0f);
        wp[i] = 0;
        lp[i] = 0.0f;
    }
    for (int ch = 0; ch < 2; ++ch)
        for (int j = 0; j < 2; ++j)
            diff[ch][j].clear();
    lastSize = lastDamp = -1.0f;
}

void FxSlot::Fdn::update (float size, float dampN, double srate)
{
    if (std::abs (size - lastSize) > 0.002f || std::abs (dampN - lastDamp) > 0.001f)
    {
        lastSize = size;
        lastDamp = dampN;

        const float rt60 = juce::jlimit (0.20f, 4.5f, 0.25f + (size - 0.15f) * 2.6f);
        for (int i = 0; i < kLines; ++i)
        {
            const int newLen = juce::jlimit (8, maxLen[i] - 2, (int) (baseMs[i] * srate / 1000.0 * size));
            len[i] = newLen;
            // Shrinking the line used to reset wp to 0 (all 8 lines jumped to the
            // start of their buffers = click on every SIZE step down). Clamp it into
            // the new length instead: the move is at most the size of the step.
            if (wp[i] >= newLen)
                wp[i] = newLen - 1;
            g[i] = (float) std::pow (10.0, -3.0 * ((double) newLen / srate) / rt60);
        }

        const float cutoff = expMap (1.0f - juce::jlimit (0.0f, 1.0f, dampN), 700.0f, 16000.0f);
        dampA = 1.0f - std::exp (-6.2831853f * cutoff / (float) srate);
    }
}

void FxSlot::Fdn::process (const float* inL, const float* inR, float* outL, float* outR, int n)
{
    for (int i = 0; i < n; ++i)
    {
        float dl = diff[0][0].process (inL[i]);
        dl = diff[0][1].process (dl);
        float dr = diff[1][0].process (inR[i]);
        dr = diff[1][1].process (dr);
        const float in = (dl + dr) * 0.32f;

        float v[kLines];
        float sum = 0.0f;
        for (int k = 0; k < kLines; ++k)
        {
            const float d = line[k][(size_t) wp[k]];
            lp[k] += dampA * (d - lp[k]);
            v[k] = lp[k];
            sum += v[k];
        }
        const float mixTerm = (2.0f / (float) kLines) * sum;

        float yl = 0.0f, yr = 0.0f;
        for (int k = 0; k < kLines; ++k)
        {
            const float fb = v[k] - mixTerm;
            line[k][(size_t) wp[k]] = in + fb * g[k];
            if (++wp[k] >= len[k])
                wp[k] = 0;
            if ((k & 1) == 0) yl += v[k]; else yr += v[k];
        }
        outL[i] = yl * 0.42f;
        outR[i] = yr * 0.42f;
    }
}

// ---------------------------------------------------------------------------
// FxSlot lifecycle
// ---------------------------------------------------------------------------
void FxSlot::prepare (double sampleRate, int maxBlockSize)
{
    sr = sampleRate;
    srF = (float) sampleRate;
    dcL.setCutoffHz (20.0f, srF);
    dcR.setCutoffHz (20.0f, srF);
    captureSize = nextPow2 ((int) (sampleRate * 2.4));
    cap.prepare (captureSize);

    svfL.reset(); svfR.reset();
    combL.prepare ((int) (sampleRate / 30.0) + 8);
    combR.prepare ((int) (sampleRate / 30.0) + 8);
    combDampL.reset(); combDampR.reset();

    // scratch buffers are jmax(maxBlockSize,16) + 8 long (see below): the
    // oversampler must cover the same length or a block larger than prepared
    // writes past the end of its internal buffers.
    const int scratchSize = juce::jmax (maxBlockSize, 16) + 8;
    driveOs = std::make_unique<juce::dsp::Oversampling<float>> (
        2, 1, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, true);
    driveOs->initProcessing ((size_t) scratchSize);

    dlL.prepare ((int) (sampleRate * 1.05) + 8);
    dlR.prepare ((int) (sampleRate * 1.05) + 8);
    dampL.reset(); dampR.reset();
    toneL.reset(); toneR.reset();
    dcL.reset(); dcR.reset();

    reverb.prepare (sampleRate);

    flL.prepare ((int) (sampleRate * 0.02) + 8);
    flR.prepare ((int) (sampleRate * 0.02) + 8);

    attackA  = 1.0f - std::exp (-1.0f / (0.0012f * srF));
    releaseA = 1.0f - std::exp (-1.0f / (0.020f * srF));

    scratchL.assign ((size_t) scratchSize, 0.0f);
    scratchR.assign ((size_t) scratchSize, 0.0f);

    reset();
}

void FxSlot::reset()
{
    cap.clear();
    curType = 0;
    prevGate = false;
    lastP1 = 0.5f; lastP2 = 0.5f; lastMix = 0.0f;
    rP1.snap (0.5f); rP2.snap (0.5f); rMix.snap (0.0f);
    smP1 = smP2 = -1.0f;
    offFade = 1.0f; fadingOut = false;
    osEnv = 0.0f;
    rng.seed (0x5eed1234u);
    resetEffectState();
}

void FxSlot::resetEffectState()
{
    svfL.reset(); svfR.reset();
    combL.clear(); combR.clear(); combDampL.reset(); combDampR.reset();
    driveLastXL = driveLastXR = 0.0f;
    driveAdaaL = driveAdaaR = 0.0f;
    toneL.reset(); toneR.reset(); dcL.reset(); dcR.reset();
    bcHeldL = bcHeldR = 0.0f; bcCount = 0;
    dlL.clear(); dlR.clear(); dampL.reset(); dampR.reset();
    reverb.reset();
    rmPhase = 0.0;
    flL.clear(); flR.clear(); flPhase = 0.0;
    for (int ch = 0; ch < 2; ++ch)
        for (int s = 0; s < 6; ++s)
            phX1[ch][s] = phY1[ch][s] = 0.0f;
    phFbL = phFbR = 0.0f; phPhase = 0.0; phAL = phAR = 0.0f;
    vsPos = 0.0; vsSpeed = 1.0f; vsElapsed = 0.0f;
    rtPos = rvPos = shPosF = 0.0;
    rtGain = 1.0f;
    rtStart = rvStart = 0;
    rtSliceLen = rvLen = shSliceLen = shCountdown = 0;
    rvDirInt = -1;
    for (auto& g : grains) g = Grain{};
    grainCounter = 0; grainSpawnAcc = 0.0;
    gaterPhase = 0.0; gaterGain = 1.0f;
}

inline float FxSlot::readCap (double absPos, float& l, float& r) const noexcept
{
    const int64_t i0 = (int64_t) std::floor (absPos);
    const float frac = (float) (absPos - (double) i0);
    cap.read (i0, frac, l, r);
    return 0.0f;
}

// ---------------------------------------------------------------------------
// Trigger handling
// ---------------------------------------------------------------------------
void FxSlot::handleTrigger (int type, float p1n, float p2n, double anchorAbs)
{
    osEnv = 0.0f;               // let the one-shot attack ramp (attackA, 1.2 ms) do the click guard
    const double writeAbs = anchorAbs;

    switch ((FxType) type)
    {
        case FxType::TapeStop:
            vsPos = writeAbs;
            vsSpeed = 1.0f;
            vsElapsed = 0.0f;
            break;

        case FxType::BackSpin:
        {
            vsPos = writeAbs;
            vsElapsed = 0.0f;
            vsSpeed = 1.0f;
            // Backward travel over `secs` is (|vsStartSpeed| - 1) * secs * sr / 3.
            // The old formula (1 + 3*depth .. 4x, up to 5 s -> 3.3-6.7 s of audio)
            // ran past the 2.4 s capture: vsPos clamped at the oldest sample and the
            // reel sat frozen there for the rest of the gesture. Cap the excursion
            // to the capture so the whole spin is audible.
            const float secs = juce::jlimit (0.01f, 5.0f, fxP1 (type, p1n));
            const float depth = juce::jlimit (0.0f, 1.0f, p2n);
            const float wantSamples = (2.0f + 3.0f * depth) * secs * srF / 3.0f;
            const float maxSamples = (float) juce::jmax ((int64_t) 0, juce::jmin ((int64_t) (captureSize - 16), cap.writeAbs));
            const float reach = wantSamples > maxSamples ? 3.0f * maxSamples / (secs * srF)
                                                         : (2.0f + 3.0f * depth);
            vsStartSpeed = -(1.0f + juce::jmax (0.0f, reach));
            break;
        }

        case FxType::Retrigger:
        {
            const int len = juce::jlimit (32, captureSize / 2, (int) (fxP1 (type, p1n) * sr));
            // Only captured audio can be repeated: a trigger right after a reset /
            // sample-rate change used to "repeat" zeros past the write head.
            const int64_t have = juce::jmin ((int64_t) len, cap.writeAbs);
            if (have < 32)
                break;
            rtSliceLen = (int) have;
            rtStart = cap.writeAbs - have;
            rtPos = 0.0;
            rtGain = 1.0f;
            break;
        }

        case FxType::Reverser:
        {
            const int len = juce::jlimit (64, captureSize - 8, (int) (fxP1 (type, p1n) * sr));
            const int64_t have = juce::jmin ((int64_t) len, cap.writeAbs);
            if (have < 64)
                break;
            rvLen = (int) have;
            rvStart = cap.writeAbs - have;
            rvPos = (double) (have - 1);       // start on the newest captured sample, not past the head
            rvDirInt = -1;
            break;
        }

        case FxType::Stretcher:
        {
            const double gl = juce::jlimit (64.0, (double) (captureSize / 4), fxP1 (type, p1n) * sr);
            const double have = juce::jmin (gl, (double) cap.writeAbs);
            if (have < 64.0)
                break;
            grainLenSm = have;
            grainAnchorAbs = (double) cap.writeAbs - have;
            for (auto& g : grains) g = Grain{};
            grainCounter = 1;           // grain 0 is launched right here; the next spawn uses slot 1
            grainSpawnAcc = 0.0;
            // launch the first grain immediately
            grains[0].active = true;
            grains[0].phase = 0.0;
            grains[0].srcStart = grainAnchorAbs;
            break;
        }

        case FxType::Shuffler:
        {
            const int len = juce::jlimit (64, captureSize / 4, (int) (fxP1 (type, p1n) * sr));
            const int64_t have = juce::jmin ((int64_t) len, cap.writeAbs);
            if (have < 64)
                break;
            shSliceLen = (int) have;
            shPosF = (double) (cap.writeAbs - have);
            shCountdown = (int) have;
            shAge = 0;
            break;
        }

        default:
            break;
    }
}

// ---------------------------------------------------------------------------
// Process: capture + effect + gate + mix
// ---------------------------------------------------------------------------
void FxSlot::process (float* L, float* R, int n, int type, float p1n, float p2n,
                      float mixN, float mixScale, bool gate)
{
    const int chunk = juce::jmax (1, (int) scratchL.size());
    while (n > 0)
    {
        const int c = juce::jmin (n, chunk);
        processChunk (L, R, c, type, p1n, p2n, mixN, mixScale, gate);
        L += c;
        R += c;
        n -= c;
    }
}

void FxSlot::processChunk (float* L, float* R, int n, int type, float p1n, float p2n,
                           float mixN, float mixScale, bool gate)
{
    if (n <= 0)
        return;

    // input capture (runs for every slot, every block)
    for (int i = 0; i < n; ++i)
        cap.push (L[i], R[i]);

    type = juce::jlimit (0, kNumFxTypes - 1, type);

    // ---- effect type changes fade instead of hard-swapping the wet signal -----
    // A preset click or ROLL FX used to swap the wet path instantly and reset the
    // old effect's state (click + chopped tail). Now the old effect keeps running
    // while its contribution fades to zero over ~4 ms, then the new effect is
    // reset and fades in from zero. Gain 0 is dry, so both sides meet there.
    if (type != curType && type != pendingType)
    {
        if (curType == 0)
        {
            curType = type;                  // idle slot: start straight away
            resetEffectState();
            prevGate = false;
            osEnv = 0.0f;
            rng.seed (0x5eed1234u + (uint32_t) type * 7919u);
            swapDir = 0;
            swapGain = 1.0f;
        }
        else
        {
            pendingType = type;
            swapDir = 1;                     // fade the running effect out first
        }
    }
    else if (swapDir == 1 && type == curType)
    {
        pendingType = curType;               // reselected the running type: cancel the swap
    }

    if (type == 0 && curType == 0)
    {
        prevGate = gate;
        osEnv = 0.0f;
        swapDir = 0;
        swapGain = 1.0f;
        pendingType = -1;
        smP1 = p1n; smP2 = p2n;      // snap: next type starts from the current knob
        lastP1 = p1n; lastP2 = p2n; lastMix = mixN * mixScale;
        rP1.snap (lastP1); rP2.snap (lastP2); rMix.snap (lastMix);
        return;
    }

    const int runType = curType;
    const bool oneShot = isOneShot (runType);

    // A trigger belongs to the START of this chunk: the capture buffer was already
    // pushed with all n samples above, so anchor at writeAbs - n (a one-shot used
    // to be anchored at the chunk end, i.e. up to a whole sub-block late).
    const double chunkAnchorAbs = (double) cap.writeAbs - (double) n;

    // rising edge
    if (gate && !prevGate)
    {
        handleTrigger (runType, p1n, p2n, chunkAnchorAbs);
        if (runType == (int) FxType::Gater)
            gaterPhase = 0.0;               // chops start on the gate edge, not wherever the LFO happened to be
    }
    prevGate = gate;

    // smoothing ramps: one-pole at chunk rate (~2 ms) so the effective ramp time is
    // the same whether the block arrived as one chunk or was split at MIDI events
    if (smP1 < 0.0f) { smP1 = p1n; smP2 = p2n; }
    {
        const float smCoef = 1.0f - std::exp (-(float) n / (0.002f * srF));
        smP1 += (p1n - smP1) * smCoef;
        smP2 += (p2n - smP2) * smCoef;
    }
    rP1.set (smP1, n);
    rP2.set (smP2, n);

    const float targetMix = oneShot ? juce::jlimit (0.0f, 1.0f, mixN * mixScale)
                                    : juce::jlimit (0.0f, 1.0f, gate ? mixN * mixScale : 0.0f);
    rMix.set (targetMix, n);

    // Each effect routine writes the WET signal into the buffers, using the
    // ramps; the dry signal is kept aside for the mix below.
    std::copy (L, L + n, scratchL.begin());
    std::copy (R, R + n, scratchR.begin());

    switch ((FxType) runType)
    {
        case FxType::Lowpass:   processFilter (L, R, n, 0); break;
        case FxType::Highpass:  processFilter (L, R, n, 1); break;
        case FxType::Bandpass:  processFilter (L, R, n, 2); break;
        case FxType::Comb:      processComb (L, R, n); break;
        case FxType::Drive:     processDrive (L, R, n); break;
        case FxType::Bitcrush:  processBitcrush (L, R, n); break;
        case FxType::Delay:     processDelay (L, R, n); break;
        case FxType::Reverb:
        {
            reverb.update (fxP1 ((int) FxType::Reverb, rP1.at (n - 1)), rP2.at (n - 1), sr);
            reverb.process (scratchL.data(), scratchR.data(), L, R, n);   // dry is in scratchL/R
            break;
        }
        case FxType::RingMod:   processRingMod (L, R, n); break;
        case FxType::Flanger:   processFlanger (L, R, n); break;
        case FxType::Phaser:    processPhaser (L, R, n); break;
        case FxType::TapeStop:  processVarSpeed (L, R, n, false); break;
        case FxType::BackSpin:  processVarSpeed (L, R, n, true); break;
        case FxType::Retrigger: processRetrigger (L, R, n); break;
        case FxType::Reverser:  processReverser (L, R, n); break;
        case FxType::Stretcher: processStretcher (L, R, n); break;
        case FxType::Gater:     processGater (L, R, n); break;
        case FxType::Shuffler:  processShuffler (L, R, n); break;
        default: break;
    }

    // Swap crossfade gain for this chunk (linear sw0 -> sw1).
    const float invN = 1.0f / (float) juce::jmax (1, n);
    const float fadeN = juce::jmax (16.0f, 0.004f * srF);
    float sw0 = swapGain, sw1 = swapGain;
    if (swapDir == 1)
        sw1 = juce::jmax (0.0f, swapGain - (float) n / fadeN);
    else if (swapDir == 2)
        sw1 = juce::jmin (1.0f, swapGain + (float) n / fadeN);

    // Envelope + wet/dry mix. When fx_on was switched off the wet mix is faded
    // out over ~5 ms (fadingOut) on top of the normal mix ramp.
    const float envCoef = gate ? attackA : releaseA;
    const float fadeCoef = 1.0f - std::exp (-1.0f / (0.005f * srF));
    if (! fadingOut)
        offFade = 1.0f;
    if (runType != (int) FxType::Drive)
    {
        for (int i = 0; i < n; ++i)
        {
            if (oneShot)
                osEnv += ((gate ? 1.0f : 0.0f) - osEnv) * envCoef;
            if (fadingOut)
                offFade += (0.0f - offFade) * fadeCoef;

            const float sw = sw0 + (sw1 - sw0) * (float) i * invN;
            const float m = juce::jlimit (0.0f, 1.0f, rMix.at (i)) * (oneShot ? osEnv : 1.0f)
                          * (fadingOut ? offFade : 1.0f) * sw;
            const float dryL = scratchL[(size_t) i];
            const float dryR = scratchR[(size_t) i];
            L[i] = dryL + (L[i] - dryL) * m;
            R[i] = dryR + (R[i] - dryR) * m;
        }
    }
    else
    {
        // Drive already mixed its dry/wet pair inside the oversampled domain
        // (processDrive); only the swap gain is applied here.
        for (int i = 0; i < n; ++i)
        {
            if (fadingOut)
                offFade += (0.0f - offFade) * fadeCoef;
            const float sw = sw0 + (sw1 - sw0) * (float) i * invN;
            L[i] *= sw;
            R[i] *= sw;
        }
    }

    swapGain = sw1;
    if (swapDir == 1 && swapGain <= 0.0f)
    {
        // old effect fully faded: switch to the requested type and fade it in
        curType = pendingType;
        pendingType = -1;
        resetEffectState();
        prevGate = false;
        osEnv = 0.0f;
        rng.seed (0x5eed1234u + (uint32_t) juce::jmax (0, curType) * 7919u);
        swapDir = curType == 0 ? 0 : 2;
        swapGain = curType == 0 ? 1.0f : 0.0f;
    }
    else if (swapDir == 2 && swapGain >= 1.0f)
    {
        swapDir = 0;
        swapGain = 1.0f;
    }

    if (fadingOut && offFade < 1.0e-4f)
    {
        // fade complete: the slot goes idle (curType 0 = nothing running). Buffers
        // are NOT cleared here; selecting a type again goes through the
        // type-change path above.
        curType = 0;
        prevGate = false;
        osEnv = 0.0f;
        rMix.snap (0.0f);
        offFade = 1.0f;
        swapDir = 0;
        swapGain = 1.0f;
        pendingType = -1;
    }
    else if (oneShot && !gate && osEnv < 0.0005f)
        osEnv = 0.0f;

    lastP1 = p1n; lastP2 = p2n; lastMix = mixN * mixScale;
}

void FxSlot::processDisabled (float* L, float* R, int n, float p1n, float p2n, float mixN, float mixScale)
{
    if (curType == 0)
    {
        // idle: nothing to fade, just keep the capture buffer warm
        for (int i = 0; i < n; ++i)
            cap.push (L[i], R[i]);
        return;
    }

    fadingOut = true;
    process (L, R, n, curType, p1n, p2n, mixN, mixScale, false);
    fadingOut = false;
}

// ---------------------------------------------------------------------------
// Individual effects – all write WET signal back into L/R.
// ---------------------------------------------------------------------------

// Filters -----------------------------------------------------------------
void FxSlot::processFilter (float* L, float* R, int n, int mode)
{
    for (int i = 0; i < n; ++i)
    {
        const float p1 = rP1.at (i), p2 = rP2.at (i);
        if ((i & 7) == 0)
        {
            const float fc = fxP1 (curType, p1);
            const float q  = fxP2 (curType, p2);
            svfL.set (fc, q, srF);
            svfR.set (fc, q, srF);
        }
        float lp, bp, hp;
        svfL.process (L[i], lp, bp, hp);
        float l2, b2, h2;
        svfR.process (R[i], l2, b2, h2);
        if (mode == 0) { L[i] = lp; R[i] = l2; }
        else if (mode == 1) { L[i] = hp; R[i] = h2; }
        else { L[i] = bp; R[i] = b2; }
    }
}

void FxSlot::processComb (float* L, float* R, int n)
{
    // constant damping corner: once per chunk, not an exp() per sample after the
    // filter had already run with the previous coefficient
    combDampL.setCutoff (6000.0f, srF);
    combDampR.setCutoff (6000.0f, srF);
    const MappedRamp freqR = mappedP1 (curType, rP1), fbR = mappedP2 (curType, rP2);
    for (int i = 0; i < n; ++i)
    {
        const float freq = freqR.at (i);
        const float fb = fbR.at (i);
        const float d = juce::jlimit (2.0f, (float) (combL.size - 4), srF / freq);
        const float dl = combL.read (d);
        const float dr = combR.read (d);
        const float flp = combDampL.process (dl);
        const float frp = combDampR.process (dr);
        combL.push (L[i] + flp * fb);
        combR.push (R[i] + frp * fb);
        // resonant-gain compensation: a feedback comb peaks at 1 / (1 - fb); without
        // this the resonant band reached +21.9 dB at FDBK 100 % and slammed the clip guard.
        const float wc = 1.0f - fb;
        L[i] = dl * wc;
        R[i] = dr * wc;
    }
}

void FxSlot::processDrive (float* L, float* R, int n)
{
    const float p1t = rP1.to, p2t = rP2.to;
    const float db = fxP1 (curType, p1t);
    const float gain = std::pow (10.0f, db * 0.05f * 0.9f);
    // Level-matched auto gain: at DRIVE 0 a 0.5 reference passes as tanh (0.5);
    // at full drive the saturating output lands on the same level (the old
    // 1 / (0.35 + 0.65 sqrt (g)) made max DRIVE ~6.5 dB QUIETER than DRIVE 0).
    const float norm = std::tanh (0.5f) / std::max (1.0e-4f, std::tanh (0.5f * gain));
    const float toneHz = fxP2 (curType, p2t);
    // gain and tone coefficient are ramped across the chunk: a knob jump used to
    // step both at the chunk boundary (clipped click / zipper on DRIVE / TONE)
    const float aTone  = 1.0f - std::exp (-6.283185307f * std::min (toneHz, srF * 0.45f) / srF);
    const float aTone0 = toneL.a;
    const float gain0  = driveGainSm;
    driveGainSm = gain;

    float* chans[2] = { L, R };
    juce::dsp::AudioBlock<float> block (chans, 2, (size_t) n);
    auto up = driveOs->processSamplesUp (block);
    float* w0 = up.getChannelPointer (0);
    float* w1 = up.getChannelPointer (1);
    const int m = (int) up.getNumSamples();
    const float invM = 1.0f / (float) std::max (1, m);

    for (int i = 0; i < m; ++i)
    {
        const float g = gain0 + (gain - gain0) * (float) i * invM;
        const float xl = w0[i] * g;          // w0/w1 still hold the upsampled DRY here
        const float xr = w1[i] * g;
        // ADAA1 tanh: the antiderivative of the previous sample is cached, so this
        // is one adaaTanh call per channel per sample instead of two.
        float fl, fr;
        if (std::abs (xl - driveLastXL) > 1e-5f)
        {
            const float a = adaaTanh (xl);
            fl = (a - driveAdaaL) / (xl - driveLastXL);
            driveAdaaL = a;
        }
        else
        {
            fl = std::tanh (0.5f * (xl + driveLastXL));
            driveAdaaL = adaaTanh (xl);
        }
        if (std::abs (xr - driveLastXR) > 1e-5f)
        {
            const float a = adaaTanh (xr);
            fr = (a - driveAdaaR) / (xr - driveLastXR);
            driveAdaaR = a;
        }
        else
        {
            fr = std::tanh (0.5f * (xr + driveLastXR));
            driveAdaaR = adaaTanh (xr);
        }
        driveLastXL = xl;
        driveLastXR = xr;
        // Mix dry + wet INSIDE the oversampled domain. The dry copy used to stay at
        // base rate and lag the oversampling round trip (~2.6 samples), so MIX below
        // 100 % comb-filtered the slot: a null at fs / 5.27 (9.09 kHz @ 48 k).
        const float mix = juce::jlimit (0.0f, 1.0f, rMix.at (juce::jmin (n - 1, i >> 1)));
        w0[i] += (fl * norm - w0[i]) * mix;
        w1[i] += (fr * norm - w1[i]) * mix;
    }
    driveOs->processSamplesDown (block);

    const float invN = 1.0f / (float) std::max (1, n);
    for (int i = 0; i < n; ++i)
    {
        const float a = aTone0 + (aTone - aTone0) * (float) i * invN;
        toneL.a = a;
        toneR.a = a;
        L[i] = dcL.process (toneL.process (L[i]));
        R[i] = dcR.process (toneR.process (R[i]));
    }
}

void FxSlot::processBitcrush (float* L, float* R, int n)
{
    const MappedRamp bitsR = mappedP1 (curType, rP1), holdR = mappedP2 (curType, rP2);
    float levels = 1.0f;
    for (int i = 0; i < n; ++i)
    {
        if ((i & 3) == 0)
            levels = std::exp2 (juce::jlimit (1.0f, 16.0f, bitsR.at (i)) - 1.0f);
        // HOLD is a length at 48 kHz: scale it with the sample rate so the same
        // preset keeps the same down-sampled character at 44.1 / 96 / 192 kHz.
        // Fractional holds (the knob's continuous range) are kept as a fractional
        // count instead of being rounded to whole samples.
        const float hold = juce::jlimit (1.0f, 192.0f, holdR.at (i) * (srF / 48000.0f));
        if (bcCount <= 0.0f)
        {
            bcHeldL = std::round (juce::jlimit (-1.0f, 1.0f, L[i]) * levels) / levels;
            bcHeldR = std::round (juce::jlimit (-1.0f, 1.0f, R[i]) * levels) / levels;
            bcCount = hold;
        }
        bcCount -= 1.0f;
        L[i] = bcHeldL;
        R[i] = bcHeldR;
    }
}

void FxSlot::processDelay (float* L, float* R, int n)
{
    dampL.setCutoff (3800.0f, srF);
    dampR.setCutoff (3800.0f, srF);
    const MappedRamp msR = mappedP1 (curType, rP1), fbR = mappedP2 (curType, rP2);
    for (int i = 0; i < n; ++i)
    {
        const float ms = msR.at (i);
        const float fb = fbR.at (i);
        const float d = juce::jlimit (2.0f, (float) (dlL.size - 4), ms * 0.001f * srF);
        const float dl = dlL.read (d);
        const float dr = dlR.read (d);
        const float fl = dampL.process (dl);
        const float fr = dampR.process (dr);
        dlL.push (L[i] + fl * fb);
        dlR.push (R[i] + fr * fb);
        L[i] = dl;
        R[i] = dr;
    }
}

void FxSlot::processRingMod (float* L, float* R, int n)
{
    const MappedRamp incR = mappedP1 (curType, rP1);
    for (int i = 0; i < n; ++i)
    {
        const double inc = (double) incR.at (i) / sr;
        const float depth = juce::jlimit (0.0f, 1.0f, rP2.at (i));

        rmPhase += inc;
        if (rmPhase >= 1.0) rmPhase -= std::floor (rmPhase);
        const float c = (float) std::sin (6.283185307179586 * rmPhase);
        const float g = 1.0f - depth + depth * c;
        L[i] *= g;
        R[i] *= g;
    }
}

void FxSlot::processFlanger (float* L, float* R, int n)
{
    const MappedRamp incR = mappedP1 (curType, rP1);
    for (int i = 0; i < n; ++i)
    {
        const double inc = (double) incR.at (i) / sr;
        const float depth = juce::jlimit (0.0f, 1.0f, rP2.at (i));

        flPhase += inc;
        if (flPhase >= 1.0) flPhase -= 1.0;

        const float baseMs = 0.4f + depth * 5.5f * (0.5f + 0.5f * std::sin (6.2831853f * (float) flPhase));
        const float dL = baseMs * 0.001f * srF;
        const float dR = (baseMs * (0.85f + 0.3f * (0.5f + 0.5f * std::sin (6.2831853f * (float) flPhase + 1.5707963f)))) * 0.001f * srF;
        const float fb = 0.25f + 0.5f * depth;

        const float dl = flL.read (dL);
        const float dr = flR.read (dR);
        flL.push (juce::jlimit (-4.0f, 4.0f, L[i] + dl * fb));
        flR.push (juce::jlimit (-4.0f, 4.0f, R[i] + dr * fb));
        L[i] = dl;
        R[i] = dr;
    }
}

void FxSlot::processPhaser (float* L, float* R, int n)
{
    const MappedRamp incR = mappedP1 (curType, rP1);
    for (int i = 0; i < n; ++i)
    {
        const double inc = (double) incR.at (i) / sr;
        const float depth = juce::jlimit (0.0f, 1.0f, rP2.at (i));

        phPhase += inc;
        if (phPhase >= 1.0) phPhase -= 1.0;

        // The LFO tops out at 5 Hz, so the two sin()/pow()/tan() coefficient sets are
        // refreshed every 4 samples (a 0.4 % frequency step at the worst case, far
        // below what a 6-stage allpass chain can zipper on) - per-sample they cost
        // ~2.8 ms of CPU per second of audio per active Phaser slot.
        if ((i & 3) == 0)
        {
            const float oct = 0.5f + 2.5f * depth;         // 0.5 .. 3 octaves total
            const float fL = 520.0f * std::pow (2.0f, oct * (std::sin (6.2831853f * (float) phPhase)));
            const float fR = 520.0f * std::pow (2.0f, oct * (std::sin (6.2831853f * (float) phPhase + 1.5707963f)));
            auto coeff = [this] (float hz)
            {
                const float t = std::tan (3.14159265f * juce::jlimit (60.0f, srF * 0.4f, hz) / srF);
                return (t - 1.0f) / (t + 1.0f);
            };
            phAL = coeff (fL);
            phAR = coeff (fR);
        }

        float xl = L[i] + phFbL * 0.55f;
        float xr = R[i] + phFbR * 0.55f;
        for (int s = 0; s < 6; ++s)
        {
            const float yl = phAL * xl + phX1[0][s] - phAL * phY1[0][s];
            phX1[0][s] = xl; phY1[0][s] = yl; xl = yl;
            const float yr = phAR * xr + phX1[1][s] - phAR * phY1[1][s];
            phX1[1][s] = xr; phY1[1][s] = yr; xr = yr;
        }
        phFbL = juce::jlimit (-2.0f, 2.0f, xl);
        phFbR = juce::jlimit (-2.0f, 2.0f, xr);
        L[i] = xl;
        R[i] = xr;
    }
}

// Variable-speed playback (Tape Stop / Back Spin) ----------------------------
void FxSlot::processVarSpeed (float* L, float* R, int n, bool backSpin)
{
    if (!prevGate && vsSpeed > 0.999f && !backSpin)
    {
        // idle passthrough
        return;
    }

    const MappedRamp secsR = mappedP1 (curType, rP1), depthR = mappedP2 (curType, rP2);
    for (int i = 0; i < n; ++i)
    {
        const float secs = juce::jlimit (0.01f, 5.0f, secsR.at (i));
        const double writeAbs = (double) cap.writeAbs;

        if (prevGate)
        {
            vsElapsed += 1.0f / srF;
            const float u = juce::jlimit (0.0f, 1.0f, vsElapsed / secs);
            if (!backSpin)
            {
                const float depth = juce::jlimit (0.0f, 1.0f, depthR.at (i));
                vsSpeed = 1.0f - depth * u * u;      // 0 % = no dive, 100 % = true halt
            }
            else
            {
                // DEPTH is read live (it used to be baked at trigger): reach =
                // 2 + 3 * depth sixteenths, capped by the captured history.
                const float depth = juce::jlimit (0.0f, 1.0f, depthR.at (i));
                const float maxS = (float) juce::jmax ((int64_t) 0, juce::jmin ((int64_t) (captureSize - 16), cap.writeAbs));
                const float want = (2.0f + 3.0f * depth) * secs * srF / 3.0f;
                const float reach = want > maxS ? juce::jmin (3.0f, 3.0f * maxS / juce::jmax (1.0f, secs * srF))
                                                : (2.0f + 3.0f * depth);
                vsStartSpeed = -(1.0f + reach);
                vsSpeed = 1.0f + (vsStartSpeed - 1.0f) * (1.0f - u) * (1.0f - u);
            }
        }
        else
        {
            // release: snap back to normal speed
            vsSpeed += (1.0f - vsSpeed) * (1.0f - std::exp (-1.0f / (0.025f * srF)));
            if (std::abs (vsSpeed - 1.0f) < 0.002f)
                vsSpeed = 1.0f;
        }

        if (!prevGate && vsSpeed == 1.0f)
        {
            vsPos = writeAbs;
            // passthrough
            continue;
        }

        vsPos += (double) vsSpeed;
        if (vsPos > writeAbs - 1.0)
            vsPos = writeAbs - 1.0;
        double minPos = (double) cap.oldestValid() + 3.0;
        if (minPos < 0.0)
            minPos = 0.0;                    // nothing captured before sample 0 to spin back into
        if (vsPos < minPos)
            vsPos = minPos;

        float l, r;
        readCap (vsPos, l, r);
        L[i] = l;
        R[i] = r;
    }
}

void FxSlot::processRetrigger (float* L, float* R, int n)
{
    if (rtSliceLen <= 0)
        return;

    const float decay = juce::jlimit (0.0f, 1.0f, rP2.to);
    const float perLoop = 1.0f - 0.97f * decay;

    // Live LENGTH knob (was baked at trigger) and re-anchor when the source slice
    // has aged out of the 2.4 s ring (a held gate longer than that read new audio).
    const int liveLen = juce::jlimit (32, captureSize / 2, (int) (fxP1 ((int) FxType::Retrigger, rP1.to) * sr));
    if (liveLen != rtSliceLen)
    {
        rtSliceLen = liveLen;
        if (rtPos >= (double) rtSliceLen)
            rtPos = std::fmod (rtPos, (double) rtSliceLen);
    }
    if (cap.writeAbs > 0 && ! cap.valid (rtStart))
        rtStart = juce::jmax ((int64_t) 0, cap.writeAbs - (int64_t) rtSliceLen);   // source aged out of the ring

    // never read past the write head (a trigger with short history used to loop zeros)
    const int64_t avail = cap.writeAbs - rtStart;
    if (avail < 32)
        return;
    const int span = juce::jmin (rtSliceLen, (int) avail);
    // click-free loop point: ~1.5 ms window at both slice edges (linear, gain 0 at the wrap)
    const double xfN = (double) juce::jmax (4, (int) (0.0015 * sr));

    for (int i = 0; i < n; ++i)
    {
        const int64_t idx0 = rtStart + (int64_t) rtPos;
        const int64_t idx1 = idx0 + 1 < rtStart + span ? idx0 + 1 : rtStart;
        const float f = (float) (rtPos - std::floor (rtPos));
        const float l = cap.readL (idx0) + (cap.readL (idx1) - cap.readL (idx0)) * f;
        const float r = cap.readR (idx0) + (cap.readR (idx1) - cap.readR (idx0)) * f;
        const float w = (float) juce::jlimit (0.0, 1.0, juce::jmin (rtPos, (double) span - 1.0 - rtPos) / xfN);

        L[i] = l * rtGain * w;
        R[i] = r * rtGain * w;

        rtPos += 1.0;
        if (rtPos >= (double) span)
        {
            rtPos -= (double) span;
            rtGain *= perLoop;
            if (rtGain < 0.001f) rtGain = 0.001f;
        }
    }
}

void FxSlot::processReverser (float* L, float* R, int n)
{
    if (rvLen <= 0)
        return;

    const bool ping = rP2.to > 0.5f;

    const int liveLen = juce::jlimit (64, captureSize - 8, (int) (fxP1 ((int) FxType::Reverser, rP1.to) * sr));
    if (liveLen != rvLen)
    {
        rvLen = liveLen;
        if (rvPos >= (double) rvLen)
            rvPos = std::fmod (rvPos, (double) rvLen);
    }
    if (cap.writeAbs > 0 && ! cap.valid (rvStart))
        rvStart = juce::jmax ((int64_t) 0, cap.writeAbs - (int64_t) rvLen);   // slice aged out: re-capture

    const int64_t avail = cap.writeAbs - rvStart;
    if (avail < 16)
        return;
    const double span = (double) juce::jmin ((int64_t) rvLen, avail);
    if (rvPos >= span)
        rvPos = span - 1.0;
    const double xfN = (double) juce::jmax (4, (int) (0.0015 * sr));   // click-free boundary window

    for (int i = 0; i < n; ++i)
    {
        rvPos += rvDirInt;
        if (rvPos < 0.0)
        {
            if (ping) { rvDirInt = 1; rvPos = 0.0; }
            else rvPos = span - 1.0;
        }
        else if (rvPos >= span)
        {
            rvDirInt = -1;
            rvPos = span - 1.0;
        }

        const int64_t idx = rvStart + (int64_t) rvPos;
        const float w = (float) juce::jlimit (0.0, 1.0, juce::jmin (rvPos, span - 1.0 - rvPos) / xfN);
        L[i] = cap.readL (idx) * w;
        R[i] = cap.readR (idx) * w;
    }
}

void FxSlot::processStretcher (float* L, float* R, int n)
{
    // GRAIN follows the live knob; the anchor re-captures when it has aged out of
    // the ring (a gate held past 2.4 s used to read whatever was written since).
    grainLenSm = juce::jlimit (64.0, (double) (captureSize / 4), fxP1 ((int) FxType::Stretcher, rP1.to) * sr);
    const double gl = grainLenSm;
    const double speed = juce::jlimit (0.0f, 2.0f, fxP2 (curType, rP2.to));
    const double writeAbs = (double) cap.writeAbs;
    if (writeAbs > 0.0 && ! cap.valid ((int64_t) grainAnchorAbs))
        grainAnchorAbs = juce::jmax (0.0, writeAbs - gl);

    for (int i = 0; i < n; ++i)
    {
        // spawn grains every half grain length (50% overlap, Hann COLA)
        grainSpawnAcc += 1.0;
        if (grainSpawnAcc >= gl * 0.5)
        {
            grainSpawnAcc -= gl * 0.5;
            Grain& g = grains[grainCounter & 1];
            // SPEED > 1x: the launched position outruns the write head, so clamp
            // to the newest complete grain window instead of spawning nothing
            // (which left the effect silent above 1.0x).
            const double newest = writeAbs - gl - 3.0;
            double srcStart = grainAnchorAbs + (double) grainCounter * gl * 0.5 * speed;
            if (newest > grainAnchorAbs)
            {
                srcStart = juce::jmin (srcStart, newest);
                g.active = true;
                g.phase = 0.0;
                g.srcStart = srcStart;
            }
            else
            {
                g.active = false;
            }
            ++grainCounter;
        }

        float sl = 0.0f, sr = 0.0f;
        for (int k = 0; k < 2; ++k)
        {
            Grain& g = grains[k];
            if (!g.active) continue;
            const double ph = g.phase;
            const float w = 0.5f - 0.5f * std::cos (6.2831853f * (float) ph);
            const double rpPos = g.srcStart + ph * gl;
            if (rpPos >= (double) cap.writeAbs - 1.0)
            {
                g.active = false;            // grain would read past the write head (first grain after a reset)
                continue;
            }
            const int64_t i0 = (int64_t) std::floor (rpPos);
            const float frac = (float) (rpPos - (double) i0);
            float l, r;
            cap.read (i0, frac, l, r);
            sl += l * w;
            sr += r * w;
            g.phase += 1.0 / gl;
            if (g.phase >= 1.0) g.active = false;
        }
        L[i] = sl;
        R[i] = sr;
    }
}

void FxSlot::processGater (float* L, float* R, int n)
{
    const float coef = 1.0f - std::exp (-1.0f / (0.0018f * srF));
    const MappedRamp incR = mappedP1 (curType, rP1), dutyR = mappedP2 (curType, rP2);
    for (int i = 0; i < n; ++i)
    {
        const double inc = (double) incR.at (i) / sr;
        const float duty = juce::jlimit (0.02f, 0.98f, dutyR.at (i));
        gaterPhase += inc;
        if (gaterPhase >= 1.0) gaterPhase -= 1.0;
        const float target = gaterPhase < (double) duty ? 1.0f : 0.0f;
        gaterGain += (target - gaterGain) * coef;
        L[i] *= gaterGain;
        R[i] *= gaterGain;
    }
}

void FxSlot::processShuffler (float* L, float* R, int n)
{
    if (shSliceLen <= 0)
        return;

    const float chaos = juce::jlimit (0.0f, 1.0f, rP2.to);
    const double writeAbs = (double) cap.writeAbs;

    const int liveLen = juce::jlimit (64, captureSize / 4, (int) (fxP1 ((int) FxType::Shuffler, rP1.to) * sr));
    if (liveLen != shSliceLen)
    {
        shSliceLen = liveLen;
        if (shCountdown > shSliceLen)
            shCountdown = shSliceLen;
    }
    double minPos = (double) cap.oldestValid() + 7.0;
    if (minPos < 0.0)
        minPos = 0.0;                    // never look back before sample 0

    const double xfN = (double) juce::jmax (4, (int) (0.0015 * sr));   // splice window

    for (int i = 0; i < n; ++i)
    {
        const int64_t idx = (int64_t) shPosF;
        // Every splice used to be a hard sample step (a tick every slice). Window the
        // slice edges: gain ramps in after a jump and out before the next boundary.
        const double toEnd = juce::jmax (0.0, juce::jmin ((double) juce::jmax (0, shCountdown), (writeAbs - 2.0) - shPosF));
        const float w = (float) juce::jlimit (0.0, 1.0, juce::jmin ((double) shAge, toEnd) / xfN);
        L[i] = cap.readL (idx) * w;
        R[i] = cap.readR (idx) * w;

        shPosF += 1.0;
        --shCountdown;
        ++shAge;

        if (shPosF >= writeAbs - 2.0 || shCountdown <= 0)
        {
            if (shCountdown <= 0)
                shCountdown = shSliceLen;
            shAge = 0;

            const float roll = rng.nextFloat();
            if (roll < chaos * 0.34f)
            {
                // jump to another spot in the captured past
                shPosF = writeAbs - (double) shSliceLen - (double) (rng.nextFloat() * (float) (captureSize / 2));
            }
            else if (roll < chaos * 0.67f)
            {
                // step backwards by one slice
                shPosF -= (double) shSliceLen * 2.0;
            }
            else
            {
                shPosF = writeAbs - (double) shSliceLen;
            }

            if (shPosF < minPos) shPosF = minPos;
            if (shPosF > writeAbs - 2.0) shPosF = writeAbs - 2.0;
        }
    }
}

} // namespace mfx
