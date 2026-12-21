#pragma once

#include <vector>
#include <cmath>
#include <cstdint>
#include <algorithm>

namespace mfx
{

// ---------------------------------------------------------------------------
// Fast deterministic hash-based PRNG.  The same inputs always give the same
// outputs, which is what makes the DETERMINISTIC mode repeatable.
// ---------------------------------------------------------------------------
inline uint32_t hash32 (uint32_t x) noexcept
{
    x ^= x >> 16; x *= 0x7feb352du;
    x ^= x >> 15; x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

struct Rng
{
    uint32_t state = 0x1234567u;

    void seed (uint32_t s) noexcept { state = s == 0 ? 0x9e3779b9u : s; }
    inline uint32_t next() noexcept
    {
        state ^= state << 13; state ^= state >> 17; state ^= state << 5;
        return state * 2654435761u;
    }
    inline float nextFloat() noexcept { return (float) (next() >> 8) * (1.0f / 16777216.0f); }
    inline int nextInt (int n) noexcept { return n <= 1 ? 0 : (int) (nextFloat() * (float) n) % n; }
};

// ---------------------------------------------------------------------------
// Small helpers
// ---------------------------------------------------------------------------
inline int nextPow2 (int n) noexcept
{
    int p = 1; while (p < n) p <<= 1; return p;
}

// Antiderivative of tanh: log(cosh(x)), computed stably for large |x|.
inline float adaaTanh (float x) noexcept
{
    // antiderivative of tanh(2x)... log(cosh(x)): for |x| > 12 -> |x| - ln2;
    // else |x| - ln2 + log1p(exp(-2|x|)). One exp + one log1p instead of cosh + log.
    const float ax = std::abs (x);
    if (ax > 12.0f)
        return ax - 0.69314718f;
    return ax - 0.69314718f + std::log1p (std::exp (-2.0f * ax));
}

// Linear-interpolated parameter ramp across one block.
struct BlockRamp
{
    float from = 0.0f, to = 0.0f, invN = 1.0f;

    void set (float target, int n) noexcept
    {
        from = to;
        to = target;
        invN = n > 1 ? 1.0f / (float) (n - 1) : 1.0f;
    }
    void snap (float v) noexcept { from = to = v; }
    inline float at (int i) const noexcept { return from + (to - from) * (float) i * invN; }
};

// Chunk-rate mapping of a ramped parameter: physical value at sample 0 and the
// per-sample increment. Effect loops interpolate these instead of calling
// fxP1/fxP2 (exp/pow) once per sample.
struct MappedRamp
{
    float v0 = 0.0f, dv = 0.0f;
    inline float at (int i) const noexcept { return v0 + dv * (float) i; }
};

// ---------------------------------------------------------------------------
// TPT State Variable Filter (Zavalishin).  Stable at any frequency, gives
// LP / BP / HP outputs from the same integrator pair.
// ---------------------------------------------------------------------------
struct Svf
{
    float g = 0.0f, k = 1.0f, a1 = 0.0f, a2 = 0.0f, a3 = 0.0f;
    float ic1 = 0.0f, ic2 = 0.0f;

    void reset() noexcept { ic1 = ic2 = 0.0f; }

    void set (float freq, float q, float sr) noexcept
    {
        const float fc = std::min (freq, sr * 0.45f);
        g  = std::tan (3.14159265358979f * fc / sr);
        k  = 1.0f / std::max (0.05f, q);
        a1 = 1.0f / (1.0f + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
    }

    inline void process (float v0, float& lp, float& bp, float& hp) noexcept
    {
        const float v3 = v0 - ic2;
        const float v1 = a1 * ic1 + a2 * v3;
        const float v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0f * v1 - ic1;
        ic2 = 2.0f * v2 - ic2;
        lp = v2;
        bp = v1;
        hp = v0 - k * v1 - v2;
    }
};

// ---------------------------------------------------------------------------
// One-pole low-pass (simple, for tone / damping / de-click smoothing)
// ---------------------------------------------------------------------------
struct OnePole
{
    float z = 0.0f, a = 1.0f;

    void reset (float v = 0.0f) noexcept { z = v; }
    void setCutoff (float hz, float sr) noexcept
    {
        a = 1.0f - std::exp (-6.283185307f * std::min (hz, sr * 0.45f) / sr);
    }
    inline float process (float x) noexcept { z += a * (x - z); return z; }
    inline float lp (float x) noexcept { z += a * (x - z); return z; }
};

// One-pole high-pass (DC blocker). The 0.9975 default is a 20 Hz corner at 48 kHz;
// call setCutoffHz() from prepare() so the corner stays at 20 Hz at every rate
// (0.9975 at 96 kHz was a 40 Hz corner, 10 Hz at 24 kHz).
struct DcBlock
{
    float x1 = 0.0f, y1 = 0.0f, a = 0.9975f;

    void reset() noexcept { x1 = y1 = 0.0f; }
    void setCutoffHz (float hz, float sr) noexcept { a = std::exp (-6.283185307f * hz / sr); }
    inline float process (float x) noexcept
    {
        const float y = x - x1 + a * y1;
        x1 = x; y1 = y;
        return y;
    }
};

// ---------------------------------------------------------------------------
// Stereo ring capture buffer with absolute (monotonic) indexing.
// `writeAbs` is the total number of frames ever pushed; the buffer holds the
// most recent `size` frames.  Readers address frames by absolute index.
// ---------------------------------------------------------------------------
struct CaptureBuffer
{
    std::vector<float> L, R;
    int size = 0, mask = 0;
    int writePos = 0;
    int64_t writeAbs = 0;

    void prepare (int numSamples)
    {
        size = nextPow2 (std::max (1024, numSamples));
        mask = size - 1;
        L.assign ((size_t) size, 0.0f);
        R.assign ((size_t) size, 0.0f);
        writePos = 0;
        writeAbs = 0;
    }

    void clear() noexcept
    {
        std::fill (L.begin(), L.end(), 0.0f);
        std::fill (R.begin(), R.end(), 0.0f);
        writePos = 0;
        writeAbs = 0;
    }

    inline void push (float l, float r) noexcept
    {
        L[(size_t) writePos] = l;
        R[(size_t) writePos] = r;
        writePos = (writePos + 1) & mask;
        ++writeAbs;
    }

    inline int idx (int64_t abs) const noexcept { return (int) (abs & (int64_t) mask); }
    inline float readL (int64_t abs) const noexcept { return L[(size_t) idx (abs)]; }
    inline float readR (int64_t abs) const noexcept { return R[(size_t) idx (abs)]; }

    // Fractional read with linear interpolation (pos is absolute frame index).
    inline void read (int64_t abs, float frac, float& l, float& r) const noexcept
    {
        const int i0 = idx (abs);
        const int i1 = (i0 + 1) & mask;
        l = L[(size_t) i0] + (L[(size_t) i1] - L[(size_t) i0]) * frac;
        r = R[(size_t) i0] + (R[(size_t) i1] - R[(size_t) i0]) * frac;
    }

    // True if absolute frame `abs` is still inside the unread/uncorrupted window.
    inline bool valid (int64_t abs) const noexcept
    {
        return abs >= oldestValid() && abs < writeAbs;
    }

    // Oldest absolute frame still present in the ring (may be negative before the
    // buffer has filled once - callers clamp to sample 0).
    inline int64_t oldestValid() const noexcept { return writeAbs - (int64_t) size + 1; }
};

// ---------------------------------------------------------------------------
// A mono delay line with fractional read (for delay / comb / flanger)
// ---------------------------------------------------------------------------
struct DelayLine
{
    std::vector<float> buf;
    int size = 0, mask = 0, writePos = 0;

    void prepare (int maxSamples)
    {
        size = nextPow2 (std::max (4, maxSamples));
        mask = size - 1;
        buf.assign ((size_t) size, 0.0f);
        writePos = 0;
    }
    void clear() noexcept { std::fill (buf.begin(), buf.end(), 0.0f); writePos = 0; }

    inline void push (float x) noexcept { buf[(size_t) writePos] = x; writePos = (writePos + 1) & mask; }

    inline float read (float delaySamples) const noexcept
    {
        const float d = std::min (std::max (delaySamples, 0.0f), (float) (size - 2));
        const float rp = (float) writePos - 1.0f - d;
        float f = rp - std::floor (rp);
        int i0 = (int) std::floor (rp);
        int i1 = i0 + 1;
        const float a = buf[(size_t) (i0 & mask)];
        const float b = buf[(size_t) (i1 & mask)];
        return a + (b - a) * f;
    }
};

// ---------------------------------------------------------------------------
// Schroeder all-pass diffuser (reverb input)
// ---------------------------------------------------------------------------
struct Allpass
{
    std::vector<float> buf;
    int size = 1, pos = 0;
    float g = 0.6f;

    void prepare (int len) { size = std::max (1, len); buf.assign ((size_t) size, 0.0f); pos = 0; }
    void clear() noexcept { std::fill (buf.begin(), buf.end(), 0.0f); pos = 0; }
    inline float process (float x) noexcept
    {
        const float delayed = buf[(size_t) pos];
        const float y = -g * x + delayed;
        buf[(size_t) pos] = x + g * y;
        pos = pos + 1 == size ? 0 : pos + 1;
        return y;
    }
};

// 16th-note swing warp (shared by the processor's block splitter and the glitch
// engine's event/slice lengths). d = swing * 0.5 in 0..0.5: the odd 16th of every
// pair is pushed d sixteenths late and the following even 16th is pulled d early,
// so the pair still spans exactly 2 sixteenths.
inline double swungPos16 (double p, double d) noexcept
{
    if (d <= 0.0)
        return p;
    const double pair = std::floor (p * 0.5) * 2.0;
    const double f = p - pair;
    return f <= 1.0 ? pair + f * (1.0 + d)
                    : pair + 1.0 + d + (f - 1.0) * (1.0 - d);
}

inline double invSwungPos16 (double q, double d) noexcept
{
    if (d <= 0.0)
        return q;
    const double pair = std::floor (q * 0.5) * 2.0;
    const double f = q - pair;
    return f <= 1.0 + d ? pair + f / (1.0 + d)
                        : pair + 1.0 + (f - 1.0 - d) / (1.0 - d);
}

} // namespace mfx
