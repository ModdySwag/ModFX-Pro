#pragma once

#include <juce_core/juce_core.h>
#include <cmath>

namespace mfx
{
inline constexpr int kNumSlots = 6;
inline constexpr int kNumScenes = 8;   // MIDI-recallable setups per preset
inline constexpr int kMaxBars  = 4;

// ---------------------------------------------------------------------------
// Effect types. Index 0 is "Off"; 1..18 are the effects.
// Order is stable because it is saved in presets / automation.
// ---------------------------------------------------------------------------
enum class FxType : int
{
    Off = 0, Lowpass, Highpass, Bandpass, Comb, Drive, Bitcrush, Delay, Reverb,
    RingMod, Flanger, Phaser, TapeStop, BackSpin, Retrigger, Reverser, Stretcher,
    Gater, Shuffler, Count
};

inline constexpr int kNumFxTypes = (int) FxType::Count; // 19 including Off

struct FxMeta
{
    const char* name;
    const char* p1;
    const char* p2;
    const char* desc;
};

inline const FxMeta& fxMeta (int type) noexcept
{
    static const FxMeta table[kNumFxTypes] = {
        { "Off",        "-",         "-",         "Slot bypassed - audio passes straight through." },
        { "Lowpass",    "CUTOFF",    "RESO",      "Resonant low-pass filter - darkens and sweeps the top end." },
        { "Highpass",   "FREQ",      "RESO",      "Resonant high-pass filter - thins out the low end." },
        { "Bandpass",   "FREQ",      "RESO",      "Band-pass filter - focuses a moving band of frequencies." },
        { "Comb",       "TUNE",      "FDBK",      "Short feedback comb filter - metallic, pitched resonance." },
        { "Drive",      "DRIVE",     "TONE",      "Saturation / waveshaper with a post tone control." },
        { "Bitcrush",   "BITS",      "RATE",      "Bit crusher with sample-rate hold." },
        { "Delay",      "TIME",      "FDBK",      "Feedback delay with damped repeats." },
        { "Reverb",     "SIZE",      "DAMP",      "Compact algorithmic reverb." },
        { "Ring Mod",   "FREQ",      "DEPTH",     "Ring modulator - metallic sidebands." },
        { "Flanger",    "RATE",      "DEPTH",     "Swept flanger - jet-plane comb sweep." },
        { "Phaser",     "RATE",      "DEPTH",     "Multi-stage phaser - liquid notch sweep." },
        { "Tape Stop",  "STOP TIME", "DEPTH",     "Tape stop - pitch dives to a halt." },
        { "Back Spin",  "SPIN TIME", "DEPTH",     "Back spin - rewinds the buffer and releases." },
        { "Retrigger",  "SLICE",     "DECAY",     "Retrigger - repeats a short slice rhythmically." },
        { "Reverser",   "TIME",      "PING-PONG", "Reverser - plays the buffer backwards." },
        { "Stretcher",  "GRAIN",     "SPEED",     "Stretcher - granular time-stretch / freeze." },
        { "Gater",      "RATE",      "DUTY",      "Gater - rhythmic amplitude tremolo gate." },
        { "Shuffler",   "SLICE",     "CHAOS",     "Shuffler - chaotic micro-slice rearranger." },
    };
    return table[juce::jlimit (0, kNumFxTypes - 1, type)];
}

// True for effects that capture audio on the rising edge of their gate.
inline bool isOneShot (int type) noexcept
{
    switch ((FxType) type)
    {
        case FxType::TapeStop:
        case FxType::BackSpin:
        case FxType::Retrigger:
        case FxType::Reverser:
        case FxType::Stretcher:
        case FxType::Shuffler:
            return true;
        default:
            return false;
    }
}

inline float expMap (float n, float lo, float hi) noexcept
{
    return lo * std::pow (hi / lo, juce::jlimit (0.0f, 1.0f, n));
}

inline juce::String hzText (float hz)
{
    if (hz >= 1000.0f)
        return juce::String (hz / 1000.0f, hz >= 10000.0f ? 1 : 2) + " kHz";
    // LFO rates run down to 0.02 Hz: one decimal printed "0.1 Hz" for 0.083 Hz, which
    // typed back as 0.28 instead of 0.25 (fxParamText -> parseFxNorm round trip).
    if (hz < 1.0f)
        return juce::String (hz, 3) + " Hz";
    if (hz < 10.0f)
        return juce::String (hz, 2) + " Hz";
    return (hz < 100.0f ? juce::String (hz, 1) : juce::String (juce::roundToInt (hz))) + " Hz";
}

inline juce::String msText (float ms)
{
    if (ms >= 1000.0f)
        return juce::String (ms / 1000.0f, ms < 10000.0f ? 2 : 1) + " s";
    return (ms < 100.0f ? juce::String (ms, 1) : juce::String (juce::roundToInt (ms))) + " ms";
}

inline juce::String pctText (float n)
{
    return juce::String (juce::roundToInt (juce::jlimit (0.0f, 1.0f, n) * 100.0f)) + "%";
}

// Parsers matching the formatters above (host "type a value" / pluginval text
// round-trip). Without them a host parses "50%" as the float 50, clamps it to 1.0.
inline float normFromPctText (const juce::String& text)
{
    auto t = text.trim();
    const bool hadPct = t.containsChar ('%');
    t = t.replace ("%", "").trim();
    if (t.isEmpty())
        return 0.0f;
    const float v = t.getFloatValue();
    return juce::jlimit (0.0f, 1.0f, (hadPct || v > 1.0f) ? v / 100.0f : v);
}

inline float normFromStepsText (const juce::String& text)
{
    auto t = text.trim().toUpperCase();
    if (t.isEmpty())
        return 0.0f;
    int steps = -1;
    if (t.contains ("BAR"))
        steps = 16;
    else if (t.contains ("/"))
    {
        const float a = t.upToFirstOccurrenceOf ("/", false, false).getFloatValue();
        const float b = t.fromFirstOccurrenceOf ("/", false, false).getFloatValue();
        if (b > 0.0f)
            steps = juce::roundToInt (16.0f * a / b);
    }
    if (steps < 0)
    {
        const float v = t.getFloatValue();
        if (v <= 1.0f)
            return juce::jlimit (0.0f, 1.0f, v);
        steps = juce::roundToInt (v);
    }
    return (float) (juce::jlimit (1, 16, steps) - 1) / 15.0f;
}

inline float normFromMsText (const juce::String& text, float fullScaleMs)
{
    return juce::jlimit (0.0f, 1.0f, text.retainCharacters ("0123456789.-+").getFloatValue() / fullScaleMs);
}

// Musical name for a length given in sixteenth notes.
inline juce::String stepsToText (int steps)
{
    switch (steps)
    {
        case 1:  return "1/16";
        case 2:  return "1/8";
        case 3:  return "3/16";
        case 4:  return "1/4";
        case 6:  return "3/8";
        case 8:  return "1/2";
        case 12: return "3/4";
        case 16: return "1 BAR";
        default: return juce::String (steps) + "/16";
    }
}

// ---------------------------------------------------------------------------
// Parameter ranges: normalised 0..1 -> physical value and display text.
// Shared by the DSP and the editor so a readout always matches the audio.
// ---------------------------------------------------------------------------
inline float fxP1 (int type, float n) noexcept
{
    switch ((FxType) type)
    {
        case FxType::Lowpass:   return expMap (n, 30.0f, 20000.0f);
        case FxType::Highpass:  return expMap (n, 20.0f, 14000.0f);
        case FxType::Bandpass:  return expMap (n, 40.0f, 14000.0f);
        case FxType::Comb:      return expMap (n, 40.0f, 1200.0f);
        case FxType::Drive:     return n * 36.0f;                 // dB drive
        case FxType::Bitcrush:  return 16.0f - n * 15.0f;         // bits
        case FxType::Delay:     return expMap (n, 10.0f, 1000.0f);
        case FxType::Reverb:    return 0.15f + n * 1.65f;          // room scale
        case FxType::RingMod:   return expMap (n, 20.0f, 4000.0f);
        case FxType::Flanger:   return expMap (n, 0.02f, 6.0f);
        case FxType::Phaser:    return expMap (n, 0.02f, 5.0f);
        case FxType::TapeStop:  return expMap (n, 0.03f, 2.0f);    // seconds
        case FxType::BackSpin:  return expMap (n, 0.05f, 2.0f);    // seconds
        case FxType::Retrigger: return expMap (n, 0.02f, 0.6f);    // seconds
        case FxType::Reverser:  return expMap (n, 0.05f, 1.2f);    // seconds
        case FxType::Stretcher: return expMap (n, 0.01f, 0.25f);   // seconds
        case FxType::Gater:     return expMap (n, 0.25f, 20.0f);   // Hz
        case FxType::Shuffler:  return expMap (n, 0.03f, 0.4f);    // seconds
        default:                return n;
    }
}

inline float fxP2 (int type, float n) noexcept
{
    switch ((FxType) type)
    {
        case FxType::Lowpass:
        case FxType::Highpass:  return 0.5f * std::pow (30.0f, n);           // Q 0.5..15
        case FxType::Bandpass:  return 0.5f + n * n * 17.0f;                  // Q 0.5..17.5
        case FxType::Comb:      return n * 0.92f;                             // feedback
        case FxType::Drive:     return expMap (n, 1500.0f, 18000.0f);         // tone Hz
        case FxType::Bitcrush:  return juce::jlimit (1.0f, 48.0f, expMap (n, 1.0f, 48.0f));   // hold length in samples @ 48 kHz, continuous (the DSP scales it by fs / 48 k)
        case FxType::Delay:     return n * 0.92f;                             // feedback
        case FxType::Reverb:    return n;                                     // damp
        case FxType::RingMod:   return n;                                     // depth
        case FxType::Flanger:   return n;                                     // depth
        case FxType::Phaser:    return n;                                     // depth
        case FxType::TapeStop:  return n;                                     // 0 = no dive, 1 = halt
        case FxType::BackSpin:  return n;                                     // spin depth
        case FxType::Retrigger: return n;                                     // decay per repeat
        case FxType::Reverser:  return n;                                     // ping-pong amount
        case FxType::Stretcher: return n;                                     // speed 0..1x (a realtime stretcher cannot play future audio, so >1x is not offered)
        case FxType::Gater:     return 0.05f + n * 0.9f;                      // duty
        case FxType::Shuffler:  return n;                                     // chaos
        default:                return n;
    }
}

inline juce::String fxParamText (int type, int which, float n)
{
    const float v = which == 1 ? fxP1 (type, n) : fxP2 (type, n);
    switch ((FxType) type)
    {
        case FxType::Lowpass:
        case FxType::Highpass:
        case FxType::Bandpass:
            return which == 1 ? hzText (v) : pctText (n);
        case FxType::Comb:
            return which == 1 ? hzText (v) : pctText (v / 0.92f);
        case FxType::Drive:
            return which == 1 ? juce::String (v, 1) + " dB" : hzText (v);
        case FxType::Bitcrush:
            // hold length in samples at 48 kHz (the DSP scales it by fs / 48 k, so the same
            // preset keeps the same time-domain hold at any rate)
            return which == 1 ? juce::String (v, 1) + " bit"
                              : juce::String ("\xc3\xb7") + " " + juce::String (v, 1);
        case FxType::Delay:
            return which == 1 ? msText (v) : pctText (v / 0.92f);
        case FxType::Reverb:
            return which == 1 ? pctText ((v - 0.15f) / 1.65f) : pctText (n);   // DAMP: higher n = darker (matches the DSP)
        case FxType::RingMod:
        case FxType::Flanger:
        case FxType::Phaser:
            return which == 1 ? hzText (v) : pctText (v);
        case FxType::TapeStop:
            return which == 1 ? msText (v * 1000.0f) : pctText (v);
        case FxType::BackSpin:
            return which == 1 ? msText (v * 1000.0f) : pctText (v);
        case FxType::Retrigger:
            return which == 1 ? msText (v * 1000.0f) : pctText (v);
        case FxType::Reverser:
            return which == 1 ? msText (v * 1000.0f) : (n <= 0.5f ? juce::String ("LOOP") : juce::String ("PING-PONG"));
        case FxType::Stretcher:
            return which == 1 ? msText (v * 1000.0f)
                              : juce::String (v, 2) + "x";   // 0.00x .. 1.00x
        case FxType::Gater:
            return which == 1 ? juce::String (v, 2) + " Hz" : pctText (v);      // true duty (5..95 %), not renormalised
        case FxType::Shuffler:
            return which == 1 ? msText (v * 1000.0f) : pctText (v);
        default:
            return pctText (n);
    }
}

inline float logNorm (float phys, float lo, float hi)
{
    return juce::jlimit (0.0f, 1.0f, std::log (juce::jmax (lo, phys) / lo) / std::log (hi / lo));
}

// Parse a typed value ("1.2 kHz", "500 ms", "0.5 s", "45%", "8 bit", "-3 dB") into a
// normalised 0..1 value for the given effect parameter.
inline bool parseFxNorm (int type, int which, const juce::String& textIn, float& out)
{
    auto t = textIn.trim().toLowerCase();
    if (t.isEmpty())
        return false;

    // Off / unknown slot type: plain percent (the host "Slot N P1/P2" text for an
    // empty slot is just pctText(n); without this it parsed as 0.5).
    if (type <= 0 || type >= kNumFxTypes)
    {
        out = normFromPctText (textIn);
        return true;
    }

    // Reverser P2 is LOOP / PING-PONG rather than a number: accept the two words
    // the readout prints (0 = LOOP ... 0.5, 1 = PING-PONG) instead of falling
    // back to 0.
    if ((FxType) type == FxType::Reverser && which == 2)
    {
        if (t.contains ("ping") || t.contains ("pong")) { out = 1.0f; return true; }
        if (t.contains ("loop")) { out = 0.0f; return true; }
    }

    int i = 0;
    // Bitcrush P2 reads "\xc3\xb7 N" (a hold factor): skip the leading symbol before the number
    if ((FxType) type == FxType::Bitcrush && which == 2)
        while (i < t.length() && ! juce::CharacterFunctions::isDigit (t[i]))
            ++i;
    juce::String num;
    while (i < t.length() && (juce::CharacterFunctions::isDigit (t[i]) || t[i] == '.' || t[i] == '-' || t[i] == '+'))
        num += t[i++];
    if (num.isEmpty())
        return false;

    const float v = num.getFloatValue();
    const juce::String unit = t.substring (i).trim();
    const bool kUnit = unit.contains ("k");
    const float hz = kUnit ? v * 1000.0f : v;
    const float ms = (unit == "s" || unit.startsWith ("s ") || unit == "sec" || unit == "secs") ? v * 1000.0f : v;

    float n = 0.5f;
    switch ((FxType) type)
    {
        case FxType::Lowpass:   n = which == 1 ? logNorm (hz, 30.0f, 20000.0f) : v / 100.0f; break;
        case FxType::Highpass:  n = which == 1 ? logNorm (hz, 20.0f, 14000.0f) : v / 100.0f; break;
        case FxType::Bandpass:  n = which == 1 ? logNorm (hz, 40.0f, 14000.0f) : v / 100.0f; break;
        case FxType::Comb:      n = which == 1 ? logNorm (hz, 40.0f, 1200.0f) : v / 100.0f; break;
        case FxType::Drive:     n = which == 1 ? v / 36.0f : logNorm (hz, 1500.0f, 18000.0f); break;
        case FxType::Bitcrush:  n = which == 1 ? (16.0f - v) / 15.0f
                                              : (kUnit ? logNorm (48.0f / juce::jmax (0.5f, v), 1.0f, 48.0f) : logNorm (v, 1.0f, 48.0f)); break;
        case FxType::Delay:     n = which == 1 ? logNorm (ms, 10.0f, 1000.0f) : v / 100.0f; break;
        case FxType::Reverb:    n = which == 1 ? v / 100.0f : v / 100.0f; break;   // DAMP readout is pctText(n)
        case FxType::RingMod:   n = which == 1 ? logNorm (hz, 20.0f, 4000.0f) : v / 100.0f; break;
        case FxType::Flanger:   n = which == 1 ? logNorm (hz, 0.02f, 6.0f) : v / 100.0f; break;
        case FxType::Phaser:    n = which == 1 ? logNorm (hz, 0.02f, 5.0f) : v / 100.0f; break;
        case FxType::TapeStop:  n = which == 1 ? logNorm (ms, 30.0f, 2000.0f) : v / 100.0f; break;
        case FxType::BackSpin:  n = which == 1 ? logNorm (ms, 50.0f, 2000.0f) : v / 100.0f; break;
        case FxType::Retrigger: n = which == 1 ? logNorm (ms, 20.0f, 600.0f) : v / 100.0f; break;
        case FxType::Reverser:  n = which == 1 ? logNorm (ms, 50.0f, 1200.0f) : v / 100.0f; break;
        case FxType::Stretcher: n = which == 1 ? logNorm (ms, 10.0f, 250.0f) : juce::jlimit (0.0f, 1.0f, v); break;
        case FxType::Gater:     n = which == 1 ? logNorm (hz, 0.25f, 20.0f) : (v - 5.0f) / 90.0f; break;   // readout is the true duty 5..95 %, knob maps 0..1
        case FxType::Shuffler:  n = which == 1 ? logNorm (ms, 30.0f, 400.0f) : v / 100.0f; break;
        default: break;
    }
    out = juce::jlimit (0.0f, 1.0f, n);
    return true;
}

// Choice lists -------------------------------------------------------------
inline juce::StringArray gridChoices()
{
    return { "1/32", "1/16T", "1/16", "1/8T", "1/8", "1/4", "1/2", "1 BAR" };
}

// Grid step length in 16th notes for each gridChoices() entry.
inline float gridStepIn16ths (int index) noexcept
{
    static const float table[] = { 0.5f, 2.0f / 3.0f, 1.0f, 4.0f / 3.0f, 2.0f, 4.0f, 8.0f, 16.0f };
    return table[juce::jlimit (0, 7, index)];
}

inline juce::StringArray repeatLenChoices()
{
    return { "1 BAR", "3/4", "1/2", "3/8", "1/4", "3/16", "1/8", "1/16" };
}

// Length in 16ths for each repeatLenChoices() entry.
inline constexpr int repeatLen16ths[8] = { 16, 12, 8, 6, 4, 3, 2, 1 };

inline juce::StringArray seqBarsChoices()
{
    return { "1/4 BAR", "1/2 BAR", "1 BAR", "2 BARS", "4 BARS" };
}

// Loop length in 16ths for each seqBarsChoices() entry.
inline constexpr int seqBars16ths[5] = { 4, 8, 16, 32, 64 };

inline juce::StringArray autoRateChoices()
{
    return { "OFF", "1/2 BAR", "1 BAR", "2 BARS", "4 BARS", "8 BARS" };
}

// Interval in 16ths for each autoRateChoices() entry (0 = off).
inline constexpr int autoRate16ths[6] = { 0, 8, 16, 32, 64, 128 };

// Parameter IDs ------------------------------------------------------------
namespace ids
{
    inline constexpr const char* g_on      = "g_on";
    inline constexpr const char* g_mix     = "g_mix";
    inline constexpr const char* g_grid    = "g_grid";
    inline constexpr const char* g_maxlen  = "g_maxlen";
    inline constexpr const char* g_minlen  = "g_minlen";
    inline constexpr const char* g_randpos = "g_randpos";
    inline constexpr const char* g_reverse = "g_reverse";
    inline constexpr const char* g_repeat  = "g_repeat";
    inline constexpr const char* g_repeatlen = "g_repeatlen";
    inline constexpr const char* g_fire    = "g_fire";
    inline constexpr const char* g_fade    = "g_fade";
    inline constexpr const char* g_det     = "g_det";
    inline constexpr const char* g_seed    = "g_seed";
    inline constexpr const char* g_mask    = "g_mask";
    inline constexpr const char* g_midionly = "g_midionly";
    inline constexpr const char* seq_bars  = "seq_bars";
    inline constexpr const char* swing    = "swing";
    inline constexpr const char* r_auto    = "r_auto";
    inline constexpr const char* r_depth   = "r_depth";
    inline constexpr const char* r_int     = "r_int";      // 0 subtle, 1 bold, 2 total
    inline constexpr const char* lock_g    = "lock_g";     // rolls keep the glitch engine
    inline constexpr const char* lock_fx   = "lock_fx";    // rolls keep the FX types/params
    inline constexpr const char* lock_seq  = "lock_seq";   // rolls keep the FX step masks
    inline constexpr const char* fx_on     = "fx_on";
    inline constexpr const char* out_lim   = "out_lim";    // zero-latency clip guard
    inline constexpr const char* scene_sel    = "scn_sel";    // 0..7: selected / recalled scene
    inline constexpr const char* scene_store  = "scn_store";  // momentary: store into scene_sel
    inline constexpr const char* scene_recall = "scn_recall"; // momentary: recall scene_sel
    inline constexpr const char* scene_base   = "scn_base";   // MIDI note of scene 1 (notes +0..+7)
    inline constexpr const char* cc_on        = "cc_on";      // MIDI CC control (default map) on/off
    inline constexpr const char* scn_midi     = "scn_midi";   // MIDI scene recall on/off (scene notes scn_base..+7; PC selects presets)
    inline constexpr const char* xy_on     = "xy_on";
    inline constexpr const char* xy_x      = "xy_x";
    inline constexpr const char* xy_y      = "xy_y";
    inline constexpr const char* out_gain  = "out_gain";

    inline juce::String glProb (int i) { return "gl_p" + juce::String (i); }
    inline juce::String type   (int slot) { return "type" + juce::String (slot); }   // 1..6
    inline juce::String p1     (int slot) { return "p1_" + juce::String (slot); }
    inline juce::String p2     (int slot) { return "p2_" + juce::String (slot); }
    inline juce::String mix    (int slot) { return "mix" + juce::String (slot); }
    inline juce::String mask   (int slot, int bar)  // bar 0..3
    {
        return bar == 0 ? "mask" + juce::String (slot)
                        : "mask" + juce::String (bar + 1) + "_" + juce::String (slot);
    }
    // Chain order: the slot (0..5) that sits at serial position pos (0..5).
    inline juce::String ord    (int pos) { return "ord" + juce::String (pos); }
    // MIDI drag-out note per slot (1..6): the note written for that slot's gated
    // steps in buildPatternMidiFile() / the DRAG MIDI handle.
    inline juce::String midiNote (int slot) { return "mn" + juce::String (slot); }
}

} // namespace mfx
