#pragma once

#include "Widgets.h"

namespace mfx::ui
{

// ===========================================================================
// MfxMiniBar — compact horizontal bar bound to a 0..1 parameter (with
// optional caption on the left and value text on the right).
// ===========================================================================
class MfxMiniBar : public juce::Component, public juce::SettableTooltipClient
{
public:
    MfxMiniBar();
    void bind (juce::AudioProcessorValueTreeState& s, const juce::String& paramId,
               const juce::String& caption, std::function<juce::String (float)> textFn,
               juce::Colour accentCol = theme::amber);
    void paint (juce::Graphics& g) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;
    void resized() override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;
    void mouseDoubleClick (const juce::MouseEvent& e) override;
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override;
    void mouseMove (const juce::MouseEvent& e) override;
    void mouseExit (const juce::MouseEvent& e) override;
    bool keyPressed (const juce::KeyPress& k) override;
    void focusGained (juce::Component::FocusChangeType) override { repaint(); }
    void focusLost (juce::Component::FocusChangeType) override { repaint(); }

private:
    void updateLayout();          // caption / track / value columns sized from measured text
    void poll();                  // vblank: repaint when the bound value changes (automation, CC, undo)
    void setFromX (float x);

    ParamBinding b;
    juce::String caption;
    std::function<juce::String (float)> textFn;
    juce::Colour accent = theme::amber;
    bool dragging = false;
    juce::Rectangle<float> bar, capBox, valBox;
    float lastSeen = -1.0f;
    juce::String badgeText, lastBadge;    // MIDI CC badge shown after the caption
    float badgeW = 0.0f;
    juce::Rectangle<float> pillBox;       // pill geometry computed in updateLayout
    float badgeFontSz = 0.0f;
    juce::VBlankAttachment vblank;
};

// ===========================================================================
// SeedBox — inline editable integer readout for the glitch seed.
// ===========================================================================
class SeedBox : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit SeedBox (ModFxAudioProcessor& p);
    ~SeedBox() override;
    void paint (juce::Graphics& g) override;
    void mouseDown (const juce::MouseEvent& e) override;
private:
    void startEdit();
    void commitEdit();

    ModFxAudioProcessor& proc;
    ParamBinding b;
    std::unique_ptr<juce::TextEditor> editor;
};

// ===========================================================================
// MidiDragButton — the "DRAG MIDI" handle in the FX SEQUENCER header: drag it
// into a DAW / onto the desktop to drop the current step pattern as a .mid
// file; right-click offers Save MIDI file... (a plain file chooser).
// ===========================================================================
class MidiDragButton : public juce::Component, public juce::SettableTooltipClient
{
public:
    MidiDragButton();

    std::function<void (juce::Component*)> onDragOut;
    std::function<void()> onSave;

    void paint (juce::Graphics& g) override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;
    void mouseEnter (const juce::MouseEvent&) override { hover = true; repaint(); }
    void mouseExit (const juce::MouseEvent&) override { hover = false; pressed = false; repaint(); }

private:
    bool hover = false, pressed = false, dragStarted = false;
};

// ===========================================================================
// PerformPage — glitch engine + FX rack summary + sequencer.
// ===========================================================================
class PerformPage : public juce::Component
{
public:
    explicit PerformPage (ModFxAudioProcessor& p);
    ~PerformPage() override;

    void paint (juce::Graphics& g) override;
    void resized() override;
    void updateDynamic();
    void refreshSlotLabels();

    std::function<void (juce::Component*)> onDragMidi;   // drag-out started from the handle
    std::function<void()> onSaveMidi;                     // right-click -> Save MIDI file...

private:
    void layoutControls (float k);

    ModFxAudioProcessor& proc;
    juce::VBlankAttachment vblank;

    MfxKnob kMix, kFire, kRandpos, kReverse, kRepeat, kRepeatLen, kGuard;
    MfxKnob kProb[8];
    MfxButton bGlitchOn, bDet, bMidiOnly, bXyBlend;
    MfxChoice cTiming;
    StepLeds pattern;
    SeedBox seed;

    // FX rack summary cell
    struct SlotCell
    {
        MfxChoice type;
        MfxKnob mix, p1, p2;
    };
    std::array<SlotCell, kNumSlots> cells;
    MfxButton bRollFx;
    int lastTypes[kNumSlots] {};

    SequencerView seq;
    MfxChoice cAuto, cSeqBars;
    MfxMiniBar depthBar;
    MfxMiniBar swingBar;
    MfxChoice cRandInt;
    MfxButton bLockG, bLockFx, bLockSeq;
    MidiDragButton midiDrag;

    float kScale = 1.0f;
    int lastProbTypes = -1;
    uint32_t lastGates = 0xFFFFFFFFu;
};

// ===========================================================================
// RackPage — detailed editor for the six FX slots.
// ===========================================================================
class RackPage : public juce::Component
{
public:
    explicit RackPage (ModFxAudioProcessor& p);
    ~RackPage() override;

    void paint (juce::Graphics& g) override;
    void resized() override;
    void updateDynamic();
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;

private:
    struct Strip
    {
        MfxChoice type;
        MfxKnob mix, p1, p2;
        StepLeds gate;          // bar-1 16-step gate for this slot
        int metaType = -1;
    };

    // Chain order lives in params ord0..ord5 (slot at each serial position).
    void readOrder (int ordOut[kNumSlots]) const;
    void writeOrder (const int ord[kNumSlots]);

    ModFxAudioProcessor& proc;
    juce::VBlankAttachment vblank;
    std::array<Strip, kNumSlots> strips;
    int dragSlot = -1, dragFrom = -1, dragTo = -1;
    int shownOrder[kNumSlots] { -1, -1, -1, -1, -1, -1 };
};

// ===========================================================================
// MorphPage — XY blend pad.
// ===========================================================================
class MorphPage : public juce::Component
{
public:
    explicit MorphPage (ModFxAudioProcessor& p);
    ~MorphPage() override;

    void paint (juce::Graphics& g) override;
    void resized() override;
    void updateDynamic();

private:
    void setCorner (int index);
    void selectScene (int index);
    void storeSelectedScene();
    int selectedSceneIndex() const;

    ModFxAudioProcessor& proc;
    juce::VBlankAttachment vblank;
    XyPad pad;
    MfxButton bXyOn;
    MfxMiniBar barX, barY;
    std::array<MfxButton, 4> corners;   // 0 glitch only TL, 1 fx + glitch TR, 2 dry BL, 3 fx only BR
    std::array<MfxButton, kNumScenes> sceneKeys;
    MfxButton bSceneStore, bSceneRecall;
    float lastX = -1.0f, lastY = -1.0f;
    int lastOn = -1, lastQuad = -2, lastScene = -1, lastSceneBase = -1;
};

} // namespace mfx::ui
