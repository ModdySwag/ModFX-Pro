#pragma once

#include "DspCore.h"
#include "Params.h"
#include <juce_dsp/juce_dsp.h>

namespace mfx
{

inline MappedRamp mappedP1 (int type, const BlockRamp& r) noexcept
{
    const float a = fxP1 (type, r.from), b = fxP1 (type, r.to);
    return { a, (b - a) * r.invN };
}

inline MappedRamp mappedP2 (int type, const BlockRamp& r) noexcept
{
    const float a = fxP2 (type, r.from), b = fxP2 (type, r.to);
    return { a, (b - a) * r.invN };
}

// ---------------------------------------------------------------------------
// FxSlot: one serial effect slot.  Holds the state for all 18 effect types so
// switching type never allocates on the audio thread.
// ---------------------------------------------------------------------------
class FxSlot
{
public:
    void prepare (double sampleRate, int maxBlockSize);
    void reset();

    // Round-trip latency of the Drive oversampler in base-rate samples. Integer
    // latency is on (useIntegerLatency), so this is a whole number of samples
    // (4 for the 2x polyphase IIR, max quality) and the same at every sample
    // rate; valid after prepare().
    int latencySamples() const noexcept
    {
        return driveOs != nullptr ? (int) std::lround (driveOs->getLatencyInSamples()) : 0;
    }

    // Processes one sub-block in place.  `type` is an FxType index (0 = Off).
    // `mixScale` is the XY blend multiplier (1 when XY blend is off).
    void process (float* L, float* R, int n, int type, float p1n, float p2n,
                  float mixN, float mixScale, bool gate);

    // FX OFF: a running effect keeps processing with its wet mix faded to dry
    // over ~5 ms (no click, delay/reverb tails ring out) and then goes idle.
    // Gated on curType != 0; an idle slot only keeps its capture buffer warm.
    void processDisabled (float* L, float* R, int n, float p1n, float p2n, float mixN, float mixScale);

private:
    void processChunk (float* L, float* R, int n, int type, float p1n, float p2n,
                       float mixN, float mixScale, bool gate);

    double sr = 48000.0;
    float srF = 48000.0f;
    int captureSize = 0;

    CaptureBuffer cap;

    // Generic state
    int curType = 0;
    bool prevGate = false;
    float lastP1 = 0.5f, lastP2 = 0.5f, lastMix = 0.0f;
    BlockRamp rP1, rP2, rMix;
    Rng rng { 0x5eed1234u };

    // Scratch buffers (allocated in prepare, never resized on the audio thread)
    std::vector<float> scratchL, scratchR;

    // Effect-type change crossfade (see processChunk): the running effect fades
    // out, the new one is reset and fades in, instead of a hard wet swap.
    int pendingType = -1;
    int swapDir = 0;               // 0 none, 1 fading out, 2 fading in
    float swapGain = 1.0f;

    // Envelope for one-shot effects
    float osEnv = 0.0f;
    float attackA = 0.5f, releaseA = 0.01f;

    // FX OFF fade (see processDisabled)
    bool fadingOut = false;
    float offFade = 1.0f;

    // Chunk-rate one-pole smoothing of p1/p2 (~2 ms) so the ramp time does not
    // depend on how a block happened to be split into sub-blocks by MIDI events
    float smP1 = -1.0f, smP2 = -1.0f;

    // Filter (LP / HP / BP)
    Svf svfL, svfR;

    // Comb
    DelayLine combL, combR;
    OnePole combDampL, combDampR;

    // Drive
    std::unique_ptr<juce::dsp::Oversampling<float>> driveOs;
    float driveLastXL = 0.0f, driveLastXR = 0.0f; // for ADAA
    float driveAdaaL = 0.0f, driveAdaaR = 0.0f;   // cached adaaTanh(driveLastX) - one call per sample
    OnePole toneL, toneR;
    DcBlock dcL, dcR;
    float driveGainSm = 1.0f;

    // Bitcrush
    float bcHeldL = 0.0f, bcHeldR = 0.0f;
    float bcCount = 0.0f;

    // Delay
    DelayLine dlL, dlR;
    OnePole dampL, dampR;

    // Reverb
    struct Fdn
    {
        static constexpr int kLines = 8;
        static const int baseMs[kLines];
        std::vector<float> line[kLines];
        int maxLen[kLines] {}, len[kLines] {}, wp[kLines] {};
        float lp[kLines] {};
        float g[kLines] {};
        Allpass diff[2][2];
        float dampA = 0.5f, lastSize = -1.0f, lastDamp = -1.0f;

        void prepare (double srate);
        void reset();
        void update (float size, float dampN, double srate);
        void process (const float* inL, const float* inR, float* outL, float* outR, int n);
    } reverb;

    // Ring mod
    double rmPhase = 0.0;

    // Flanger
    DelayLine flL, flR;
    double flPhase = 0.0;

    // Phaser
    float phX1[2][6] {}, phY1[2][6] {}, phFbL = 0.0f, phFbR = 0.0f;
    float phAL = 0.0f, phAR = 0.0f;               // allpass coefficients, refreshed every 4 samples
    double phPhase = 0.0;

    // Variable-speed playback (Tape Stop / Back Spin)
    double vsPos = 0.0;
    float vsSpeed = 1.0f, vsElapsed = 0.0f;
    float vsStartSpeed = -1.0f;

    // Retrigger / Reverser / Stretcher / Shuffler
    int64_t rtStart = 0, rvStart = 0;
    double rtPos = 0.0, rvPos = 0.0, shPosF = 0.0;
    float rtGain = 1.0f;
    int rtSliceLen = 0, rvLen = 0, shSliceLen = 0, shCountdown = 0;
    int shAge = 0;                 // samples since the last shuffler splice (click-free window)
    int rvDirInt = -1;

    // Granular stretcher
    struct Grain { bool active = false; double phase = 0.0; double srcStart = 0.0; };
    Grain grains[2];
    double grainAnchorAbs = 0.0;
    int grainCounter = 0;
    double grainSpawnAcc = 0.0;
    double grainLenSm = 2400.0;

    // Gater
    double gaterPhase = 0.0;
    float gaterGain = 1.0f;

    // Helpers
    void handleTrigger (int type, float p1n, float p2n, double anchorAbs);
    void resetEffectState();
    inline float readCap (double absPos, float& l, float& r) const noexcept;
    void processFilter (float* L, float* R, int n, int mode);
    void processComb (float* L, float* R, int n);
    void processDrive (float* L, float* R, int n);
    void processBitcrush (float* L, float* R, int n);
    void processDelay (float* L, float* R, int n);
    void processRingMod (float* L, float* R, int n);
    void processFlanger (float* L, float* R, int n);
    void processPhaser (float* L, float* R, int n);
    void processVarSpeed (float* L, float* R, int n, bool backSpin);
    void processRetrigger (float* L, float* R, int n);
    void processReverser (float* L, float* R, int n);
    void processStretcher (float* L, float* R, int n);
    void processGater (float* L, float* R, int n);
    void processShuffler (float* L, float* R, int n);
};

} // namespace mfx
