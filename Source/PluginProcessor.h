#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "dsp/Params.h"
#include "dsp/GlitchEngine.h"
#include "dsp/FxChain.h"
#include "dsp/Presets.h"
#include <array>
#include <atomic>
#include <vector>

namespace mfx
{

// Per-user UI/MIDI settings file (%APPDATA%\Moddy Audio\ModFX Pro.settings.ini).
// One shared instance for the processor and the editor (never in the plugin state).
juce::PropertiesFile& appSettings();

class ModFxAudioProcessor : public juce::AudioProcessor,
                                private juce::Timer
{
public:
    ModFxAudioProcessor();
    ~ModFxAudioProcessor() override;

    // ---- AudioProcessor ----
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "ModFX Pro"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 20.0; }   // worst-case ring: 1 s delay at high feedback rings well past 6 s (the old value)   // delay 1 s x fb 0.92 + FDN can ring past 3 s

    // Drive-slot latency (base samples): the 2x oversampler's integer round trip,
    // 4 at every sample rate. The plugin reports ZERO latency (setLatencySamples
    // is never called): 17 of the 18 effects are sample-aligned, and only the
    // Drive slot's output is 4 samples late (0.083 ms @ 48 kHz) - wet and dry are
    // mixed inside the oversampled domain, so Drive's own MIX has no comb. Kept
    // as an accessor so the tests (and a future readout) can name the number
    // instead of hard-coding it; see README "Latency".
    int driveLatencySamples() const noexcept { return fxChain.latencySamples(); }

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram (int) override;
    const juce::String getProgramName (int) override;
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // ---- Scenes (message thread): 8 MIDI-recallable setups, saved with the preset ----
    juce::ValueTree snapshotSound();           // current sound minus scene / utility params
    void ensureSceneBank();                    // fills SCENES (8 copies of the sound) when absent
    void storeScene (int index);               // capture the current sound into scene 0..7
    bool recallScene (int index);              // merge a stored scene in; pushes one undo step
    void selectSceneOnly (int index);          // move scn_sel without recalling (STORE target)
    void pollScenes();                         // recall/store triggers + pending MIDI note
    void syncScenePollState();                 // after undo/preset/state loads: do not re-fire a recall

    // ---- MIDI control (message thread): CC map + MIDI learn, polled from the timer ----
    void pollMidiControl();                    // applies CC values latched by the audio thread, PC -> preset

    // ---- MIDI CC learn (per parameter) ----
    // The learned map (CC number -> parameter id) is per-user: it lives in the
    // settings file, never in the plugin state. One CC per parameter and one
    // parameter per CC. A learned CC overrides the default performance map for
    // that CC number; cc_on gates all CC control (default + learned).
    void armMidiLearn (const juce::String& paramId);
    void cancelMidiLearn();
    bool midiLearnArmed() const noexcept { return learnArmed.load (std::memory_order_relaxed); }
    bool midiLearnArmedFor (const juce::String& paramId) const;
    int  learnedCcForParam (const juce::String& paramId) const;   // -1 = none
    int  effectiveCcForParam (const juce::String& paramId) const; // learned, else default map
    juce::String paramForCc (int cc) const;                       // learned mapping only
    bool setParamCcMapping (const juce::String& paramId, int cc); // cc -1 clears the learned mapping
    juce::String serializeMidiMap() const;                        // "74=g_mix;71=xy_x"
    void restoreMidiMap (const juce::String& text);
    void loadMidiMap (juce::PropertiesFile&);
    void saveMidiMap (juce::PropertiesFile&) const;
    static int defaultCcForParam (const juce::String& paramId);   // -1 = none (CC 1 / 74 / 71 / 11)
    void flushMidiMapToSettings();                                // persist the learned map (harness-guarded)
    // Editor refresh hooks for MIDI map changes (learn done / clear), one entry
    // per open editor: closing one editor must not remove another's hook.
    void addMidiMapChangedListener (const void* token, std::function<void()> callback);
    void removeMidiMapChangedListener (const void* token);

    // ---- MIDI drag-out: the step pattern as a standard MIDI file ----
    // Per active slot (type != Off): one note per run of consecutive gated 16ths
    // over the LOOP BARS length, note number = mn<N> (default 60 + (slot-1)*12),
    // 480 ticks per quarter, tempo = bpm, 16th = 125 ms at 120 BPM.
    juce::MidiFile buildPatternMidiFile (double bpm) const;
    bool exportPatternMidi (const juce::File& file, double bpm) const;

    // ---- Shared state for the editor (all lock-free) ----
    std::atomic<double> uiPos16 { 0.0 };        // 16th-note position (end of last block)
    std::atomic<double> uiBpm { 120.0 };
    std::atomic<double> uiSamplesPer16 { 6000.0 };
    std::atomic<bool>   uiPlaying { false };
    std::atomic<bool>   uiGlitchActive { false };
    std::atomic<int>    uiTriggerStep { -1 };    // glitch grid step index (mod 16)
    std::atomic<int>    uiStep16 { 0 };          // current 16th index
    std::atomic<uint32_t> uiGateMask { 0 };      // active FX slots at current step
    std::atomic<float>  uiInPeakL { 0.0f }, uiInPeakR { 0.0f };
    std::atomic<float>  uiOutPeakL { 0.0f }, uiOutPeakR { 0.0f };
    // Peak BEFORE the zero-latency clip guard (the guard holds the output at
    // 0.9661, so the post-guard meter can never reach the clip LED threshold).
    std::atomic<float>  uiOutPrePeak { 0.0f };

    // Called by the editor's level meter (resets the peak accumulator)
    float takeInPeakL()  { return uiInPeakL.exchange (0.0f); }
    float takeInPeakR()  { return uiInPeakR.exchange (0.0f); }
    float takeOutPeakL() { return uiOutPeakL.exchange (0.0f); }
    float takeOutPeakR() { return uiOutPeakR.exchange (0.0f); }
    float takeOutPrePeak() { return uiOutPrePeak.exchange (0.0f); }

    // ---- Message-thread actions ----
    void randomiseAll();
    void rollGlitch();
    void rollFx();
    void rollSteps();

    // ---- Undo / Redo (message thread; full parameter-state snapshots) ----
    // pushUndo() must be called BEFORE a change is made. Every user gesture in
    // the editor pushes one step; randomiseAll() pushes one step for all three rolls.
    static constexpr int kMaxUndo = 32;
    void pushUndo();
    bool undo();
    bool redo();
    bool canUndo() const noexcept { return ! undoStack.empty(); }
    bool canRedo() const noexcept { return ! redoStack.empty(); }

    // ---- Factory presets (also exposed to hosts as programs) ----
    int getNumPresets() const;
    juce::String getPresetName (int index) const;
    juce::String getPresetCategory (int index) const;   // "Glitch", "Stutter", ... (menu grouping)
    juce::String getPresetTags (int index) const;       // comma-separated search tags (preset browser)
    juce::String getPresetBlurb (int index) const;
    void loadFactoryPreset (int index);
    int currentPreset() const noexcept { return currentPresetIndex; }   // factory tick: -1 = none
    bool isLoadedPresetUnmodified();
    int matchFactoryPreset();

    // ---- User presets (.mfxp XML files) ----
    juce::File userPresetFolder() const;
    juce::StringArray getUserPresetNames (juce::File folder = {}) const;
    bool saveUserPreset (const juce::String& name, juce::File folder = {});
    bool loadUserPreset (const juce::String& name, juce::File folder = {});
    bool savePresetToFile (const juce::File& file);
    bool loadPresetFile (const juce::File& file);

    // ---- A/B compare slots (message thread) ----
    // The slot you are on is always the live state; the other slot holds the
    // stored copy. copyToOtherABSlot() clones the current sound into it so you
    // can tweak away and toggleAB() back and forth.
    bool hasOtherABSlot() const noexcept { return abSlotState[1 - abSlotIndex].isValid(); }
    int abSlot() const noexcept { return abSlotIndex; }
    void copyToOtherABSlot();
    bool toggleAB();

    // ---- Free-running tempo (used whenever no host transport is playing) ----
    void setFreeBpm (double bpm) noexcept;
    double getFreeBpm() const noexcept { return freeBpm.load(); }

    // ---- Quick access ----
    juce::AudioProcessorValueTreeState& state() noexcept { return apvts; }
    juce::RangedAudioParameter* param (const juce::String& id) const noexcept
    {
        return apvts.getParameter (id);
    }
    float raw (const char* id) const noexcept;

    juce::AudioProcessorValueTreeState apvts;

private:
    void timerCallback() override;
    void timerCallbackAutoMutate();

    struct RawPtrs
    {
        std::atomic<float>* g_on = nullptr;
        std::atomic<float>* g_mix = nullptr;
        std::atomic<float>* g_grid = nullptr;
        std::atomic<float>* g_maxlen = nullptr;
        std::atomic<float>* g_minlen = nullptr;
        std::atomic<float>* g_randpos = nullptr;
        std::atomic<float>* g_reverse = nullptr;
        std::atomic<float>* g_repeat = nullptr;
        std::atomic<float>* g_repeatlen = nullptr;
        std::atomic<float>* g_fire = nullptr;
        std::atomic<float>* g_fade = nullptr;
        std::atomic<float>* g_det = nullptr;
        std::atomic<float>* g_seed = nullptr;
        std::atomic<float>* g_mask = nullptr;
        std::atomic<float>* g_midionly = nullptr;
        std::atomic<float>* glProb[8] {};
        std::atomic<float>* seq_bars = nullptr;
        std::atomic<float>* r_auto = nullptr;
        std::atomic<float>* r_depth = nullptr;
        std::atomic<float>* r_int = nullptr;
        std::atomic<float>* lock_g = nullptr;
        std::atomic<float>* lock_fx = nullptr;
        std::atomic<float>* lock_seq = nullptr;
        std::atomic<float>* out_lim = nullptr;
        std::atomic<float>* scene_sel = nullptr;
        std::atomic<float>* scene_store = nullptr;
        std::atomic<float>* scene_recall = nullptr;
        std::atomic<float>* scene_base = nullptr;
        std::atomic<float>* cc_on = nullptr;
        std::atomic<float>* scn_midi = nullptr;
        std::atomic<float>* swing = nullptr;
        std::atomic<float>* ord[kNumSlots] {};
        std::atomic<float>* fx_on = nullptr;
        std::atomic<float>* xy_on = nullptr;
        std::atomic<float>* xy_x = nullptr;
        std::atomic<float>* xy_y = nullptr;
        std::atomic<float>* out_gain = nullptr;
        std::atomic<float>* type[kNumSlots] {};
        std::atomic<float>* p1[kNumSlots] {};
        std::atomic<float>* p2[kNumSlots] {};
        std::atomic<float>* mix[kNumSlots] {};
        std::atomic<float>* mask[kNumSlots][kMaxBars] {};
        std::atomic<float>* midiNote[kNumSlots] {};
    };

    RawPtrs rawPtrs;

    GlitchEngine glitch;
    FxChain fxChain;

    double sr = 48000.0;
    double freePos16 = 0.0;
    double lastAutoPos16 = 0.0;
    float gainPrev = 1.0f;
    float limGain = 1.0f;          // clip-guard gain-reduction state
    juce::AudioBuffer<float> monoOutScratch { 2, 0 };   // stereo working buffer for a mono output bus
    int preparedMaxBlock = 512;                         // set in prepareToPlay; processBlock splits larger blocks

    juce::Random rng { juce::Random::getSystemRandom() };

    int currentPresetIndex = 0;    // factory tick shown in the UI (cleared to -1 by edits / host state / user presets)
    int hostProgramIndex = -1;     // factory preset matching the current sound (getCurrentProgram), may be -1
    juce::ValueTree loadedPresetSnapshot;   // state right after loading a factory preset
    juce::ValueTree abSlotState[2];         // [0] = A, [1] = B (stored copies)
    int abSlotIndex = 0;
    std::atomic<double> freeBpm { 120.0 };
    // Scene triggers: audio thread posts a scene index from a MIDI note; the
    // message-thread poll picks it up. The momentary bool params are edge-detected.
    // Scene requests posted by the audio thread (MIDI notes / program change):
    // a bitmask, so two notes in one block are not lost (lowest index applies first).
    std::atomic<juce::uint64> scenePendingBits { 0 };
    bool lastSceneRecall = false, lastSceneStore = false;
    int lastSceneSel = 0;
    // MIDI CC: the audio thread stores the latest value of every CC and sets its
    // bit in ccDirty (2 x 64-bit); the message-thread poll exchanges the mask and
    // applies each dirty CC once (learned map first, else the default map:
    // CC 1 -> glitch MIX, CC 74 -> XY X, CC 71 -> XY Y, CC 11 -> OUTPUT -24..+12 dB).
    std::array<std::atomic<float>, 128> ccLatest { };
    std::atomic<juce::uint64> ccDirty[2] { { 0 }, { 0 } };
    // bit set by the audio thread when it applied that CC itself (lets the poll confirm
    // the value to the host without re-applying a stale value over a newer edit)
    std::atomic<juce::uint64> ccApplied[2] { { 0 }, { 0 } };
    std::array<juce::String, 128> ccToParam;      // learned map (message thread only)
    std::vector<std::pair<const void*, std::function<void()>>> midiMapChangedListeners;   // message thread
    // Direct audio-thread CC targets (mirror of ccToParam; the pointer is what
    // lets an offline render apply controllers without the 15 ms message timer).
    std::array<std::atomic<juce::RangedAudioParameter*>, 128> ccDirect { };
    juce::RangedAudioParameter* gMixParam = nullptr;
    juce::RangedAudioParameter* xyXParam = nullptr;
    juce::RangedAudioParameter* xyYParam = nullptr;
    juce::RangedAudioParameter* outGainParam = nullptr;
    juce::String learnParamId;                    // message thread only
    std::atomic<bool> learnArmed { false };
    // Program changes posted by the audio thread: SPSC ring, drained in order by
    // the 15 ms poll.
    // 128 entries: MIDI 1.0 (31250 baud, 3 bytes per PC) delivers at most ~15 program
    // changes in a 15 ms poll window, so a full ring (and the drop it implies) is
    // unreachable from real MIDI; a host-rendered burst filling it loses only the
    // excess (the newest entry that does not fit).
    static constexpr int kPcQueue = 128;
    std::atomic<int> pcQueue[kPcQueue] {};
    std::atomic<juce::uint32> pcHead { 0 }, pcTail { 0 };
    void persistMidiMap();

    juce::AudioProcessorValueTreeState::ParameterLayout createLayout();   // non-static: slot P1/P2 host text reads rawPtrs.type
    void cacheRawPointers();
    void setParamNorm (const juce::String& id, float norm);
    void rebuildCcDirect();
    // Roll helper: move the parameter from its current (normalised) value toward
    // targetNorm by strength (0 = stay put, 1 = full target). Intensity tiers.
    void setParamRolled (const juce::String& id, float targetNorm, float strength);
    float rollStrength() const noexcept;
    void rollGlitchImpl();
    void rollFxImpl();
    void rollStepsImpl();

    // One undo step is the whole sound plus the A/B slots, so undoing an A/B
    // switch (or undoing while the other slot holds a sound) never destroys B.
    struct UndoState
    {
        juce::ValueTree params;
        juce::ValueTree ab[2];
        int abIndex = 0;
    };
    std::vector<UndoState> undoStack, redoStack;   // oldest first; both capped at kMaxUndo
    juce::CriticalSection stateLock;                // host state calls vs the 15 ms timer on the value tree
    std::atomic<juce::uint8> defCcLive { 0x0F };   // bit 0 CC1 g_mix, 1 CC74 xy_x, 2 CC71 xy_y, 3 CC11 out_gain
    int sliceSampleOffset = 0;                     // oversize-block slicing: samples into the host block
    void loadStateTree (const juce::ValueTree& tree);
    static juce::ValueTree readStateXml (const juce::XmlElement& xml);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ModFxAudioProcessor)
};

} // namespace mfx
