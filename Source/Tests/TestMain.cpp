// ModFX Pro headless test harness.
// Exercises the audio processor: parameter layout, state round-trip, bypass
// transparency, every effect type, the glitch engine's determinism, output
// gain calibration, odd block sizes and sample rates.

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <chrono>
#include <deque>
#include <cmath>
#include <cstring>
#include <limits>
#include <vector>
#include "../PluginProcessor.h"

namespace mfx
{
juce::AudioProcessorEditor* ModFxAudioProcessor::createEditor()
{
    return new juce::GenericAudioProcessorEditor (*this);
}
}

namespace
{
int gChecks = 0, gFails = 0;

void check (bool ok, const juce::String& what)
{
    ++gChecks;
    if (! ok)
    {
        ++gFails;
        std::printf ("FAIL: %s\n", what.toRawUTF8());
    }
    else
    {
        std::printf ("ok  : %s\n", what.toRawUTF8());
    }
}

struct Runner
{
    mfx::ModFxAudioProcessor proc;
    juce::MidiBuffer midi;
    double sr = 48000.0;

    void prepare (double sampleRate, int block)
    {
        sr = sampleRate;
        proc.prepareToPlay (sampleRate, block);
        proc.reset();
    }

    void setParam (const juce::String& id, float inRangeValue)
    {
        auto* p = proc.state().getParameter (id);
        jassert (p != nullptr);
        if (p != nullptr)
            p->setValueNotifyingHost (p->convertTo0to1 (inRangeValue));
    }

    float getParam (const juce::String& id)
    {
        auto* raw = proc.state().getRawParameterValue (id);
        return raw != nullptr ? raw->load() : 0.0f;
    }

    // Processes a deterministic noise signal of totalSamples, returns output L channel.
    std::vector<float> runNoise (int totalSamples, int block, float amp = 0.35f, uint32_t seed = 1234u)
    {
        std::vector<float> out ((size_t) totalSamples, 0.0f);
        juce::AudioBuffer<float> buf (2, block);
        uint32_t st = seed;
        auto nextNoise = [&st]() -> float
        {
            st = st * 1664525u + 1013904223u;
            return ((float) ((st >> 8) & 0xFFFFFFu) / (float) 0x800000u) - 1.0f;
        };

        for (int pos = 0; pos < totalSamples; pos += block)
        {
            const int n = juce::jmin (block, totalSamples - pos);
            {
                auto* d0 = buf.getWritePointer (0);
                auto* d1 = buf.getWritePointer (1);
                for (int i = 0; i < n; ++i)
                {
                    const float v = amp * nextNoise();
                    d0[i] = v;
                    d1[i] = v;
                }
            }
            if (n < block)
                for (int ch = 0; ch < 2; ++ch)
                    buf.clear (ch, n, block - n);

            midi.clear();
            proc.processBlock (buf, midi);

            for (int i = 0; i < n; ++i)
                out[(size_t) (pos + i)] = buf.getSample (0, i);
        }
        return out;
    }

    static bool allFiniteBounded (const std::vector<float>& v, float bound)
    {
        for (float x : v)
            if (! std::isfinite (x) || std::abs (x) > bound)
                return false;
        return true;
    }

    static double rms (const std::vector<float>& v, size_t from = 0, size_t to = 0)
    {
        if (to == 0 || to > v.size()) to = v.size();
        if (to <= from) return 0.0;
        double s = 0.0;
        for (size_t i = from; i < to; ++i) s += (double) v[i] * (double) v[i];
        return std::sqrt (s / (double) (to - from));
    }

    static double maxAbsDiff (const std::vector<float>& a, const std::vector<float>& b)
    {
        double m = 0.0;
        const size_t n = juce::jmin (a.size(), b.size());
        for (size_t i = 0; i < n; ++i) m = juce::jmax (m, (double) std::abs (a[i] - b[i]));
        return m;
    }

    void resetToCleanBypass()
    {
        // Every slot Off, glitch engine off, FX section on, unity output.
        for (int s = 1; s <= mfx::kNumSlots; ++s)
        {
            setParam (mfx::ids::type (s), 0.0f);
            setParam (mfx::ids::mix (s), 1.0f);
            for (int b = 0; b < mfx::kMaxBars; ++b)
                setParam (mfx::ids::mask (s, b), 65535.0f);
        }
        setParam (mfx::ids::g_on, 0.0f);
        setParam (mfx::ids::fx_on, 1.0f);
        setParam (mfx::ids::xy_on, 0.0f);
        setParam (mfx::ids::out_gain, 0.0f);   // 0 dB
    }
};

// ---------------------------------------------------------------------------
int testParamLayout()
{
    mfx::ModFxAudioProcessor p;
    const int n = p.getParameters().size();
    check (n >= 70 && n <= 120, "parameter count sane (got " + juce::String (n) + ")");

    auto& st = p.state();
    const char* must[] = { "g_on", "g_mix", "g_grid", "g_maxlen", "g_minlen", "g_randpos", "g_reverse",
                           "g_repeat", "g_repeatlen", "g_fire", "g_fade", "g_det", "g_seed", "g_mask",
                           "g_midionly", "seq_bars", "r_auto", "r_depth", "fx_on", "xy_on", "xy_x", "xy_y",
                           "out_gain" };
    for (auto* id : must)
        check (st.getParameter (id) != nullptr, juce::String ("param exists: ") + id);

    for (int s = 1; s <= mfx::kNumSlots; ++s)
    {
        check (st.getParameter (mfx::ids::type (s)) != nullptr, "slot " + juce::String (s) + " type param");
        check (st.getParameter (mfx::ids::p1 (s)) != nullptr, "slot " + juce::String (s) + " p1 param");
        check (st.getParameter (mfx::ids::p2 (s)) != nullptr, "slot " + juce::String (s) + " p2 param");
        check (st.getParameter (mfx::ids::mix (s)) != nullptr, "slot " + juce::String (s) + " mix param");
        check (st.getParameter (mfx::ids::mask (s, 0)) != nullptr, "slot " + juce::String (s) + " mask param");
    }

    // Choice parameter has 19 entries (Off + 18 effects)
    auto* typeParam = dynamic_cast<juce::AudioParameterChoice*> (st.getParameter ("type1"));
    check (typeParam != nullptr && typeParam->choices.size() == mfx::kNumFxTypes && mfx::kNumFxTypes == 19,
           "effect choice list has 19 entries");

    // Round-trip a value
    auto* p1 = st.getParameter (mfx::ids::p1 (1));
    check (p1 != nullptr, "slot 1 p1 exists for round-trip");
    if (p1 != nullptr)
    {
        p1->setValueNotifyingHost (0.25f);
        check (std::abs (p1->getValue() - 0.25f) < 1.0e-3f, "param set/get round-trip 0.25");
        p1->setValueNotifyingHost (p1->getDefaultValue());
    }

    // State save / restore round-trip
    st.getParameter ("g_seed")->setValueNotifyingHost (0.5f);
    st.getParameter ("g_seed")->setValueNotifyingHost (st.getParameter ("g_seed")->convertTo0to1 (4242.0f));
    juce::MemoryBlock state;
    p.getStateInformation (state);
    check (state.getSize() > 16, "state blob non-empty (" + juce::String (state.getSize()) + " bytes)");

    mfx::ModFxAudioProcessor q;
    q.setStateInformation (state.getData(), (int) state.getSize());
    check (std::abs (q.state().getRawParameterValue ("g_seed")->load() - 4242.0f) < 0.6f,
           "state round-trip restores seed 4242");
    return 0;
}

// ---------------------------------------------------------------------------
int testBypassTransparency()
{
    Runner r;
    r.prepare (48000.0, 512);
    r.resetToCleanBypass();

    // Dry reference path: run through a second processor with identical settings is
    // circular, so instead compare output against the noise the runner generated.
    const int N = 48000;
    auto out = r.runNoise (N, 512);

    // Regenerate the same input to compare sample by sample
    uint32_t st = 1234u;
    auto nextNoise = [&st]() -> float
    {
        st = st * 1664525u + 1013904223u;
        return ((float) ((st >> 8) & 0xFFFFFFu) / (float) 0x800000u) - 1.0f;
    };
    double maxDiff = 0.0;
    for (int i = 0; i < N; ++i)
    {
        const float in = 0.35f * nextNoise();
        maxDiff = juce::jmax (maxDiff, (double) std::abs (in - out[(size_t) i]));
    }
    check (maxDiff < 1.0e-5, "clean bypass is sample-accurate (max diff " + juce::String (maxDiff, 8) + ")");

    // Silence stays silent in bypass
    juce::AudioBuffer<float> buf (2, 512);
    juce::MidiBuffer midi;
    buf.clear();
    double peak = 0.0;
    for (int b = 0; b < 20; ++b)
    {
        r.proc.processBlock (buf, midi);
        peak = juce::jmax (peak, (double) buf.getMagnitude (0, 512));
    }
    check (peak == 0.0, "silence in -> silence out in bypass");
    return 0;
}

// ---------------------------------------------------------------------------
int testOutputGain()
{
    Runner r;
    r.prepare (48000.0, 512);
    r.resetToCleanBypass();

    auto ref = r.runNoise (48000, 512);
    const double rmsRef = Runner::rms (ref, 4800, 48000);

    r.setParam (mfx::ids::out_gain, 0.0f);        // 0 dB
    auto at0 = r.runNoise (48000, 512);
    const double rms0 = Runner::rms (at0, 4800, 48000);
    check (std::abs (rms0 - rmsRef) / rmsRef < 1.0e-4, "0 dB output gain = unity (ratio " + juce::String (rms0 / rmsRef, 5) + ")");

    r.setParam (mfx::ids::out_gain, -6.0f);       // -6 dB
    auto atM6 = r.runNoise (48000, 512);
    const double rmsM6 = Runner::rms (atM6, 4800, 48000);
    const double db = 20.0 * std::log10 (juce::jmax (1.0e-9, rmsM6 / rmsRef));
    check (std::abs (db + 6.0) < 0.15, "-6 dB output gain measures " + juce::String (db, 2) + " dB");

    r.setParam (mfx::ids::out_gain, -24.0f);      // -24 dB
    auto atM24 = r.runNoise (48000, 512);
    const double db24 = 20.0 * std::log10 (juce::jmax (1.0e-9, Runner::rms (atM24, 4800, 48000) / rmsRef));
    check (std::abs (db24 + 24.0) < 0.3, "-24 dB output gain measures " + juce::String (db24, 2) + " dB");
    return 0;
}

// ---------------------------------------------------------------------------
int testEachEffect()
{
    Runner r;
    r.prepare (48000.0, 512);

    const int N = 48000 * 2;   // 2 s
    for (int t = 1; t < mfx::kNumFxTypes; ++t)
    {
        r.resetToCleanBypass();
        r.setParam (mfx::ids::type (1), (float) t);
        r.setParam (mfx::ids::p1 (1), 0.55f);
        r.setParam (mfx::ids::p2 (1), 0.50f);
        r.setParam (mfx::ids::mix (1), 1.0f);

        auto out = r.runNoise (N, 512);
        const double diff = Runner::rms (out, 4800, (size_t) N);
        const bool finite = Runner::allFiniteBounded (out, 6.0);
        const auto name = mfx::fxMeta (t).name;
        check (finite, juce::String ("effect ") + name + ": output finite and bounded");
        check (diff > 1.0e-4, juce::String ("effect ") + name + ": output not silent (rms " + juce::String (diff, 4) + ")");

        // dry comparison: the effect must actually alter the signal
        auto dry = [&]
        {
            Runner d;
            d.prepare (48000.0, 512);
            d.resetToCleanBypass();
            return d.runNoise (N, 512);
        }();
        const double delta = Runner::maxAbsDiff (out, dry);
        check (delta > 1.0e-5, juce::String ("effect ") + name + ": changes the audio (max delta " + juce::String (delta, 4) + ")");
    }
    return 0;
}

// ---------------------------------------------------------------------------
int testGlitchEngine()
{
    Runner a;
    a.prepare (48000.0, 512);
    a.resetToCleanBypass();
    a.setParam (mfx::ids::g_on, 1.0f);
    a.setParam (mfx::ids::g_mix, 1.0f);
    a.setParam (mfx::ids::g_fire, 1.0f);
    a.setParam (mfx::ids::g_mask, 65535.0f);
    a.setParam (mfx::ids::g_repeat, 1.0f);
    a.setParam (mfx::ids::g_reverse, 0.0f);
    a.setParam (mfx::ids::g_randpos, 0.0f);
    a.setParam (mfx::ids::g_det, 1.0f);
    a.setParam (mfx::ids::g_seed, 777.0f);
    a.setParam (mfx::ids::g_fade, 0.0f);

    const int N = 48000 * 2;
    auto outA = a.runNoise (N, 512);

    Runner b;
    b.prepare (48000.0, 512);
    b.resetToCleanBypass();
    b.setParam (mfx::ids::g_on, 1.0f);
    b.setParam (mfx::ids::g_mix, 1.0f);
    b.setParam (mfx::ids::g_fire, 1.0f);
    b.setParam (mfx::ids::g_mask, 65535.0f);
    b.setParam (mfx::ids::g_repeat, 1.0f);
    b.setParam (mfx::ids::g_reverse, 0.0f);
    b.setParam (mfx::ids::g_randpos, 0.0f);
    b.setParam (mfx::ids::g_det, 1.0f);
    b.setParam (mfx::ids::g_seed, 777.0f);
    b.setParam (mfx::ids::g_fade, 0.0f);
    auto outB = b.runNoise (N, 512);

    check (Runner::allFiniteBounded (outA, 6.0), "glitch engine: output finite and bounded");
    check (Runner::maxAbsDiff (outA, outB) < 1.0e-6, "glitch engine: deterministic seed reproduces bit-identical output");

    // glitch must alter the signal
    Runner ref;
    ref.prepare (48000.0, 512);
    ref.resetToCleanBypass();
    auto dry = ref.runNoise (N, 512);
    check (Runner::maxAbsDiff (outA, dry) > 1.0e-3, "glitch engine: audible change vs dry");
    return 0;
}

// ---------------------------------------------------------------------------
int testBlockSizesAndRates()
{
    const double rates[] = { 44100.0, 48000.0, 96000.0 };
    const int blocks[] = { 32, 64, 100, 128, 512, 1024 };

    for (double rate : rates)
    {
        for (int block : blocks)
        {
            Runner r;
            r.prepare (rate, block);
            // default patch is active (delay / bandpass / reverb + glitch)
            const int N = (int) rate;  // 1 s
            auto out = r.runNoise (N, block);
            const bool ok = Runner::allFiniteBounded (out, 8.0);
            if (! ok)
                check (false, "rate " + juce::String (rate, 0) + " block " + juce::String (block) + ": finite output");
        }
    }
    check (true, "default patch finite across 44.1/48/96 kHz x 32..1024 block sizes");
    return 0;
}

// ---------------------------------------------------------------------------
int testResetAndDefaults()
{
    Runner r;   // fresh instance: parameter defaults as shipped
    check (std::abs (r.getParam (mfx::ids::type (1)) - 7.0f) < 0.01f, "default slot 1 is Delay (7)");
    check (std::abs (r.getParam (mfx::ids::type (2)) - 3.0f) < 0.01f, "default slot 2 is Bandpass (3)");
    check (std::abs (r.getParam (mfx::ids::type (4)) - 8.0f) < 0.01f, "default slot 4 is Reverb (8)");
    check (std::abs (r.getParam (mfx::ids::g_mask) - 44329.0f) < 0.6f, "default glitch mask is 0xAD29");

    // text formatting sanity (the String(x, 0) trap)
    const auto t1 = mfx::fxParamText ((int) mfx::FxType::Delay, 1, 0.56f);
    check (t1 == "132 ms", "delay time text is rounded: " + t1);
    const auto t2 = mfx::fxParamText ((int) mfx::FxType::Bandpass, 1, 0.62f);
    check (t2.endsWith (" kHz") && t2.length() <= 9, "bandpass freq text compact: " + t2);
    return 0;
}

// ---------------------------------------------------------------------------
// Presets: factory table, host programs, preset audio, user files, A/B
// ---------------------------------------------------------------------------
int testFactoryPresets()
{
    mfx::ModFxAudioProcessor p;
    const auto& presets = mfx::factoryPresets();
    check (presets.size() >= 8, "factory preset count sane (" + juce::String ((int) presets.size()) + ")");
    check (presets.size() == 79, "factory preset count is 79 (9 originals + 70 library entries)");
    {
        // every preset carries a browser category from the fixed set and search tags
        const juce::StringArray cats { "Utility", "Stutter", "Lo-Fi", "Filter", "Glitch", "Space", "Rhythm" };
        bool allOk = true;
        bool seen[7] = {};
        for (const auto& pr : presets)
        {
            const juce::String cat = pr.category != nullptr ? pr.category : juce::String();
            const juce::String tags = pr.tags != nullptr ? pr.tags : juce::String();
            const int ci = cats.indexOf (cat);
            if (ci < 0 || tags.isEmpty())
                allOk = false;
            else
                seen[ci] = true;
        }
        bool allCats = true;
        for (bool b : seen) allCats = allCats && b;
        check (allOk, "every factory preset has a known category and search tags");
        check (allCats, "all 7 preset categories are used");

        Runner rp; rp.prepare (48000.0, 512);
        bool catsOk = rp.proc.getPresetCategory (0) == "Utility" && rp.proc.getPresetCategory (8) == "Space"
                      && rp.proc.getPresetCategory (-1).isEmpty() && rp.proc.getPresetCategory (79).isEmpty();
        for (int i = 0; i < rp.proc.getNumPresets(); ++i)
            catsOk = catsOk && rp.proc.getPresetCategory (i).isNotEmpty();
        check (catsOk, "getPresetCategory: 79 indexed categories, out-of-range empty");
    }
    check (p.getNumPrograms() == (int) presets.size() + 1 && p.getProgramName ((int) presets.size()) == "Custom",
           "host programs = factory presets + trailing Custom (custom sounds must not report Init Patch)");
    check (juce::String (presets[0].name) == "Init Patch" && p.getProgramName (0) == "Init Patch",
           "program 0 is the Init Patch");
    check (p.getProgramName (1) == presets[1].name, "program names come from the factory table");
    check (p.getPresetBlurb (1).isNotEmpty(), "factory presets carry a blurb");

    // every override id must name a real parameter, and names must be unique
    {
        int refs = 0, unknown = 0;
        bool dupName = false;
        juce::StringArray namesSeen;
        for (const auto& pr : presets)
        {
            if (namesSeen.contains (pr.name))
                dupName = true;
            namesSeen.add (pr.name);
            for (const auto& kv : pr.params)
            {
                ++refs;
                if (p.state().getParameter (kv.first) == nullptr)
                {
                    ++unknown;
                    std::printf ("      unknown preset param id: %s (%s)\n", kv.first, pr.name);
                }
            }
        }
        check (unknown == 0, "every factory preset parameter id exists (" + juce::String (refs) + " refs)");
        check (! dupName, "factory preset names are unique");
    }

    // Init = every parameter at its default
    {
        check (p.currentPreset() == 0 && p.isLoadedPresetUnmodified(),
               "fresh instance reports the Init patch as loaded and unmodified");
        p.loadFactoryPreset (0);
        bool defaultsOk = true;
        for (auto* param : p.getParameters())
            if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (param))
                defaultsOk = defaultsOk && std::abs (rp->getValue() - rp->getDefaultValue()) < 1.0e-4f;
        check (defaultsOk, "Init patch = every parameter at its default");
        check (p.currentPreset() == 0, "currentPreset tracks the loaded preset");
        check (p.isLoadedPresetUnmodified(), "freshly loaded preset reports unmodified");
        p.state().getParameter (mfx::ids::g_fire)->setValueNotifyingHost (0.1f);
        check (! p.isLoadedPresetUnmodified(), "tweaking a parameter marks the preset modified");
        check (p.getCurrentProgram() == p.getNumPresets() && p.getProgramName (p.getCurrentProgram()) == "Custom",
               "host program index: an edited preset reports Custom, not its base preset");
        p.setCurrentProgram (1);
        check (p.getCurrentProgram() == 1 && p.currentPreset() == 1, "setCurrentProgram loads the factory program");
        check (std::abs (p.raw (mfx::ids::type (1).toRawUTF8()) - 12.0f) < 0.01f,
               "program 1 (Tape Stop Stutter) sets slot 1 to Tape Stop");
    }

    // every factory preset loads and runs clean
    Runner r;
    r.prepare (48000.0, 512);
    for (int i = 0; i < (int) presets.size(); ++i)
    {
        r.proc.loadFactoryPreset (i);
        const auto name = juce::String (presets[(size_t) i].name);
        auto out = r.runNoise (48000, 512);
        check (Runner::allFiniteBounded (out, 8.0), "preset " + name + ": finite and bounded");
        check (Runner::rms (out, 4800, 48000) > 1.0e-4, "preset " + name + ": makes sound");
    }
    return 0;
}

// ---------------------------------------------------------------------------
int testUserPresetsAndAB()
{
    mfx::ModFxAudioProcessor p;
    const auto temp = juce::File::getSpecialLocation (juce::File::tempDirectory)
                          .getChildFile ("modfx-preset-test-" + juce::Uuid().toString());

    p.loadFactoryPreset (1);
    auto* outGain = p.state().getParameter (mfx::ids::out_gain);
    outGain->setValueNotifyingHost (outGain->convertTo0to1 (-6.0f));

    check (p.saveUserPreset ("Test Preset", temp), "saveUserPreset writes a file");
    check (temp.getChildFile ("Test Preset.mfxp").existsAsFile(), "preset file exists on disk");
    check (p.getUserPresetNames (temp).contains ("Test Preset"), "saved preset is listed");
    check (! p.saveUserPreset ("   ", temp), "blank preset name is refused");

    p.loadFactoryPreset (0);
    check (std::abs (p.raw (mfx::ids::out_gain)) < 0.05f, "Init clears output gain before the preset load");
    check (p.loadUserPreset ("Test Preset", temp), "loadUserPreset returns true");
    check (std::abs (p.raw (mfx::ids::out_gain) + 6.0f) < 0.06f, "user preset restores output gain -6 dB");
    check (std::abs (p.raw (mfx::ids::type (1).toRawUTF8()) - 12.0f) < 0.01f, "user preset restores slot 1 type Tape Stop");
    check (p.currentPreset() == -1, "loading a user preset clears the factory tick");
    check (! p.isLoadedPresetUnmodified(), "user preset is not reported as a factory preset");
    check (! p.loadUserPreset ("No Such Preset", temp), "missing user preset returns false");

    // a broken file is rejected and leaves the sound alone
    temp.getChildFile ("broken.mfxp").replaceWithText ("<PARAMS id=\"1\"/>");
    p.loadFactoryPreset (2);
    const float fireBefore = p.raw (mfx::ids::g_fire);
    check (! p.loadUserPreset ("broken", temp), "broken preset file is rejected");
    check (std::abs (p.raw (mfx::ids::g_fire) - fireBefore) < 0.001f, "rejected preset leaves the state untouched");

    // A/B
    p.loadFactoryPreset (1);
    check (p.abSlot() == 0 && ! p.hasOtherABSlot(), "A/B starts on slot A with no B stored");
    check (! p.toggleAB(), "A/B switch is refused until the other slot is stored");
    p.copyToOtherABSlot();
    check (p.hasOtherABSlot(), "other A/B slot exists after copy");

    auto* seedParam = p.state().getParameter (mfx::ids::g_seed);
    const float seedA = p.raw (mfx::ids::g_seed);
    const float tweakedSeed = seedA == 4242.0f ? 8080.0f : 4242.0f;
    seedParam->setValueNotifyingHost (seedParam->convertTo0to1 (tweakedSeed));
    check (std::abs (p.raw (mfx::ids::g_seed) - tweakedSeed) < 1.0f, "A tweak applied before the switch");

    check (p.toggleAB() && p.abSlot() == 1, "toggleAB stores A and switches to B");
    check (std::abs (p.raw (mfx::ids::g_seed) - seedA) < 1.0f, "B holds the sound as it was when copied");
    check (p.currentPreset() == -1, "A/B switch clears the factory tick");

    seedParam = p.state().getParameter (mfx::ids::g_seed);
    seedParam->setValueNotifyingHost (seedParam->convertTo0to1 (555.0f));
    check (p.toggleAB() && p.abSlot() == 0, "toggleAB switches back to A");
    check (std::abs (p.raw (mfx::ids::g_seed) - tweakedSeed) < 1.0f, "A kept the tweak made before leaving it");
    check (p.toggleAB() && p.abSlot() == 1, "toggleAB returns to B");
    check (std::abs (p.raw (mfx::ids::g_seed) - 555.0f) < 1.0f, "B kept the tweak made while on B");

    temp.deleteRecursively();
    return 0;
}

// ---------------------------------------------------------------------------
int testStateVersionAndTempo()
{
    mfx::ModFxAudioProcessor p;
    p.loadFactoryPreset (1);

    juce::MemoryBlock blob;
    p.getStateInformation (blob);
    auto xml = juce::AudioProcessor::getXmlFromBinary (blob.getData(), (int) blob.getSize());
    check (xml != nullptr && xml->getTagName() == "PARAMS", "state blob is a PARAMS XML document");
    check (xml != nullptr && xml->getIntAttribute ("stateVersion", 0) == 3, "state carries stateVersion 3");

    // a legacy blob without the attribute (what 1.0 builds wrote) still loads
    if (xml != nullptr)
    {
        xml->removeAttribute ("stateVersion");
        juce::MemoryBlock legacy;
        juce::AudioProcessor::copyXmlToBinary (*xml, legacy);

        mfx::ModFxAudioProcessor q;
        q.setStateInformation (legacy.getData(), (int) legacy.getSize());
        check (std::abs (q.raw (mfx::ids::type (1).toRawUTF8()) - 12.0f) < 0.01f, "legacy state without stateVersion loads");
        check (std::abs (q.raw (mfx::ids::out_gain)) < 0.05f, "legacy state restores the rest of the patch");
        check (q.currentPreset() == -1 || q.isLoadedPresetUnmodified(),
               "host-restored state: tick only when the restored state equals a factory preset");
    }

    // garbage must be ignored
    mfx::ModFxAudioProcessor g;
    const float before = g.raw (mfx::ids::g_mix);
    const char junk[] = "this is not a state blob";
    g.setStateInformation (junk, (int) sizeof (junk));
    check (std::abs (g.raw (mfx::ids::g_mix) - before) < 0.001f, "garbage state blob is ignored");

    // free tempo clamps
    g.setFreeBpm (1000.0);
    check (std::abs (g.getFreeBpm() - 300.0) < 0.001, "free BPM clamps to 300 max");
    g.setFreeBpm (5.0);
    check (std::abs (g.getFreeBpm() - 30.0) < 0.001, "free BPM clamps to 30 min");
    g.setFreeBpm (140.0);
    check (std::abs (g.getFreeBpm() - 140.0) < 0.001, "free BPM stores a normal value");
    return 0;
}

// ---------------------------------------------------------------------------
int testUndoRedo()
{
    // (1) empty stacks
    {
        mfx::ModFxAudioProcessor p;
        check (! p.canUndo() && ! p.canRedo(), "undo/redo start empty");
        check (! p.undo() && ! p.redo(), "undo/redo on empty stacks return false");
    }

    // (2) pushUndo -> tweak -> undo restores and clears the preset tick; redo re-applies
    {
        mfx::ModFxAudioProcessor p;
        p.loadFactoryPreset (1);
        auto* type1 = p.state().getParameter (mfx::ids::type (1));
        check (std::abs (p.raw (mfx::ids::type (1).toRawUTF8()) - 12.0f) < 0.01f,
               "preset 1 loaded: slot 1 is Tape Stop (12)");
        check (p.canUndo(), "loading a factory preset pushes an undo step");

        p.pushUndo();
        type1->setValueNotifyingHost (type1->convertTo0to1 (5.0f));
        check (std::abs (p.raw (mfx::ids::type (1).toRawUTF8()) - 5.0f) < 0.01f, "tweak applied after pushUndo");

        check (p.undo(), "undo returns true");
        check (std::abs (p.raw (mfx::ids::type (1).toRawUTF8()) - 12.0f) < 0.01f, "undo restores the pushed type");
        check (p.currentPreset() == -1 && ! p.isLoadedPresetUnmodified(), "undo clears the factory preset tick");
        check (p.canRedo(), "undo fills the redo stack");

        check (p.redo(), "redo returns true");
        check (std::abs (p.raw (mfx::ids::type (1).toRawUTF8()) - 5.0f) < 0.01f, "redo re-applies the tweak");
        check (p.currentPreset() == -1 && ! p.canRedo(), "redo consumes the redo stack");

        check (p.undo(), "second undo returns true");
        check (std::abs (p.raw (mfx::ids::type (1).toRawUTF8()) - 12.0f) < 0.01f, "second undo is back at preset 1");
        check (p.undo() && ! p.canUndo(), "third undo steps back over the preset load");
        check (std::abs (p.raw (mfx::ids::type (1).toRawUTF8()) - 7.0f) < 0.01f,
               "undoing the preset load returns to Init (slot 1 Delay = 7)");
    }

    // (3) a new pushUndo clears the redo stack
    {
        mfx::ModFxAudioProcessor p;
        p.loadFactoryPreset (1);
        p.pushUndo();
        auto* type1 = p.state().getParameter (mfx::ids::type (1));
        type1->setValueNotifyingHost (type1->convertTo0to1 (5.0f));
        check (p.undo() && p.canRedo(), "undo leaves a redo step");
        p.pushUndo();
        check (! p.canRedo(), "a new pushUndo clears the redo stack");
        check (p.undo() && std::abs (p.raw (mfx::ids::type (1).toRawUTF8()) - 12.0f) < 0.01f,
               "undo after the cleared redo restores the pushed state");
    }

    // (4) rollGlitch is one undoable step
    {
        mfx::ModFxAudioProcessor p;
        const float seedBefore = p.raw (mfx::ids::g_seed);
        const float mixBefore  = p.raw (mfx::ids::g_mix);
        p.rollGlitch();
        check (std::abs (p.raw (mfx::ids::g_seed) - seedBefore) > 0.5f
                   || std::abs (p.raw (mfx::ids::g_mix) - mixBefore) > 0.01f,
               "rollGlitch changes glitch parameters");
        check (p.undo(), "rollGlitch is undoable");
        check (std::abs (p.raw (mfx::ids::g_seed) - seedBefore) < 0.5f
                   && std::abs (p.raw (mfx::ids::g_mix) - mixBefore) < 0.001f
                   && ! p.canUndo(),
               "undo after rollGlitch restores seed and mix in one step");
    }

    // (5) randomiseAll is ONE undo step restoring all three rolls' parameters
    {
        mfx::ModFxAudioProcessor p;
        const float maskBefore  = p.raw (mfx::ids::g_mask);
        const float type1Before = p.raw (mfx::ids::type (1).toRawUTF8());
        const float p11Before   = p.raw (mfx::ids::p1 (1).toRawUTF8());
        const float seedBefore  = p.raw (mfx::ids::g_seed);
        p.randomiseAll();
        check (std::abs (p.raw (mfx::ids::g_mask) - maskBefore) > 0.5f
                   || std::abs (p.raw (mfx::ids::type (1).toRawUTF8()) - type1Before) > 0.01f,
               "randomiseAll rolls steps / FX");
        check (p.undo(), "randomiseAll is undoable");
        check (! p.canUndo(), "randomiseAll pushed exactly one undo step");
        check (std::abs (p.raw (mfx::ids::g_mask) - maskBefore) < 0.5f
                   && std::abs (p.raw (mfx::ids::type (1).toRawUTF8()) - type1Before) < 0.01f
                   && std::abs (p.raw (mfx::ids::p1 (1).toRawUTF8()) - p11Before) < 0.02f
                   && std::abs (p.raw (mfx::ids::g_seed) - seedBefore) < 0.5f,
               "one undo restores mask, type1, p1 and seed after randomiseAll");
    }

    // (6) toggleAB is undoable
    {
        mfx::ModFxAudioProcessor p;
        p.loadFactoryPreset (1);
        p.copyToOtherABSlot();
        auto* seed = p.state().getParameter (mfx::ids::g_seed);
        seed->setValueNotifyingHost (seed->convertTo0to1 (777.0f));
        check (p.toggleAB(), "toggleAB switches away");
        check (std::abs (p.raw (mfx::ids::g_seed) - 777.0f) > 1.0f, "switch landed on the other slot (seed differs)");
        check (p.undo(), "toggleAB is undoable");
        check (std::abs (p.raw (mfx::ids::g_seed) - 777.0f) < 1.0f, "undo after toggleAB restores the tweaked seed");
    }

    // (7) a host state restore starts a fresh history
    {
        mfx::ModFxAudioProcessor p;
        p.loadFactoryPreset (1);
        p.pushUndo();
        juce::MemoryBlock blob;
        p.getStateInformation (blob);
        p.setStateInformation (blob.getData(), (int) blob.getSize());
        check (! p.canUndo() && ! p.canRedo(), "setStateInformation clears undo and redo");
    }

    // (8) the stack is capped at kMaxUndo
    {
        mfx::ModFxAudioProcessor p;
        for (int i = 0; i < 40; ++i)
            p.pushUndo();
        int undos = 0;
        while (p.undo())
            ++undos;
        check (undos == mfx::ModFxAudioProcessor::kMaxUndo,
               "undo stack is capped at " + juce::String (mfx::ModFxAudioProcessor::kMaxUndo) + " (got " + juce::String (undos) + ")");
        int redos = 0;
        while (p.redo())
            ++redos;
        check (redos == mfx::ModFxAudioProcessor::kMaxUndo,
               "redo stack is capped at " + juce::String (mfx::ModFxAudioProcessor::kMaxUndo) + " (got " + juce::String (redos) + ")");
    }

    return 0;
}

// ---------------------------------------------------------------------------
int testSwingAndChainOrder()
{
    using namespace mfx;

    // --- Swing ---------------------------------------------------------------
    // 120 BPM, 48 kHz: one 16th = 6000 samples. Slot 1 is a steep low-pass
    // gated on step 2 only (index 1 -> mask bit 1). At swing 0 the whole of
    // step 2 (samples 6000..12000) is filtered; at 100 % swing step 2 starts
    // at 1.5 16ths (sample 9000), so the early part of step 2 is dry.
    auto rmsWindow = [&] (float swing, int from, int to) -> double
    {
        Runner r;
        r.prepare (48000.0, 512);
        r.proc.setFreeBpm (120.0);
        r.setParam (ids::g_on, 0.0f);
        r.setParam (ids::fx_on, 1.0f);
        r.setParam (ids::swing, swing);
        for (int s = 1; s <= kNumSlots; ++s)
            r.setParam (ids::mask (s, 0), 0.0f);
        r.setParam (ids::type (1), (float) (int) FxType::Lowpass);
        r.setParam (ids::p1 (1), 0.0f);
        r.setParam (ids::p2 (1), 0.0f);
        r.setParam (ids::mix (1), 1.0f);
        r.setParam (ids::mask (1, 0), 2.0f);          // step 2 of 16 (bit 1)

        const int total = 24000, block = 512;          // 4 sixteenths
        std::vector<float> out ((size_t) total, 0.0f);
        juce::AudioBuffer<float> buf (2, block);
        juce::MidiBuffer midi;
        for (int pos = 0; pos < total; pos += block)
        {
            const int n = juce::jmin (block, total - pos);
            for (int i = 0; i < n; ++i)
            {
                const float v = 0.5f * std::sin (juce::MathConstants<float>::twoPi * 12000.0f
                                                 * (float) (pos + i) / 48000.0f);
                buf.setSample (0, i, v);
                buf.setSample (1, i, v);
            }
            for (int ch = 0; ch < 2; ++ch)
                buf.clear (ch, n, block - n);
            midi.clear();
            r.proc.processBlock (buf, midi);
            for (int i = 0; i < n; ++i)
                out[(size_t) (pos + i)] = buf.getSample (0, i);
        }
        return Runner::rms (out, (size_t) from, (size_t) to);
    };

    const double earlyStraight = rmsWindow (0.0f, 6300, 8400);    // 1.05..1.4 16ths
    const double earlySwung    = rmsWindow (1.0f, 6300, 8400);
    const double lateSwung     = rmsWindow (1.0f, 10000, 11700);  // 1.67..1.95 16ths

    check (earlySwung > earlyStraight * 4.0, "swing: 100% starts the odd 16th late (early window stays dry)");
    check (lateSwung < earlySwung * 0.4, "swing: odd 16th is still gated, just later in time");
    std::printf ("info: swing rms straight=%.4f earlySwung=%.4f lateSwung=%.4f\n", earlyStraight, earlySwung, lateSwung);
    check (earlySwung > 0.2, "swing: 12 kHz sine passes at full level while the gate is off (level sanity)");

    // --- Chain order ---------------------------------------------------------
    // Drive and Lowpass do not commute: swapping positions 1 and 2 must change
    // the output.
    auto runChain = [&] (bool swapped)
    {
        Runner r;
        r.prepare (48000.0, 512);
        r.proc.setFreeBpm (120.0);
        r.setParam (ids::g_on, 0.0f);
        r.setParam (ids::fx_on, 1.0f);
        for (int s = 1; s <= kNumSlots; ++s)
            r.setParam (ids::mask (s, 0), 0.0f);
        r.setParam (ids::type (1), (float) (int) FxType::Drive);
        r.setParam (ids::p1 (1), 0.85f);
        r.setParam (ids::p2 (1), 0.5f);
        r.setParam (ids::mix (1), 1.0f);
        r.setParam (ids::mask (1, 0), 65535.0f);
        r.setParam (ids::type (2), (float) (int) FxType::Lowpass);
        r.setParam (ids::p1 (2), 0.15f);
        r.setParam (ids::p2 (2), 0.6f);
        r.setParam (ids::mix (2), 1.0f);
        r.setParam (ids::mask (2, 0), 65535.0f);
        if (swapped)
        {
            r.setParam (ids::ord (0), 1.0f);
            r.setParam (ids::ord (1), 0.0f);
        }
        return r.runNoise (24000, 512);
    };

    const auto ca = runChain (false), cb = runChain (true);
    double absDiff = 0.0, absRef = 0.0;
    for (size_t i = 0; i < ca.size(); ++i)
    {
        absDiff += std::abs ((double) ca[i] - (double) cb[i]);
        absRef += std::abs ((double) ca[i]);
    }
    check (absDiff > 0.02 * absRef, "chain order: swapping Drive/Lowpass changes the output");
    check (Runner::allFiniteBounded (cb, 16.0f), "chain order: swapped chain stays finite and bounded");

    {
        mfx::ModFxAudioProcessor p;
        bool ok = true;
        for (int pos = 0; pos < kNumSlots; ++pos)
        {
            auto* ch = dynamic_cast<juce::AudioParameterChoice*> (p.state().getParameter (ids::ord (pos)));
            ok = ok && ch != nullptr && ch->getIndex() == pos;
        }
        check (ok, "chain order: default chain is Slot 1..6 in order");
        auto* sw = p.state().getParameter (ids::swing);
        check (sw != nullptr && std::abs (sw->getValue() - sw->convertTo0to1 (0.0f)) < 1.0e-4f,
               "swing param exists, default 0");
    }
    return 0;
}

// ---------------------------------------------------------------------------
int testRandomiseAndClipGuard()
{
    using namespace mfx;

    // --- Locks: a locked lane is untouched by every roll -----------------------
    {
        Runner r; r.prepare (48000.0, 512);
        r.setParam (ids::lock_g, 1.0f);
        r.setParam (ids::lock_fx, 1.0f);
        r.setParam (ids::lock_seq, 1.0f);
        const float gm0 = r.getParam (ids::g_mix), t0 = r.getParam (ids::type (1)), m0 = r.getParam (ids::mask (1, 0));
        r.proc.randomiseAll();
        check (r.getParam (ids::g_mix) == gm0 && r.getParam (ids::type (1)) == t0 && r.getParam (ids::mask (1, 0)) == m0,
               "locks: all three locks make RANDOM ALL a no-op");
    }
    {
        Runner r; r.prepare (48000.0, 512);
        r.setParam (ids::lock_g, 1.0f);
        const float gm0 = r.getParam (ids::g_mix), gmask0 = r.getParam (ids::g_mask), fire0 = r.getParam (ids::g_fire);
        r.proc.randomiseAll();
        check (r.getParam (ids::g_mix) == gm0 && r.getParam (ids::g_fire) == fire0 && r.getParam (ids::g_mask) == gmask0,
               "locks: lock_g keeps the glitch engine and its trigger pattern");
    }
    {
        Runner r; r.prepare (48000.0, 512);
        r.setParam (ids::lock_seq, 1.0f);
        const float m0 = r.getParam (ids::mask (1, 0)), m3 = r.getParam (ids::mask (3, 2)), gm0 = r.getParam (ids::g_mask);
        r.proc.rollSteps();
        check (r.getParam (ids::mask (1, 0)) == m0 && r.getParam (ids::mask (3, 2)) == m3,
               "locks: lock_seq keeps every slot step mask");
        check (r.getParam (ids::g_mask) != gm0, "locks: with only lock_seq the glitch trigger pattern still rolls");
    }

    // --- Intensity: SUBTLE moves the glitch knobs less than TOTAL -------------
    auto meanDelta = [&] (float intensityIndex)
    {
        Runner r; r.prepare (48000.0, 512);
        r.setParam (ids::r_int, intensityIndex);
        double total = 0.0;
        const int n = 6;
        for (int i = 0; i < n; ++i)
        {
            float before[8];
            for (int k = 0; k < 8; ++k) before[k] = r.getParam (ids::glProb (k));
            r.proc.rollGlitch();
            for (int k = 0; k < 8; ++k)
                total += std::abs ((double) r.getParam (ids::glProb (k)) - (double) before[k]);
        }
        return total / n;
    };
    const double dSubtle = meanDelta (0.0f), dTotal = meanDelta (2.0f);
    std::printf ("info: roll mean delta (8 glitch probs) subtle=%.4f total=%.4f\n", dSubtle, dTotal);
    check (dSubtle > 0.0 && dSubtle < dTotal * 0.75, "intensity: SUBTLE moves the glitch knobs less than TOTAL");

    // --- Clip guard -------------------------------------------------------------
    auto runAt = [&] (float gainDb, bool limOn)
    {
        Runner r; r.prepare (48000.0, 512);
        r.resetToCleanBypass();
        r.setParam (ids::out_gain, gainDb);
        r.setParam (ids::out_lim, limOn ? 1.0f : 0.0f);
        return r.runNoise (48000, 512, 0.35f);
    };
    const auto on12 = runAt (12.0f, true);
    const auto off12 = runAt (12.0f, false);
    float peakOn = 0.0f, peakOff = 0.0f;
    for (float v : on12) peakOn = juce::jmax (peakOn, std::abs (v));
    for (float v : off12) peakOff = juce::jmax (peakOff, std::abs (v));
    check (peakOn <= 0.9665f && peakOn > 0.5f, "clip guard: +12 dB noise is held under -0.3 dBFS (peak " + juce::String (peakOn, 4) + ")");
    check (peakOff > 1.2f, "clip guard: off restores the unclipped level (peak " + juce::String (peakOff, 3) + ")");

    const auto idOnM6 = runAt (-6.0f, true);
    const auto idOffM6 = runAt (-6.0f, false);
    check (Runner::maxAbsDiff (idOnM6, idOffM6) == 0.0, "clip guard: bit-exact identity below the threshold");

    // non-finite input (inf / NaN / absurd) is zeroed, never passed on
    {
        Runner r; r.prepare (48000.0, 512);
        r.resetToCleanBypass();
        juce::AudioBuffer<float> buf (2, 256);
        buf.clear();
        buf.setSample (0, 10, std::numeric_limits<float>::infinity());
        buf.setSample (1, 20, std::numeric_limits<float>::quiet_NaN());
        buf.setSample (0, 30, 1.0e30f);
        buf.setSample (1, 40, -std::numeric_limits<float>::infinity());
        juce::MidiBuffer mm;
        r.proc.processBlock (buf, mm);
        bool finite = true;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < 256; ++i)
                finite = finite && std::isfinite (buf.getSample (ch, i));
        check (finite, "clip guard: inf / NaN / huge inputs come out finite (non-finite samples zeroed)");
    }

    // switching the guard off while it holds gain releases over ~50 ms (no snap)
    {
        Runner r; r.prepare (48000.0, 512);
        r.resetToCleanBypass();
        r.setParam (ids::out_gain, 6.0f);           // 0.5 in -> ~1.0, over the threshold
        r.setParam (ids::out_lim, 1.0f);
        juce::MidiBuffer mm;
        juce::AudioBuffer<float> buf (2, 512);
        auto fillConst = [&buf] (float v)
        {
            for (int ch = 0; ch < 2; ++ch)
            {
                float* d = buf.getWritePointer (ch);
                for (int i = 0; i < 512; ++i) d[i] = v;
            }
        };
        float held = 0.0f;
        for (int pass = 0; pass < 3; ++pass)
        {
            fillConst (0.5f);
            r.proc.processBlock (buf, mm);
            held = buf.getSample (0, 511);
        }
        check (held <= 0.9665f && held > 0.9f, "clip guard: holds the gain on a hot constant signal (" + juce::String (held, 4) + ")");
        r.setParam (ids::out_lim, 0.0f);
        float prev = held, maxStep = 0.0f, peak = 0.0f;
        for (int b = 0; b < 40; ++b)
        {
            fillConst (0.5f);
            r.proc.processBlock (buf, mm);
            for (int i = 0; i < 512; ++i)
            {
                const float v = buf.getSample (0, i);
                maxStep = juce::jmax (maxStep, std::abs (v - prev));
                prev = v;
                peak = juce::jmax (peak, v);
            }
        }
        const float full = 0.5f * std::pow (10.0f, 6.0f / 20.0f);   // 0.5 in at +6 dB = 0.9975
        check (maxStep < 0.01f && std::abs (peak - full) < 0.01f,
               "clip guard: switching off mid-signal ramps out (max step " + juce::String (maxStep, 4) + ") and reaches full level");
    }

    // default state: guard is on, intensity is BOLD
    {
        mfx::ModFxAudioProcessor p;
        auto* lim = p.state().getParameter (ids::out_lim);
        check (lim != nullptr && lim->getValue() > 0.5f, "clip guard: default ON");
        auto* ri = p.state().getParameter (ids::r_int);
        check (ri != nullptr && std::abs (ri->convertFrom0to1 (ri->getValue()) - 1.0f) < 1.0e-3f, "intensity: default BOLD");
    }

    // --- Chain reorder is one undo step (what the RACK drag pushes) -----------
    {
        Runner r; r.prepare (48000.0, 512);
        auto orderIs = [&r] (int a, int b, int c, int d, int e, int f)
        {
            const int want[6] = { a, b, c, d, e, f };
            for (int pos = 0; pos < 6; ++pos)
                if ((int) std::lround (r.getParam (ids::ord (pos))) != want[pos])
                    return false;
            return true;
        };
        check (orderIs (0, 1, 2, 3, 4, 5), "chain: default order is 1-2-3-4-5-6");
        r.proc.pushUndo();                               // snapshot before the drag
        r.setParam (ids::ord (0), 2.0f);                 // slot 3 moves to position 1
        r.setParam (ids::ord (1), 0.0f);
        r.setParam (ids::ord (2), 1.0f);
        check (orderIs (2, 0, 1, 3, 4, 5), "chain: reorder writes the new order");
        check (r.proc.undo(), "chain: undo of a reorder succeeds");
        check (orderIs (0, 1, 2, 3, 4, 5), "chain: undo restores the previous order in one step");
        check (r.proc.redo(), "chain: redo of a reorder succeeds");
        check (orderIs (2, 0, 1, 3, 4, 5), "chain: redo re-applies the reorder");
    }
    return 0;
}

// ---------------------------------------------------------------------------
int testScenes()
{
    using namespace mfx;

    // feed one note-on through the processor (Runner::runNoise clears its MIDI buffer each block)
    auto sendNote = [] (Runner& rr, int note)
    {
        juce::AudioBuffer<float> buf (2, 256);
        buf.clear();
        juce::MidiBuffer mm;
        mm.addEvent (juce::MidiMessage::noteOn (1, note, (juce::uint8) 100), 0);
        rr.proc.processBlock (buf, mm);
        rr.proc.pollScenes();
    };

    // --- fresh instance: 8 scenes, all copies of the Init sound ------------------
    {
        mfx::ModFxAudioProcessor p;
        auto bank = p.state().state.getChildWithName ("SCENES");
        check (bank.isValid() && bank.getNumChildren() == 8, "scenes: a fresh instance carries 8 scenes");
        check (bank.getChild (0).getChild (0).getNumChildren() > 50, "scenes: each scene holds the full sound");
    }

    // --- store / recall restores the exact sound, undo reverts it ----------------
    {
        Runner r; r.prepare (48000.0, 512);
        r.setParam (ids::g_mix, 0.80f);
        r.setParam (ids::swing, 0.4f);            // swing is 0..1 (= 0..100 %)
        r.setParam (ids::type (1), (float) (int) FxType::Delay);
        r.setParam (ids::p1 (1), 0.33f);
        r.setParam (ids::mask (2, 0), (float) 0x1234);
        r.setParam (ids::ord (0), 3.0f);
        r.proc.storeScene (1);

        r.setParam (ids::g_mix, 0.10f);
        r.setParam (ids::swing, 0.0f);
        r.setParam (ids::type (1), 0.0f);
        r.setParam (ids::p1 (1), 0.90f);
        r.setParam (ids::mask (2, 0), (float) 0x0001);
        r.setParam (ids::ord (0), 0.0f);

        check (r.proc.recallScene (1), "scenes: recallScene(2) succeeds");
        check (std::abs (r.getParam (ids::g_mix) - 0.80f) < 1.0e-4f, "scenes: recall restores g_mix");
        check (std::abs (r.getParam (ids::swing) - 0.4f) < 0.005f, "scenes: recall restores swing");
        check (std::abs (r.getParam (ids::type (1)) - (float) (int) FxType::Delay) < 0.01f, "scenes: recall restores the slot type");
        check (std::abs (r.getParam (ids::p1 (1)) - 0.33f) < 1.0e-4f, "scenes: recall restores the slot parameter");
        check (std::abs (r.getParam (ids::mask (2, 0)) - (float) 0x1234) < 0.5f, "scenes: recall restores a 16-bit step mask");
        check (std::abs (r.getParam (ids::ord (0)) - 3.0f) < 0.01f, "scenes: recall restores the chain order");
        check (std::abs (r.getParam (ids::scene_sel) - 1.0f) < 0.01f, "scenes: recall moves the scene selector");

        check (r.proc.undo(), "scenes: undo after a recall succeeds");
        check (std::abs (r.getParam (ids::g_mix) - 0.10f) < 1.0e-4f && std::abs (r.getParam (ids::scene_sel) - 0.0f) < 0.01f,
               "scenes: undo after recall restores the previous sound and selector");
        check (std::abs (r.getParam (ids::ord (0)) - 0.0f) < 0.01f, "scenes: undo after recall restores the chain order");
        r.proc.pollScenes();
        check (std::abs (r.getParam (ids::g_mix) - 0.10f) < 1.0e-4f, "scenes: a poll after undo does not re-recall the scene (selector sync)");
    }

    // --- scenes survive a state round trip ----------------------------------------
    {
        Runner a; a.prepare (48000.0, 512);
        a.setParam (ids::g_mix, 0.77f);
        a.setParam (ids::p1 (3), 0.21f);
        a.proc.storeScene (4);
        a.setParam (ids::g_mix, 0.20f);

        juce::MemoryBlock blob;
        a.proc.getStateInformation (blob);

        Runner b; b.prepare (48000.0, 512);
        b.proc.setStateInformation (blob.getData(), (int) blob.getSize());
        check (std::abs (b.getParam (ids::g_mix) - 0.20f) < 1.0e-4f, "scenes: loaded state keeps the live sound");
        check (b.proc.recallScene (4), "scenes: recall works after a state round trip");
        check (std::abs (b.getParam (ids::g_mix) - 0.77f) < 1.0e-4f && std::abs (b.getParam (ids::p1 (3)) - 0.21f) < 1.0e-4f,
               "scenes: a stored scene survives save/load");
    }

    // --- MIDI note recall (opt-in scn_midi): base 60 + 6 = note 66 -> scene 7 ----
    {
        Runner r; r.prepare (48000.0, 512);
        r.setParam (ids::g_mix, 0.66f);
        r.setParam (ids::g_mask, (float) 0x00FF);
        r.proc.storeScene (6);
        r.setParam (ids::g_mix, 0.11f);
        r.setParam (ids::g_mask, (float) 0x0001);

        // default: MIDI scene recall is OFF - ordinary notes on C4..G4 never swap sounds
        sendNote (r, 66);
        check (std::abs (r.getParam (ids::g_mix) - 0.11f) < 1.0e-4f && std::abs (r.getParam (ids::scene_sel)) < 0.01f,
               "scenes: scn_midi off (default) - a note on the scene octave does not recall");

        r.setParam (ids::scn_midi, 1.0f);
        sendNote (r, 66);
        check (std::abs (r.getParam (ids::g_mix) - 0.66f) < 1.0e-4f && std::abs (r.getParam (ids::g_mask) - 255.0f) < 0.5f,
               "scenes: MIDI note 66 (base 60 + 6) recalls scene 7 when scn_midi is on");
        check (std::abs (r.getParam (ids::scene_sel) - 6.0f) < 0.01f, "scenes: the MIDI recall moves the selector too");
        // two scene notes in one block are both latched (bitmask), the last wins
        r.setParam (ids::g_mix, 0.20f);
        r.proc.storeScene (1);
        r.setParam (ids::g_mix, 0.70f);
        r.proc.storeScene (2);
        r.setParam (ids::g_mix, 0.09f);
        {
            juce::AudioBuffer<float> buf (2, 256);
            buf.clear();
            juce::MidiBuffer mm;
            mm.addEvent (juce::MidiMessage::noteOn (1, 61, 0.8f), 0);
            mm.addEvent (juce::MidiMessage::noteOn (1, 62, 0.8f), 10);
            r.proc.processBlock (buf, mm);
            r.proc.pollScenes();
        }
        check (std::abs (r.getParam (ids::g_mix) - 0.70f) < 1.0e-4f, "scenes: two scene notes in one block both apply (the last wins)");

        // a note outside the octave never recalls a scene
        r.setParam (ids::g_mix, 0.13f);
        sendNote (r, 80);
        check (std::abs (r.getParam (ids::g_mix) - 0.13f) < 1.0e-4f, "scenes: a note above the 8-note range is ignored");

        // moving the base note moves the map: base 36 -> note 36 is scene 1
        r.setParam (ids::scene_base, 36.0f);
        r.setParam (ids::g_mix, 0.61f);
        r.proc.storeScene (0);
        r.setParam (ids::g_mix, 0.14f);
        sendNote (r, 36);
        check (std::abs (r.getParam (ids::g_mix) - 0.61f) < 1.0e-4f, "scenes: scn_base moves the MIDI map (base 36 -> note 36 = scene 1)");

        // top of the MIDI range: base 120 + 0 = note 120 still maps
        r.setParam (ids::scene_base, 120.0f);
        r.setParam (ids::g_mix, 0.33f);
        sendNote (r, 120);
        check (std::abs (r.getParam (ids::g_mix) - 0.61f) < 1.0e-4f, "scenes: scn_base 120 maps note 120 to scene 1 (top of the MIDI range)");
    }

    // --- held automation on a momentary trigger fires once, not every tick -------
    {
        Runner r; r.prepare (48000.0, 512);
        r.setParam (ids::g_mix, 0.44f);
        r.proc.storeScene (0);
        r.setParam (ids::g_mix, 0.22f);
        r.setParam (ids::scene_recall, 1.0f);       // host lane asserts 1
        r.proc.pollScenes();
        check (std::abs (r.getParam (ids::g_mix) - 0.44f) < 1.0e-4f, "scenes: automation recall fires on the rising edge");
        r.setParam (ids::g_mix, 0.77f);
        r.setParam (ids::scene_recall, 1.0f);       // lane keeps asserting 1 (no 0 seen in between)
        r.proc.pollScenes();
        r.proc.pollScenes();
        check (std::abs (r.getParam (ids::g_mix) - 0.77f) < 1.0e-4f, "scenes: a held trigger does not retrigger on later ticks");
        r.setParam (ids::scene_recall, 0.0f);
        r.proc.pollScenes();
        r.setParam (ids::scene_recall, 1.0f);       // a real new rising edge
        r.proc.pollScenes();
        check (std::abs (r.getParam (ids::g_mix) - 0.44f) < 1.0e-4f, "scenes: after the trigger returns to 0 a new edge fires again");
    }

    // --- momentary triggers (automation) self-reset; selector automation recalls --
    {
        Runner r; r.prepare (48000.0, 512);
        r.setParam (ids::scene_sel, 5.0f);          // automation moves the selector
        r.proc.pollScenes();
        r.setParam (ids::g_mix, 0.91f);
        r.setParam (ids::scene_store, 1.0f);        // STORE pulse
        r.proc.pollScenes();
        check (r.getParam (ids::scene_store) < 0.5f, "scenes: STORE trigger self-resets");
        r.setParam (ids::g_mix, 0.22f);
        r.setParam (ids::scene_recall, 1.0f);       // RECALL pulse
        r.proc.pollScenes();
        check (std::abs (r.getParam (ids::g_mix) - 0.91f) < 1.0e-4f, "scenes: RECALL trigger restores the stored sound");
        check (r.getParam (ids::scene_recall) < 0.5f, "scenes: RECALL trigger self-resets");
        r.setParam (ids::scene_sel, 6.0f);          // selector automation recalls that scene
        r.proc.pollScenes();
        check (std::abs (r.getParam (ids::scene_sel) - 6.0f) < 0.01f && std::abs (r.getParam (ids::g_mix) - 0.91f) > 1.0e-3f,
               "scenes: moving the selector to another scene recalls its sound");
    }

    // --- undo of a STORE brings the previous scene content back -------------------
    {
        Runner r; r.prepare (48000.0, 512);
        r.setParam (ids::scene_sel, 3.0f);
        r.proc.pollScenes();
        r.setParam (ids::g_mix, 0.93f);
        r.setParam (ids::scene_store, 1.0f);
        r.proc.pollScenes();
        check (r.proc.undo(), "scenes: undo after STORE succeeds");
        r.setParam (ids::g_mix, 0.05f);
        r.proc.recallScene (3);
        check (std::abs (r.getParam (ids::g_mix) - 0.93f) > 1.0e-3f, "scenes: undo of STORE restores the old scene content");
    }

    // --- factory preset load reseeds the bank from the preset sound ----------------
    {
        Runner r; r.prepare (48000.0, 512);
        r.setParam (ids::scene_sel, 2.0f);
        r.proc.pollScenes();
        r.setParam (ids::g_mix, 0.97f);
        r.setParam (ids::scene_store, 1.0f);
        r.proc.pollScenes();
        r.proc.loadFactoryPreset (1);
        r.proc.recallScene (2);
        check (std::abs (r.getParam (ids::g_mix) - 0.97f) > 1.0e-3f, "scenes: a factory preset load gives fresh scenes for the preset");
    }
    return 0;
}

// ---------------------------------------------------------------------------
int testStateCompat()
{
    using namespace mfx;

    // a state written before newer params existed: those params come up at their defaults
    {
        mfx::ModFxAudioProcessor p;
        p.state().getParameter (ids::swing)->setValueNotifyingHost (1.0f);
        p.state().getParameter (ids::cc_on)->setValueNotifyingHost (0.0f);
        p.state().getParameter (ids::scn_midi)->setValueNotifyingHost (1.0f);
        p.state().getParameter (ids::r_int)->setValueNotifyingHost (1.0f);   // TOTAL

        juce::MemoryBlock blob;
        p.getStateInformation (blob);
        auto xml = juce::AudioProcessor::getXmlFromBinary (blob.getData(), (int) blob.getSize());
        check (xml != nullptr, "compat: state xml parses");
        if (xml != nullptr)
        {
            const juce::StringArray drop = { ids::swing, ids::cc_on, ids::scn_midi, ids::r_int };
            for (int i = xml->getNumChildElements() - 1; i >= 0; --i)
            {
                auto* c = xml->getChildElement (i);
                if (c != nullptr && drop.contains (c->getStringAttribute ("id")))
                    xml->removeChildElement (c, true);
            }
            xml->setAttribute ("stateVersion", 2);

            juce::MemoryBlock old;
            juce::AudioProcessor::copyXmlToBinary (*xml, old);

            mfx::ModFxAudioProcessor q;
            q.state().getParameter (ids::swing)->setValueNotifyingHost (1.0f);   // dirty previous values
            q.state().getParameter (ids::cc_on)->setValueNotifyingHost (0.0f);
            q.setStateInformation (old.getData(), (int) old.getSize());

            check (std::abs (q.raw (ids::swing)) < 0.001f, "compat: a param missing from an older state comes up at its default (swing 0)");
            check (q.raw (ids::cc_on) > 0.5f, "compat: cc_on missing from an older state defaults to on");
            check (std::abs (q.raw (ids::r_int) - 1.0f) < 0.01f, "compat: r_int missing from an older state defaults to BOLD");
            check (std::abs (q.raw (ids::scn_midi)) < 0.001f, "compat: scn_midi missing from an older state defaults to off");
        }
    }

    // a preset file saved and loaded through a fresh instance restores the sound AND the scenes
    {
        mfx::ModFxAudioProcessor a;
        a.loadFactoryPreset (2);
        const auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("modfx-compat-test.mfxp");
        f.deleteFile();
        check (a.savePresetToFile (f), "compat: preset saves to .mfxp");
        juce::XmlDocument doc (f);
        auto xml = doc.getDocumentElement();
        check (xml != nullptr && xml->getIntAttribute ("stateVersion", 0) == 3, "compat: .mfxp carries stateVersion 3");
        f.deleteFile();
    }
    return 0;
}

// ---------------------------------------------------------------------------
int testMidiControl()
{
    using namespace mfx;

    auto sendMidi = [] (Runner& rr, const juce::MidiMessage& m)
    {
        juce::AudioBuffer<float> buf (2, 256);
        buf.clear();
        juce::MidiBuffer mm;
        mm.addEvent (m, 0);
        rr.proc.processBlock (buf, mm);
        rr.proc.pollScenes();
        rr.proc.pollMidiControl();
    };

    // --- default CC map (zero setup) --------------------------------------------
    {
        Runner r; r.prepare (48000.0, 512);
        sendMidi (r, juce::MidiMessage::controllerEvent (1, 1, 100));
        check (std::abs (r.getParam (ids::g_mix) - 100.0f / 127.0f) < 0.002f, "midi: CC 1 (mod wheel) drives glitch MIX");
        sendMidi (r, juce::MidiMessage::controllerEvent (1, 74, 64));
        check (std::abs (r.getParam (ids::xy_x) - 64.0f / 127.0f) < 0.002f, "midi: CC 74 drives XY X");
        sendMidi (r, juce::MidiMessage::controllerEvent (1, 71, 0));
        check (std::abs (r.getParam (ids::xy_y) - 0.0f) < 0.002f, "midi: CC 71 drives XY Y");
        sendMidi (r, juce::MidiMessage::controllerEvent (1, 11, 127));
        check (std::abs (r.getParam (ids::out_gain) - 12.0f) < 0.05f, "midi: CC 11 value 127 -> OUTPUT +12 dB");
        sendMidi (r, juce::MidiMessage::controllerEvent (1, 11, 0));
        check (std::abs (r.getParam (ids::out_gain) + 24.0f) < 0.05f, "midi: CC 11 value 0 -> OUTPUT -24 dB");

        // latched once: no new CC, no re-apply
        r.setParam (ids::g_mix, 0.25f);
        r.proc.pollMidiControl();
        check (std::abs (r.getParam (ids::g_mix) - 0.25f) < 0.002f, "midi: CC values are applied once (latched, not held)");

        // an unmapped controller changes nothing
        const float xBefore = r.getParam (ids::xy_x);
        sendMidi (r, juce::MidiMessage::controllerEvent (1, 20, 127));
        check (std::abs (r.getParam (ids::g_mix) - 0.25f) < 0.002f && std::abs (r.getParam (ids::xy_x) - xBefore) < 1.0e-6f,
               "midi: an unmapped CC changes nothing");

        // cc_on off: values are consumed and dropped; back on: applied again
        r.setParam (ids::cc_on, 0.0f);
        sendMidi (r, juce::MidiMessage::controllerEvent (1, 1, 127));
        check (std::abs (r.getParam (ids::g_mix) - 0.25f) < 0.002f, "midi: cc_on off ignores CCs");
        r.setParam (ids::cc_on, 1.0f);
        sendMidi (r, juce::MidiMessage::controllerEvent (1, 1, 127));
        check (std::abs (r.getParam (ids::g_mix) - 1.0f) < 0.002f, "midi: cc_on on applies CCs again");
    }
    {
        Runner r; r.prepare (48000.0, 512);
        sendMidi (r, juce::MidiMessage::controllerEvent (1, 1, 80));
        check (! r.proc.undo(), "midi: CC moves are performance writes, not undo steps");
    }

    // --- program change selects factory presets (0-based index) -----------------
    {
        Runner r; r.prepare (48000.0, 512);
        check (r.proc.getNumPresets() >= 9, "midi: factory presets are exposed as programs");
        sendMidi (r, juce::MidiMessage::programChange (1, 2));   // index 2 = "Bit Shard" (g_mix 0.40)
        check (r.proc.currentPreset() == 2, "midi: program change 2 loads factory preset 2");
        check (std::abs (r.getParam (ids::g_mix) - 0.40f) < 1.0e-3f, "midi: preset 2 parameters applied (g_mix 0.40)");
        sendMidi (r, juce::MidiMessage::programChange (1, 120));
        check (r.proc.currentPreset() == 2, "midi: an out-of-range program change is ignored");
        check (r.proc.undo(), "midi: a program change is one undo step");
        check (std::abs (r.getParam (ids::g_mix) - 0.50f) < 1.0e-3f, "midi: undo of the program change restores the default mix");
    }
    return 0;
}

// ---------------------------------------------------------------------------
// MIDI CC learn (per parameter) + MIDI drag-out
// ---------------------------------------------------------------------------
int testMidiLearnAndExport()
{
    using namespace mfx;

    auto sendMidi = [] (Runner& rr, const juce::MidiMessage& m)
    {
        juce::AudioBuffer<float> buf (2, 256);
        buf.clear();
        juce::MidiBuffer mm;
        mm.addEvent (m, 0);
        rr.proc.processBlock (buf, mm);
        rr.proc.pollScenes();
        rr.proc.pollMidiControl();
    };

    // --- CC learn: arm -> next CC binds -> drives the parameter ------------------
    {
        Runner r; r.prepare (48000.0, 512);
        r.setParam (ids::p2 (1), 0.20f);
        r.proc.armMidiLearn (ids::p2 (1));
        check (r.proc.midiLearnArmed() && r.proc.midiLearnArmedFor (ids::p2 (1)),
               "learn: arming targets one parameter");
        sendMidi (r, juce::MidiMessage::controllerEvent (1, 21, 100));
        check (! r.proc.midiLearnArmed(), "learn: the first CC after arming binds and disarms");
        check (r.proc.learnedCcForParam (ids::p2 (1)) == 21, "learn: CC 21 bound to slot 1 P2");
        check (std::abs (r.getParam (ids::p2 (1)) - 0.20f) < 0.01f,
               "learn: the learning CC itself is consumed (value not applied)");
        sendMidi (r, juce::MidiMessage::controllerEvent (1, 21, 64));
        check (std::abs (r.getParam (ids::p2 (1)) - 64.0f / 127.0f) < 0.003f,
               "learn: learned CC 21 drives slot 1 P2 (normalised)");
        check (r.proc.effectiveCcForParam (ids::p2 (1)) == 21, "learn: badge lookup reports CC 21");
        check (std::abs (r.getParam (ids::p2 (1)) - 64.0f / 127.0f) < 0.003f && ! r.proc.undo(),
               "learn: learned CC moves are performance writes, not undo steps");

        // a choice parameter learns too: CC 127 down / up
        r.proc.armMidiLearn (ids::g_grid);
        sendMidi (r, juce::MidiMessage::controllerEvent (1, 127, 127));
        check (r.proc.learnedCcForParam (ids::g_grid) == 127, "learn: CC 127 learns on a choice parameter");
        sendMidi (r, juce::MidiMessage::controllerEvent (1, 127, 0));
        check (std::abs (r.getParam (ids::g_grid) - 0.0f) < 0.01f, "learn: learned CC drives a choice to the bottom (index 0)");
        sendMidi (r, juce::MidiMessage::controllerEvent (1, 127, 127));
        check (std::abs (r.getParam (ids::g_grid) - 7.0f) < 0.01f, "learn: ... and to the top (index 7)");

        // one CC -> one parameter: rebinding CC 21 to another param moves it
        r.proc.armMidiLearn (ids::g_mix);
        sendMidi (r, juce::MidiMessage::controllerEvent (1, 21, 30));
        check (r.proc.learnedCcForParam (ids::g_mix) == 21 && r.proc.learnedCcForParam (ids::p2 (1)) == -1,
               "learn: a CC belongs to one parameter (rebinding moves it)");

        // a learned CC overrides the default map on that CC number
        r.proc.setParamCcMapping (ids::g_mix, -1);           // g_mix back on its default CC 1
        check (r.proc.effectiveCcForParam (ids::g_mix) == 1, "learn: g_mix defaults to CC 1");
        r.proc.armMidiLearn (ids::swing);
        sendMidi (r, juce::MidiMessage::controllerEvent (1, 1, 127));   // default CC 1 = glitch MIX
        check (r.proc.learnedCcForParam (ids::swing) == 1, "learn: CC 1 can be rebound from its default");
        check (r.proc.effectiveCcForParam (ids::g_mix) == -1, "learn: the overridden default no longer claims CC 1");
        sendMidi (r, juce::MidiMessage::controllerEvent (1, 1, 50));
        check (std::abs (r.getParam (ids::swing) - 50.0f / 127.0f) < 0.003f, "learn: the rebound CC 1 drives SWING");

        // clearing restores the default map
        r.proc.setParamCcMapping (ids::swing, -1);
        check (r.proc.learnedCcForParam (ids::swing) == -1 && r.proc.effectiveCcForParam (ids::g_mix) == 1,
               "learn: clearing a learned mapping restores the default CC 1 -> glitch MIX");

        // arm + cancel
        r.proc.armMidiLearn (ids::g_reverse);
        r.proc.cancelMidiLearn();
        check (! r.proc.midiLearnArmed(), "learn: cancel disarms");
        sendMidi (r, juce::MidiMessage::controllerEvent (1, 55, 127));
        check (r.proc.learnedCcForParam (ids::g_reverse) == -1, "learn: a CC after cancel does not bind");

        // cc_on is the master gate for learned mappings too
        r.proc.armMidiLearn (ids::p2 (2));
        sendMidi (r, juce::MidiMessage::controllerEvent (1, 22, 100));  // binds CC 22 (consumed)
        check (r.proc.learnedCcForParam (ids::p2 (2)) == 22, "learn: CC 22 bound to slot 2 P2");
        sendMidi (r, juce::MidiMessage::controllerEvent (1, 22, 100));  // now applies
        check (std::abs (r.getParam (ids::p2 (2)) - 100.0f / 127.0f) < 0.003f, "learn: learned CC 22 drives slot 2 P2");
        r.setParam (ids::cc_on, 0.0f);
        sendMidi (r, juce::MidiMessage::controllerEvent (1, 22, 0));
        check (std::abs (r.getParam (ids::p2 (2)) - 100.0f / 127.0f) < 0.003f,
               "learn: cc_on off drops learned CCs too");

        // serialisation round-trip + PropertiesFile round-trip (temp folder)
        const auto text = r.proc.serializeMidiMap();
        Runner s2; s2.prepare (48000.0, 512);
        s2.proc.restoreMidiMap (text);
        check (s2.proc.learnedCcForParam (ids::p2 (1)) == -1 && s2.proc.learnedCcForParam (ids::g_mix) == -1
                 && s2.proc.learnedCcForParam (ids::g_grid) == 127 && s2.proc.learnedCcForParam (ids::p2 (2)) == 22
                 && s2.proc.learnedCcForParam (ids::swing) == -1,
               "learn: the map round-trips through the serialised string");

        const auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory)
                             .getChildFile ("modfx-ccmap-" + juce::Uuid().toString());
        tmp.createDirectory();
        const auto pfFile = tmp.getChildFile ("settings.properties");
        {
            juce::PropertiesFile::Options o;
            o.storageFormat = juce::PropertiesFile::storeAsXML;
            juce::PropertiesFile pf (pfFile, o);
            r.proc.saveMidiMap (pf);
            pf.saveIfNeeded();
        }
        {
            Runner s3; s3.prepare (48000.0, 512);
            juce::PropertiesFile pf (pfFile, juce::PropertiesFile::Options());
            s3.proc.loadMidiMap (pf);
            check (s3.proc.learnedCcForParam (ids::g_grid) == 127 && s3.proc.learnedCcForParam (ids::p2 (2)) == 22,
                   "learn: the map round-trips through the settings file");
        }
        tmp.deleteRecursively();
    }

    // --- MIDI drag-out: the step pattern as a standard MIDI file ----------------
    {
        Runner r; r.prepare (48000.0, 512);
        for (int s = 1; s <= kNumSlots; ++s)
        {
            r.setParam (ids::type (s), 0.0f);
            for (int b = 0; b < kMaxBars; ++b)
                r.setParam (ids::mask (s, b), 0.0f);
        }
        r.setParam (ids::seq_bars, 2.0f);                 // 1 BAR = 16 steps
        r.setParam (ids::type (1), (float) (int) FxType::Delay);
        r.setParam (ids::mask (1, 0), (float) 0x8001);     // steps 15 and 0: one circular run of 2
        r.setParam (ids::midiNote (1), 36.0f);
        r.setParam (ids::type (2), (float) (int) FxType::Gater);
        r.setParam (ids::mask (2, 0), (float) 0x0010);     // step 4 only
        r.setParam (ids::mask (3, 0), (float) 0xFFFF);     // slot 3 is Off: ignored

        check (std::abs (r.getParam (ids::midiNote (2)) - 72.0f) < 0.01f,
               "export: slot 2 drag-out note defaults to 72 (60 + (slot-1)*12)");

        juce::MemoryBlock blob;
        {
            juce::MemoryOutputStream mos (blob, false);
            check (r.proc.buildPatternMidiFile (120.0).writeTo (mos, 1), "export: MidiFile writes to a stream");
        }
        juce::MidiFile loaded;
        {
            juce::MemoryInputStream mis (blob, false);
            check (loaded.readFrom (mis, true), "export: written bytes parse back as a MIDI file");
        }
        loaded.convertTimestampTicksToSeconds();

        check (loaded.getNumTracks() == 3, "export: tempo track + 2 active slot tracks (idle slot skipped)");
        if (loaded.getNumTracks() == 3)
        {
            const auto* header = loaded.getTrack (0);
            bool hasTempo = false, hasTimeSig = false;
            for (int i = 0; i < header->getNumEvents(); ++i)
            {
                const auto msg = header->getEventPointer (i)->message;
                if (msg.isTempoMetaEvent() && std::abs (msg.getTempoSecondsPerQuarterNote() - 0.5) < 1.0e-4)
                    hasTempo = true;
                if (msg.isTimeSignatureMetaEvent())
                    hasTimeSig = true;
            }
            check (hasTempo, "export: tempo meta event = 120 BPM (500000 us per quarter)");
            check (hasTimeSig, "export: 4/4 time signature meta event present");

            // slot 1: note 36, wrap run steps 15+0 -> on 1.875 s, length 0.25 s
            const auto* t1 = loaded.getTrack (1);
            int on1 = 0, off1 = 0;
            double onT1 = -1.0, offT1 = -1.0; int note1 = -1;
            for (int i = 0; i < t1->getNumEvents(); ++i)
            {
                const auto msg = t1->getEventPointer (i)->message;
                if (msg.isNoteOn())
                {
                    ++on1; onT1 = msg.getTimeStamp(); note1 = msg.getNoteNumber();
                }
                else if (msg.isNoteOff())
                {
                    ++off1; offT1 = msg.getTimeStamp();
                }
            }
            check (on1 == 1 && off1 == 1, "export: a circular run is one note (steps 15+0)");
            check (note1 == 36, "export: slot 1 uses its drag-out note (mn1 = 36)");
            check (std::abs (onT1 - 1.875) < 0.002, "export: note starts at step 15 = 1.875 s at 120 BPM");
            check (std::abs ((offT1 - onT1) - 0.25) < 0.002, "export: length = 2 sixteenths = 0.25 s");

            // slot 2: note 72 at step 4 = 0.5 s, one sixteenth 125 ms
            const auto* t2 = loaded.getTrack (2);
            double onT2 = -1.0, offT2 = -1.0; int on2 = 0, note2 = -1;
            for (int i = 0; i < t2->getNumEvents(); ++i)
            {
                const auto msg = t2->getEventPointer (i)->message;
                if (msg.isNoteOn()) { ++on2; onT2 = msg.getTimeStamp(); note2 = msg.getNoteNumber(); }
                else if (msg.isNoteOff()) offT2 = msg.getTimeStamp();
            }
            check (on2 == 1 && note2 == 72, "export: slot 2 single gated step -> one note 72");
            check (std::abs (onT2 - 0.5) < 0.002, "export: step 4 starts at 0.5 s at 120 BPM");
            check (std::abs ((offT2 - onT2) - 0.125) < 0.002, "export: one sixteenth = 125 ms at 120 BPM");
        }

        // all-gated loop = one note across the whole loop; multi-bar masks honoured
        for (int s = 1; s <= kNumSlots; ++s)
        {
            r.setParam (ids::type (s), 0.0f);
            for (int b = 0; b < kMaxBars; ++b)
                r.setParam (ids::mask (s, b), 0.0f);
        }
        r.setParam (ids::type (1), (float) (int) FxType::Lowpass);
        r.setParam (ids::mask (1, 0), (float) 0xFFFF);     // every step of bar 1
        r.setParam (ids::type (2), (float) (int) FxType::Reverb);
        r.setParam (ids::seq_bars, 3.0f);                  // 2 BARS = 32 steps
        r.setParam (ids::mask (2, 0), (float) 0x0001);     // step 0
        r.setParam (ids::mask (2, 1), (float) 0x0001);     // step 16 (bar 2, mask2_2)
        r.setParam (ids::midiNote (2), 60.0f);
        {
            auto mf = r.proc.buildPatternMidiFile (120.0);
            mf.convertTimestampTicksToSeconds();
            check (mf.getNumTracks() == 3, "export: 2-bar pattern -> header + 2 tracks");
            if (mf.getNumTracks() == 3)
            {
                const auto* t1 = mf.getTrack (1);
                int on1 = 0; double onT1 = -1.0, offT1 = -1.0;
                for (int i = 0; i < t1->getNumEvents(); ++i)
                {
                    const auto msg = t1->getEventPointer (i)->message;
                    if (msg.isNoteOn()) { ++on1; onT1 = msg.getTimeStamp(); }
                    else if (msg.isNoteOff()) offT1 = msg.getTimeStamp();
                }
                check (on1 == 1 && std::abs (onT1) < 1.0e-6 && std::abs ((offT1 - onT1) - 2.0) < 0.003,
                       "export: all-gated 1 bar (mask 0xFFFF) = one note, 16 sixteenths = 2 s");

                const auto* t2 = mf.getTrack (2);
                int on2 = 0; double onA = -1.0, onB = -1.0;
                for (int i = 0; i < t2->getNumEvents(); ++i)
                {
                    const auto msg = t2->getEventPointer (i)->message;
                    if (msg.isNoteOn()) { if (on2 == 0) onA = msg.getTimeStamp(); else onB = msg.getTimeStamp(); ++on2; }
                }
                check (on2 == 2 && std::abs (onA) < 1.0e-6 && std::abs (onB - 2.0) < 0.003,
                       "export: bar-2 mask (mask2_2) adds a note at 2.0 s (step 16)");
            }
        }

        // file export writes a readable .mid on disk
        const auto f = juce::File::getSpecialLocation (juce::File::tempDirectory)
                           .getChildFile ("modfx-pattern-" + juce::Uuid().toString() + ".mid");
        check (r.proc.exportPatternMidi (f, 120.0) && f.existsAsFile() && f.getSize() > 40,
               "export: exportPatternMidi writes the file");
        {
            juce::FileInputStream fis (f);
            juce::MidiFile back;
            check (fis.openedOk() && back.readFrom (fis, true) && back.getNumTracks() == 3,
                   "export: the file on disk parses back");
        }
        f.deleteFile();
    }
    return 0;
}

// ---------------------------------------------------------------------------
// MIDI CC learn / preset / export edge cases (chaser pass 7)
// ---------------------------------------------------------------------------
int testMidiLearnEdgeCases()
{
    using namespace mfx;

    auto sendMidi = [] (Runner& rr, const juce::MidiMessage& m)
    {
        juce::AudioBuffer<float> buf (2, 256);
        buf.clear();
        juce::MidiBuffer mm;
        mm.addEvent (m, 0);
        rr.proc.processBlock (buf, mm);
        rr.proc.pollScenes();
        rr.proc.pollMidiControl();
    };
    auto sendMidiNoPoll = [] (Runner& rr, const juce::MidiMessage& m)
    {
        juce::AudioBuffer<float> buf (2, 256);
        buf.clear();
        juce::MidiBuffer mm;
        mm.addEvent (m, 0);
        rr.proc.processBlock (buf, mm);
    };

    // --- a host state load trumps a queued program change and CC ---------------
    {
        Runner r; r.prepare (48000.0, 512);
        r.setParam (ids::g_mix, 0.33f);
        juce::MemoryBlock blob;
        r.proc.getStateInformation (blob);

        sendMidiNoPoll (r, juce::MidiMessage::programChange (1, 2));
        sendMidiNoPoll (r, juce::MidiMessage::controllerEvent (1, 1, 127));
        r.proc.setStateInformation (blob.getData(), (int) blob.getSize());
        r.proc.pollScenes();
        r.proc.pollMidiControl();
        check (r.proc.currentPreset() == -1, "midi: a state load drops a queued program change");
        check (std::abs (r.getParam (ids::g_mix) - 0.33f) < 0.005f, "midi: a state load drops a queued CC");
    }

    // --- two program changes in one block: the first wins -----------------------
    {
        Runner r; r.prepare (48000.0, 512);
        juce::AudioBuffer<float> buf (2, 512);
        buf.clear();
        juce::MidiBuffer mm;
        mm.addEvent (juce::MidiMessage::programChange (1, 2), 0);
        mm.addEvent (juce::MidiMessage::programChange (1, 3), 10);
        r.proc.processBlock (buf, mm);
        r.proc.pollMidiControl();
        check (r.proc.currentPreset() == 2, "midi: two program changes in one block -> the first applies");
    }

    // --- the end-of-track meta stays the last event (wrap run rings past the loop)
    {
        Runner r; r.prepare (48000.0, 512);
        for (int s = 1; s <= kNumSlots; ++s)
        {
            r.setParam (ids::type (s), 0.0f);
            for (int b = 0; b < kMaxBars; ++b)
                r.setParam (ids::mask (s, b), 0.0f);
        }
        r.setParam (ids::seq_bars, 2.0f);                 // 1 bar = 16 steps
        r.setParam (ids::type (1), (float) (int) FxType::Delay);
        r.setParam (ids::mask (1, 0), (float) 0x8001);     // steps 15+0: note-off at 17 sixteenths

        juce::MemoryBlock blob;
        {
            juce::MemoryOutputStream mos (blob, false);
            r.proc.buildPatternMidiFile (120.0).writeTo (mos, 1);
        }
        juce::MidiFile loaded;
        {
            juce::MemoryInputStream mis (blob, false);
            loaded.readFrom (mis, true);
        }
        bool eotLast = loaded.getNumTracks() == 2;
        for (int t = 0; t < loaded.getNumTracks() && eotLast; ++t)
        {
            const auto* tr = loaded.getTrack (t);
            eotLast = tr->getNumEvents() > 0 && tr->getEventPointer (tr->getNumEvents() - 1)->message.isEndOfTrackMetaEvent();
        }
        check (eotLast, "export: end-of-track is the last event of every track (wrap run)");

        loaded.convertTimestampTicksToSeconds();
        if (loaded.getNumTracks() == 2)
        {
            const auto* t1 = loaded.getTrack (1);
            double offT = -1.0, eotT = -1.0;
            for (int i = 0; i < t1->getNumEvents(); ++i)
            {
                const auto msg = t1->getEventPointer (i)->message;
                if (msg.isNoteOff()) offT = msg.getTimeStamp();
                if (msg.isEndOfTrackMetaEvent()) eotT = msg.getTimeStamp();
            }
            check (offT > 0.0 && eotT >= offT, "export: the wrap note-off is before the end-of-track meta");
        }
    }

    // --- restoreMidiMap keeps the map invariants and rejects junk ---------------
    {
        Runner r; r.prepare (48000.0, 512);
        r.proc.restoreMidiMap ("21=p2_1;22=p2_1");
        check (r.proc.learnedCcForParam (ids::p2 (1)) == 21 && r.proc.paramForCc (22).isEmpty(),
               "learn: a restored map keeps one CC per parameter (first entry wins)");
        const float before = r.getParam (ids::p2 (1));
        sendMidi (r, juce::MidiMessage::controllerEvent (1, 22, 127));
        check (std::abs (r.getParam (ids::p2 (1)) - before) < 1.0e-4f, "learn: the dropped duplicate CC does not move the param");

        r.proc.restoreMidiMap ("CC21=g_mix");
        check (r.proc.learnedCcForParam (ids::g_mix) == -1 && r.proc.serializeMidiMap().isEmpty(),
               "learn: a junk CC token is rejected (not read as CC 0)");
        r.proc.restoreMidiMap ("0=out_gain");
        check (r.proc.learnedCcForParam (ids::out_gain) == 0, "learn: a real CC 0 entry is kept");
        r.proc.restoreMidiMap (" =g_mix");
        check (r.proc.serializeMidiMap().isEmpty(), "learn: a blank CC field is rejected (not CC 0)");
        r.proc.restoreMidiMap ("21=p2_1; =out_gain");
        check (r.proc.learnedCcForParam (ids::out_gain) == -1 && r.proc.learnedCcForParam (ids::p2 (1)) == 21,
               "learn: a blank CC entry is skipped, the valid entry survives");
        r.proc.restoreMidiMap ("22=no_such_param;23=g_reverse");
        check (r.proc.learnedCcForParam (ids::g_reverse) == 23 && r.proc.paramForCc (22).isEmpty(),
               "learn: an unknown parameter id in the map is skipped");
        check (r.proc.learnedCcForParam ({}) == -1 && r.proc.effectiveCcForParam ({}) == -1,
               "learn: an empty parameter id reports no CC (never CC 0)");

        r.proc.restoreMidiMap ("30=swing");
        check (! r.proc.setParamCcMapping (ids::swing, 128) && r.proc.learnedCcForParam (ids::swing) == 30,
               "learn: an out-of-range CC is refused and keeps the current mapping");
        check (! r.proc.setParamCcMapping (ids::swing, -2) && r.proc.learnedCcForParam (ids::swing) == 30,
               "learn: a CC below -1 is refused and keeps the current mapping");
    }

    // --- a batch of two CCs in front of an armed control ---------------------------
    {
        Runner r; r.prepare (48000.0, 512);
        r.proc.restoreMidiMap ("30=swing");
        const float swingBefore = r.getParam (ids::swing);
        r.proc.armMidiLearn (ids::g_reverse);
        juce::AudioBuffer<float> buf (2, 256);
        buf.clear();
        juce::MidiBuffer mm;
        mm.addEvent (juce::MidiMessage::controllerEvent (1, 31, 127), 0);
        mm.addEvent (juce::MidiMessage::controllerEvent (1, 30, 127), 8);
        r.proc.processBlock (buf, mm);
        r.proc.pollMidiControl();
        check (r.proc.learnedCcForParam (ids::g_reverse) == 30 && ! r.proc.midiLearnArmed(),
               "learn: with two CCs in one batch the lowest CC binds");
        check (std::abs (r.getParam (ids::swing) - swingBefore) < 1.0e-4f,
               "learn: the learning CC is consumed (the old owner does not move)");
    }

    // --- program change 0 and out-of-range -----------------------------------------
    {
        Runner r; r.prepare (48000.0, 512);
        r.proc.loadFactoryPreset (5);
        sendMidi (r, juce::MidiMessage::programChange (1, 0));
        check (r.proc.currentPreset() == 0, "midi: program change 0 selects the Init patch");
        r.proc.loadFactoryPreset (5);
        const float gm = r.getParam (ids::g_mix);
        const float tu = r.getParam (ids::type (1));
        sendMidi (r, juce::MidiMessage::programChange (1, 100));      // > 79 presets
        check (r.proc.currentPreset() == 5 && std::abs (r.getParam (ids::g_mix) - gm) < 1.0e-5f
                 && std::abs (r.getParam (ids::type (1)) - tu) < 1.0e-5f,
               "midi: a program change beyond the preset count is ignored");
    }

    // --- Reverb DAMP readout matches the DSP (higher = darker) ----------------------
    {
        check (fxParamText ((int) FxType::Reverb, 2, 0.0f) == "0%" && fxParamText ((int) FxType::Reverb, 2, 1.0f) == "100%"
                 && fxParamText ((int) FxType::Reverb, 2, 0.8f) == "80%",
               "text: Reverb DAMP shows n, the getter the DSP actually uses (not inverted)");
    }

    // --- arming ignores latched CCs; re-aim; same control twice cancels -----------
    {
        Runner r; r.prepare (48000.0, 512);
        sendMidiNoPoll (r, juce::MidiMessage::controllerEvent (1, 1, 100));
        r.proc.armMidiLearn (ids::swing);
        check (std::abs (r.getParam (ids::g_mix) - 100.0f / 127.0f) < 0.01f,
               "learn: arming applies a CC that was already queued (not lost, not bound)");
        r.proc.pollMidiControl();
        check (r.proc.midiLearnArmed() && r.proc.learnedCcForParam (ids::swing) == -1,
               "learn: a CC that arrived before arming does not bind");
        sendMidi (r, juce::MidiMessage::controllerEvent (1, 30, 100));
        check (r.proc.learnedCcForParam (ids::swing) == 30, "learn: the next new CC binds");

        r.proc.armMidiLearn (ids::g_mix);
        r.proc.armMidiLearn (ids::p2 (1));
        check (r.proc.midiLearnArmedFor (ids::p2 (1)) && ! r.proc.midiLearnArmedFor (ids::g_mix),
               "learn: arming another control re-aims the single arm slot");
        r.proc.armMidiLearn (ids::g_reverse);
        r.proc.armMidiLearn (ids::g_reverse);
        check (! r.proc.midiLearnArmed(), "learn: clicking MIDI Learn twice on the same control cancels");
    }

    // --- mn1..6: count, defaults, scenes, state, factory-preset behaviour ----------
    {
        Runner r; r.prepare (48000.0, 512);
        check (r.proc.getParameters().size() == 103, "params: 103 parameters (incl. mn1..6)");
        check (std::abs (r.getParam (ids::midiNote (1)) - 60.0f) < 0.01f
                 && std::abs (r.getParam (ids::midiNote (6)) - 120.0f) < 0.01f,
               "mn: defaults are 60 + (slot-1)*12 (slot 6 = 120)");

        r.setParam (ids::midiNote (1), 36.0f);
        r.setParam (ids::g_mix, 0.40f);
        r.proc.storeScene (0);
        r.setParam (ids::midiNote (1), 40.0f);
        r.setParam (ids::g_mix, 0.20f);
        r.proc.recallScene (0);
        check (std::abs (r.getParam (ids::g_mix) - 0.40f) < 0.005f && std::abs (r.getParam (ids::midiNote (1)) - 40.0f) < 0.01f,
               "scenes: mn1 is export config and is not restored by a scene");

        juce::MemoryBlock blob;
        r.proc.getStateInformation (blob);
        Runner q; q.prepare (48000.0, 512);
        q.proc.setStateInformation (blob.getData(), (int) blob.getSize());
        check (std::abs (q.getParam (ids::midiNote (1)) - 40.0f) < 0.01f, "state: mn1 is saved with the plugin state");

        r.setParam (ids::cc_on, 0.0f);
        r.setParam (ids::scn_midi, 1.0f);
        r.setParam (ids::midiNote (2), 50.0f);
        r.proc.loadFactoryPreset (2);                     // "Bit Shard" - lists no mn ids
        check (std::abs (r.getParam (ids::cc_on) - 0.0f) < 0.01f && std::abs (r.getParam (ids::scn_midi) - 1.0f) < 0.01f,
               "preset: a factory preset / program change keeps cc_on and scn_midi");
        check (std::abs (r.getParam (ids::midiNote (2)) - 50.0f) < 0.01f,
               "preset: an unlisted drag-out note (mn2) survives a factory preset");

        int kit = -1;
        for (int i = 0; i < r.proc.getNumPresets(); ++i)
            if (r.proc.getPresetName (i) == "Hand Trigger")
                kit = i;
        check (kit >= 0, "presets: the MIDI kit preset exists");
        r.setParam (ids::midiNote (1), 99.0f);
        r.proc.loadFactoryPreset (kit);
        check (std::abs (r.getParam (ids::midiNote (1)) - 48.0f) < 0.01f
                 && std::abs (r.getParam (ids::midiNote (6)) - 57.0f) < 0.01f,
               "preset: a MIDI-kit preset applies its own mn1..6 (48..57)");
    }
    return 0;
}

// pluginval strictness 10 "Plugin state restoration": a host can write an in-between
// normalised value to a bool (curve automation, random fuzz). AudioParameterBool keeps
// that raw float while convertFrom0to1 snaps it, so APVTS replaceState skipped the
// write-back and the parameter stayed at the mid value. loadStateTree now re-applies
// every parameter that still disagrees with the restored tree.
static void testBoolStateRestoration()
{
    auto paramOf = [] (mfx::ModFxAudioProcessor& p, const char* id) { return p.state().getParameter (id); };

    // saved state: g_on = 1, lock_g = 0, xy_on = 1
    juce::MemoryBlock onOff;
    {
        mfx::ModFxAudioProcessor a;
        a.prepareToPlay (48000.0, 512);
        paramOf (a, mfx::ids::g_on)->setValueNotifyingHost (1.0f);
        paramOf (a, mfx::ids::lock_g)->setValueNotifyingHost (0.0f);
        paramOf (a, mfx::ids::xy_on)->setValueNotifyingHost (1.0f);
        a.getStateInformation (onOff);
    }
    {
        mfx::ModFxAudioProcessor b;
        b.prepareToPlay (48000.0, 512);
        paramOf (b, mfx::ids::g_on)->setValueNotifyingHost (0.201846f);
        paramOf (b, mfx::ids::lock_g)->setValueNotifyingHost (0.334537f);
        paramOf (b, mfx::ids::xy_on)->setValueNotifyingHost (0.785754f);
        b.setStateInformation (onOff.getData(), (int) onOff.getSize());
        check (std::abs (paramOf (b, mfx::ids::g_on)->getValue() - 1.0f) < 1e-4f
                 && std::abs (paramOf (b, mfx::ids::lock_g)->getValue() - 0.0f) < 1e-4f
                 && std::abs (paramOf (b, mfx::ids::xy_on)->getValue() - 1.0f) < 1e-4f,
               "bool restore: host mid values (0.20 / 0.33 / 0.79) end at 1 / 0 / 1 after setStateInformation");

        // the audio thread must agree with the snapped values
        juce::AudioBuffer<float> buf (2, 512);
        buf.clear();
        juce::MidiBuffer midi;
        b.processBlock (buf, midi);
        check (std::abs (paramOf (b, mfx::ids::g_on)->getValue() - 1.0f) < 1e-4f,
               "bool restore: the value stays snapped after a processBlock");
    }

    // reverse direction: saved g_on = 0, lock_g = 1
    juce::MemoryBlock offOn;
    {
        mfx::ModFxAudioProcessor a;
        a.prepareToPlay (48000.0, 512);
        paramOf (a, mfx::ids::g_on)->setValueNotifyingHost (0.0f);
        paramOf (a, mfx::ids::lock_g)->setValueNotifyingHost (1.0f);
        a.getStateInformation (offOn);
    }
    {
        mfx::ModFxAudioProcessor b;
        b.prepareToPlay (48000.0, 512);
        paramOf (b, mfx::ids::g_on)->setValueNotifyingHost (0.583f);
        paramOf (b, mfx::ids::lock_g)->setValueNotifyingHost (0.423809f);
        b.setStateInformation (offOn.getData(), (int) offOn.getSize());
        check (std::abs (paramOf (b, mfx::ids::g_on)->getValue() - 0.0f) < 1e-4f
                 && std::abs (paramOf (b, mfx::ids::lock_g)->getValue() - 1.0f) < 1e-4f,
               "bool restore: host mid values (0.58 / 0.42) end at 0 / 1");
    }
}

// ---------------------------------------------------------------------------
// VST host-facing fixes: text round-trip, discrete int params, mono input bus,
// Stretcher above 1.0x, sample-accurate MIDI note-ons, CC 123, audio-thread CC.
// ---------------------------------------------------------------------------
static void testHostFacingFixes()
{
    using namespace mfx;

    // ---- text round-trip: every parameter formats -> parses -> formats -----
    {
        ModFxAudioProcessor proc;
        int bad = 0, total = 0, intParams = 0, intDiscrete = 0;
        juce::String firstBad;
        auto probe = [&] (juce::RangedAudioParameter* p, float v, float tol)
        {
            const auto text = p->getText (v, 0);
            const float back = p->getValueForText (text);
            const auto text2 = p->getText (back, 0);
            if (text2 != text || std::abs (back - v) > tol)
            {
                ++bad;
                if (firstBad.isEmpty())
                    firstBad = p->paramID + " '" + text + "' -> " + juce::String (back, 3) + " ('" + text2 + "')";
            }
        };
        for (auto* raw : proc.getParameters())
        {
            auto* p = dynamic_cast<juce::RangedAudioParameter*> (raw);
            if (p == nullptr)
                continue;
            ++total;
            if (dynamic_cast<juce::AudioParameterInt*> (raw) != nullptr)
            {
                ++intParams;
                if (p->isDiscrete())
                    ++intDiscrete;
            }
            if (p->isBoolean())
            {
                probe (p, 0.0f, 0.01f);
                probe (p, 1.0f, 0.01f);
            }
            else if (p->isDiscrete())
            {
                const int steps = juce::jmax (2, p->getNumSteps());
                for (int i = 0; i < steps; ++i)
                    probe (p, (float) i / (float) (steps - 1), 0.02f);
            }
            else
            {
                for (float v : { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f })
                    probe (p, v, 0.035f);
            }
        }
        check (total == 103, "text round-trip: 103 parameters walked");
        check (bad == 0, "text round-trip: every parameter formats -> parses -> formats identically"
                             + (bad > 0 ? " (" + juce::String (bad) + " bad, first: " + firstBad + ")" : juce::String()));
        check (intParams == 33 && intDiscrete == 33,
               "discrete: all 33 AudioParameterInt report isDiscrete() == true (" + juce::String (intDiscrete) + "/" + juce::String (intParams) + ")");
    }

    // ---- mono input bus accepted, mono source reaches both output channels --
    {
        ModFxAudioProcessor p;
        p.prepareToPlay (48000.0, 512);
        juce::AudioProcessor::BusesLayout mono;
        mono.inputBuses.add (juce::AudioChannelSet::mono());
        mono.outputBuses.add (juce::AudioChannelSet::stereo());
        check (p.checkBusesLayoutSupported (mono), "buses: mono -> stereo layout is supported");
        check (p.setBusesLayout (mono) && p.getTotalNumInputChannels() == 1,
               "buses: setBusesLayout(mono -> stereo) applies");
        p.prepareToPlay (48000.0, 512);
        juce::AudioBuffer<float> buf (2, 512);
        buf.clear();
        auto* L = buf.getWritePointer (0);
        for (int i = 0; i < 512; ++i)
            L[i] = 0.25f * ((i & 1) != 0 ? 1.0f : -1.0f);
        juce::MidiBuffer midi;
        p.processBlock (buf, midi);
        float diff = 0.0f;
        for (int i = 0; i < 512; ++i)
            diff = juce::jmax (diff, std::abs (buf.getSample (0, i) - buf.getSample (1, i)));
        check (diff < 1.0e-6f && buf.getMagnitude (0, 512) > 1.0e-3f,
               "buses: a mono input is copied to both stereo output channels");
    }

    // ---- mono-in/mono-out bus accepted; single-channel buffer processes ------
    {
        ModFxAudioProcessor p;
        p.prepareToPlay (48000.0, 512);
        juce::AudioProcessor::BusesLayout monoMono;
        monoMono.inputBuses.add (juce::AudioChannelSet::mono());
        monoMono.outputBuses.add (juce::AudioChannelSet::mono());
        check (p.checkBusesLayoutSupported (monoMono), "buses: mono -> mono layout is supported");
        check (p.setBusesLayout (monoMono) && p.getTotalNumOutputChannels() == 1, "buses: setBusesLayout(mono -> mono) applies");
        p.prepareToPlay (48000.0, 512);
        juce::AudioBuffer<float> buf (1, 512);
        auto* d = buf.getWritePointer (0);
        for (int i = 0; i < 512; ++i) d[i] = 0.25f * ((i & 1) != 0 ? 1.0f : -1.0f);
        juce::MidiBuffer midi;
        p.processBlock (buf, midi);
        const float mag = buf.getMagnitude (0, 512);
        check (std::isfinite (mag) && mag > 1.0e-3f, "buses: a mono buffer is processed into the single output channel");
    }

    // ---- bypass is transparent: stereo byte-identical, mono duplicated --------
    {
        ModFxAudioProcessor p;
        p.prepareToPlay (48000.0, 512);
        juce::AudioBuffer<float> buf (2, 512);
        auto* l = buf.getWritePointer (0);
        auto* r = buf.getWritePointer (1);
        for (int i = 0; i < 512; ++i) { l[i] = 0.1f * (float) (((i * 37) % 91) - 45) / 45.0f; r[i] = -0.7f * l[i]; }
        juce::AudioBuffer<float> ref (buf);
        juce::MidiBuffer midi;
        p.processBlockBypassed (buf, midi);
        check (std::memcmp (buf.getReadPointer (0), ref.getReadPointer (0), 512 * sizeof (float)) == 0
                 && std::memcmp (buf.getReadPointer (1), ref.getReadPointer (1), 512 * sizeof (float)) == 0,
               "bypass: stereo buffer is passed through byte-identical");
        juce::AudioProcessor::BusesLayout mono;
        mono.inputBuses.add (juce::AudioChannelSet::mono());
        mono.outputBuses.add (juce::AudioChannelSet::stereo());
        p.setBusesLayout (mono);
        p.prepareToPlay (48000.0, 512);
        juce::AudioBuffer<float> mb (2, 256);
        mb.clear();
        auto* ml = mb.getWritePointer (0);
        for (int i = 0; i < 256; ++i) ml[i] = 0.3f * ((i & 1) != 0 ? 1.0f : -1.0f);
        juce::AudioBuffer<float> mref (mb);
        juce::MidiBuffer mm;
        p.processBlockBypassed (mb, mm);
        check (mb.getMagnitude (1, 0, 256) > 0.0f
                 && std::memcmp (mb.getReadPointer (1), mref.getReadPointer (0), 256 * sizeof (float)) == 0,
               "bypass: mono-in -> stereo-out copies the input to both channels (right channel not cleared)");
    }

    // ---- Stretcher 0..1x stays audible ---------------------------------------
    for (float p2n : { 0.25f, 0.5f, 0.75f, 0.95f })
    {
        Runner r; r.prepare (48000.0, 512);
        r.resetToCleanBypass();
        r.setParam (ids::type (1), (float) FxType::Stretcher);
        r.setParam (ids::p1 (1), 0.5f);
        r.setParam (ids::p2 (1), p2n);
        r.setParam (ids::mix (1), 1.0f);
        auto out = r.runNoise (48000 * 3 / 2, 512);
        const double tail = Runner::rms (out, 48000, out.size());
        check (std::isfinite (tail) && tail > 1.0e-3,
               "stretcher: speed " + juce::String (p2n, 2) + "x stays audible for 1.5 s (rms " + juce::String (tail, 4) + ")");
    }

    // ---- MIDI note-ons are sample-position accurate; CC 123 drops the arm ----
    {
        auto fillBlock = [] (juce::AudioBuffer<float>& b, uint32_t seed)
        {
            uint32_t st = seed;
            for (int i = 0; i < b.getNumSamples(); ++i)
            {
                st = st * 1664525u + 1013904223u;
                const float v = 0.35f * (((float) ((st >> 8) & 0xFFFFFFu) / (float) 0x800000u) - 1.0f);
                b.setSample (0, i, v);
                b.setSample (1, i, v);
            }
        };
        auto setup = [] (Runner& r)
        {
            r.prepare (48000.0, 2048);
            r.proc.setFreeBpm (300.0);       // 16th = 2400 samples, 1/32 grid step = 1200
            r.resetToCleanBypass();
            r.setParam (ids::g_on, 1.0f);
            r.setParam (ids::g_mix, 1.0f);
            r.setParam (ids::g_grid, 0.0f);  // 1/32
            r.setParam (ids::g_fire, 1.0f);
            r.setParam (ids::g_mask, 65535.0f);
            r.setParam (ids::g_midionly, 1.0f);
            r.setParam (ids::g_det, 1.0f);
            r.setParam (ids::g_fade, 0.0f);
            r.setParam (ids::g_repeat, 1.0f);
            r.setParam (ids::g_randpos, 0.0f);
            r.setParam (ids::g_reverse, 0.0f);
            r.setParam (ids::fx_on, 0.0f);
            r.proc.prepareToPlay (48000.0, 2048);   // restart the free-run position at 0
        };
        auto diffFirstBlock = [] (const std::vector<float>& a, const std::vector<float>& b)
        {
            float d = 0.0f;
            for (size_t i = 0; i < 2048; ++i)
                d = juce::jmax (d, std::abs (a[i] - b[i]));
            return d;
        };
        auto runTwo = [&fillBlock] (Runner& r, const juce::MidiBuffer& m1, const juce::MidiBuffer& m2,
                          std::vector<float>& out)
        {
            out.resize (4096);
            for (int blk = 0; blk < 2; ++blk)
            {
                juce::AudioBuffer<float> buf (2, 2048);
                fillBlock (buf, blk == 0 ? 1234u : 4321u);
                juce::MidiBuffer mm = blk == 0 ? m1 : m2;
                r.proc.processBlock (buf, mm);
                for (int i = 0; i < 2048; ++i)
                    out[(size_t) (blk * 2048 + i)] = buf.getSample (0, i);
            }
        };

        // a note at sample 1500 of a 2048 block is AFTER the grid boundary at 1200:
        // it must not fire on that boundary (nothing changes in the block)
        {
            Runner a, b; setup (a); setup (b);
            juce::MidiBuffer none1, none2, late1, none2b;
            late1.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 1500);
            std::vector<float> outA, outB;
            runTwo (a, late1, none2, outA);
            runTwo (b, none1, none2b, outB);
            check (diffFirstBlock (outA, outB) == 0.0,
                   "midi timing: a note-on at sample 1500 does not fire the grid step at sample 1200");
        }
        // control: the same note at sample 1000 (before the boundary) DOES fire it
        {
            Runner a, b; setup (a); setup (b);
            juce::MidiBuffer early1, none2, none1, none2b;
            early1.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 1000);
            std::vector<float> outA, outB;
            runTwo (a, early1, none2, outA);
            runTwo (b, none1, none2b, outB);
            check (diffFirstBlock (outA, outB) > 1.0e-4,
                   "midi timing: a note-on at sample 1000 fires the grid step at sample 1200");
        }
        // CC 123 (all notes off) in the next block drops the arm: no glitch fires
        {
            Runner a, b; setup (a); setup (b);
            juce::MidiBuffer note1, cc123, none1, none2;
            note1.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 1500);
            cc123.addEvent (juce::MidiMessage::controllerEvent (1, 123, 0), 0);
            std::vector<float> outA, outB;
            runTwo (a, note1, cc123, outA);
            runTwo (b, none1, none2, outB);
            check (Runner::maxAbsDiff (outA, outB) == 0.0,
                   "midi: CC 123 (all notes off) clears a held note arm, no glitch fires afterwards");
        }
        // note at 100 then CC 123 at 300 in the SAME block: the later all-notes-off wins
        {
            Runner a, b; setup (a); setup (b);
            juce::MidiBuffer both, none2, none1, none2b;
            both.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 100);
            both.addEvent (juce::MidiMessage::controllerEvent (1, 123, 0), 300);
            std::vector<float> outA, outB;
            runTwo (a, both, none2, outA);
            runTwo (b, none1, none2b, outB);
            check (Runner::maxAbsDiff (outA, outB) == 0.0,
                   "midi: note-on at 100 then CC 123 at 300 in one block - all-notes-off wins, nothing fires later");
        }
    }

    // ---- CC applied on the audio thread (offline render, no timer poll) ------
    {
        Runner r; r.prepare (48000.0, 512);
        r.resetToCleanBypass();
        juce::AudioBuffer<float> buf (2, 256);
        buf.clear();
        juce::MidiBuffer mm;
        mm.addEvent (juce::MidiMessage::controllerEvent (1, 1, 100), 0);
        r.proc.processBlock (buf, mm);      // deliberately no pollMidiControl()
        check (std::abs (r.getParam (ids::g_mix) - 100.0f / 127.0f) < 0.002f,
               "midi: CC 1 is applied on the audio thread without the message-thread poll (offline bounce)");
        // the poll must not re-apply a stale CC over a newer knob edit
        r.setParam (ids::g_mix, 0.25f);
        r.proc.pollMidiControl();
        check (std::abs (r.getParam (ids::g_mix) - 0.25f) < 0.002f,
               "midi: a later knob edit is not overwritten by the message-thread CC poll");
    }

    // ---- out_gain text parser ("-3.0 dB") --------------------------------------
    {
        ModFxAudioProcessor proc;
        auto* og = proc.state().getParameter (mfx::ids::out_gain);
        check (og != nullptr && std::abs (og->getValueForText ("-3.0 dB") - og->convertTo0to1 (-3.0f)) < 1.0e-3f
                 && std::abs (og->getValueForText ("6 dB") - og->convertTo0to1 (6.0f)) < 1.0e-3f,
               "text: out_gain parses typed values with a dB suffix");
    }

    // ---- clip LED source: pre-guard peak passes the threshold ----------------
    {
        Runner r; r.prepare (48000.0, 512);
        r.resetToCleanBypass();
        r.setParam (ids::out_gain, 12.0f);
        r.setParam (ids::out_lim, 1.0f);
        r.runNoise (4800, 512, 0.9f);
        const float pre = r.proc.takeOutPrePeak();
        const float post = r.proc.takeOutPeakL();
        check (pre > 0.999f && post <= 0.9662f && post > 0.9f,
               "clip LED: pre-guard peak reaches the clip threshold while the guarded output stays capped ("
                   + juce::String (pre, 3) + " -> " + juce::String (post, 3) + ")");
    }
}

} // namespace


// ---------------------------------------------------------------------------
// Pass-3 batch: fx_on fade, BackSpin reach, clip-guard-off NaN, program match,
// malformed state value
// ---------------------------------------------------------------------------
static void testDspBatch3()
{
    using namespace mfx;

    // ---- A2: fx_on off fades wet -> dry over ~5 ms (no click, tail rings out) --
    {
        Runner r; r.prepare (48000.0, 512); r.resetToCleanBypass();
        r.setParam (mfx::ids::type (1), 7.0f);        // Delay
        r.setParam (mfx::ids::p1 (1), 0.35f);         // ~35 ms
        r.setParam (mfx::ids::p2 (1), 0.8f);          // feedback
        r.setParam (mfx::ids::mix (1), 1.0f);

        std::vector<float> out;
        long pos = 0;
        auto run = [&] (int n, float fxOn)
        {
            r.setParam (mfx::ids::fx_on, fxOn);
            juce::AudioBuffer<float> buf (2, n);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < n; ++i)
                    buf.setSample (ch, i, 0.3f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 220.0 * (double) (pos + i) / 48000.0));
            juce::MidiBuffer mm;
            r.proc.processBlock (buf, mm);
            for (int i = 0; i < n; ++i) out.push_back (buf.getSample (0, i));
            pos += n;
        };
        for (int k = 0; k < 40; ++k) run (512, 1.0f);   // ~0.43 s wet delay
        const size_t t = out.size();
        run (512, 0.0f);                                 // switch fx_on off
        float maxStep = 0.0f;
        for (size_t i = t - 2; i < t + 3; ++i)
            maxStep = juce::jmax (maxStep, std::abs (out[i] - out[i - 1]));
        check (maxStep < 0.03f, "fx_on off: wet->dry fades instead of snapping (max step at the toggle "
                                 + juce::String (maxStep, 4) + ")");

        for (int k = 0; k < 20; ++k) run (512, 0.0f);   // let the fade finish
        float maxDryErr = 0.0f;
        for (size_t i = out.size() - 2048; i < out.size(); ++i)
        {
            const float dry = 0.3f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 220.0 * (double) i / 48000.0);
            maxDryErr = juce::jmax (maxDryErr, std::abs (out[i] - dry));
        }
        check (maxDryErr < 1.0e-3f, "fx_on off: after the fade the slot is fully dry (err "
                                     + juce::String (maxDryErr, 6) + ")");
    }

    // ---- A5: BackSpin at 5 s / full depth reaches into the capture, not pinned
    //          to the 2.4 s echo --------------------------------------------------
    {
        Runner r; r.prepare (48000.0, 512); r.resetToCleanBypass();
        r.setParam (mfx::ids::type (1), 13.0f);       // BackSpin
        r.setParam (mfx::ids::p1 (1), 1.0f);          // 5 s
        r.setParam (mfx::ids::p2 (1), 1.0f);          // full depth
        r.setParam (mfx::ids::mix (1), 1.0f);
        const int total = 48000 * 4;
        auto out = r.runNoise (total, 512, 0.35f, 99u);
        // regenerate the same input (LCG, see Runner::runNoise)
        std::vector<float> in ((size_t) total, 0.0f);
        {
            uint32_t st = 99u;
            for (int i = 0; i < total; ++i)
            {
                st = st * 1664525u + 1013904223u;
                in[(size_t) i] = 0.35f * (((float) ((st >> 8) & 0xFFFFFFu) / (float) 0x800000u) - 1.0f);
            }
        }
        // with the old excursion the read head hit the oldest sample at ~0.7 s and
        // then tracked a fixed 2.4 s echo; at 3.0-3.5 s out[i] == in[i - 2.4 s]
        double echoDiff = 0.0;
        for (int i = 48000 * 3; i < 48000 * 3 + 24000; ++i)
            echoDiff = juce::jmax (echoDiff, (double) std::abs (out[(size_t) i] - in[(size_t) (i - (int) (48000 * 2.4))]));
        check (Runner::rms (out, 48000 * 3, 48000 * 3 + 24000) > 0.05, "backspin: still audible at 3 s");
        check (echoDiff > 0.05, "backspin: the reel is still spinning at 3 s (not pinned to the 2.4 s echo, diff "
                                 + juce::String (echoDiff, 4) + ")");
    }

    // ---- A10: out_lim off still zeroes non-finite input -----------------------
    {
        Runner r; r.prepare (48000.0, 512); r.resetToCleanBypass();
        r.setParam (mfx::ids::out_lim, 0.0f);
        juce::AudioBuffer<float> buf (2, 512);
        buf.clear();
        buf.setSample (0, 100, std::numeric_limits<float>::quiet_NaN());
        buf.setSample (1, 200, std::numeric_limits<float>::infinity());
        juce::MidiBuffer mm;
        r.proc.processBlock (buf, mm);
        bool ok = true;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < 512; ++i)
                ok = ok && std::isfinite (buf.getSample (ch, i));
        check (ok, "out_lim off: non-finite samples are zeroed, nothing non-finite reaches the output");
    }

    // ---- A13: a host state load reports the matching factory preset index ------
    {
        ModFxAudioProcessor p;
        p.prepareToPlay (48000.0, 512);
        p.setCurrentProgram (12);
        check (p.getCurrentProgram() == 12, "program: setCurrentProgram(12) reports 12");
        juce::MemoryBlock st;
        p.getStateInformation (st);
        ModFxAudioProcessor q;
        q.prepareToPlay (48000.0, 512);
        q.setStateInformation (st.getData(), (int) st.getSize());
        check (q.getCurrentProgram() == 12, "program: a host state load restores the matching preset index (got "
                                              + juce::String (q.getCurrentProgram()) + ")");

        // a modified sound matches no factory preset, and the report must not lie
        if (auto* g = q.state().getParameter (mfx::ids::g_mix))
            g->setValueNotifyingHost (0.123f);
        juce::MemoryBlock st2;
        q.getStateInformation (st2);
        ModFxAudioProcessor s;
        s.prepareToPlay (48000.0, 512);
        s.setStateInformation (st2.getData(), (int) st2.getSize());
        check (s.matchFactoryPreset() == -1, "program: a modified sound matches no factory preset");
    }

    // ---- A15: a malformed state value falls back to the default -----------------
    {
        ModFxAudioProcessor p;
        p.prepareToPlay (48000.0, 512);
        p.setCurrentProgram (5);
        juce::MemoryBlock st;
        p.getStateInformation (st);
        std::unique_ptr<juce::XmlElement> xml (juce::AudioProcessor::getXmlFromBinary (st.getData(), (int) st.getSize()));
        bool found = false;
        if (xml != nullptr)
            for (auto* c : xml->getChildWithTagNameIterator ("PARAM"))
                if (c->getStringAttribute ("id") == mfx::ids::g_mix)
                {
                    c->setAttribute ("value", "garbage");
                    found = true;
                }
        check (xml != nullptr && found, "malformed: state xml has a g_mix PARAM child to corrupt");
        if (xml != nullptr && found)
        {
            juce::MemoryBlock bad;
            juce::AudioProcessor::copyXmlToBinary (*xml, bad);
            ModFxAudioProcessor q;
            q.prepareToPlay (48000.0, 512);
            q.setStateInformation (bad.getData(), (int) bad.getSize());
            auto* gp = q.state().getParameter (mfx::ids::g_mix);
            auto* raw = q.state().getRawParameterValue (mfx::ids::g_mix);
            const float def = gp != nullptr ? gp->convertFrom0to1 (gp->getDefaultValue()) : -1.0f;
            check (raw != nullptr && gp != nullptr && std::abs (raw->load() - def) < 0.01f,
                   "malformed: a garbage value falls back to the parameter default (got "
                       + juce::String (raw != nullptr ? raw->load() : -1.0f, 3) + ")");
        }
    }
}

// ---------------------------------------------------------------------------
// Pass-4 test gaps: host contract, bit-exact null (incl 88.2/192 kHz), oversize
// block split, re-prepare continuity, all-parameter / per-effect extremum sweeps,
// fxParamText -> parseFxNorm round trip
// ---------------------------------------------------------------------------
static void testHostContract4()
{
    using namespace mfx;

    // ---- host contract values -------------------------------------------------
    {
        ModFxAudioProcessor p;
        p.prepareToPlay (48000.0, 512);
        check (p.getLatencySamples() == 0, "contract: zero latency");
        check (p.getBypassParameter() == nullptr, "contract: host bypass uses processBlockBypassed (no bypass parameter)");
        check (p.acceptsMidi() && ! p.producesMidi() && ! p.isMidiEffect(), "contract: MIDI in, no MIDI out, not a MIDI effect");
        check (p.getTailLengthSeconds() >= 20.0, "contract: tail length covers the worst-case delay ring (>= 20 s)");
        check (p.getNumPrograms() == p.getNumPresets() + 1 && p.getNumPresets() >= 50, "contract: programs = factory presets + Custom");
        check (p.hasEditor(), "contract: has an editor");
    }

    // ---- bit-exact null in clean bypass across rates incl. 88.2 / 192 kHz -----
    {
        const double rates[] = { 44100.0, 48000.0, 88200.0, 96000.0, 192000.0 };
        const int blocks[] = { 32, 512 };
        bool allExact = true, allFinite = true;
        for (double rate : rates)
            for (int block : blocks)
            {
                Runner r; r.prepare (rate, block); r.resetToCleanBypass();
                const int N = block * 20;
                auto out = r.runNoise (N, block, 0.35f, 4242u);
                std::vector<float> in ((size_t) N);
                uint32_t st = 4242u;
                for (int i = 0; i < N; ++i)
                {
                    st = st * 1664525u + 1013904223u;
                    in[(size_t) i] = 0.35f * (((float) ((st >> 8) & 0xFFFFFFu) / (float) 0x800000u) - 1.0f);
                }
                if (Runner::maxAbsDiff (in, out) != 0.0)
                    allExact = false;
                if (! Runner::allFiniteBounded (out, 2.0f))
                    allFinite = false;
            }
        check (allExact, "null test: clean bypass is bit-exact (0.0 diff) at 44.1/48/88.2/96/192 kHz");
        check (allFinite, "null test: output finite at 88.2 / 192 kHz");
    }

    // ---- oversize block: prepare(256) then a 1024 block = four 256 slices -----
    {
        const int N = 1024;
        Runner ref; ref.prepare (48000.0, 256); ref.resetToCleanBypass();
        ref.setParam (ids::type (1), 7.0f); ref.setParam (ids::p1 (1), 0.35f);
        ref.setParam (ids::p2 (1), 0.8f);   ref.setParam (ids::mix (1), 1.0f);
        auto refOut = ref.runNoise (N, 256, 0.35f, 77u);

        Runner big; big.prepare (48000.0, 256); big.resetToCleanBypass();
        big.setParam (ids::type (1), 7.0f); big.setParam (ids::p1 (1), 0.35f);
        big.setParam (ids::p2 (1), 0.8f);   big.setParam (ids::mix (1), 1.0f);
        auto bigOut = big.runNoise (N, 1024, 0.35f, 77u);

        const double d = Runner::maxAbsDiff (refOut, bigOut);
        check (Runner::allFiniteBounded (bigOut, 8.0f), "oversize block: 1024 samples after prepare(256) is finite");
        check (d == 0.0, "oversize block: a 1024-sample block equals four 256-sample slices bit-exactly (diff " + juce::String (d, 8) + ")");
    }

    // ---- re-prepare continuity ------------------------------------------------
    {
        Runner r; r.prepare (48000.0, 512); r.resetToCleanBypass();
        r.setParam (ids::type (1), 8.0f);   // Reverb
        r.setParam (ids::mix (1), 1.0f);
        auto a = r.runNoise (24000, 512, 0.35f, 5u);
        r.prepare (96000.0, 512);
        auto b = r.runNoise (24000, 512, 0.35f, 5u);
        r.prepare (48000.0, 128);
        auto c = r.runNoise (24000, 128, 0.35f, 5u);
        check (Runner::allFiniteBounded (a, 8.0f) && Runner::allFiniteBounded (b, 8.0f) && Runner::allFiniteBounded (c, 8.0f),
               "re-prepare: 48k -> 96k -> 48k(128) stays finite with an active reverb");

        r.resetToCleanBypass();
        r.setParam (ids::type (1), 0.0f);
        r.runNoise (4096, 128, 0.35f, 8u);   // type changes fade out over ~4 ms before the slot idles
        const int N = 4096;
        auto d = r.runNoise (N, 128, 0.35f, 9u);
        std::vector<float> in ((size_t) N);
        uint32_t st = 9u;
        for (int i = 0; i < N; ++i)
        {
            st = st * 1664525u + 1013904223u;
            in[(size_t) i] = 0.35f * (((float) ((st >> 8) & 0xFFFFFFu) / (float) 0x800000u) - 1.0f);
        }
        check (Runner::maxAbsDiff (in, d) == 0.0, "re-prepare: clean bypass is bit-exact again after re-preparing");
    }

    // ---- all-parameter min/mid/max finite sweep ------------------------------
    {
        Runner r; r.prepare (48000.0, 256);
        int bad = 0, runs = 0;
        juce::String firstBad;
        for (auto* raw : r.proc.getParameters())
            if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (raw))
                for (float v : { 0.0f, 0.5f, 1.0f })
                {
                    r.resetToCleanBypass();
                    r.setParam (ids::type (1), 7.0f);       // Delay
                    r.setParam (ids::type (2), 8.0f);       // Reverb
                    rp->setValueNotifyingHost (v);
                    auto out = r.runNoise (2048, 256, 0.35f, 123u);
                    ++runs;
                    if (! Runner::allFiniteBounded (out, 32.0f))
                    {
                        ++bad;
                        if (firstBad.isEmpty())
                            firstBad = rp->paramID + " @ " + juce::String (v, 2);
                    }
                }
        check (bad == 0, "param sweep: every parameter at min/mid/max stays finite bounded ("
                           + juce::String (runs) + " runs, " + juce::String (bad) + " bad"
                           + (firstBad.isEmpty() ? juce::String() : ", first " + firstBad) + ")");
    }

    // ---- per-FX-type extreme parameter sweep ---------------------------------
    {
        Runner r; r.prepare (48000.0, 512);
        int bad = 0, runs = 0;
        juce::String firstBad;
        for (int t = 1; t < kNumFxTypes; ++t)
            for (float pv : { 0.0f, 0.5f, 1.0f })
                for (float mv : { 0.0f, 0.5f, 1.0f })
                {
                    r.resetToCleanBypass();
                    r.setParam (ids::type (1), (float) t);
                    r.setParam (ids::p1 (1), pv);
                    r.setParam (ids::p2 (1), pv);
                    r.setParam (ids::mix (1), mv);
                    auto out = r.runNoise (8192, 512, 0.35f, 321u);
                    ++runs;
                    if (! Runner::allFiniteBounded (out, 32.0f))
                    {
                        ++bad;
                        if (firstBad.isEmpty())
                            firstBad = "type " + juce::String (t) + " p=" + juce::String (pv, 1) + " mix=" + juce::String (mv, 1);
                    }
                }
        check (bad == 0, "fx sweep: every effect type at p1/p2/mix extremes stays finite ("
                           + juce::String (runs) + " runs, " + juce::String (bad) + " bad"
                           + (firstBad.isEmpty() ? juce::String() : ", first " + firstBad) + ")");
    }

    // ---- parseFxNorm <-> fxParamText round trip ------------------------------
    {
        int bad = 0, runs = 0;
        juce::String firstBad;
        // Compare the mapped physical value, not the raw normalised number: coarse
        // readouts (Bitcrush hold in integer samples, percent readouts) round the
        // text, and what must survive the round trip is the value the DSP uses.
        auto phys = [] (int t, int which, float v) { return which == 1 ? fxP1 (t, v) : fxP2 (t, v); };
        for (int t = 1; t < kNumFxTypes; ++t)
            for (int which = 1; which <= 2; ++which)
                for (float v : { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f })
                {
                    const juce::String txt = fxParamText (t, which, v);
                    float n = -1.0f;
                    const bool ok = parseFxNorm (t, which, txt, n);
                    ++runs;
                    const float p0 = phys (t, which, v), p1 = phys (t, which, n);
                    bool good = ok && std::abs (p1 - p0) <= 0.06f * juce::jmax (std::abs (p0), std::abs (p1)) + 1e-3f;
                    if ((FxType) t == FxType::Reverser && which == 2)   // LOOP / PING-PONG text is two-state
                        good = ok && n == (v <= 0.5f ? 0.0f : 1.0f);
                    if (! good)
                    {
                        ++bad;
                        if (firstBad.isEmpty())
                            firstBad = juce::String (fxMeta (t).name) + ((which == 1) ? " P1 " : " P2 ") + "\"" + txt + "\" -> "
                                       + juce::String (n, 3) + " (want " + juce::String (v, 2) + ")";
                    }
                }
        check (bad == 0, "fx text round trip: fxParamText -> parseFxNorm returns the original value ("
                           + juce::String (runs) + " cases, " + juce::String (bad) + " bad"
                           + (firstBad.isEmpty() ? juce::String() : ", first: " + firstBad) + ")");
    }
}

// ---------------------------------------------------------------------------
// Preset browser search (the factory presets' search tags were carried since
// 1.0 with no way to search them)
// ---------------------------------------------------------------------------
static void testPresetSearch4()
{
    using namespace mfx;
    ModFxAudioProcessor p;
    const int n = p.getNumPresets();
    auto m = [&p] (int i, const juce::String& q)
    {
        return presetSearchMatches (p.getPresetName (i), p.getPresetCategory (i),
                                    p.getPresetTags (i), p.getPresetBlurb (i), q);
    };
    auto count = [&] (const juce::String& q)
    {
        int c = 0;
        for (int i = 0; i < n; ++i)
            if (m (i, q))
                ++c;
        return c;
    };

    check (count ("") == n && count ("   ") == n, "preset search: an empty query matches every factory preset");

    int tapeIdx = -1;
    for (int i = 0; i < n; ++i)
        if (p.getPresetName (i) == "Tape Stop Stutter")
            tapeIdx = i;
    check (tapeIdx >= 0 && m (tapeIdx, "tape") && m (tapeIdx, "TAPE") && count ("tape") == count ("TAPE"),
           "preset search: matches by name, case-insensitively ('tape' finds Tape Stop Stutter)");

    const int loFi = count ("lo-fi");
    bool loFiOk = loFi > 0;
    for (int i = 0; i < n; ++i)
        if (m (i, "lo-fi"))
            loFiOk = loFiOk && (p.getPresetCategory (i) + " " + p.getPresetName (i) + " " + p.getPresetTags (i) + " " + p.getPresetBlurb (i))
                                   .toLowerCase().contains ("lo-fi");
    check (loFiOk, "preset search: category word 'lo-fi' matches only presets that mention it (" + juce::String (loFi) + ")");

    const int both = count ("delay reverb");
    bool bothOk = both > 0;
    for (int i = 0; i < n; ++i)
        if (m (i, "delay reverb"))
        {
            const auto hay = (p.getPresetName (i) + " " + p.getPresetCategory (i) + " " + p.getPresetTags (i) + " " + p.getPresetBlurb (i)).toLowerCase();
            bothOk = bothOk && hay.contains ("delay") && hay.contains ("reverb");
        }
    check (bothOk, "preset search: several words must all match ('delay reverb' -> " + juce::String (both) + ")");
    check (count ("  delay   reverb ") == both, "preset search: extra whitespace in the query is ignored");
    check (count ("zzzz") == 0, "preset search: a word no preset mentions matches nothing");

    // every preset answers to its own first tag (tags are searchable)
    bool tagsOk = true;
    for (int i = 0; i < n; ++i)
    {
        const juce::String tags = p.getPresetTags (i);
        tagsOk = tagsOk && tags.isNotEmpty();
        auto first = tags.upToFirstOccurrenceOf (",", false, false).trim();
        if (first.isEmpty() || ! m (i, first))
            tagsOk = false;
    }
    check (tagsOk, "preset search: every preset is found by its own first search tag");
    check (p.getPresetTags (-1).isEmpty() && p.getPresetTags (n).isEmpty(), "preset search: getPresetTags is bounds-safe");
}

// ---------------------------------------------------------------------------
// Regressions for the pass-7 audit fixes (capture lookback, g_on cut, MIDI-only
// trigger, A/B undo, preset keep-list, user preset names, parsers, CC map).
// ---------------------------------------------------------------------------
static void testPass8()
{
    using namespace mfx;

    // ---- "Custom" pseudo-program -------------------------------------------
    {
        Runner r; r.prepare (48000.0, 512);
        check (r.proc.getCurrentProgram() == r.proc.currentPreset() || r.proc.getCurrentProgram() == 0,
               "programs: the default sound reports its preset");
        r.setParam (ids::g_mix, 0.42f);
        check (r.proc.getCurrentProgram() == r.proc.getNumPresets()
                   && r.proc.getProgramName (r.proc.getCurrentProgram()) == "Custom",
               "programs: an edited sound reports Custom, not its base preset");
        juce::MemoryBlock blob;
        r.proc.getStateInformation (blob);
        Runner q; q.prepare (48000.0, 512);
        q.proc.setStateInformation (blob.getData(), (int) blob.getSize());
        check (std::abs (q.getParam (ids::g_mix) - 0.42f) < 0.01f && q.proc.getCurrentProgram() == q.proc.getNumPresets(),
               "programs: a restored custom sound reports Custom, not Init Patch");
        q.proc.setCurrentProgram (q.proc.getNumPresets());     // host re-sends "Custom": must not load
        check (std::abs (q.getParam (ids::g_mix) - 0.42f) < 0.001f, "programs: setCurrentProgram(Custom) is a no-op");
        r.proc.setCurrentProgram (2);
        check (r.proc.getCurrentProgram() == 2 && r.proc.currentPreset() == 2, "programs: a real program still loads");
        // the two length-range params respond to the menu's normalised steps
        auto* gm = r.proc.state().getParameter (ids::g_maxlen);
        gm->setValueNotifyingHost ((8.0f - 1.0f) / 15.0f);
        check (std::abs (r.getParam (ids::g_maxlen) - 0.4667f) < 0.01f, "glitch length range: max 1/2 bar maps to 8 sixteenths");
    }

    // ---- program changes in consecutive blocks are queued, not dropped ------
    {
        Runner r; r.prepare (48000.0, 512);
        juce::AudioBuffer<float> buf (2, 512);
        buf.clear();
        {
            juce::MidiBuffer mm; mm.addEvent (juce::MidiMessage::programChange (1, 2), 0);
            r.proc.processBlock (buf, mm);
        }
        {
            juce::MidiBuffer mm; mm.addEvent (juce::MidiMessage::programChange (1, 3), 0);
            r.proc.processBlock (buf, mm);
        }
        r.proc.pollMidiControl();
        check (r.proc.currentPreset() == 3, "midi: program changes in consecutive blocks both apply, in order");

        // a longer burst: six PCs, one per block, all queued and applied in order
        Runner r2; r2.prepare (48000.0, 512);
        juce::AudioBuffer<float> b2 (2, 512);
        b2.clear();
        for (int k = 0; k < 6; ++k)
        {
            juce::MidiBuffer mm; mm.addEvent (juce::MidiMessage::programChange (1, 5 + k), 0);
            r2.proc.processBlock (b2, mm);
        }
        r2.proc.pollMidiControl();
        check (r2.proc.currentPreset() == 10, "midi: a burst of six program changes across six blocks ends on the last");
        int undone = 0;
        while (r2.proc.undo()) ++undone;
        check (undone >= 6, "midi: each queued program change was its own undo step (" + juce::String (undone) + ")");
    }

    // ---- swing helpers --------------------------------------------------------
    {
        check (std::abs (swungPos16 (1.0, 0.5) - 1.5) < 1e-9 && std::abs (swungPos16 (2.0, 0.5) - 2.0) < 1e-9,
               "swing: odd 16th lands late, the pair still spans 2 sixteenths");
        check (std::abs (invSwungPos16 (swungPos16 (3.3, 0.4), 0.4) - 3.3) < 1e-9, "swing: inverse is consistent");
        // glitch engine with hard swing and full-length repeats stays finite + audible
        Runner r; r.prepare (48000.0, 512);
        r.resetToCleanBypass();
        r.setParam (ids::g_on, 1.0f); r.setParam (ids::g_mix, 1.0f); r.setParam (ids::g_fire, 1.0f);
        r.setParam (ids::g_repeat, 1.0f); r.setParam (ids::g_repeatlen, 0.5f);
        r.setParam (ids::g_grid, 0.0f); r.setParam (ids::g_mask, 65535.0f); r.setParam (ids::swing, 1.0f);
        const auto out = r.runNoise (48000, 512);
        check (Runner::allFiniteBounded (out, 2.0f) && Runner::rms (out, 24000, 48000) > 0.02,
               "swing: hard-swung glitch events stay bounded and audible");
    }

    // ---- one-shot knobs are live + long gates do not read overwritten audio ---
    {
        Runner r; r.prepare (48000.0, 512);
        r.resetToCleanBypass();
        // slot 1 = Reverser, gate open for the whole run (mask 0xFFFF), 2.5 s > capture
        r.setParam (ids::type (1), (float) (int) FxType::Reverser);
        r.setParam (ids::mix (1), 1.0f);
        r.setParam (ids::p1 (1), 0.3f); r.setParam (ids::p2 (1), 0.0f);   // LOOP
        r.setParam (ids::fx_on, 1.0f);
        juce::AudioBuffer<float> buf (2, 512);
        r.proc.prepareToPlay (48000.0, 512);            // re-prepare: gate mask default is off
        r.setParam (ids::type (1), (float) (int) FxType::Reverser);
        r.setParam (ids::mix (1), 1.0f); r.setParam (ids::p1 (1), 0.3f); r.setParam (ids::p2 (1), 0.0f);
        r.setParam (ids::fx_on, 1.0f);
        // open slot-1 gates on all 4 bars
        for (int b = 0; b < kMaxBars; ++b) r.setParam (ids::mask (1, b), 65535.0f);
        r.setParam (ids::seq_bars, 4.0f);
        uint32_t st = 7u;
        auto fill = [&]
        {
            auto* d = buf.getWritePointer (0);
            for (int i = 0; i < 512; ++i)
            {
                st = st * 1664525u + 1013904223u;
                d[i] = 0.3f * (((float) ((st >> 8) & 0xFFFFFFu) / (float) 0x800000u) - 1.0f);
            }
            buf.copyFrom (1, 0, buf, 0, 0, 512);
        };
        // run 3 s; the re-anchor keeps the output finite and non-silent past the 2.4 s capture
        double rmsTail = 0.0;
        for (int b = 0; b < 280; ++b)
        {
            fill();
            juce::MidiBuffer mm;
            r.proc.processBlock (buf, mm);
            if (b >= 200)
                for (int i = 0; i < 512; ++i)
                    rmsTail += (double) buf.getSample (0, i) * buf.getSample (0, i);
        }
        check (std::isfinite (rmsTail) && std::sqrt (rmsTail / (80.0 * 512.0)) > 0.01,
               "one-shot: a gate held past the capture length keeps playing valid audio (re-anchored)");
    }
}

static void testAuditFixes7()
{
    using namespace mfx;

    // ---- glitch lookback is clamped to captured history --------------------
    {
        Runner r; r.prepare (48000.0, 512);
        r.resetToCleanBypass();
        r.setParam (ids::g_on, 1.0f); r.setParam (ids::g_mix, 1.0f); r.setParam (ids::g_fire, 1.0f);
        r.setParam (ids::g_repeat, 1.0f); r.setParam (ids::g_repeatlen, 0.0f);
        r.setParam (ids::g_reverse, 0.0f); r.setParam (ids::g_randpos, 0.0f);
        r.setParam (ids::g_grid, 0.0f); r.setParam (ids::g_mask, 65535.0f); r.setParam (ids::g_fade, 0.0f);
        const auto out = r.runNoise (4800, 512);
        const double rms0 = Runner::rms (out, 0, 2400);
        check (rms0 > 0.05, "glitch: repeat slice at t=0 plays captured audio, not zero-filled ring (rms "
                            + juce::String (rms0, 3) + ")");
    }

    // ---- GLITCH OFF cuts a running event short ------------------------------
    {
        Runner r; r.prepare (48000.0, 512);
        r.resetToCleanBypass();
        r.setParam (ids::g_on, 1.0f); r.setParam (ids::g_mix, 1.0f); r.setParam (ids::g_fire, 1.0f);
        r.setParam (ids::g_repeat, 1.0f); r.setParam (ids::g_repeatlen, 1.0f);   // 1-bar event
        r.setParam (ids::g_grid, 0.0f); r.setParam (ids::g_mask, 65535.0f); r.setParam (ids::g_fade, 0.0f);
        const auto on = r.runNoise (9600, 512);
        check (Runner::rms (on, 4800, 9600) > 0.02, "glitch: 1-bar event is running before GLITCH OFF");
        r.setParam (ids::g_on, 0.0f);
        const auto off = r.runNoise (4800, 512);
        Runner d; d.prepare (48000.0, 512);
        d.resetToCleanBypass();
        const auto dry = d.runNoise (4800, 512);
        const double tailDiff = Runner::maxAbsDiff (std::vector<float> (off.begin() + 2400, off.end()),
                                                    std::vector<float> (dry.begin() + 2400, dry.end()));
        check (tailDiff < 1e-4, "glitch: GLITCH OFF fades an in-flight event out within ~50 ms (diff "
                                + juce::String (tailDiff, 5) + ")");
    }

    // ---- MIDI trigger only: a note always fires, g_fire = 0 included --------
    {
        Runner r; r.prepare (48000.0, 512);
        r.resetToCleanBypass();
        r.setParam (ids::g_on, 1.0f); r.setParam (ids::g_mix, 1.0f); r.setParam (ids::g_fire, 0.0f);
        r.setParam (ids::g_midionly, 1.0f); r.setParam (ids::g_repeat, 1.0f); r.setParam (ids::g_repeatlen, 0.0f);
        r.setParam (ids::g_grid, 0.0f); r.setParam (ids::g_mask, 65535.0f);
        r.runNoise (9600, 512);                       // capture history, no trigger (midiOnly, no note)
        // the armed note fires at the next grid crossing: keep feeding a steady 0.2
        // for 16 blocks (8192 samples > one 1/16 at 120 BPM) and look for wet output
        juce::AudioBuffer<float> buf (2, 512);
        juce::MidiBuffer mb;
        mb.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
        double s = 0.0;
        int cnt = 0;
        for (int b = 0; b < 16; ++b)
        {
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < 512; ++i)
                    buf.setSample (ch, i, 0.2f);
            r.proc.processBlock (buf, mb);
            mb.clear();
            for (int i = 0; i < 512; ++i)
            {
                const double d = (double) buf.getSample (0, i) - 0.2;
                s += d * d;
                ++cnt;
            }
        }
        check (std::sqrt (s / (double) cnt) > 0.01, "glitch: MIDI trigger only fires a note even with g_fire = 0");
    }

    // ---- A/B switch undo keeps the other slot -------------------------------
    {
        Runner r; r.prepare (48000.0, 512);
        r.setParam (ids::g_mix, 0.2f);
        r.proc.copyToOtherABSlot();                   // B = 0.2
        r.setParam (ids::g_mix, 0.8f);
        r.proc.toggleAB();                            // live = B (0.2); A stored (0.8)
        check (std::abs (r.getParam (ids::g_mix) - 0.2f) < 0.01f, "A/B: toggle loads the other slot");
        r.proc.undo();
        check (std::abs (r.getParam (ids::g_mix) - 0.8f) < 0.01f, "A/B: undo restores the sound");
        r.proc.toggleAB();
        check (std::abs (r.getParam (ids::g_mix) - 0.2f) < 0.01f, "A/B: the stored slot survives undoing a switch");
    }

    // ---- preset keep-list; Init resets everything ---------------------------
    {
        Runner r; r.prepare (48000.0, 512);
        r.setParam (ids::lock_g, 1.0f); r.setParam (ids::r_auto, 2.0f); r.setParam (ids::r_depth, 0.9f);
        r.setParam (ids::out_lim, 0.0f); r.setParam (ids::scn_midi, 1.0f); r.setParam (ids::scene_base, 36.0f);
        r.proc.loadFactoryPreset (5);
        check (r.getParam (ids::lock_g) > 0.5f && std::abs (r.getParam (ids::r_auto) - 2.0f) < 0.01f
               && std::abs (r.getParam (ids::r_depth) - 0.9f) < 0.02f && r.getParam (ids::out_lim) < 0.5f
               && r.getParam (ids::scn_midi) > 0.5f && std::abs (r.getParam (ids::scene_base) - 36.0f) < 0.01f,
               "preset load keeps locks, AUTO rate/DEPTH, clip guard and MIDI scene config");

        // Init Patch keeps global MIDI configuration / locks / scene base too (selecting
        // Init as a host program used to switch MIDI CC control and scene recall OFF and
        // clear the locks) and resets the sound parameters to their defaults.
        Runner fresh2; fresh2.prepare (48000.0, 512);
        r.setParam (ids::midiNote (1), 40.0f);
        r.setParam (ids::type (1), 6.0f);
        r.proc.loadFactoryPreset (0);
        check (r.getParam (ids::cc_on) > 0.5f && std::abs (r.getParam (ids::midiNote (1)) - 40.0f) < 0.01f
               && r.getParam (ids::lock_g) > 0.5f && std::abs (r.getParam (ids::scene_base) - 36.0f) < 0.01f,
               "Init Patch keeps global MIDI config, locks and scene base");
        check (std::abs (r.getParam (ids::type (1)) - fresh2.getParam (ids::type (1))) < 0.01f,
               "Init Patch resets the sound parameters to their defaults");
    }

    // ---- user preset names the file dialog can create -----------------------
    {
        auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                       .getChildFile ("mfx-up7-" + juce::String::toHexString (juce::Time::currentTimeMillis()));
        dir.createDirectory();
        ModFxAudioProcessor p;
        p.loadFactoryPreset (3);
        const auto f = dir.getChildFile ("Pad #3, v2.1.mfxp");
        check (p.savePresetToFile (f), "user preset: saved with #, comma and dots in the name");
        check (p.getUserPresetNames (dir).contains ("Pad #3, v2.1"), "user preset: listed under its exact stem");
        ModFxAudioProcessor q;
        check (q.loadUserPreset ("Pad #3, v2.1", dir), "user preset: loads by its listed name");
        check (std::abs (q.raw (ids::g_mix) - p.raw (ids::g_mix)) < 0.01f, "user preset: loaded the saved sound");
        dir.deleteRecursively();
    }

    // ---- text / parse fixes --------------------------------------------------
    {
        float n = -1.0f;
        check (parseFxNorm ((int) FxType::Reverser, 2, "LOOP", n) && n == 0.0f, "Reverser P2 'LOOP' parses to 0");
        ModFxAudioProcessor p;
        auto* gl = p.state().getParameter (ids::glProb (0));
        check (gl != nullptr && std::abs (gl->convertFrom0to1 (gl->getValueForText ("50%")) - 0.5f) < 0.01f
               && std::abs (gl->convertFrom0to1 (gl->getValueForText ("0.25")) - 0.25f) < 0.01f,
               "gl_p: '50%' and '0.25' both parse to the expected probability");
        check (std::abs (p.raw (ids::g_maxlen) - 1.0f) < 0.001f, "default Max Glitch Length reaches 1 bar (16 sixteenths)");
        auto* t1 = p.state().getParameter (ids::type (1));
        t1->setValueNotifyingHost (t1->convertTo0to1 ((float) (int) FxType::Delay));
        auto* p1 = p.state().getParameter (ids::p1 (1));
        check (p1->getText (p1->getValue(), 0).contains ("ms"), "slot P1 host text uses the effect unit (Delay -> ms)");
    }

    // ---- a learned CC replaces the default CC --------------------------------
    {
        Runner r; r.prepare (48000.0, 512);
        r.resetToCleanBypass();
        r.proc.restoreMidiMap ("7=g_mix");
        r.setParam (ids::g_mix, 0.5f);
        {
            juce::AudioBuffer<float> buf (2, 512); buf.clear();
            juce::MidiBuffer mb; mb.addEvent (juce::MidiMessage::controllerEvent (1, 1, 100), 0);
            r.proc.processBlock (buf, mb);
        }
        check (std::abs (r.getParam (ids::g_mix) - 0.5f) < 0.01f,
               "CC map: CC 1 no longer moves g_mix after g_mix is learned to CC 7");
        {
            juce::AudioBuffer<float> buf (2, 512); buf.clear();
            juce::MidiBuffer mb; mb.addEvent (juce::MidiMessage::controllerEvent (1, 7, 100), 0);
            r.proc.processBlock (buf, mb);
        }
        check (r.getParam (ids::g_mix) > 0.7f, "CC map: learned CC 7 moves g_mix");
        r.proc.restoreMidiMap ({});
    }
}

// ---------------------------------------------------------------------------
// CPU benchmark: `ModFXTests --bench [seconds]` measures wall time per second
// of audio for a set of representative patches (48 kHz, block 512, also one at
// 192 kHz and one at block 32).
// ---------------------------------------------------------------------------
static int runBench (double seconds)
{
    using namespace mfx;
    using clk = std::chrono::steady_clock;
    std::printf ("== ModFX Pro CPU bench: %.1f s of audio per scenario ==\n", seconds);

    struct Scen { const char* name; double rate; int block; std::function<void (Runner&)> set; };

    std::vector<Scen> scens;
    scens.push_back ({ "clean bypass (6 slots off)", 48000.0, 512, [] (Runner&) {} });
    scens.push_back ({ "1x Delay", 48000.0, 512, [] (Runner& r)
    {
        r.setParam (ids::type (1), (float) (int) FxType::Delay);
        r.setParam (ids::p1 (1), 0.4f); r.setParam (ids::p2 (1), 0.6f);
    } });
    scens.push_back ({ "1x Reverb", 48000.0, 512, [] (Runner& r)
    {
        r.setParam (ids::type (1), (float) (int) FxType::Reverb);
        r.setParam (ids::p1 (1), 0.7f); r.setParam (ids::p2 (1), 0.4f);
    } });
    scens.push_back ({ "6x Reverb", 48000.0, 512, [] (Runner& r)
    {
        for (int k = 1; k <= kNumSlots; ++k)
        {
            r.setParam (ids::type (k), (float) (int) FxType::Reverb);
            r.setParam (ids::p1 (k), 0.7f); r.setParam (ids::p2 (k), 0.4f);
        }
    } });
    scens.push_back ({ "6x heavy mix (Drive/Bitcrush/Phaser/Flanger/Stretcher/Reverb)", 48000.0, 512, [] (Runner& r)
    {
        const FxType t[6] = { FxType::Drive, FxType::Bitcrush, FxType::Phaser, FxType::Flanger, FxType::Stretcher, FxType::Reverb };
        for (int k = 1; k <= kNumSlots; ++k)
        {
            r.setParam (ids::type (k), (float) (int) t[k - 1]);
            r.setParam (ids::p1 (k), 0.6f); r.setParam (ids::p2 (k), 0.5f);
        }
    } });
    scens.push_back ({ "6x Phaser", 48000.0, 512, [] (Runner& r)
    {
        for (int k = 1; k <= kNumSlots; ++k)
            r.setParam (ids::type (k), (float) (int) FxType::Phaser);
    } });
    scens.push_back ({ "6x Drive (oversampled)", 48000.0, 512, [] (Runner& r)
    {
        for (int k = 1; k <= kNumSlots; ++k)
            r.setParam (ids::type (k), (float) (int) FxType::Drive);
    } });
    scens.push_back ({ "glitch engine on, slots off", 48000.0, 512, [] (Runner& r)
    {
        r.setParam (ids::g_on, 1.0f); r.setParam (ids::g_mix, 0.6f);
        r.setParam (ids::g_grid, 2.0f);
    } });
    scens.push_back ({ "heavy mix, block 32", 48000.0, 32, [] (Runner& r)
    {
        const FxType t[6] = { FxType::Drive, FxType::Bitcrush, FxType::Phaser, FxType::Flanger, FxType::Stretcher, FxType::Reverb };
        for (int k = 1; k <= kNumSlots; ++k)
        {
            r.setParam (ids::type (k), (float) (int) t[k - 1]);
            r.setParam (ids::p1 (k), 0.6f); r.setParam (ids::p2 (k), 0.5f);
        }
    } });
    scens.push_back ({ "heavy mix @ 192 kHz", 192000.0, 512, [] (Runner& r)
    {
        const FxType t[6] = { FxType::Drive, FxType::Bitcrush, FxType::Phaser, FxType::Flanger, FxType::Stretcher, FxType::Reverb };
        for (int k = 1; k <= kNumSlots; ++k)
        {
            r.setParam (ids::type (k), (float) (int) t[k - 1]);
            r.setParam (ids::p1 (k), 0.6f); r.setParam (ids::p2 (k), 0.5f);
        }
    } });

    static std::deque<juce::String> benchNames;   // stable storage for scene names
    benchNames.clear();
    for (auto& sc : scens)
    {
        benchNames.push_back (juce::String (sc.name));
        sc.name = benchNames.back().toRawUTF8();
    }
    for (int t = 1; t < kNumFxTypes; ++t)
    {
        benchNames.push_back ("1x #" + juce::String (t) + " " + juce::String (fxMeta (t).name));
        scens.push_back ({ benchNames.back().toRawUTF8(), 48000.0, 512, [t] (Runner& r)
        {
            r.setParam (ids::type (1), (float) t);
            r.setParam (ids::p1 (1), 0.6f); r.setParam (ids::p2 (1), 0.6f);
        } });
    }

    for (const auto& sc : scens)
    {
        Runner r; r.prepare (sc.rate, sc.block);
        r.resetToCleanBypass();
        sc.set (r);

        juce::AudioBuffer<float> buf (2, sc.block);
        uint32_t st = 20261220u;
        auto fill = [&]
        {
            for (int ch = 0; ch < 2; ++ch)
            {
                auto* d = buf.getWritePointer (ch);
                for (int i = 0; i < sc.block; ++i)
                {
                    st = st * 1664525u + 1013904223u;
                    d[i] = 0.2f * (((float) ((st >> 8) & 0xFFFFFFu) / (float) 0x800000u) - 1.0f);
                }
            }
        };
        juce::MidiBuffer midi;

        // warm-up (1 s of audio) so buffers, oversampler latency and gate state settle
        for (int pos = 0; pos < (int) sc.rate; pos += sc.block)
        {
            fill();
            r.proc.processBlock (buf, midi);
        }

        const int blocks = (int) std::ceil (seconds * sc.rate / (double) sc.block);
        const auto t0 = clk::now();
        for (int b = 0; b < blocks; ++b)
        {
            fill();
            r.proc.processBlock (buf, midi);
        }
        const auto t1 = clk::now();
        const double wallMs = std::chrono::duration<double, std::milli> (t1 - t0).count();
        const double audioMs = seconds * 1000.0;
        std::printf ("  %-62s %8.2f ms/audio-s  %7.1fx realtime\n", sc.name, wallMs / seconds, audioMs / wallMs);
    }
    return 0;
}


// ---------------------------------------------------------------------------
// Pass 11 — hostile-audit regressions (NaN input, comb / drive levels, drive
// MIX comb, type-change click, bitcrush sample-rate invariance).
// ---------------------------------------------------------------------------
static std::vector<float> renderMonoBlock (Runner& r, const std::vector<float>& in, int block)
{
    const int N = (int) in.size();
    std::vector<float> out ((size_t) N, 0.0f);
    juce::AudioBuffer<float> buf (2, block);
    juce::MidiBuffer mb;
    for (int pos = 0; pos < N; pos += block)
    {
        const int n = juce::jmin (block, N - pos);
        for (int i = 0; i < n; ++i)
        {
            buf.setSample (0, i, in[(size_t) (pos + i)]);
            buf.setSample (1, i, in[(size_t) (pos + i)]);
        }
        mb.clear();
        r.proc.processBlock (buf, mb);
        for (int i = 0; i < n; ++i)
            out[(size_t) (pos + i)] = buf.getSample (0, i);
    }
    return out;
}

static double peakOf (const std::vector<float>& v, size_t from, size_t to)
{
    double p = 0.0;
    for (size_t i = from; i < to && i < v.size(); ++i)
        p = juce::jmax (p, (double) std::abs (v[i]));
    return p;
}

static void testCriticPass11()
{
    using namespace mfx;
    const float kPi = 3.14159265358979f;

    // ---- NaN / Inf input does not poison the instance --------------------------
    {
        Runner r; r.prepare (48000.0, 512);
        r.resetToCleanBypass();
        r.setParam (ids::type (1), (float) FxType::Lowpass);
        r.setParam (ids::type (2), (float) FxType::Delay);
        r.setParam (ids::p1 (1), 0.5f);
        const int N = 48000;
        std::vector<float> in ((size_t) N, 0.0f);
        for (int i = 0; i < N; ++i)
            in[(size_t) i] = 0.4f * std::sin (2.0f * kPi * 220.0f * (float) i / 48000.0f);
        in[300] = std::numeric_limits<float>::quiet_NaN();
        in[700] = std::numeric_limits<float>::infinity();
        const auto out = renderMonoBlock (r, in, 512);
        check (Runner::allFiniteBounded (out, 4.0), "nan: output stays finite after NaN / Inf input samples");
        const double tailRms = Runner::rms (out, 24000, (size_t) N);
        check (tailRms > 0.05, "nan: the instance still passes audio after a NaN input (rms " + juce::String (tailRms, 3) + ")");
    }

    // ---- Comb at FDBK 100 % is level-normalised --------------------------------
    {
        Runner r; r.prepare (48000.0, 512);
        r.resetToCleanBypass();
        r.setParam (ids::type (1), (float) FxType::Comb);
        r.setParam (ids::p1 (1), 0.5f);
        r.setParam (ids::p2 (1), 1.0f);              // FDBK 100 % = feedback 0.92
        r.setParam (ids::mix (1), 1.0f);
        const auto wet = r.runNoise (48000 * 2, 512);
        check (Runner::allFiniteBounded (wet, 1.0),
               "comb: FDBK 100 % stays inside +-1.0 (the resonator is gain-normalised; it used to reach +21.9 dB)");
    }

    // ---- Drive auto gain is level-matched (DRIVE 100 vs 0) ---------------------
    {
        auto peakAt = [&] (float p1n)
        {
            Runner r; r.prepare (48000.0, 512);
            r.resetToCleanBypass();
            r.setParam (ids::type (1), (float) FxType::Drive);
            r.setParam (ids::p1 (1), p1n);
            r.setParam (ids::p2 (1), 1.0f);          // tone 18 kHz (no colouring)
            r.setParam (ids::mix (1), 1.0f);
            std::vector<float> in ((size_t) 48000, 0.0f);
            for (int i = 0; i < 48000; ++i)
                in[(size_t) i] = 0.5f * std::sin (2.0f * kPi * 440.0f * (float) i / 48000.0f);
            const auto out = renderMonoBlock (r, in, 512);
            return peakOf (out, 24000, 48000);
        };
        const double p0 = peakAt (0.0f), p1 = peakAt (1.0f);
        const double dB = 20.0 * std::log10 (juce::jmax (1.0e-6, p1) / juce::jmax (1.0e-6, p0));
        check (std::abs (dB) < 1.0, "drive: auto gain is level-matched (DRIVE 100 vs 0: " + juce::String (dB, 2) + " dB)");
    }

    // ---- Drive MIX below 100 % no longer comb-filters the slot -----------------
    {
        auto ampAt9101 = [&] (bool withDrive)
        {
            Runner r; r.prepare (48000.0, 512);
            r.resetToCleanBypass();
            if (withDrive)
            {
                r.setParam (ids::type (1), (float) FxType::Drive);
                r.setParam (ids::p1 (1), 0.0f);      // 0 dB drive: linear-ish pass
                r.setParam (ids::p2 (1), 1.0f);
                r.setParam (ids::mix (1), 0.5f);     // 50 % wet used to null 9.1 kHz
            }
            std::vector<float> in ((size_t) 48000, 0.0f);
            for (int i = 0; i < 48000; ++i)
                in[(size_t) i] = 0.25f * std::sin (2.0f * kPi * 9101.0f * (float) i / 48000.0f);
            const auto out = renderMonoBlock (r, in, 512);
            return peakOf (out, 24000, 48000);
        };
        const double dry = ampAt9101 (false), wet = ampAt9101 (true);
        const double dB = 20.0 * std::log10 (juce::jmax (1.0e-6, wet) / juce::jmax (1.0e-6, dry));
        check (dB > -1.5, "drive: MIX 50 % does not notch the oversampler half-band frequency (9.1 kHz: "
                          + juce::String (dB, 2) + " dB vs dry; dry/wet used to cancel to -inf there)");
    }

    // ---- type change fades (no sample step at the switch) ----------------------
    {
        Runner r; r.prepare (48000.0, 512);
        r.resetToCleanBypass();
        r.setParam (ids::type (1), (float) FxType::Delay);
        r.setParam (ids::p1 (1), 0.3f);
        r.setParam (ids::p2 (1), 0.7f);
        r.setParam (ids::mix (1), 1.0f);
        const int N = 8192;
        std::vector<float> in ((size_t) N * 2, 0.0f);
        for (int i = 0; i < N * 2; ++i)
            in[(size_t) i] = 0.4f * std::sin (2.0f * kPi * 220.0f * (float) i / 48000.0f);
        std::vector<float> first (in.begin(), in.begin() + N);
        renderMonoBlock (r, first, 512);
        r.setParam (ids::type (1), (float) FxType::Bitcrush);   // hard swap used to click
        r.setParam (ids::p1 (1), 0.4f);
        r.setParam (ids::p2 (1), 0.2f);
        const auto out = renderMonoBlock (r, in, 512);
        double maxStep = 0.0;
        for (int i = 1; i < N; ++i)
            maxStep = juce::jmax (maxStep, (double) std::abs (out[(size_t) i] - out[(size_t) i - 1]));
        check (maxStep < 0.2, "type change: fades instead of a step (max sample step after the switch "
                              + juce::String (maxStep, 3) + ")");
    }

    // ---- bitcrush hold is a time length (same at 48 kHz and 96 kHz) ------------
    {
        auto holdRate = [&] (double sr)
        {
            Runner r; r.prepare (sr, 512);
            r.resetToCleanBypass();
            r.setParam (ids::type (1), (float) FxType::Bitcrush);
            r.setParam (ids::p1 (1), 1.0f);          // 16 bit
            r.setParam (ids::p2 (1), 0.5f);          // hold ~6.93 samples @ 48 kHz
            r.setParam (ids::mix (1), 1.0f);
            const int N = (int) sr;
            std::vector<float> in ((size_t) N, 0.0f);
            for (int i = 0; i < N; ++i)
                in[(size_t) i] = 0.6f * std::sin (2.0f * kPi * 100.0f * (float) i / (float) sr);
            const auto out = renderMonoBlock (r, in, 512);
            int changes = 0;
            for (int i = N / 2 + 1; i < N; ++i)
                if (std::abs (out[(size_t) i] - out[(size_t) i - 1]) > 1.0e-4f)
                    ++changes;
            return (double) changes / ((double) (N / 2) / sr);   // held steps per second
        };
        const double a = holdRate (48000.0), b = holdRate (96000.0);
        check (std::abs (a - b) / juce::jmax (1.0, a) < 0.03,
               "bitcrush: hold length is sample-rate invariant (steps/s 48 k " + juce::String (a, 1)
                   + " vs 96 k " + juce::String (b, 1) + ")");
    }
}

// ---------------------------------------------------------------------------
// Pass 12 — latency contract, measured. The plugin reports zero latency and
// adds no delay anywhere except the Drive slot's 2x oversampler (integer
// round trip: 4 base samples at every rate). Measured as the lag that best
// lines the output up with a 1 kHz tone: the DC blocker and the tone low-pass
// are both ~0 samples of group delay at 1 kHz, so the lag is the real delay.
// README "Latency" documents the Drive slip; this pins the numbers.
// ---------------------------------------------------------------------------
static int lagFor (const std::vector<float>& in, const std::vector<float>& out, int from, int to)
{
    int best = 0;
    double bestC = -1.0e30;
    for (int d = -8; d <= 12; ++d)
    {
        double c = 0.0;
        for (int i = from; i < to; ++i)
            c += (double) in[(size_t) i] * (double) out[(size_t) (i + d)];
        if (c > bestC) { bestC = c; best = d; }
    }
    return best;
}

static void testLatencyPass12()
{
    using namespace mfx;

    auto probe = [&] (double sr, int type, float mixN)
    {
        Runner r; r.prepare (sr, 512);
        r.resetToCleanBypass();
        if (type != 0)
        {
            r.setParam (ids::type (1), (float) type);
            r.setParam (ids::p1 (1), 0.0f);      // 0 dB drive: tanh in its linear region
            r.setParam (ids::p2 (1), 1.0f);      // tone 18 kHz
            r.setParam (ids::mix (1), mixN);
        }
        const int N = (int) (sr * 0.5);
        std::vector<float> in ((size_t) N, 0.0f);
        for (int i = 0; i < N; ++i)
            in[(size_t) i] = 0.3f * std::sin (2.0f * 3.14159265358979f * 1000.0f * (float) i / (float) sr);
        const auto out = renderMonoBlock (r, in, 512);
        return std::make_tuple (lagFor (in, out, N / 3, 2 * N / 3), r.proc.getLatencySamples(), r.proc.driveLatencySamples());
    };

    {
        const auto c = probe (48000.0, 0, 1.0f);
        std::printf ("info: latency probe clean: lag %d, reported %d, drive OS %d\n",
                     std::get<0> (c), std::get<1> (c), std::get<2> (c));
        check (std::get<0> (c) == 0 && std::get<1> (c) == 0, "latency: clean path is sample-aligned and the plugin reports 0 (lag "
            + juce::String (std::get<0> (c)) + ")");
        check (std::get<2> (c) == 4, "latency: Drive oversampler round trip is 4 base samples (got " + juce::String (std::get<2> (c)) + ")");
    }
    {
        const auto d = probe (48000.0, (int) FxType::Drive, 1.0f);
        std::printf ("info: latency probe drive: lag %d, reported %d, drive OS %d\n",
                     std::get<0> (d), std::get<1> (d), std::get<2> (d));
        check (std::get<0> (d) == std::get<2> (d) && std::get<1> (d) == 0,
               "latency: Drive slot is delayed by the oversampler only (lag " + juce::String (std::get<0> (d))
                   + " = OS round trip, reported latency stays 0)");
    }
    {
        const auto h = probe (48000.0, (int) FxType::Drive, 0.5f);
        check (std::get<0> (h) == std::get<2> (h), "latency: Drive MIX 50 % dry/wet pair is aligned (lag " + juce::String (std::get<0> (h)) + ")");
    }
    for (double sr : { 44100.0, 96000.0 })
    {
        const auto d = probe (sr, (int) FxType::Drive, 1.0f);
        check (std::get<0> (d) == std::get<2> (d) && std::get<2> (d) == 4,
               "latency: Drive round trip is still 4 samples at " + juce::String (sr, 0) + " Hz (lag " + juce::String (std::get<0> (d)) + ")");
    }

    // the reported latency never changes, whatever the slots hold
    {
        Runner r; r.prepare (48000.0, 512);
        r.resetToCleanBypass();
        const int l0 = r.proc.getLatencySamples();
        r.setParam (ids::type (1), (float) FxType::Drive);
        r.runNoise (2048, 512);
        r.setParam (ids::type (1), (float) FxType::Reverb);
        r.runNoise (2048, 512);
        r.setParam (ids::type (2), (float) FxType::Drive);
        r.setParam (ids::type (3), (float) FxType::Drive);
        r.runNoise (2048, 512);
        check (r.proc.getLatencySamples() == l0 && l0 == 0,
               "latency: reported latency stays 0 across Off / Drive / Reverb / 2x Drive");
    }

    // host bypass stays a raw copy
    {
        Runner r; r.prepare (48000.0, 512);
        r.resetToCleanBypass();
        const int N = 1024;
        juce::AudioBuffer<float> buf (2, 512);
        juce::MidiBuffer mb;
        std::vector<float> in ((size_t) N, 0.0f);
        for (int i = 0; i < N; ++i) in[(size_t) i] = 0.25f * std::sin (0.05f * (float) i);
        bool exact = true;
        for (int pos = 0; pos < N; pos += 512)
        {
            for (int i = 0; i < 512; ++i) { buf.setSample (0, i, in[(size_t) (pos + i)]); buf.setSample (1, i, in[(size_t) (pos + i)]); }
            mb.clear();
            r.proc.processBlockBypassed (buf, mb);
            for (int i = 0; i < 512; ++i)
                if (buf.getSample (0, i) != in[(size_t) (pos + i)]) exact = false;
        }
        check (exact, "host bypass: processBlockBypassed is a raw copy (no delay added)");
    }
}

// ---------------------------------------------------------------------------
// Final-pass regression: a dense host MIDI block must not lose trigger events
// after an arbitrary fixed count. The old 256-slot deferred table dropped CC
// 123 here and left a held MIDI-only glitch armed. Read the sorted MidiBuffer in
// place from the sub-block loop, so all 512 notes and the release are honored.
// ---------------------------------------------------------------------------
static void testDenseMidiFinal()
{
    using namespace mfx;

    auto glitchActiveAfterDenseBlock = [] (bool sendRelease)
    {
        Runner r;
        r.prepare (48000.0, 1024);
        r.resetToCleanBypass();
        r.setParam (ids::g_on, 1.0f);
        r.setParam (ids::g_midionly, 1.0f);
        r.setParam (ids::g_mix, 1.0f);
        r.setParam (ids::g_mask, 65535.0f);
        r.setParam (ids::g_fade, 0.0f);
        r.setParam (ids::fx_on, 0.0f);
        r.setParam (ids::out_lim, 0.0f);

        auto nextBlock = [&r] (juce::MidiBuffer& mb, int index)
        {
            juce::AudioBuffer<float> buf (2, 1024);
            for (int ch = 0; ch < 2; ++ch)
            {
                auto* d = buf.getWritePointer (ch);
                for (int i = 0; i < 1024; ++i)
                    d[i] = 0.25f * std::sin (2.0f * 3.14159265f * (180.0f + 20.0f * (float) ch)
                                             * (float) (index * 1024 + i) / 48000.0f);
            }
            r.proc.processBlock (buf, mb);
        };

        // Seven silent-control blocks put the playhead at 7168, after the 6000-
        // sample grid line. The dense test block (7168..8192) has no grid line;
        // the next one is 12000 = 2 sixteenths at 120 BPM / 48 kHz.
        for (int b = 0; b < 7; ++b) { juce::MidiBuffer empty; nextBlock (empty, b); }

        {
            juce::MidiBuffer dense;
            for (int i = 0; i < 512; ++i)
                dense.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 1 + (i % 500));
            if (sendRelease)
                dense.addEvent (juce::MidiMessage::controllerEvent (1, 123, 0), 501);
            nextBlock (dense, 7);
        }
        for (int b = 8; b < 12; ++b) { juce::MidiBuffer empty; nextBlock (empty, b); }
        return r.proc.uiGlitchActive.load();
    };

    check (glitchActiveAfterDenseBlock (false),
           "dense MIDI: 512 sample-accurate note-ons arm and fire at the next grid line");
    check (! glitchActiveAfterDenseBlock (true),
           "dense MIDI: CC 123 after 512 deferred note-ons still releases the held trigger");
}

// ---------------------------------------------------------------------------
// Factory preset loudness: `ModFXTests --presets` renders each factory preset
// (48 kHz, block 512, 0.35 noise, RMS over 0.1 .. 1.0 s) and prints the RMS.
// Diagnostic only (no pass/fail): after the pass-11 comb gain normalisation the
// comb presets are deliberately quieter than they used to be.
// ---------------------------------------------------------------------------
static int runPresetLoudness()
{
    using namespace mfx;
    const auto& presets = factoryPresets();
    std::printf ("== ModFX Pro factory preset loudness (48 kHz, 0.35 noise, RMS 0.1..1.0 s) ==\n");
    Runner r;
    r.prepare (48000.0, 512);
    double lo = 1.0e9, hi = 0.0;
    int loIdx = -1, hiIdx = -1;
    for (int i = 0; i < (int) presets.size(); ++i)
    {
        r.proc.loadFactoryPreset (i);
        const auto out = r.runNoise (48000, 512);
        const double v = Runner::rms (out, 4800, 48000);
        std::printf ("%2d  %-26s rms %.4f\n", i, presets[(size_t) i].name, v);
        if (v < lo) { lo = v; loIdx = i; }
        if (v > hi) { hi = v; hiIdx = i; }
    }
    std::printf ("quietest: %s (%.4f)   loudest: %s (%.4f)\n",
                 presets[(size_t) juce::jmax (0, loIdx)].name, lo,
                 presets[(size_t) juce::jmax (0, hiIdx)].name, hi);
    return 0;
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    for (int i = 1; i < argc; ++i)
    {
        if (juce::String (argv[i]) == "--bench")
            return runBench (i + 1 < argc ? juce::String (argv[i + 1]).getDoubleValue() : 10.0);
        if (juce::String (argv[i]) == "--presets")
            return runPresetLoudness();
    }

    std::printf ("== ModFX Pro test harness ==\n");
    testParamLayout();
    testResetAndDefaults();
    testBypassTransparency();
    testOutputGain();
    testEachEffect();
    testGlitchEngine();
    testBlockSizesAndRates();
    testFactoryPresets();
    testUserPresetsAndAB();
    testStateVersionAndTempo();
    testUndoRedo();
    testSwingAndChainOrder();
    testRandomiseAndClipGuard();
    testScenes();
    testStateCompat();
    testMidiControl();
    testMidiLearnAndExport();
    testMidiLearnEdgeCases();
    testBoolStateRestoration();
    testHostFacingFixes();
    testDspBatch3();
    testHostContract4();
    testPresetSearch4();
    testAuditFixes7();
    testPass8();
    testCriticPass11();
    testLatencyPass12();
    testDenseMidiFinal();

    std::printf ("== %d checks, %d failures ==\n", gChecks, gFails);
    return gFails == 0 ? 0 : 1;
}
