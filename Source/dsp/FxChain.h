#pragma once

#include "Effects.h"

namespace mfx
{

// ---------------------------------------------------------------------------
// Six serial FX slots.  Gates are supplied per sub-block as a bit mask.
// ---------------------------------------------------------------------------
class FxChain
{
public:
    void prepare (double sampleRate, int maxBlockSize)
    {
        for (auto& s : slots)
            s.prepare (sampleRate, maxBlockSize);
    }

    // Largest per-slot latency in base-rate samples (the Drive oversampler).
    int latencySamples() const noexcept
    {
        int m = 0;
        for (auto& s : slots)
            m = juce::jmax (m, s.latencySamples());
        return m;
    }

    void reset()
    {
        for (auto& s : slots)
            s.reset();
    }

    void process (float* L, float* R, int n,
                  const int* order,
                  const int* types, const float* p1, const float* p2, const float* mix,
                  uint32_t gateBits, bool fxOn, float xyScale)
    {
        if (! fxOn)
        {
            // FX OFF: a running effect fades wet -> dry over ~5 ms (no click, delay
            // and reverb tails ring out once) instead of snapping to type 0, which
            // used to hard-cut the tail and clear the FDN / delay lines inline in
            // the audio callback. The capture buffers stay warm.
            for (int s = 0; s < kNumSlots; ++s)
                slots[(size_t) s].processDisabled (L, R, n, p1[s], p2[s], mix[s], xyScale);
            return;
        }

        // Serial chain in the order chosen by ord0..ord5: position pos runs slot
        // order[pos]. Slots keep their own state; only the signal flow changes.
        for (int pos = 0; pos < kNumSlots; ++pos)
        {
            const int s = juce::jlimit (0, kNumSlots - 1, order[pos]);
            slots[(size_t) s].process (L, R, n,
                                       types[s], p1[s], p2[s], mix[s], xyScale,
                                       ((gateBits >> s) & 1u) != 0u);
        }
    }

private:
    std::array<FxSlot, kNumSlots> slots;
};

} // namespace mfx
