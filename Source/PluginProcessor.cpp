#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace mfx
{

// ---------------------------------------------------------------------------
// Per-user settings file (shared by the processor's MIDI map and the editor's
// theme / reduce-motion / free tempo keys).
// ---------------------------------------------------------------------------
juce::PropertiesFile& appSettings()
{
    static std::unique_ptr<juce::PropertiesFile> pf;
    if (pf == nullptr)
    {
        juce::PropertiesFile::Options o;
        o.applicationName     = "ModFX Pro";
        o.filenameSuffix      = ".settings.ini";
        o.folderName          = "Moddy Audio";
        o.osxLibrarySubFolder = "Application Support";
        o.commonToAllUsers    = false;
        pf = std::make_unique<juce::PropertiesFile> (o);
    }
    return *pf;
}

// ---------------------------------------------------------------------------
// Parameter layout
// ---------------------------------------------------------------------------
static juce::StringArray fxTypeNames()
{
    juce::StringArray a;
    for (int i = 0; i < kNumFxTypes; ++i)
        a.add (fxMeta (i).name);
    return a;
}

static juce::String stepsFromNorm (float v)
{
    return stepsToText (1 + (int) std::lround (juce::jlimit (0.0f, 1.0f, v) * 15.0f));
}

// JUCE 9's AudioParameterInt does not override isDiscrete() (only Bool and Choice
// do), so a VST3 host sees stepCount 0 and draws a continuous automation lane for
// integer parameters such as the 0..65535 step masks. Override it so DAWs show
// stepped lanes and zipper-free integer edits.
class MfxIntParam : public juce::AudioParameterInt
{
public:
    using juce::AudioParameterInt::AudioParameterInt;
    bool isDiscrete() const override { return true; }
    // JUCE's default getAllValueStrings() enumerates one String per step when
    // isDiscrete() is true: 100 001 strings for SEED, 65 536 per mask. Hosts that
    // ask for the list only need the numeric formatting, so nothing is enumerated.
    juce::StringArray getAllValueStrings() const override { return {}; }
};

static juce::AudioProcessorValueTreeState::ParameterLayout createLayoutImpl (std::atomic<float>* const* slotTypePtrs)
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;

    const auto pct = [] (float v, int) { return pctText (v); };
    const auto pctParse = [] (const String& s) { return normFromPctText (s); };
    const auto stepsParse = [] (const String& s) { return normFromStepsText (s); };
    const auto fadeParse = [] (const String& s) { return normFromMsText (s, 40.0f); };
    const auto plainParse = [] (const String& s) { return jlimit (0.0f, 1.0f, s.getFloatValue()); };
    const auto NR01 = NormalisableRange<float> (0.0f, 1.0f, 0.0f);

    // ---- Glitch engine ---------------------------------------------------
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { ids::g_on, 1 }, "Glitch On", true));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::g_mix, 1 }, "Glitch Mix", NR01, 0.5f,
                                                       AudioParameterFloatAttributes().withStringFromValueFunction (pct).withValueFromStringFunction (pctParse)));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { ids::g_grid, 1 }, "Glitch Timing", gridChoices(), 2));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::g_maxlen, 1 }, "Max Glitch Length", NR01, 1.0f,
                                                       AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return stepsFromNorm (v); }).withValueFromStringFunction (stepsParse)));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::g_minlen, 1 }, "Min Glitch Length", NR01, 0.0f,
                                                       AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return stepsFromNorm (v); }).withValueFromStringFunction (stepsParse)));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::g_randpos, 1 }, "Random Position", NR01, 0.13f,
                                                       AudioParameterFloatAttributes().withStringFromValueFunction (pct).withValueFromStringFunction (pctParse)));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::g_reverse, 1 }, "Reverse", NR01, 0.30f,
                                                       AudioParameterFloatAttributes().withStringFromValueFunction (pct).withValueFromStringFunction (pctParse)));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::g_repeat, 1 }, "Repeat Probability", NR01, 0.60f,
                                                       AudioParameterFloatAttributes().withStringFromValueFunction (pct).withValueFromStringFunction (pctParse)));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::g_repeatlen, 1 }, "Repeat Length", NR01, 0.0f,
                                                       AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return stepsFromNorm (v); }).withValueFromStringFunction (stepsParse)));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::g_fire, 1 }, "Fire Probability", NR01, 0.85f,
                                                       AudioParameterFloatAttributes().withStringFromValueFunction (pct).withValueFromStringFunction (pctParse)));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::g_fade, 1 }, "Click Guard", NormalisableRange<float> (0.0f, 1.0f), 0.2f,
                                                       AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (v * 40.0f, 1) + " ms"; }).withValueFromStringFunction (fadeParse)));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { ids::g_det, 1 }, "Deterministic", false));
    layout.add (std::make_unique<MfxIntParam> (ParameterID { ids::g_seed, 1 }, "Seed", 0, 99999, 12345));
    layout.add (std::make_unique<MfxIntParam> (ParameterID { ids::g_mask, 1 }, "Glitch Step Pattern", 0, 65535, 0xAD29));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { ids::g_midionly, 1 }, "MIDI Trigger Only", false));

    static const float defaultProbs[8] = { 0.05f, 0.05f, 0.08f, 0.08f, 0.12f, 0.12f, 0.30f, 0.20f };
    for (int k = 0; k < 8; ++k)
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::glProb (k), 1 },
                                                           "Repeat Length Prob " + repeatLenChoices()[k],
                                                           NR01, defaultProbs[k],
                                                           AudioParameterFloatAttributes().withStringFromValueFunction (pct).withValueFromStringFunction (pctParse)));

    // ---- FX slots ----------------------------------------------------------
    // Opening patch: a musical, showcase-ready default that shows the sequencer
    // doing real work - Delay on the first and third quarter, Bandpass sweeping
    // the second quarter, Reverb catching the last beat.
    struct SlotDef { int type; float p1, p2, mix; int mask; };
    static const SlotDef slotDefs[kNumSlots] = {
        { (int) FxType::Delay,    0.56f, 0.42f, 0.35f, 0x0F0F },
        { (int) FxType::Bandpass, 0.62f, 0.55f, 0.55f, 0x00F0 },
        { (int) FxType::Off,      0.50f, 0.50f, 0.85f, 0x0000 },
        { (int) FxType::Reverb,   0.62f, 0.40f, 0.45f, 0xF000 },
        { (int) FxType::Off,      0.50f, 0.50f, 0.85f, 0x0000 },
        { (int) FxType::Off,      0.50f, 0.50f, 0.85f, 0x0000 },
    };
    const auto names = fxTypeNames();
    for (int s = 1; s <= kNumSlots; ++s)
    {
        const auto sn = String (s);
        const auto& d = slotDefs[s - 1];
        layout.add (std::make_unique<AudioParameterChoice> (ParameterID { ids::type (s), 1 }, "Slot " + sn + " Type", names, d.type));
        // Host-facing value text mirrors the editor readout for the slot's current
        // effect type ("132 ms", "1.20 kHz"), and typed host values parse with the
        // same unit rules ("1.2 kHz", "45%"). rawPtrs.type is null while the layout
        // is being built, so those calls fall back to plain percent.
        const auto slotType = [slotTypePtrs, s]() -> int
        {
            auto* tp = slotTypePtrs != nullptr ? slotTypePtrs[s - 1] : nullptr;
            return tp != nullptr ? (int) std::lround (tp->load()) : 0;
        };
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::p1 (s), 1 }, "Slot " + sn + " P1", NR01, d.p1,
            AudioParameterFloatAttributes()
                .withStringFromValueFunction ([slotType] (float v, int) { return fxParamText (slotType(), 1, v); })
                .withValueFromStringFunction ([slotType] (const String& t) { float n = 0.0f; return parseFxNorm (slotType(), 1, t, n) ? n : normFromPctText (t); })));
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::p2 (s), 1 }, "Slot " + sn + " P2", NR01, d.p2,
            AudioParameterFloatAttributes()
                .withStringFromValueFunction ([slotType] (float v, int) { return fxParamText (slotType(), 2, v); })
                .withValueFromStringFunction ([slotType] (const String& t) { float n = 0.0f; return parseFxNorm (slotType(), 2, t, n) ? n : normFromPctText (t); })));
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::mix (s), 1 }, "Slot " + sn + " Mix", NR01, d.mix,
                                                           AudioParameterFloatAttributes().withStringFromValueFunction (pct).withValueFromStringFunction (pctParse)));
        for (int b = 0; b < kMaxBars; ++b)
            layout.add (std::make_unique<MfxIntParam> (ParameterID { ids::mask (s, b), 1 },
                                                             "Slot " + sn + (b == 0 ? " Steps" : " Steps Bar " + String (b + 1)),
                                                             0, 65535, b == 0 ? d.mask : 0));
    }

    // ---- Sequencing --------------------------------------------------------
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { ids::seq_bars, 1 }, "FX Seq Length", seqBarsChoices(), 2));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { ids::r_auto, 1 }, "Auto Mutate", autoRateChoices(), 0));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::r_depth, 1 }, "Mutation Depth", NR01, 0.5f,
                                                       AudioParameterFloatAttributes().withStringFromValueFunction (pct).withValueFromStringFunction (pctParse)));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::swing, 1 }, "Swing", NR01, 0.0f,
                                                       AudioParameterFloatAttributes().withStringFromValueFunction (pct).withValueFromStringFunction (pctParse)));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { ids::r_int, 1 }, "Random Intensity",
                                                        juce::StringArray { "SUBTLE", "BOLD", "TOTAL" }, 1));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { ids::lock_g, 1 }, "Lock Glitch", false));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { ids::lock_fx, 1 }, "Lock FX", false));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { ids::lock_seq, 1 }, "Lock Steps", false));

    // ---- Chain order: which slot sits at each position of the serial chain ----
    {
        juce::StringArray slotNames;
        for (int s = 0; s < kNumSlots; ++s)
            slotNames.add ("Slot " + juce::String (s + 1));
        for (int pos = 0; pos < kNumSlots; ++pos)
            layout.add (std::make_unique<AudioParameterChoice> (ParameterID { ids::ord (pos), 1 },
                                                                "Chain Position " + juce::String (pos + 1),
                                                                slotNames, pos));
    }

    // ---- Master ------------------------------------------------------------
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { ids::fx_on, 1 }, "FX Section On", true));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { ids::xy_on, 1 }, "XY Blend On", false));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::xy_x, 1 }, "XY FX Amount", NR01, 0.5f,
                                                       AudioParameterFloatAttributes().withStringFromValueFunction (pct).withValueFromStringFunction (pctParse)));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::xy_y, 1 }, "XY Glitch Amount", NR01, 0.5f,
                                                       AudioParameterFloatAttributes().withStringFromValueFunction (pct).withValueFromStringFunction (pctParse)));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::out_gain, 1 }, "Output",
                                                       NormalisableRange<float> (-24.0f, 12.0f, 0.1f), 0.0f,
                                                       AudioParameterFloatAttributes().withStringFromValueFunction (
                                                           [] (float v, int) { return String (v, 1) + " dB"; })
                                                           .withValueFromStringFunction ([] (const String& s)
                                                           {
                                                               auto t = s.trim().toLowerCase();
                                                               t = t.replace ("db", "").trim();
                                                               return jlimit (-24.0f, 12.0f, t.getFloatValue());
                                                           })));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { ids::out_lim, 1 }, "Output Clip Guard", true));

    // ---- MIDI drag-out: the note each slot writes into the exported .mid ------
    for (int s = 1; s <= kNumSlots; ++s)
        layout.add (std::make_unique<MfxIntParam> (ParameterID { ids::midiNote (s), 1 },
                                                         "Slot " + String (s) + " MIDI Note",
                                                         0, 127, juce::jmin (127, 60 + (s - 1) * 12)));

    // ---- scenes: 8 MIDI-recallable setups per preset --------------------------
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { ids::scene_sel, 1 }, "Scene",
                                                        juce::StringArray { "1", "2", "3", "4", "5", "6", "7", "8" }, 0));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { ids::scene_store, 1 }, "Store Scene", false));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { ids::scene_recall, 1 }, "Recall Scene", false));
    layout.add (std::make_unique<MfxIntParam> (ParameterID { ids::scene_base, 1 }, "Scene Base Note", 0, 120, 60));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { ids::cc_on, 1 }, "MIDI CC Control", true));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { ids::scn_midi, 1 }, "MIDI Scene Recall", false));

    return layout;
}

juce::AudioProcessorValueTreeState::ParameterLayout ModFxAudioProcessor::createLayout()
{
    return createLayoutImpl (rawPtrs.type);
}

// ---------------------------------------------------------------------------
ModFxAudioProcessor::ModFxAudioProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createLayout())
{
    cacheRawPointers();
    ensureSceneBank();                          // 8 scenes, all starting as the Init patch
    loadedPresetSnapshot = apvts.copyState();   // a fresh instance is the untouched Init patch
#ifndef MFX_TEST_HARNESS
    loadMidiMap (appSettings());                // per-user learned CC map
#endif
    startTimer (15);
}

ModFxAudioProcessor::~ModFxAudioProcessor()
{
    stopTimer();
}

void ModFxAudioProcessor::cacheRawPointers()
{
    auto get = [this] (const juce::String& id) { return apvts.getRawParameterValue (id); };

    rawPtrs.g_on = get (ids::g_on);
    rawPtrs.g_mix = get (ids::g_mix);
    rawPtrs.g_grid = get (ids::g_grid);
    rawPtrs.g_maxlen = get (ids::g_maxlen);
    rawPtrs.g_minlen = get (ids::g_minlen);
    rawPtrs.g_randpos = get (ids::g_randpos);
    rawPtrs.g_reverse = get (ids::g_reverse);
    rawPtrs.g_repeat = get (ids::g_repeat);
    rawPtrs.g_repeatlen = get (ids::g_repeatlen);
    rawPtrs.g_fire = get (ids::g_fire);
    rawPtrs.g_fade = get (ids::g_fade);
    rawPtrs.g_det = get (ids::g_det);
    rawPtrs.g_seed = get (ids::g_seed);
    rawPtrs.g_mask = get (ids::g_mask);
    rawPtrs.g_midionly = get (ids::g_midionly);
    for (int k = 0; k < 8; ++k)
        rawPtrs.glProb[k] = get (ids::glProb (k));
    rawPtrs.seq_bars = get (ids::seq_bars);
    rawPtrs.r_auto = get (ids::r_auto);
    rawPtrs.r_depth = get (ids::r_depth);
    rawPtrs.r_int = get (ids::r_int);
    rawPtrs.lock_g = get (ids::lock_g);
    rawPtrs.lock_fx = get (ids::lock_fx);
    rawPtrs.lock_seq = get (ids::lock_seq);
    rawPtrs.out_lim = get (ids::out_lim);
    rawPtrs.scene_sel = get (ids::scene_sel);
    rawPtrs.scene_store = get (ids::scene_store);
    rawPtrs.scene_recall = get (ids::scene_recall);
    rawPtrs.scene_base = get (ids::scene_base);
    rawPtrs.cc_on = get (ids::cc_on);
    rawPtrs.scn_midi = get (ids::scn_midi);
    rawPtrs.swing = get (ids::swing);
    for (int pos = 0; pos < kNumSlots; ++pos)
        rawPtrs.ord[pos] = get (ids::ord (pos));
    rawPtrs.fx_on = get (ids::fx_on);
    rawPtrs.xy_on = get (ids::xy_on);
    rawPtrs.xy_x = get (ids::xy_x);
    rawPtrs.xy_y = get (ids::xy_y);
    rawPtrs.out_gain = get (ids::out_gain);

    for (int s = 0; s < kNumSlots; ++s)
    {
        rawPtrs.type[s] = get (ids::type (s + 1));
        rawPtrs.p1[s] = get (ids::p1 (s + 1));
        rawPtrs.p2[s] = get (ids::p2 (s + 1));
        rawPtrs.mix[s] = get (ids::mix (s + 1));
        rawPtrs.midiNote[s] = get (ids::midiNote (s + 1));
        for (int b = 0; b < kMaxBars; ++b)
            rawPtrs.mask[s][b] = get (ids::mask (s + 1, b));
    }

    // Ranged parameter pointers used by the audio-thread CC path.
    gMixParam = apvts.getParameter (ids::g_mix);
    xyXParam = apvts.getParameter (ids::xy_x);
    xyYParam = apvts.getParameter (ids::xy_y);
    outGainParam = apvts.getParameter (ids::out_gain);
}

float ModFxAudioProcessor::raw (const char* id) const noexcept
{
    if (auto* p = apvts.getRawParameterValue (id))
        return p->load();
    return 0.0f;
}

// ---------------------------------------------------------------------------
void ModFxAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    sr = sampleRate;
    preparedMaxBlock = juce::jmax (16, samplesPerBlock);
    glitch.prepare (sampleRate);
    fxChain.prepare (sampleRate, preparedMaxBlock);
    freePos16 = 0.0;
    lastAutoPos16 = 0.0;
    gainPrev = juce::Decibels::decibelsToGain (rawPtrs.out_gain != nullptr ? rawPtrs.out_gain->load() : 0.0f);
    limGain = 1.0f;
    monoOutScratch.setSize (2, juce::jmax (samplesPerBlock, 16) + 8, false, true, false);
    uiOutPrePeak.store (0.0f);
}

// Host bypass (VST3 bypassParameter / frozen bypass): pass the input through.
// The default AudioProcessor::processBypassed clears channels from
// getMainBusNumInputChannels() up to getTotalNumOutputChannels(), which would
// zero the right channel of a mono-in -> stereo-out bus; copy instead.
void ModFxAudioProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    const int numSamples = buffer.getNumSamples();
    if (getTotalNumInputChannels() == 1 && buffer.getNumChannels() >= 2)
        buffer.copyFrom (1, 0, buffer, 0, 0, numSamples);
    else
        for (int ch = getMainBusNumInputChannels(); ch < juce::jmin (buffer.getNumChannels(), getTotalNumOutputChannels()); ++ch)
            buffer.clear (ch, 0, numSamples);
}

void ModFxAudioProcessor::releaseResources()
{
}

bool ModFxAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& in = layouts.getMainInputChannelSet();
    const auto& out = layouts.getMainOutputChannelSet();
    // Stereo in/out, mono-in -> stereo-out and mono-in/mono-out: the plugin loads
    // on a mono track in every host (Cubase / Nuendo / Studio One reject the
    // stereo-only layout outright, others instantiate a mono track mono-in/out).
    const bool inOk  = in == juce::AudioChannelSet::stereo() || in == juce::AudioChannelSet::mono();
    const bool outOk = out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
    return inOk && outOk;
}

// ---------------------------------------------------------------------------
// 16th-note swing: logical (straight) position in 16ths -> swung position.
// Even 16ths stay on the straight grid; odd 16ths are late by d (0..0.5 of a
// 16th) and the following even 16th still lands on time, so the loop length
// is unchanged. d = swing * 0.5.
// ---------------------------------------------------------------------------
// The warp lives in DspCore.h so the glitch engine lengths use the same maths.
static double swungPos (double p, double d) noexcept { return mfx::swungPos16 (p, d); }
static double invSwungPos (double q, double d) noexcept { return mfx::invSwungPos16 (q, d); }

// ---------------------------------------------------------------------------
void ModFxAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();
    if (numSamples <= 0)
        return;

    // Some hosts deliver blocks larger than the maxBlockSize they reported to
    // prepareToPlay (and the DSP scratch buffers are sized for preparedMaxBlock):
    // run the block as slices of that size instead of writing past the buffers.
    if (numSamples > preparedMaxBlock)
    {
        for (int pos = 0; pos < numSamples; pos += preparedMaxBlock)
        {
            const int n = juce::jmin (preparedMaxBlock, numSamples - pos);
            juce::AudioBuffer<float> slice (buffer.getArrayOfWritePointers(), buffer.getNumChannels(), pos, n);
            juce::MidiBuffer sub;
            sub.addEvents (midiMessages, pos, n, -pos);
            sliceSampleOffset = pos;      // host playhead reports the block start: offset each slice
            processBlock (slice, sub);
        }
        sliceSampleOffset = 0;
        return;
    }

    // Bus handling: stereo in/out; mono-in -> stereo-out (input duplicated on
    // both sides); mono-in/mono-out (the stereo chain runs in a scratch buffer
    // and the mono sum is written back to the single output channel).
    const bool monoOut = buffer.getNumChannels() < 2;
    float* L = nullptr;
    float* R = nullptr;
    if (monoOut)
    {
        if (monoOutScratch.getNumSamples() < numSamples)
            monoOutScratch.setSize (2, numSamples, false, true, false);
        L = monoOutScratch.getWritePointer (0);
        R = monoOutScratch.getWritePointer (1);
        const auto* in = buffer.getReadPointer (0);
        juce::FloatVectorOperations::copy (L, in, numSamples);
        juce::FloatVectorOperations::copy (R, in, numSamples);
    }
    else
    {
        if (getTotalNumInputChannels() == 1)
            buffer.copyFrom (1, 0, buffer, 0, 0, numSamples);
        L = buffer.getWritePointer (0);
        R = buffer.getWritePointer (1);
    }

    // ---- sanitise the input: one NaN / Inf from upstream used to poison the
    // capture ring and the filter states for good (NaN * feedback stays NaN).
    for (int i = 0; i < numSamples; ++i)
    {
        if (! std::isfinite (L[i])) L[i] = 0.0f;
        if (! std::isfinite (R[i])) R[i] = 0.0f;
    }

    // ---- transport ----
    double bpm = freeBpm.load(), ppq = 0.0;
    bool playing = false, havePpq = false;
    if (auto* ph = getPlayHead())
    {
        if (auto pos = ph->getPosition())
        {
            if (auto b = pos->getBpm())
                if (*b > 20.0 && *b < 400.0)
                    bpm = *b;
            playing = pos->getIsPlaying();
            if (auto p = pos->getPpqPosition())
            {
                ppq = *p;
                havePpq = true;
            }
        }
    }

    const double samplesPer16 = 60.0 / (bpm * 4.0) * sr;
    double curPos = (playing && havePpq) ? ppq * 4.0 + (double) sliceSampleOffset / samplesPer16 : freePos16;

    // ---- MIDI trigger ----
    // Note-on fires the glitch engine. Scene recall over MIDI is opt-in (scn_midi,
    // default off, so ordinary playing on C4..G4 never swaps sounds): when on,
    // notes scene_base .. scene_base+7 request scenes 1..8 (applied on the message
    // thread by pollScenes()) and a note used as a scene key does not fire the
    // glitch engine. A program change selects the factory preset with that
    // (0-based) index. Controllers store their latest value in ccLatest[] and set
    // a dirty bit; pollMidiControl() applies them (learned map, else the default
    // performance map).
    const bool sceneMidi = rawPtrs.scn_midi != nullptr && rawPtrs.scn_midi->load() > 0.5f;
    const int sceneBaseNote = (int) std::lround (rawPtrs.scene_base->load());
    // The sub-block loop below reads note-ons and all-notes-off directly from the
    // host's sorted MidiBuffer as the playhead reaches their sample position: a
    // note at sample 500 must not fire on a grid boundary at sample 300 (one step
    // early), and a later CC 123 must still clear an earlier note in the same
    // block. Reading the buffer in place keeps every event; the old 256-entry
    // stack copy silently lost dense MIDI bursts after its 256th event.
    bool pcTakenThisBlock = false;
    for (const auto meta : midiMessages)
    {
        const auto m = meta.getMessage();
        if (m.isNoteOn (false))
        {
            const int n = m.getNoteNumber();
            if (sceneMidi && n >= sceneBaseNote && n < sceneBaseNote + kNumScenes)
                scenePendingBits.fetch_or (1ull << (n - sceneBaseNote), std::memory_order_relaxed);
            else
            {
                // Triggered at its exact sample position by the sub-block loop.
            }
        }
        else if (m.isProgramChange())
        {
            // first one in a block wins (one key press = one PC); program changes in
            // later blocks queue in a small ring so the 15 ms poll applies all of
            // them in order (two PCs a block apart used to lose the second)
            if (! pcTakenThisBlock)
            {
                pcTakenThisBlock = true;
                const juce::uint32 h = pcHead.load (std::memory_order_relaxed);
                if (h - pcTail.load (std::memory_order_acquire) < (juce::uint32) kPcQueue)
                {
                    pcQueue[h % (juce::uint32) kPcQueue].store (juce::jlimit (0, 127, m.getProgramChangeNumber()),
                                                               std::memory_order_relaxed);
                    pcHead.store (h + 1, std::memory_order_release);
                }
            }
        }
        else if (m.isController())
        {
            const int cc = juce::jlimit (0, 127, m.getControllerNumber());
            const int cval = juce::jlimit (0, 127, m.getControllerValue());
            if (cc == 123 || cc == 120)
            {
                // all notes off / all sound off drops a held MIDI arm at its own
                // sample position in the sub-block loop below.
            }
            ccLatest[(size_t) cc].store ((float) cval / 127.0f, std::memory_order_relaxed);
            // release pairs with the poll's acquire exchange: the value store above
            // must be visible before the dirty bit
            ccDirty[cc >> 6].fetch_or (1ull << (cc & 63), std::memory_order_release);

            // Offline renders never pump the message-thread timer, so apply the
            // controller here on the audio thread too (MIDI learn stays on the
            // message thread; the poll only confirms the value to the host).
            if (! learnArmed.load (std::memory_order_relaxed)
                && rawPtrs.cc_on != nullptr && rawPtrs.cc_on->load() > 0.5f)
            {
                const float v = (float) cval / 127.0f;
                // setValueNotifyingHost: this is the same path a VST3 host uses for
                // host-side automation on the audio thread (setValue alone does not
                // notify the APVTS adapter that owns the raw parameter atomics).
                ccApplied[cc >> 6].fetch_or (1ull << (cc & 63), std::memory_order_relaxed);
                const juce::uint8 live = defCcLive.load (std::memory_order_relaxed);
                if (auto* target = ccDirect[(size_t) cc].load (std::memory_order_acquire))
                    target->setValueNotifyingHost (v);
                else if (cc == 1 && gMixParam != nullptr && (live & 1) != 0)
                    gMixParam->setValueNotifyingHost (v);
                else if (cc == 74 && xyXParam != nullptr && (live & 2) != 0)
                    xyXParam->setValueNotifyingHost (v);
                else if (cc == 71 && xyYParam != nullptr && (live & 4) != 0)
                    xyYParam->setValueNotifyingHost (v);
                else if (cc == 11 && outGainParam != nullptr && (live & 8) != 0)
                    outGainParam->setValueNotifyingHost (outGainParam->convertTo0to1 (-24.0f + v * 36.0f));
            }
        }
    }
    // In-place deferred trigger iterator. No stack event table and no allocation:
    // the MidiBuffer is already sorted and its storage is owned by the host.
    auto pendingIt = midiMessages.begin();
    const auto pendingEnd = midiMessages.end();
    int pendingPos = 0;
    bool pendingAllOff = false, hasPending = false;
    auto advancePending = [&]() -> bool
    {
        while (pendingIt != pendingEnd)
        {
            const auto meta = *pendingIt;
            ++pendingIt;
            const auto msg = meta.getMessage();
            if (msg.isNoteOn (false))
            {
                pendingAllOff = false;
                pendingPos = juce::jlimit (0, numSamples - 1, meta.samplePosition);
                return true;
            }
            if (msg.isController() && (msg.getControllerNumber() == 123 || msg.getControllerNumber() == 120))
            {
                pendingAllOff = true;
                pendingPos = juce::jlimit (0, numSamples - 1, meta.samplePosition);
                return true;
            }
        }
        return false;
    };
    hasPending = advancePending();

    // ---- parameters ----
    const bool gOn = rawPtrs.g_on->load() > 0.5f;
    const bool fxOn = rawPtrs.fx_on->load() > 0.5f;
    const bool xyOn = rawPtrs.xy_on->load() > 0.5f;
    const float xyX = xyOn ? rawPtrs.xy_x->load() : 1.0f;
    const float xyY = xyOn ? rawPtrs.xy_y->load() : 1.0f;

    GlitchParams gp;
    gp.on = gOn;
    gp.mix = rawPtrs.g_mix->load() * xyY;
    gp.grid = (int) std::lround (rawPtrs.g_grid->load());
    gp.minLen = rawPtrs.g_minlen->load();
    gp.swing = rawPtrs.swing != nullptr ? rawPtrs.swing->load() : 0.0f;
    gp.maxLen = rawPtrs.g_maxlen->load();
    for (int k = 0; k < 8; ++k)
        gp.probs[(size_t) k] = rawPtrs.glProb[k]->load();
    gp.randPos = rawPtrs.g_randpos->load();
    gp.reverse = rawPtrs.g_reverse->load();
    gp.repeat = rawPtrs.g_repeat->load();
    gp.repeatLen = rawPtrs.g_repeatlen->load();
    gp.fire = rawPtrs.g_fire->load();
    gp.fade = rawPtrs.g_fade->load();
    gp.deterministic = rawPtrs.g_det->load() > 0.5f;
    gp.seed = (int) std::lround (rawPtrs.g_seed->load());
    gp.mask = (int) std::lround (rawPtrs.g_mask->load());
    gp.midiOnly = rawPtrs.g_midionly->load() > 0.5f;

    int types[kNumSlots];
    float p1[kNumSlots], p2[kNumSlots], mix[kNumSlots];
    for (int s = 0; s < kNumSlots; ++s)
    {
        types[s] = juce::jlimit (0, kNumFxTypes - 1, (int) std::lround (rawPtrs.type[s]->load()));
        p1[s] = rawPtrs.p1[s]->load();
        p2[s] = rawPtrs.p2[s]->load();
        mix[s] = rawPtrs.mix[s]->load();
    }

    const int seqBars = juce::jlimit (0, 4, (int) std::lround (rawPtrs.seq_bars->load()));
    const int loop16 = seqBars16ths[seqBars];

    int seqMasks[kNumSlots][kMaxBars];
    for (int s = 0; s < kNumSlots; ++s)
        for (int b = 0; b < kMaxBars; ++b)
            seqMasks[s][b] = (int) std::lround (rawPtrs.mask[s][b]->load());

    auto gatesAt = [&] (double pos16Now) -> uint32_t
    {
        const int64_t step16 = (int64_t) std::floor (pos16Now + 1.0e-7);
        int idx = (int) (step16 % loop16);
        if (idx < 0) idx += loop16;
        const int bar = idx / 16;
        const int bit = idx % 16;
        uint32_t g = 0;
        for (int s = 0; s < kNumSlots; ++s)
            if (((seqMasks[s][bar] >> bit) & 1) != 0)
                g |= (1u << s);
        return g;
    };

    // ---- input metering ----
    float inL = 0.0f, inR = 0.0f;
    for (int i = 0; i < numSamples; ++i)
    {
        inL = juce::jmax (inL, std::abs (L[i]));
        inR = juce::jmax (inR, std::abs (R[i]));
    }

    // ---- output gain ramp ----
    const float gainTarget = juce::Decibels::decibelsToGain (rawPtrs.out_gain->load());
    const float gainStep = (gainTarget - gainPrev) / (float) numSamples;
    float gainNow = gainPrev;

    // ---- sub-block loop split at glitch-grid and 16th boundaries ----
    const double grid16 = (double) gridStepIn16ths (juce::jlimit (0, 7, gp.grid));
    // Swing warps *when* the 16ths fall (odd 16ths late); the sequencer and the
    // glitch engine still see the straight logical position curPos.
    const double swingD = juce::jlimit (0.0, 0.5, (double) rawPtrs.swing->load() * 0.5);
    // Chain order (sanitised into a real permutation even under wild automation)
    int chainOrder[kNumSlots];
    {
        bool used[kNumSlots] = {};
        for (int pos = 0; pos < kNumSlots; ++pos)
        {
            int s = juce::jlimit (0, kNumSlots - 1, (int) std::lround (rawPtrs.ord[pos]->load()));
            if (used[s])
                for (int alt = 0; alt < kNumSlots; ++alt)
                    if (! used[alt]) { s = alt; break; }
            used[s] = true;
            chainOrder[pos] = s;
        }
    }
    int offset = 0;
    uint32_t lastGates = 0;

    while (offset < numSamples)
    {
        // apply any deferred note-on / all-notes-off due at this sample
        while (hasPending && pendingPos <= offset)
        {
            if (pendingAllOff)
                glitch.allNotesOff();
            else
                glitch.noteOn();
            hasPending = advancePending();
        }

        // curPos runs on straight time; the sequencer and the glitch engine see
        // the logical position (odd 16ths reached late when swing is on).
        const double lNow = invSwungPos (curPos, swingD);
        const double next16 = std::floor (lNow + 1.0e-9) + 1.0;
        const double nextGrid = (std::floor (lNow / grid16 + 1.0e-9) + 1.0) * grid16;
        const double nextB = juce::jmin (next16, nextGrid);
        double toNext = (swungPos (nextB, swingD) - curPos) * samplesPer16;
        if (toNext < 1.0) toNext = 1.0;
        int seg = (int) std::ceil (toNext - 1.0e-9);
        seg = juce::jlimit (1, numSamples - offset, seg);
        if (hasPending)
            seg = juce::jlimit (1, seg, pendingPos - offset);

        const uint32_t gates = gatesAt (lNow);
        lastGates = gates;

        glitch.process (L + offset, R + offset, seg, gp, lNow, samplesPer16);
        fxChain.process (L + offset, R + offset, seg, chainOrder, types, p1, p2, mix, gates, fxOn, xyX);

        for (int i = 0; i < seg; ++i)
        {
            gainNow += gainStep;
            L[offset + i] *= gainNow;
            R[offset + i] *= gainNow;
        }

        offset += seg;
        curPos += (double) seg / samplesPer16;
    }

    gainPrev = gainTarget;
    freePos16 = curPos;

    // ---- clip guard: zero-latency peak limiter, target -0.3 dBFS ------------
    // Instant attack, 50 ms release; identity (gain 1) below the threshold, so
    // normal levels stay bit-exact. Switching it off releases any held gain over
    // ~50 ms instead of snapping (no click on the toggle). Non-finite samples
    // (inf / NaN from a misbehaving upstream) are zeroed rather than passed on.
    // Peak before the guard, for the clip LED (the guard caps the output at
    // 0.9661 so the post-guard meter can never reach the clip threshold).
    {
        float pre = 0.0f;
        for (int i = 0; i < numSamples; ++i)
            pre = juce::jmax (pre, juce::jmax (std::abs (L[i]), std::abs (R[i])));
        uiOutPrePeak.store (juce::jmax (uiOutPrePeak.load(), pre));
    }
    const float rel50 = 1.0f - std::exp (-1.0f / (0.050f * (float) sr));
    if (! (rawPtrs.out_lim->load() > 0.5f))
    {
        // Clip guard off: still zero non-finite samples. Inf / NaN from upstream
        // used to pass straight through to the output (and the meter) when the
        // guard was bypassed.
        for (int i = 0; i < numSamples; ++i)
        {
            if (! std::isfinite (L[i])) L[i] = 0.0f;
            if (! std::isfinite (R[i])) R[i] = 0.0f;
        }
    }
    if (rawPtrs.out_lim->load() > 0.5f)
    {
        const float thr = 0.9661f;
        for (int i = 0; i < numSamples; ++i)
        {
            const float a = L[i], b = R[i];
            const float peak = juce::jmax (std::abs (a), std::abs (b));
            if (! (std::isfinite (a) && std::isfinite (b) && peak <= 1.0e6f))   // inf / NaN / absurd: silence the sample
            {
                L[i] = 0.0f;
                R[i] = 0.0f;
                limGain = 1.0f;
                continue;
            }
            const float want = peak > thr ? thr / peak : 1.0f;
            limGain = want < limGain ? want : limGain + (want - limGain) * rel50;
            L[i] = a * limGain;
            R[i] = b * limGain;
        }
    }
    else if (limGain < 0.9999f)
    {
        for (int i = 0; i < numSamples; ++i)
        {
            limGain += (1.0f - limGain) * rel50;
            L[i] *= limGain;
            R[i] *= limGain;
        }
        if (limGain > 0.9999f)
            limGain = 1.0f;
    }

    // ---- metering ----
    float outL = 0.0f, outR = 0.0f;
    for (int i = 0; i < numSamples; ++i)
    {
        outL = juce::jmax (outL, std::abs (L[i]));
        outR = juce::jmax (outR, std::abs (R[i]));
    }
    uiInPeakL.store (juce::jmax (uiInPeakL.load(), inL));
    uiInPeakR.store (juce::jmax (uiInPeakR.load(), inR));
    uiOutPeakL.store (juce::jmax (uiOutPeakL.load(), outL));
    uiOutPeakR.store (juce::jmax (uiOutPeakR.load(), outR));

    // mono output bus: fold the processed stereo pair back to the one channel
    if (monoOut)
    {
        auto* out = buffer.getWritePointer (0);
        for (int i = 0; i < numSamples; ++i)
            out[i] = 0.5f * (L[i] + R[i]);
    }

    // ---- shared UI state ----
    uiPos16.store (curPos);
    uiBpm.store (bpm);
    uiSamplesPer16.store (samplesPer16);
    uiPlaying.store (playing);
    uiGlitchActive.store (glitch.isActive());
    uiTriggerStep.store ((int) (glitch.getLastStepIdx() & 15));
    uiStep16.store ((int) (int64_t) std::floor (curPos + 1.0e-7));
    uiGateMask.store (lastGates);
}

// ---------------------------------------------------------------------------
void ModFxAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    // Serialise against setStateInformation / the timer's scene-bank edits: in VST3
    // the host's state calls are not guaranteed to arrive on the message thread.
    const juce::ScopedLock sl (stateLock);
    auto state = apvts.copyState();
    state.setProperty ("stateVersion", 3, nullptr);   // 3 = carries the SCENES bank
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void ModFxAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    const juce::ScopedLock sl (stateLock);
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
    {
        auto tree = readStateXml (*xml);
        scenePendingBits.store (0, std::memory_order_relaxed);   // a host state load trumps queued MIDI scenes
        pcTail.store (pcHead.load (std::memory_order_relaxed), std::memory_order_release);   // ... and queued program changes / CCs
        ccDirty[0].exchange (0, std::memory_order_acquire);
        ccDirty[1].exchange (0, std::memory_order_acquire);
        ccApplied[0].exchange (0, std::memory_order_acquire);
        ccApplied[1].exchange (0, std::memory_order_acquire);
        if (tree.isValid())
        {
            loadStateTree (tree);
            // A host-restored state that equals a factory preset shows that preset's
            // tick again (the sound IS unmodified); any other state has no tick.
            const int matched = hostProgramIndex;
            currentPresetIndex = matched >= 0 ? matched : -1;
            loadedPresetSnapshot = matched >= 0 ? apvts.copyState() : juce::ValueTree();
            // ...but the host program parameter must be truthful: loadStateTree has set
            // hostProgramIndex from matchFactoryPreset(), so getCurrentProgram() returns
            // the matching preset (it returned 0 whatever was loaded, and a host that
            // saved program 0 pushes it back through the VST3 program parameter, which
            // would reload preset 0 over the restored state).
            updateHostDisplay (juce::AudioProcessor::ChangeDetails().withNonParameterStateChanged (true)
                                                              .withProgramChanged (true));
            // A restored project starts with a fresh history.
            undoStack.clear();
            redoStack.clear();
        }
    }
}

juce::ValueTree ModFxAudioProcessor::readStateXml (const juce::XmlElement& xml)
{
    if (xml.getTagName() != "PARAMS")
        return {};
    auto tree = juce::ValueTree::fromXml (xml);
    // A real APVTS state always carries its parameter children; an empty
    // <PARAMS/> shell is treated as a broken preset rather than a reset.
    return tree.isValid() && tree.hasType ("PARAMS") && tree.getNumChildren() > 0
               ? tree : juce::ValueTree();
}

void ModFxAudioProcessor::loadStateTree (const juce::ValueTree& tree)
{
    if (! tree.isValid())
        return;
    auto t = tree.createCopy();
    // Parameters that did not exist when an older state / preset was written take
    // their defaults instead of leaking whatever the previous patch happened to hold.
    for (auto* p : getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p))
        {
            const auto id = rp->paramID;
            if (! t.getChildWithProperty ("id", id).isValid())
            {
                juce::ValueTree c { juce::Identifier (id) };
                c.setProperty ("id", id, nullptr);
                c.setProperty ("value", rp->convertFrom0to1 (rp->getDefaultValue()), nullptr);
                t.addChild (c, -1, nullptr);
            }
        }
    apvts.replaceState (t);
    // AudioParameterBool keeps the raw normalised float a host last wrote (e.g.
    // 0.583 from an automation curve) while convertFrom0to1 snaps it to 1. APVTS's
    // replaceState compares denormalised values, sees "equal" and skips the write,
    // so the parameter stayed at 0.583 while the state (and the audio) said 1
    // (pluginval strictness 10 "Plugin state restoration"). Re-apply any
    // parameter whose value still disagrees with the restored tree.
    for (auto* p : getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p))
        {
            const auto child = t.getChildWithProperty ("id", rp->paramID);
            const float defPlain = (float) rp->convertFrom0to1 (rp->getDefaultValue());
            // a malformed value (garbage text, NaN / Inf token, missing property) falls
            // back to the parameter default instead of parsing as 0 (= range minimum)
            const auto txt = child.getProperty ("value", juce::String (defPlain)).toString().trim();
            const bool numeric = txt.isNotEmpty() && txt.containsOnly ("0123456789+-.eE");
            const float saved = numeric ? (float) txt.getDoubleValue() : defPlain;
            const float want = juce::jlimit (0.0f, 1.0f, rp->convertTo0to1 (saved));
            if (std::abs (rp->getValue() - want) > 1e-6f)
                rp->setValueNotifyingHost (want);
        }
    ensureSceneBank();   // older states (and preset files without SCENES) start with 8 copies of the sound
    syncScenePollState();   // undo / state loads move scn_sel without meaning to recall
    hostProgramIndex = matchFactoryPreset();   // truthful getCurrentProgram() after any state load
    // withProgramChanged: the DAW program selector must follow undo / redo /
    // scene recall / user preset / A/B switch - JUCE only re-syncs the VST3
    // program parameter when this flag is set.
    updateHostDisplay (juce::AudioProcessor::ChangeDetails().withNonParameterStateChanged (true)
                                                  .withProgramChanged (true));
}

// After anything that reloads parameters wholesale (undo, redo, preset load, host
// state), the scene poll must treat the restored selector as "already applied".
// Without this, the next poll sees scn_sel != lastSceneSel and silently recalls
// the restored scene over the undone state.
void ModFxAudioProcessor::syncScenePollState()
{
    if (rawPtrs.scene_sel != nullptr)
        lastSceneSel = juce::jlimit (0, kNumScenes - 1, (int) std::lround (rawPtrs.scene_sel->load()));
    if (rawPtrs.scene_recall != nullptr)
        lastSceneRecall = rawPtrs.scene_recall->load() > 0.5f;
    if (rawPtrs.scene_store != nullptr)
        lastSceneStore = rawPtrs.scene_store->load() > 0.5f;
}

// ---------------------------------------------------------------------------
// Scenes: a SCENES child of the APVTS state holds 8 SCENE children, each with a
// trimmed copy of the sound (params only, no scene controls / locks / guard
// / auto-mutate rate). Because it lives inside the state tree, scenes are saved
// with host state, presets, A/B slots and undo snapshots automatically.
// ---------------------------------------------------------------------------
juce::ValueTree ModFxAudioProcessor::snapshotSound()
{
    auto state = apvts.copyState();
    for (int c = state.getNumChildren(); --c >= 0;)
    {
        const auto id = state.getChild (c).getProperty ("id").toString();
        if (id.isEmpty()
            || id == ids::scene_sel || id == ids::scene_store || id == ids::scene_recall || id == ids::scene_base
            || id == ids::lock_g || id == ids::lock_fx || id == ids::lock_seq
            || id == ids::out_lim || id == ids::r_auto
            || id == ids::cc_on || id == ids::scn_midi)   // MIDI config is global, not part of a sound
            state.removeChild (c, nullptr);
        else
        {
            bool isNote = false;                         // drag-out MIDI notes are export config too
            for (int s = 1; s <= kNumSlots; ++s)
                if (id == ids::midiNote (s))
                    isNote = true;
            if (isNote)
                state.removeChild (c, nullptr);
        }
    }
    state.removeProperty ("stateVersion", nullptr);
    state.removeProperty ("name", nullptr);
    return state;
}

void ModFxAudioProcessor::ensureSceneBank()
{
    auto& root = apvts.state;
    if (auto bank = root.getChildWithName ("SCENES"); bank.isValid())
    {
        // a complete bank needs exactly one populated SCENE per index 0..7;
        // a partial / hand-edited one is rebuilt from the current sound
        bool ok = bank.getNumChildren() == kNumScenes;
        for (int i = 0; i < kNumScenes && ok; ++i)
        {
            bool found = false;
            for (int c = 0; c < bank.getNumChildren(); ++c)
                if ((int) bank.getChild (c).getProperty ("index") == i && bank.getChild (c).getNumChildren() > 0)
                {
                    found = true;
                    break;
                }
            ok = found;
        }
        if (ok)
            return;
        root.removeChild (bank, nullptr);
    }
    auto sound = snapshotSound();
    juce::ValueTree bank ("SCENES");
    for (int i = 0; i < kNumScenes; ++i)
    {
        juce::ValueTree sc ("SCENE");
        sc.setProperty ("index", i, nullptr);
        sc.addChild (sound.createCopy(), -1, nullptr);
        bank.addChild (sc, -1, nullptr);
    }
    root.addChild (bank, -1, nullptr);
}

void ModFxAudioProcessor::storeScene (int index)
{
    if (index < 0 || index >= kNumScenes)
        return;
    ensureSceneBank();
    auto bank = apvts.state.getChildWithName ("SCENES");
    for (int c = 0; c < bank.getNumChildren(); ++c)
    {
        auto sc = bank.getChild (c);
        if ((int) sc.getProperty ("index") == index)
        {
            while (sc.getNumChildren() > 0)
                sc.removeChild (0, nullptr);
            sc.addChild (snapshotSound(), -1, nullptr);
            // the bank lives in the state tree, not in a parameter: tell the host
            // the non-parameter state changed so it marks the project dirty / saves
            updateHostDisplay (juce::AudioProcessor::ChangeDetails().withNonParameterStateChanged (true));
            return;
        }
    }
    juce::ValueTree sc ("SCENE");
    sc.setProperty ("index", index, nullptr);
    sc.addChild (snapshotSound(), -1, nullptr);
    bank.addChild (sc, -1, nullptr);
    updateHostDisplay (juce::AudioProcessor::ChangeDetails().withNonParameterStateChanged (true));
}

bool ModFxAudioProcessor::recallScene (int index)
{
    if (index < 0 || index >= kNumScenes)
        return false;
    ensureSceneBank();
    const auto bank = apvts.state.getChildWithName ("SCENES");
    juce::ValueTree sc;
    for (int c = 0; c < bank.getNumChildren(); ++c)
        if ((int) bank.getChild (c).getProperty ("index") == index)
        {
            sc = bank.getChild (c);
            break;
        }
    if (! sc.isValid() || sc.getNumChildren() == 0)
        return false;

    auto state = apvts.copyState();
    const auto& src = sc.getChild (0);
    bool changed = false;
    for (int c = 0; c < src.getNumChildren(); ++c)
    {
        const auto sChild = src.getChild (c);
        auto dChild = state.getChildWithProperty ("id", sChild.getProperty ("id"));
        if (dChild.isValid() && (double) dChild.getProperty ("value") != (double) sChild.getProperty ("value"))
        {
            dChild.setProperty ("value", sChild.getProperty ("value"), nullptr);
            changed = true;
        }
    }
    // the selection parameter follows the recalled scene
    auto selChild = state.getChildWithProperty ("id", juce::String (ids::scene_sel));
    const bool selChanged = selChild.isValid() && (int) selChild.getProperty ("value") != index;
    if (selChanged)
        selChild.setProperty ("value", index, nullptr);
    if (! changed && ! selChanged)
    {
        lastSceneSel = index;
        return true;                  // already on this scene: no undo step, no reload
    }
    pushUndo();                       // one undo step per real recall
    loadStateTree (state);
    lastSceneSel = index;
    return true;
}

void ModFxAudioProcessor::pollScenes()
{
    // 1. scene requests posted by the audio thread (MIDI notes / program change):
    //    a bitmask, lowest index first, so two notes in one block are not lost
    const juce::uint64 bits = scenePendingBits.exchange (0, std::memory_order_relaxed);
    for (int i = 0; i < kNumScenes; ++i)
        if ((bits & (1ull << i)) != 0)
            recallScene (i);

    // 2. host automation / UI moved the scene selector
    const int sel = juce::jlimit (0, kNumScenes - 1, (int) std::lround (rawPtrs.scene_sel->load()));
    if (sel != lastSceneSel)
    {
        if (! recallScene (sel))
            lastSceneSel = sel;
    }

    // 3. momentary RECALL / STORE triggers. Rising edge fires once and the latch
    //    stays TRUE until the parameter is seen at 0 again - a host lane that
    //    keeps re-asserting 1 therefore cannot retrigger on every tick. The
    //    parameter is also reset to 0 so UI buttons do not stay lit.
    const bool rec = rawPtrs.scene_recall->load() > 0.5f;
    if (rec && ! lastSceneRecall)
    {
        recallScene ((int) std::lround (rawPtrs.scene_sel->load()));
        setParamNorm (ids::scene_recall, 0.0f);
        lastSceneRecall = true;
    }
    else if (! rec)
        lastSceneRecall = false;

    const bool sto = rawPtrs.scene_store->load() > 0.5f;
    if (sto && ! lastSceneStore)
    {
        pushUndo();
        storeScene ((int) std::lround (rawPtrs.scene_sel->load()));
        setParamNorm (ids::scene_store, 0.0f);
        lastSceneStore = true;
    }
    else if (! sto)
        lastSceneStore = false;
}

// ---------------------------------------------------------------------------
// Factory presets (host programs) + user presets (.mfxp) + A/B slots
// ---------------------------------------------------------------------------
int ModFxAudioProcessor::getNumPresets() const
{
    return (int) factoryPresets().size();
}

juce::String ModFxAudioProcessor::getPresetName (int index) const
{
    const auto& list = factoryPresets();
    if (index < 0 || index >= (int) list.size())
        return {};
    return list[(size_t) index].name;
}

juce::String ModFxAudioProcessor::getPresetCategory (int index) const
{
    const auto& list = factoryPresets();
    if (index < 0 || index >= (int) list.size())
        return {};
    return list[(size_t) index].category != nullptr ? juce::String (list[(size_t) index].category) : juce::String();
}

juce::String ModFxAudioProcessor::getPresetTags (int index) const
{
    const auto& list = factoryPresets();
    if (index < 0 || index >= (int) list.size())
        return {};
    return list[(size_t) index].tags != nullptr ? juce::String (list[(size_t) index].tags) : juce::String();
}

juce::String ModFxAudioProcessor::getPresetBlurb (int index) const
{
    const auto& list = factoryPresets();
    if (index < 0 || index >= (int) list.size())
        return {};
    return list[(size_t) index].blurb;
}

int ModFxAudioProcessor::getNumPrograms()
{
    // Factory presets + one trailing "Custom" entry: getCurrentProgram() has to be
    // able to say "this sound is not a stored preset" (it used to report program 0,
    // Init Patch, so a reopened project with a custom sound showed Init in the DAW
    // and could reload Init over it).
    return juce::jmax (1, getNumPresets()) + 1;
}

int ModFxAudioProcessor::getCurrentProgram()
{
    // The program index is truthful at all times: an unmodified loaded preset reports
    // its own index, anything else is compared with the factory table and reports the
    // trailing "Custom" program when it matches nothing. (It used to report the preset
    // the sound started from after edits, and 0 = Init Patch for any non-factory
    // state, so a reopened project with a custom sound showed Init in the DAW.)
    const int matched = (currentPresetIndex >= 0 && isLoadedPresetUnmodified()) ? currentPresetIndex
                                                                                : matchFactoryPreset();
    return matched >= 0 ? matched : getNumPresets();
}
void ModFxAudioProcessor::setCurrentProgram (int index)
{
    if (index < 0 || index >= getNumPresets())
        return;                       // "Custom" is not a stored program: nothing to load
    loadFactoryPreset (index);
}

const juce::String ModFxAudioProcessor::getProgramName (int index)
{
    if (index == getNumPresets())
        return "Custom";
    return getPresetName (index);
}

void ModFxAudioProcessor::loadFactoryPreset (int index)
{
    const auto& list = factoryPresets();
    if (list.empty())
        return;
    index = juce::jlimit (0, (int) list.size() - 1, index);
    pushUndo();

    // Global MIDI configuration and performance state are never part of a preset:
    // cc_on, scn_midi, the scene base note, the output clip guard, the three LOCKS
    // and AUTO rate + DEPTH survive a factory preset / program change. The drag-out
    // notes mn1..6 are kept too unless this preset lists its own (MIDI kit presets
    // do). Init Patch (index 0) keeps them too: selecting Init in the DAW used to
    // switch MIDI CC control and scene recall OFF and clear the locks.
    juce::StringArray keepIds;
    keepIds.addArray ({ ids::cc_on, ids::scn_midi, ids::scene_base, ids::out_lim,
                        ids::lock_g, ids::lock_fx, ids::lock_seq, ids::r_auto, ids::r_depth });
    for (int s = 1; s <= kNumSlots; ++s)
    {
        const auto id = ids::midiNote (s);
        bool listed = false;
        for (const auto& kv : list[(size_t) index].params)
            listed = listed || id == kv.first;
        if (! listed)
            keepIds.add (id);
    }
    std::vector<float> keepVals ((size_t) keepIds.size(), 0.0f);
    for (int i = 0; i < keepIds.size(); ++i)
        if (auto* p = apvts.getParameter (keepIds[i]))
            keepVals[(size_t) i] = p->convertFrom0to1 (p->getValue());

    // Init patch first: every parameter back to its own default.
    for (auto* p : getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p))
            rp->setValueNotifyingHost (rp->getDefaultValue());

    for (const auto& kv : list[(size_t) index].params)
        if (auto* p = apvts.getParameter (kv.first))
            p->setValueNotifyingHost (p->convertTo0to1 (kv.second));

    for (int i = 0; i < keepIds.size(); ++i)
        if (auto* p = apvts.getParameter (keepIds[i]))
            p->setValueNotifyingHost (p->convertTo0to1 (keepVals[(size_t) i]));

    // factory presets carry no scenes of their own: reseed the bank from the new sound
    apvts.state.removeChild (apvts.state.getChildWithName ("SCENES"), nullptr);
    ensureSceneBank();
    syncScenePollState();   // the preset reset scn_sel to its default; that is not a recall request

    currentPresetIndex = index;
    hostProgramIndex = index;
    loadedPresetSnapshot = apvts.copyState();
    // tell the host the program changed too, not only the parameters: after a
    // preset load the DAW program selector used to stay on the previous program
    updateHostDisplay (juce::AudioProcessor::ChangeDetails().withNonParameterStateChanged (true)
                                                      .withProgramChanged (true));
}

// Which factory preset, if any, equals the current parameter values?
int ModFxAudioProcessor::matchFactoryPreset()
{
    const auto& list = factoryPresets();
    std::vector<juce::RangedAudioParameter*> sound;
    for (auto* p : getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p))
        {
            const auto id = rp->paramID;
            if (id == ids::cc_on || id == ids::scn_midi || id == ids::out_lim || id == ids::r_auto
                || id == ids::lock_g || id == ids::lock_fx || id == ids::lock_seq
                || id == ids::scene_sel || id == ids::scene_store || id == ids::scene_recall || id == ids::scene_base)
                continue;
            bool isNote = false;
            for (int s = 1; s <= kNumSlots; ++s)
                if (id == ids::midiNote (s))
                    isNote = true;
            if (! isNote)
                sound.push_back (rp);
        }

    for (int idx = 0; idx < (int) list.size(); ++idx)
    {
        bool ok = true;
        for (auto* rp : sound)
        {
            float wantPlain = (float) rp->convertFrom0to1 (rp->getDefaultValue());
            for (const auto& kv : list[(size_t) idx].params)
                if (rp->paramID == kv.first)
                {
                    wantPlain = kv.second;
                    break;
                }
            const float have = rp->getValue();
            const float want = juce::jlimit (0.0f, 1.0f, rp->convertTo0to1 (wantPlain));
            if (std::abs (have - want) > 2.0e-5f)
            {
                ok = false;
                break;
            }
        }
        if (ok)
            return idx;
    }
    return -1;
}

bool ModFxAudioProcessor::isLoadedPresetUnmodified()
{
    if (currentPresetIndex < 0 || ! loadedPresetSnapshot.isValid())
        return false;
    return loadedPresetSnapshot.isEquivalentTo (apvts.copyState());
}

juce::File ModFxAudioProcessor::userPresetFolder() const
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
               .getChildFile ("Moddy Audio")
               .getChildFile ("ModFX Pro")
               .getChildFile ("Presets");
}

juce::StringArray ModFxAudioProcessor::getUserPresetNames (juce::File folder) const
{
    if (folder == juce::File())
        folder = userPresetFolder();

    juce::StringArray names;
    for (const auto& f : folder.findChildFiles (juce::File::findFiles, false, "*.mfxp"))
        names.add (f.getFileNameWithoutExtension());
    names.sort (true);
    return names;
}

bool ModFxAudioProcessor::savePresetToFile (const juce::File& file)
{
    auto target = file.hasFileExtension ("mfxp") ? file : file.withFileExtension ("mfxp");
    if (target.getParentDirectory().createDirectory().failed())
        return false;

    auto state = apvts.copyState();
    state.setProperty ("stateVersion", 3, nullptr);   // same format as the host state blob
    auto xml = state.createXml();
    if (xml == nullptr)
        return false;
    return target.replaceWithText (xml->toString());
}

bool ModFxAudioProcessor::loadPresetFile (const juce::File& file)
{
    auto xml = juce::XmlDocument::parse (file);
    if (xml == nullptr)
        return false;
    auto tree = readStateXml (*xml);
    if (! tree.isValid())
        return false;

    pushUndo();
    loadStateTree (tree);
    currentPresetIndex = -1;
    loadedPresetSnapshot = juce::ValueTree();
    return true;
}

bool ModFxAudioProcessor::saveUserPreset (const juce::String& name, juce::File folder)
{
    if (folder == juce::File())
        folder = userPresetFolder();
    auto stem = juce::File::createLegalFileName (name.trim());
    if (stem.isEmpty())
        return false;
    return savePresetToFile (folder.getChildFile (stem + ".mfxp"));
}

void ModFxAudioProcessor::selectSceneOnly (int index)
{
    index = juce::jlimit (0, kNumScenes - 1, index);
    if (auto* p = apvts.getParameter (ids::scene_sel))
        p->setValueNotifyingHost (p->convertTo0to1 ((float) index));
    syncScenePollState();          // selection, not a recall request: the poll must not load it
}

bool ModFxAudioProcessor::loadUserPreset (const juce::String& name, juce::File folder)
{
    if (folder == juce::File())
        folder = userPresetFolder();
    // The menu lists raw file stems: try the exact name first (a preset saved by
    // the file dialog as "V2.1" or "Pad #3" has a legal file name that is not
    // createLegalFileName(stem) - re-deriving it made those presets unloadable).
    const auto exact = folder.getChildFile (name.trim() + ".mfxp");
    if (exact.existsAsFile())
        return loadPresetFile (exact);
    auto stem = juce::File::createLegalFileName (name.trim());
    if (stem.isEmpty())
        return false;
    auto f = folder.getChildFile (stem + ".mfxp");
    if (! f.existsAsFile())
        return false;
    return loadPresetFile (f);
}

void ModFxAudioProcessor::copyToOtherABSlot()
{
    abSlotState[1 - abSlotIndex] = apvts.copyState();
    updateHostDisplay (juce::AudioProcessor::ChangeDetails().withNonParameterStateChanged (true));
}

bool ModFxAudioProcessor::toggleAB()
{
    const int other = 1 - abSlotIndex;
    if (! abSlotState[other].isValid())
        return false;

    pushUndo();
    abSlotState[abSlotIndex] = apvts.copyState();   // capture the live sound in the slot we leave
    abSlotIndex = other;
    loadStateTree (abSlotState[abSlotIndex]);       // loadStateTree copies, so the stored copy stays intact
    currentPresetIndex = -1;
    loadedPresetSnapshot = juce::ValueTree();
    return true;
}

void ModFxAudioProcessor::setFreeBpm (double bpm) noexcept
{
    freeBpm.store (juce::jlimit (30.0, 300.0, bpm));
}

// ---------------------------------------------------------------------------
// Randomisation (message thread)
// ---------------------------------------------------------------------------
void ModFxAudioProcessor::setParamNorm (const juce::String& id, float norm)
{
    if (auto* p = apvts.getParameter (id))
        p->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, norm));
}

float ModFxAudioProcessor::rollStrength() const noexcept
{
    // r_int: 0 = SUBTLE, 1 = BOLD, 2 = TOTAL
    const int i = juce::jlimit (0, 2, (int) std::lround (rawPtrs.r_int != nullptr ? rawPtrs.r_int->load() : 1.0f));
    static constexpr float st[3] = { 0.40f, 0.85f, 1.0f };
    return st[i];
}

void ModFxAudioProcessor::setParamRolled (const juce::String& id, float targetNorm, float strength)
{
    auto* p = apvts.getParameter (id);
    if (p == nullptr)
        return;
    auto* raw = apvts.getRawParameterValue (id);
    const float cur = raw != nullptr ? p->convertTo0to1 (raw->load()) : targetNorm;
    const float target = juce::jlimit (0.0f, 1.0f, targetNorm);
    if (auto* ch = dynamic_cast<juce::AudioParameterChoice*> (p))
    {
        // choices move in whole steps; intensity caps the jump: SUBTLE +-1, BOLD +-2, TOTAL anywhere
        const int n = ch->choices.size();
        if (n > 1)
        {
            const int curIdx = juce::jlimit (0, n - 1, (int) std::lround (cur * (float) (n - 1)));
            const int tgtIdx = juce::jlimit (0, n - 1, (int) std::lround (target * (float) (n - 1)));
            const int maxStep = strength < 0.5f ? 1 : (strength < 0.95f ? 2 : n);
            const int step = juce::jlimit (-maxStep, maxStep, tgtIdx - curIdx);
            p->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, (float) (curIdx + step) / (float) (n - 1)));
            return;
        }
    }
    p->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, cur + (target - cur) * strength));
}

void ModFxAudioProcessor::rollGlitch()
{
    if (rawPtrs.lock_g != nullptr && rawPtrs.lock_g->load() > 0.5f)
        return;               // locked lane: no edit, so no undo step (and redo survives)
    pushUndo();
    rollGlitchImpl();
}

void ModFxAudioProcessor::rollFx()
{
    if (rawPtrs.lock_fx != nullptr && rawPtrs.lock_fx->load() > 0.5f)
        return;
    pushUndo();
    rollFxImpl();
}

void ModFxAudioProcessor::rollSteps()
{
    // rollStepsImpl rolls the glitch trigger pattern (lock_g) and the slot step
    // masks (lock_seq): only a no-op when both are locked.
    const bool lg = rawPtrs.lock_g != nullptr && rawPtrs.lock_g->load() > 0.5f;
    const bool ls = rawPtrs.lock_seq != nullptr && rawPtrs.lock_seq->load() > 0.5f;
    if (lg && ls)
        return;
    pushUndo();
    rollStepsImpl();
}

void ModFxAudioProcessor::randomiseAll()
{
    const bool lg = rawPtrs.lock_g != nullptr && rawPtrs.lock_g->load() > 0.5f;
    const bool lf = rawPtrs.lock_fx != nullptr && rawPtrs.lock_fx->load() > 0.5f;
    const bool ls = rawPtrs.lock_seq != nullptr && rawPtrs.lock_seq->load() > 0.5f;
    if (lg && lf && ls)
        return;
    pushUndo();               // one undo step for all three rolls
    if (! lg) rollGlitchImpl();
    if (! lf) rollFxImpl();
    if (! ls) rollStepsImpl();
}

// Randomise intensity (r_int): SUBTLE pulls each setting 40 % of the way to
// the rolled value, BOLD 85 %, TOTAL takes it in full. Locks keep their lane
// exactly as it is (lock_g = glitch engine + trigger pattern, lock_fx = slot
// types/params, lock_seq = slot step masks).

void ModFxAudioProcessor::rollGlitchImpl()
{
    if (rawPtrs.lock_g->load() > 0.5f)
        return;

    const float st = rollStrength();
    auto r = [this] { return rng.nextFloat(); };

    setParamRolled (ids::g_mix, 0.30f + r() * 0.65f, st);
    setParamRolled (ids::g_grid, (float) rng.nextInt (8) / 7.0f, st);

    const float mn = r() * 0.35f;
    const float mx = juce::jmin (1.0f, mn + 0.25f + r() * 0.7f);
    setParamRolled (ids::g_minlen, mn, st);
    setParamRolled (ids::g_maxlen, mx, st);

    for (int k = 0; k < 8; ++k)
        setParamRolled (ids::glProb (k), r() * r() * 0.9f + 0.02f, st);

    setParamRolled (ids::g_randpos, r() * 0.45f, st);
    setParamRolled (ids::g_reverse, r() * 0.65f, st);
    setParamRolled (ids::g_repeat, 0.25f + r() * 0.65f, st);
    setParamRolled (ids::g_repeatlen, r() * 0.4f, st);
    setParamRolled (ids::g_fire, 0.55f + r() * 0.45f, st);
    setParamRolled (ids::g_fade, 0.08f + r() * 0.3f, st);

    if (auto* p = apvts.getParameter (ids::g_seed))
        p->setValueNotifyingHost (p->convertTo0to1 ((float) rng.nextInt (90000) + 1));
}

void ModFxAudioProcessor::rollFxImpl()
{
    if (rawPtrs.lock_fx->load() > 0.5f)
        return;

    const float st = rollStrength();
    for (int s = 0; s < kNumSlots; ++s)
    {
        const float t = rng.nextFloat() < 0.88f ? (float) (1 + rng.nextInt (kNumFxTypes - 1)) / (float) (kNumFxTypes - 1) : 0.0f;
        setParamRolled (ids::type (s + 1), t, st);
        setParamRolled (ids::p1 (s + 1), rng.nextFloat(), st);
        setParamRolled (ids::p2 (s + 1), rng.nextFloat(), st);
        setParamRolled (ids::mix (s + 1), 0.35f + rng.nextFloat() * 0.65f, st);
    }
}

// Keep a share of the old bits so SUBTLE / BOLD leave the groove recognisable;
// TOTAL takes the rolled mask as is.
static int blendMask (int cur, int rolled, float strength, juce::Random& rng)
{
    if (strength >= 0.999f)
        return rolled;
    int m = 0;
    for (int b = 0; b < 16; ++b)
    {
        const bool keepOld = rng.nextFloat() > strength;
        const bool bit = keepOld ? (((cur >> b) & 1) != 0) : (((rolled >> b) & 1) != 0);
        if (bit)
            m |= (1 << b);
    }
    return m;
}

void ModFxAudioProcessor::rollStepsImpl()
{
    const float st = rollStrength();

    // glitch trigger pattern (locked with the glitch engine)
    if (rawPtrs.lock_g->load() <= 0.5f)
    {
        const float dens = 0.40f + rng.nextFloat() * 0.45f;
        int m = 0;
        for (int b = 0; b < 16; ++b)
            if (rng.nextFloat() < dens)
                m |= (1 << b);
        if (m == 0) m = 0x8421;
        if (auto* p = apvts.getParameter (ids::g_mask))
        {
            const int cur = (int) std::lround (rawPtrs.g_mask->load());
            p->setValueNotifyingHost (p->convertTo0to1 ((float) blendMask (cur, m, st, rng)));
        }
    }

    if (rawPtrs.lock_seq->load() > 0.5f)
        return;

    for (int s = 0; s < kNumSlots; ++s)
    {
        const float dens = 0.15f + rng.nextFloat() * 0.45f;
        for (int b = 0; b < kMaxBars; ++b)
        {
            int m = 0;
            for (int k = 0; k < 16; ++k)
                if (rng.nextFloat() < dens)
                    m |= (1 << k);
            if (m == 0 && rng.nextFloat() < 0.4f)
                m = 1 << rng.nextInt (16);
            if (auto* p = apvts.getParameter (ids::mask (s + 1, b)))
            {
                const int cur = (int) std::lround (rawPtrs.mask[s][b]->load());
                p->setValueNotifyingHost (p->convertTo0to1 ((float) blendMask (cur, m, st, rng)));
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Undo / Redo (message thread)
// ---------------------------------------------------------------------------
void ModFxAudioProcessor::pushUndo()
{
    undoStack.push_back (UndoState { apvts.copyState(), { abSlotState[0], abSlotState[1] }, abSlotIndex });
    while ((int) undoStack.size() > kMaxUndo)
        undoStack.erase (undoStack.begin());
    redoStack.clear();
}

bool ModFxAudioProcessor::undo()
{
    if (undoStack.empty())
        return false;

    redoStack.push_back (UndoState { apvts.copyState(), { abSlotState[0], abSlotState[1] }, abSlotIndex });
    while ((int) redoStack.size() > kMaxUndo)
        redoStack.erase (redoStack.begin());

    const auto e = undoStack.back();
    undoStack.pop_back();
    abSlotState[0] = e.ab[0];
    abSlotState[1] = e.ab[1];
    abSlotIndex = e.abIndex;
    loadStateTree (e.params);
    currentPresetIndex = -1;
    loadedPresetSnapshot = juce::ValueTree();
    return true;
}

bool ModFxAudioProcessor::redo()
{
    if (redoStack.empty())
        return false;

    undoStack.push_back (UndoState { apvts.copyState(), { abSlotState[0], abSlotState[1] }, abSlotIndex });
    while ((int) undoStack.size() > kMaxUndo)
        undoStack.erase (undoStack.begin());

    const auto e = redoStack.back();
    redoStack.pop_back();
    abSlotState[0] = e.ab[0];
    abSlotState[1] = e.ab[1];
    abSlotIndex = e.abIndex;
    loadStateTree (e.params);
    currentPresetIndex = -1;
    loadedPresetSnapshot = juce::ValueTree();
    return true;
}

// ---------------------------------------------------------------------------
// Auto mutate (message thread)
// ---------------------------------------------------------------------------
void ModFxAudioProcessor::timerCallback()
{
    const juce::ScopedLock sl (stateLock);
    pollScenes();
    pollMidiControl();
    timerCallbackAutoMutate();
}

// MIDI control poll (message thread). Program change selects a factory preset.
// Controllers: the first CC seen while MIDI learn is armed binds to the armed
// parameter and is consumed; otherwise each dirty CC is applied once - learned
// map first, else the default performance map (CC 1 -> glitch MIX, CC 74 -> XY X,
// CC 71 -> XY Y, CC 11 -> OUTPUT -24..+12 dB). cc_on is the master gate: off
// consumes and drops every CC. These are performance writes, not undo steps.
void ModFxAudioProcessor::pollMidiControl()
{
    // ---- program change -> factory preset (0-based), in arrival order ----
    {
        juce::uint32 tail = pcTail.load (std::memory_order_relaxed);
        const juce::uint32 head = pcHead.load (std::memory_order_acquire);
        while (tail != head)
        {
            const int pc = pcQueue[tail % (juce::uint32) kPcQueue].load (std::memory_order_relaxed);
            ++tail;
            if (pc >= 0 && pc < getNumPresets())
                loadFactoryPreset (pc);  // pushes one undo step, reseeds scenes, syncs the poll state
        }
        pcTail.store (tail, std::memory_order_release);
    }

    juce::uint64 applied[2] = { ccApplied[0].exchange (0, std::memory_order_acquire),
                               ccApplied[1].exchange (0, std::memory_order_acquire) };
    const juce::uint64 d0 = ccDirty[0].exchange (0, std::memory_order_acquire);
    const juce::uint64 d1 = ccDirty[1].exchange (0, std::memory_order_acquire);
    if ((d0 | d1) == 0)
        return;

    juce::uint64 bits[2] = { d0, d1 };

    // ---- MIDI learn: the lowest CC in this batch binds to the armed parameter ----
    if (learnArmed.load (std::memory_order_relaxed) && learnParamId.isNotEmpty())
    {
        int first = -1;
        for (int cc = 0; cc < 128 && first < 0; ++cc)
            if ((bits[cc >> 6] & (1ull << (cc & 63))) != 0)
                first = cc;

        const auto target = learnParamId;
        learnParamId.clear();
        learnArmed.store (false, std::memory_order_relaxed);
        if (first >= 0)
        {
            setParamCcMapping (target, first);
            bits[first >> 6] &= ~(1ull << (first & 63));   // the learning CC is consumed
            persistMidiMap();
            for (const auto& l : midiMapChangedListeners)
                if (l.second)
                    l.second();
        }
    }

    if (rawPtrs.cc_on != nullptr && rawPtrs.cc_on->load() <= 0.5f)
        return;                          // master gate off: values consumed and dropped

    // The audio thread applied the CCs it saw (that is what makes offline renders
    // work). This poll then only confirms the value to the host - and only when the
    // parameter still holds that value: if a knob or host automation moved it since
    // (the poll can run up to 15 ms late), the newer value wins. CCs the audio thread
    // did not apply (received while MIDI learn was armed) are applied here as before.
    auto confirmIfUnchanged = [this] (juce::RangedAudioParameter* p, float norm)
    {
        if (p != nullptr && std::abs (p->getValue() - norm) < 1.0e-4f)
            p->setValueNotifyingHost (norm);
    };

    for (int cc = 0; cc < 128; ++cc)
    {
        if ((bits[cc >> 6] & (1ull << (cc & 63))) == 0)
            continue;

        const float v = ccLatest[(size_t) cc].load (std::memory_order_relaxed);
        const bool appliedByAudio = (applied[cc >> 6] & (1ull << (cc & 63))) != 0;
        const auto& pid = ccToParam[(size_t) cc];

        if (pid.isNotEmpty())
        {
            if (auto* p = apvts.getParameter (pid))
            {
                if (appliedByAudio) confirmIfUnchanged (p, v);
                else                p->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, v));
            }
            continue;
        }

        const juce::uint8 live = defCcLive.load (std::memory_order_relaxed);
        switch (cc)
        {
            case 1:
                if ((live & 1) == 0) break;
                if (appliedByAudio) confirmIfUnchanged (gMixParam, v);
                else                setParamNorm (ids::g_mix, v);
                break;
            case 74:
                if ((live & 2) == 0) break;
                if (appliedByAudio) confirmIfUnchanged (xyXParam, v);
                else                setParamNorm (ids::xy_x, v);
                break;
            case 71:
                if ((live & 4) == 0) break;
                if (appliedByAudio) confirmIfUnchanged (xyYParam, v);
                else                setParamNorm (ids::xy_y, v);
                break;
            case 11:
                if ((live & 8) != 0 && outGainParam != nullptr)
                {
                    const float norm = outGainParam->convertTo0to1 (-24.0f + v * 36.0f);
                    if (appliedByAudio) confirmIfUnchanged (outGainParam, norm);
                    else                outGainParam->setValueNotifyingHost (norm);
                }
                break;
            default: break;
        }
    }
}

// ---------------------------------------------------------------------------
// MIDI CC learn: per-user learned map (CC -> parameter id)
// ---------------------------------------------------------------------------
void ModFxAudioProcessor::armMidiLearn (const juce::String& paramId)
{
    if (apvts.getParameter (paramId) == nullptr)
        return;
    if (learnArmed.load (std::memory_order_relaxed) && learnParamId == paramId)
    {
        cancelMidiLearn();               // clicking MIDI Learn again cancels
        return;
    }
    learnParamId = paramId;
    // a CC that arrived before the user clicked MIDI Learn is not "the next CC":
    // apply anything already queued first (so an in-flight knob move is not lost),
    // then clear the latches - only CCs arriving after this point can bind.
    if (! learnArmed.load (std::memory_order_relaxed))
        pollMidiControl();
    ccDirty[0].exchange (0, std::memory_order_acquire);
    ccDirty[1].exchange (0, std::memory_order_acquire);
    ccApplied[0].exchange (0, std::memory_order_acquire);
    ccApplied[1].exchange (0, std::memory_order_acquire);
    learnParamId = paramId;             // pollMidiControl cannot clear it (we were not armed)
    learnArmed.store (true, std::memory_order_relaxed);
}

void ModFxAudioProcessor::cancelMidiLearn()
{
    learnParamId.clear();
    learnArmed.store (false, std::memory_order_relaxed);
}

bool ModFxAudioProcessor::midiLearnArmedFor (const juce::String& paramId) const
{
    return learnArmed.load (std::memory_order_relaxed) && learnParamId == paramId;
}

int ModFxAudioProcessor::learnedCcForParam (const juce::String& paramId) const
{
    if (paramId.isEmpty())
        return -1;                    // ccToParam[0] is empty too - never match an empty id
    for (int cc = 0; cc < 128; ++cc)
        if (ccToParam[(size_t) cc] == paramId)
            return cc;
    return -1;
}

int ModFxAudioProcessor::defaultCcForParam (const juce::String& paramId)
{
    if (paramId == ids::g_mix)    return 1;
    if (paramId == ids::xy_x)     return 74;
    if (paramId == ids::xy_y)     return 71;
    if (paramId == ids::out_gain) return 11;
    return -1;
}

int ModFxAudioProcessor::effectiveCcForParam (const juce::String& paramId) const
{
    if (paramId.isEmpty())
        return -1;
    const int learned = learnedCcForParam (paramId);
    if (learned >= 0)
        return learned;

    const int def = defaultCcForParam (paramId);
    if (def < 0)
        return -1;
    // a learned mapping on the default CC replaces it for that CC number
    return ccToParam[(size_t) def].isEmpty() ? def : -1;
}

juce::String ModFxAudioProcessor::paramForCc (int cc) const
{
    if (cc < 0 || cc > 127)
        return {};
    return ccToParam[(size_t) cc];
}

bool ModFxAudioProcessor::setParamCcMapping (const juce::String& paramId, int cc)
{
    if (apvts.getParameter (paramId) == nullptr || cc < -1 || cc > 127)
        return false;

    // one parameter -> one CC: drop its previous learned CC
    for (int i = 0; i < 128; ++i)
        if (ccToParam[(size_t) i] == paramId)
            ccToParam[(size_t) i].clear();

    if (cc >= 0)
        ccToParam[(size_t) cc] = paramId;   // one CC -> one parameter: replaces the old owner

    rebuildCcDirect();
    return true;
}

// Mirror the learned map into the audio-thread pointer table (acquire/release).
void ModFxAudioProcessor::rebuildCcDirect()
{
    for (int i = 0; i < 128; ++i)
        ccDirect[(size_t) i].store (ccToParam[(size_t) i].isNotEmpty()
                                        ? apvts.getParameter (ccToParam[(size_t) i]) : nullptr,
                                    std::memory_order_release);
    // The four default CCs only stay live while neither their CC number nor their
    // parameter has been re-mapped - a learned CC is the one and only CC for that
    // parameter (before, learning g_mix to CC 7 left CC 1 still moving it).
    juce::uint8 live = 0;
    if (ccToParam[1].isEmpty()  && learnedCcForParam (ids::g_mix) < 0)    live |= 1;
    if (ccToParam[74].isEmpty() && learnedCcForParam (ids::xy_x) < 0)     live |= 2;
    if (ccToParam[71].isEmpty() && learnedCcForParam (ids::xy_y) < 0)     live |= 4;
    if (ccToParam[11].isEmpty() && learnedCcForParam (ids::out_gain) < 0) live |= 8;
    defCcLive.store (live, std::memory_order_relaxed);
}

void ModFxAudioProcessor::addMidiMapChangedListener (const void* token, std::function<void()> callback)
{
    midiMapChangedListeners.emplace_back (token, std::move (callback));
}

void ModFxAudioProcessor::removeMidiMapChangedListener (const void* token)
{
    midiMapChangedListeners.erase (std::remove_if (midiMapChangedListeners.begin(), midiMapChangedListeners.end(),
                                                   [token] (const auto& l) { return l.first == token; }),
                                   midiMapChangedListeners.end());
}

juce::String ModFxAudioProcessor::serializeMidiMap() const
{
    juce::StringArray parts;
    for (int cc = 0; cc < 128; ++cc)
        if (ccToParam[(size_t) cc].isNotEmpty())
            parts.add (juce::String (cc) + "=" + ccToParam[(size_t) cc]);
    return parts.joinIntoString (";");
}

void ModFxAudioProcessor::restoreMidiMap (const juce::String& text)
{
    for (auto& s : ccToParam)
        s.clear();
    rebuildCcDirect();

    for (const auto& part : juce::StringArray::fromTokens (text, ";", ""))
    {
        const int eq = part.indexOfChar ('=');
        if (eq <= 0)
            continue;
        const auto ccTok = part.substring (0, eq).trim();
        const int cc = ccTok.getIntValue();
        const auto pid = part.substring (eq + 1).trim();
        if (ccTok.isEmpty() || ! ccTok.containsOnly ("0123456789") || cc < 0 || cc > 127
            || apvts.getParameter (pid) == nullptr)
            continue;                       // blank token / junk / unknown id: ignore the entry
        if (learnedCcForParam (pid) >= 0)
            continue;                       // one CC per parameter: the first entry wins
        setParamCcMapping (pid, cc);
    }
}

void ModFxAudioProcessor::loadMidiMap (juce::PropertiesFile& props)
{
    restoreMidiMap (props.getValue ("midiCcMap", {}));
}

void ModFxAudioProcessor::saveMidiMap (juce::PropertiesFile& props) const
{
    props.setValue ("midiCcMap", serializeMidiMap());
}

void ModFxAudioProcessor::persistMidiMap()
{
#ifndef MFX_TEST_HARNESS
    saveMidiMap (appSettings());
    appSettings().saveIfNeeded();
#endif
}

void ModFxAudioProcessor::flushMidiMapToSettings()
{
    persistMidiMap();           // same harness guard as the learn path
}

// ---------------------------------------------------------------------------
// MIDI drag-out: the step pattern as a standard MIDI file
// ---------------------------------------------------------------------------
juce::MidiFile ModFxAudioProcessor::buildPatternMidiFile (double bpm) const
{
    juce::MidiFile mf;
    const int tpq = 480;
    mf.setTicksPerQuarterNote (tpq);
    bpm = juce::jlimit (20.0, 400.0, bpm);

    juce::MidiMessageSequence header;
    header.addEvent (juce::MidiMessage::tempoMetaEvent ((int) std::llround (60.0e6 / bpm)), 0.0);
    header.addEvent (juce::MidiMessage::timeSignatureMetaEvent (4, 4), 0.0);
    header.addEvent (juce::MidiMessage::endOfTrack(), 0.0);
    mf.addTrack (header);

    const int sixteenthTicks = tpq / 4;
    const int seqBars = juce::jlimit (0, 4, (int) std::lround (rawPtrs.seq_bars->load()));
    const int loop16 = seqBars16ths[seqBars];

    for (int s = 0; s < kNumSlots; ++s)
    {
        const int type = juce::jlimit (0, kNumFxTypes - 1, (int) std::lround (rawPtrs.type[s]->load()));
        if (type == 0)
            continue;                    // an idle slot plays nothing

        bool gated[64] = {};
        int gatedCount = 0;
        for (int i = 0; i < loop16; ++i)
        {
            const int bar = i / 16, bit = i % 16;
            const int m = (int) std::lround (rawPtrs.mask[s][bar]->load());
            gated[i] = ((m >> bit) & 1) != 0;
            gatedCount += gated[i] ? 1 : 0;
        }
        if (gatedCount == 0)
            continue;

        const int note = juce::jlimit (0, 127, (int) std::lround (rawPtrs.midiNote[s]->load()));
        juce::MidiMessageSequence track;

        auto addRun = [&] (int startStep, int lenSteps)
        {
            const double onTicks = (double) startStep * sixteenthTicks;
            const double offTicks = (double) (startStep + lenSteps) * sixteenthTicks;
            track.addEvent (juce::MidiMessage::noteOn (1, note, (juce::uint8) 100), onTicks);
            track.addEvent (juce::MidiMessage::noteOff (1, note), offTicks);
        };

        if (gatedCount == loop16)
        {
            addRun (0, loop16);          // every step gated: one note across the loop
        }
        else
        {
            for (int i = 0; i < loop16; ++i)
            {
                if (! gated[i] || gated[(i + loop16 - 1) % loop16])
                    continue;            // not the start of a circular run
                int len = 0;
                while (len < loop16 && gated[(i + len) % loop16])
                    ++len;
                addRun (i, len);
            }
        }

        track.updateMatchedPairs();
        // A circular run can ring past the loop end (e.g. steps 15+0 -> off at
        // 17 sixteenths); the end-of-track meta must stay the LAST event.
        track.addEvent (juce::MidiMessage::endOfTrack(),
                        juce::jmax ((double) loop16 * sixteenthTicks, track.getEndTime()));
        mf.addTrack (track);
    }

    return mf;
}

bool ModFxAudioProcessor::exportPatternMidi (const juce::File& file, double bpm) const
{
    juce::FileOutputStream os (file);
    if (! os.openedOk())
        return false;
    const auto mf = buildPatternMidiFile (bpm);
    const bool ok = mf.writeTo (os, 1);
    os.flush();
    return ok && os.getStatus().wasOk();
}

void ModFxAudioProcessor::timerCallbackAutoMutate()
{
    const int rateIdx = (int) std::lround (rawPtrs.r_auto->load());
    const double pos = uiPos16.load();

    // Gate on the sequencer position advancing, not on the host transport: the
    // sequencer is free-running when the transport is stopped (and in the
    // Standalone app, whose player reports no isPlaying/PPQ at all), and AUTO
    // MUTATE was dead there.
    if (rateIdx <= 0)
    {
        lastAutoPos16 = pos;
        return;
    }

    const int interval = autoRate16ths[juce::jlimit (0, 5, rateIdx)];
    const double idx = std::floor (pos / interval);
    const double lastIdx = std::floor (lastAutoPos16 / interval);

    if (idx <= lastIdx)
        return;

    lastAutoPos16 = pos;
    // AUTO MUTATE deliberately pushes no undo step: the 32-deep undo stack used to
    // fill with auto-mutate passes in about 32 seconds, pushing the user's own edits
    // out. Ctrl+Z undoes the user's last manual change.

    const float depth = juce::jlimit (0.0f, 1.0f, rawPtrs.r_depth->load());
    auto chance = [this] (float p) { return rng.nextFloat() < p; };
    auto nudge = [this, depth] (const juce::String& id, float amount)
    {
        if (auto* p = apvts.getParameter (id))
            p->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, p->getValue() + (rng.nextFloat() * 2.0f - 1.0f) * amount * depth));
    };

    if (chance (0.35f)) nudge (ids::g_mix, 0.5f);
    if (chance (0.35f)) nudge (ids::g_reverse, 0.5f);
    if (chance (0.35f)) nudge (ids::g_repeat, 0.5f);
    if (chance (0.35f)) nudge (ids::g_randpos, 0.5f);
    if (chance (0.35f)) nudge (ids::g_fire, 0.4f);
    for (int k = 0; k < 8; ++k)
        if (chance (0.20f))
            nudge (ids::glProb (k), 0.6f);

    for (int s = 0; s < kNumSlots; ++s)
    {
        if (chance (0.55f))
        {
            nudge (ids::p1 (s + 1), 0.55f);
            nudge (ids::p2 (s + 1), 0.55f);
            nudge (ids::mix (s + 1), 0.45f);
        }
        if (chance (0.06f))
        {
            const float t = (float) (1 + rng.nextInt (kNumFxTypes - 1)) / (float) (kNumFxTypes - 1);
            setParamNorm (ids::type (s + 1), t);
        }
    }

    if (chance (0.25f))
    {
        for (int k = 0; k < 16; ++k)
            if (chance (0.15f))
            {
                if (auto* p = apvts.getParameter (ids::g_mask))
                {
                    const int cur = (int) std::lround (p->convertFrom0to1 (p->getValue()));
                    p->setValueNotifyingHost (p->convertTo0to1 ((float) (cur ^ (1 << k))));
                }
                break;
            }
    }
}

} // namespace mfx

// ---------------------------------------------------------------------------
// Plugin factory
// ---------------------------------------------------------------------------
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new mfx::ModFxAudioProcessor();
}
