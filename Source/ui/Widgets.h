#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include "Theme.h"
#include "../PluginProcessor.h"

namespace mfx::ui
{

// Per-editor UI hooks. The editor owns one UiHooks object (it implements
// UiHooksHost); every widget finds it by walking up its parent chain, so two
// editors open on two plugin instances each talk to their own processor.
// (These used to be process-global std::functions: the last editor constructed
// won, and closing one editor nulled the hooks for the other.)
struct UiHooks
{
    // Undo hook: the editor sets this to proc.pushUndo(). Widgets call
    // userGesture(this) once at the top of every user gesture that is about to
    // change a parameter (before the first write) so the snapshot holds the
    // pre-edit state.
    std::function<void()> onUserGesture;

    // MIDI CC learn hooks: badge text, right-click menu entries, map refresh.
    std::function<juce::String (const juce::String&)> midiBadgeText;
    std::function<bool (const juce::String&)> midiHasLearned;
    std::function<int (const juce::String&)> midiLearnedCc;   // learned CC for a param, -1 = none
    std::function<void (const juce::String&)> onMidiLearn;
    std::function<void (const juce::String&)> onMidiClear;

    bool reduceMotion = false;      // per editor (read from the settings file)
};

class UiHooksHost
{
public:
    virtual ~UiHooksHost() = default;
    virtual UiHooks& uiHooks() = 0;
};

UiHooks* findHooks (const juce::Component* c);   // walks up to the UiHooksHost editor; nullptr if none

inline void userGesture (const juce::Component* c)
{
    if (auto* h = findHooks (c))
        if (h->onUserGesture)
            h->onUserGesture();
}

inline juce::String midiBadgeFor (const juce::Component* c, const juce::String& paramId)
{
    auto* h = findHooks (c);
    return (h != nullptr && h->midiBadgeText && paramId.isNotEmpty()) ? h->midiBadgeText (paramId) : juce::String();
}

// Shared MIDI CC badge look (knob, choice, mini bar). The pill is jade for a
// mapped control and amber while armed for learn; the ink (solid black or
// solid white) is whichever gives the higher WCAG contrast against the pill, so
// every theme stays readable (bone's mid-luminance jade/amber take the better
// of the two; teal/onyx jade take black).
inline float midiRelLum (juce::Colour c)
{
    const auto lin = [] (float v) { return v <= 0.03928f ? v / 12.92f : std::pow ((v + 0.055f) / 1.055f, 2.4f); };
    return 0.2126f * lin (c.getRed() / 255.0f) + 0.7152f * lin (c.getGreen() / 255.0f) + 0.0722f * lin (c.getBlue() / 255.0f);
}

inline juce::Colour midiBadgeInk (juce::Colour pill)
{
    const float l = juce::jlimit (0.0f, 1.0f, midiRelLum (pill));
    const float onWhite = 1.05f / (l + 0.05f);
    const float onBlack = (l + 0.05f) / 0.05f;
    return onBlack >= onWhite ? juce::Colours::black : juce::Colours::white;
}

inline juce::Colour midiBadgePill (const juce::String& text)
{
    return text == "LEARN" ? theme::amber : theme::jade;
}

struct ParamBinding
{
    juce::RangedAudioParameter* p = nullptr;
    std::atomic<float>* raw = nullptr;   // raw in-range value (not normalised)
    juce::String paramId;

    void bind (juce::AudioProcessorValueTreeState& s, const juce::String& id)
    {
        p = s.getParameter (id);
        raw = s.getRawParameterValue (id);
        paramId = id;
    }
    bool valid() const noexcept { return p != nullptr && raw != nullptr; }
    float value() const noexcept { return raw ? raw->load() : 0.0f; }          // in-range value
    float normalised() const { return p ? p->getValue() : 0.0f; }               // 0..1
    float value01() const noexcept { return p ? p->convertTo0to1 (value()) : 0.0f; }
    void setValue (float v) const { if (p) notify (p->convertTo0to1 (v)); }
    void setNormalised (float n) const { notify (juce::jlimit (0.0f, 1.0f, n)); }
    void setDefault() const { if (p) notify (p->getDefaultValue()); }

    // Host gestures: every interaction that is not an ongoing drag is wrapped in
    // beginChangeGesture / endChangeGesture, so hosts record automation touches and
    // write automation correctly for buttons, choices, bars, wheel and resets too.
    void notify (float norm) const
    {
        if (! p)
            return;
        p->beginChangeGesture();
        p->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, norm));
        p->endChangeGesture();
    }

    // for a control that is already inside its own begin..endChangeGesture bracket
    void setNormalisedNoGesture (float n) const { if (p) p->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, n)); }
    void beginGesture() const { if (p) p->beginChangeGesture(); }
    void endGesture() const { if (p) p->endChangeGesture(); }
};

// ===========================================================================
// Accessibility helpers (G9): value interfaces shared by the custom widgets.
// Screen readers see a role + the component's title (set in bind / ctor), the
// formatted value text, and can set a normalised value or toggle a key.
// ===========================================================================
struct ParamAccessibilityValue final : public juce::AccessibilityValueInterface
{
    ParamAccessibilityValue (ParamBinding& binding, std::function<juce::String()> textFnIn)
        : b (binding), textFn (std::move (textFnIn)) {}
    bool isReadOnly() const override { return false; }
    double getCurrentValue() const override { return (double) b.normalised(); }
    juce::String getCurrentValueAsString() const override { return textFn ? textFn() : juce::String(); }
    void setValue (double v) override { b.setNormalised ((float) v); }
    void setValueAsString (const juce::String&) override {}
    AccessibleValueRange getRange() const override { return { { 0.0, 1.0 }, 0.01 }; }
    ParamBinding& b;
    std::function<juce::String()> textFn;
};

struct ReadOnlyTextValue final : public juce::AccessibilityValueInterface
{
    explicit ReadOnlyTextValue (std::function<juce::String()> textFnIn) : textFn (std::move (textFnIn)) {}
    bool isReadOnly() const override { return true; }
    double getCurrentValue() const override { return 0.0; }
    juce::String getCurrentValueAsString() const override { return textFn ? textFn() : juce::String(); }
    void setValue (double) override {}
    void setValueAsString (const juce::String&) override {}
    AccessibleValueRange getRange() const override { return {}; }
    std::function<juce::String()> textFn;
};

// ===========================================================================
// MfxKnob — brass knob: screen-printed label, value arc, VFD readout.
// ===========================================================================
class MfxKnob : public juce::Component, public juce::SettableTooltipClient
{
public:
    MfxKnob();
    ~MfxKnob() override;

    void bind (juce::AudioProcessorValueTreeState& s, const juce::String& paramId,
               const juce::String& labelText, std::function<juce::String (float)> textFn,
               juce::Colour accentCol = theme::amber, const juce::String& tip = {});

    void setLabel (const juce::String& l) { labelText = l; repaint(); }
    void setLabelAndText (const juce::String& l, std::function<juce::String (float)> fn);
    void setAccent (juce::Colour c) { accent = c; repaint(); }
    void setBipolar (bool b) { bipolar = b; }
    void setCompact (bool c) { compact = c; repaint(); }
    // Optional parser: text -> normalised value (for "type value..." on FX knobs)
    void setParseFn (std::function<bool (const juce::String&, float&)> fn) { parseFn = std::move (fn); }

    juce::String currentText() const;
    bool keyPressed (const juce::KeyPress& k) override;

    void paint (juce::Graphics& g) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;
    void mouseDoubleClick (const juce::MouseEvent& e) override;
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override;
    void mouseMove (const juce::MouseEvent& e) override;
    void mouseExit (const juce::MouseEvent& e) override;
    void focusGained (juce::Component::FocusChangeType) override { repaint(); }
    void focusLost (juce::Component::FocusChangeType) override { repaint(); }

private:
    void onVblank (double t);
    void startEditing();
    void commitEdit();
    void resetToDefault();

    ParamBinding b;
    juce::String labelText, tipText;
    std::function<juce::String (float)> textFn;
    std::function<bool (const juce::String&, float&)> parseFn;
    juce::Colour accent = theme::amber;

    float display = 0.0f;
    double lastT = 0.0;
    bool bipolar = false, dragging = false, hover = false, compact = false;
    float dragStartNorm = 0.0f;
    bool dragMoved = false;        // undo snapshot is pushed on the first real drag movement
    juce::String lastBadge;        // MIDI CC badge text last painted (repaint on change)

    juce::VBlankAttachment vblank;
    std::unique_ptr<juce::TextEditor> editor;
};

// ===========================================================================
// MfxButton — tactile key / page tab / momentary button with LED state.
// ===========================================================================
class MfxButton : public juce::Component, public juce::SettableTooltipClient
{
public:
    enum class Style { Key, Tab };

    explicit MfxButton (const juce::String& text = {}, Style s = Style::Key);
    ~MfxButton() override;

    MfxButton& bindToggle (juce::AudioProcessorValueTreeState& s, const juce::String& paramId);
    MfxButton& setMomentary (std::function<void()> fn) { onClick = std::move (fn); momentary = true; return *this; }
    MfxButton& setText (const juce::String& t) { text = t; repaint(); return *this; }
    MfxButton& setOnText (const juce::String& t) { textOn = t; repaint(); return *this; }
    MfxButton& setOffText (const juce::String& t) { textOff = t; repaint(); return *this; }
    MfxButton& setAccent (juce::Colour c) { accent = c; repaint(); return *this; }
    MfxButton& setShowLed (bool b) { showLed = b; repaint(); return *this; }
    void setSelected (bool s) { selected = s; repaint(); }
    void setToggleState (bool s) { forcedOn = s; repaint(); }
    bool getState() const { return isOn(); }   // for the accessibility handler (on/off in the accessible name)

    void paint (juce::Graphics& g) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;
    void mouseEnter (const juce::MouseEvent&) override { hover = true; repaint(); }
    void mouseExit (const juce::MouseEvent&) override { hover = false; pressed = false; repaint(); }
    bool keyPressed (const juce::KeyPress& k) override;      // Space / Return: press the key
    void focusGained (juce::Component::FocusChangeType) override { repaint(); }
    void focusLost (juce::Component::FocusChangeType) override { repaint(); }

private:
    void onVblank (double t);
    bool isOn() const;

    ParamBinding b;
    bool hasParam = false, momentary = false, showLed = true, hover = false, pressed = false, selected = false;
    bool forcedOn = false, lastState = false;
    std::function<void()> onClick;
    juce::String text, textOn, textOff;
    Style style = Style::Key;
    juce::Colour accent = theme::amber;
    double flashUntil = 0.0;
    juce::VBlankAttachment vblank;
};

// ===========================================================================
// MfxChoice — hardware selector bound to a choice parameter.
// ===========================================================================
class MfxChoice : public juce::Component, public juce::SettableTooltipClient
{
public:
    MfxChoice();
    void bind (juce::AudioProcessorValueTreeState& s, const juce::String& paramId,
               juce::StringArray items, std::function<juce::String (int)> displayFn = {});
    void setAccent (juce::Colour c) { accent = c; repaint(); }
    void setShowArrows (bool b) { showArrows = b; }

    // tiny accessors for the accessibility value interface (and tests)
    int getSelectedIndex() const { return currentIndex(); }
    void setSelectedIndex (int i) { setIndex (i); }
    int getNumItems() const { return items.size(); }
    juce::String getSelectedText() const
    {
        const int i = currentIndex();
        if (i < 0 || i >= items.size())
            return {};
        return displayFn ? displayFn (i) : items[i];
    }
    void setSelectedText (const juce::String& t) { const int i = items.indexOf (t); if (i >= 0) setIndex (i); }

    void paint (juce::Graphics& g) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseMove (const juce::MouseEvent& e) override;
    void mouseExit (const juce::MouseEvent&) override { hoverArrow = 0; repaint(); }
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override;
    bool keyPressed (const juce::KeyPress& k) override;
    void focusGained (juce::Component::FocusChangeType) override { repaint(); }
    void focusLost (juce::Component::FocusChangeType) override { repaint(); }

private:
    int currentIndex() const;
    void setIndex (int idx);
    bool isBadgeShown() const;
    juce::Rectangle<float> leftRect() const;
    juce::Rectangle<float> rightRect() const;

    ParamBinding b;
    juce::StringArray items;
    std::function<juce::String (int)> displayFn;
    juce::Colour accent = theme::amber;
    int hoverArrow = 0;
    bool showArrows = true;
    void poll();
    float lastSeen = -1.0f;
    juce::String lastBadge;        // MIDI CC badge text last painted (repaint on change)
    juce::VBlankAttachment vblank;
};

// ===========================================================================
// StepLeds — 16-step trigger pattern bound to an int bitmask parameter.
// ===========================================================================
class StepLeds : public juce::Component, public juce::SettableTooltipClient
{
public:
    StepLeds();
    void bind (juce::AudioProcessorValueTreeState& s, const juce::String& paramId);
    void setAccent (juce::Colour c) { accent = c; repaint(); }
    void setPlayStep (int s) { if (s != playStep) { playStep = s; repaint(); } }
    int getCursor() const { return cursor; }

    void paint (juce::Graphics& g) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    bool keyPressed (const juce::KeyPress& k) override;      // arrows move the cursor, Space/Return toggles the cell
    void focusGained (juce::Component::FocusChangeType) override { repaint(); }
    void focusLost (juce::Component::FocusChangeType) override { repaint(); }

private:
    int cellAt (juce::Point<float> p) const;
    void applyAt (int cell, bool lit);
    juce::String patternText() const;

    ParamBinding b;
    juce::Colour accent = theme::amber;
    int playStep = -1;
    int cursor = 0;                 // keyboard cursor cell (0..15)
    int dragMask = 0;
    bool dragLit = false, dragging = false;
};

// ===========================================================================
// SequencerView — 6-lane block sequencer bound to the slot mask parameters.
// ===========================================================================
class SequencerView : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit SequencerView (ModFxAudioProcessor& p);
    ~SequencerView() override;

    void paint (juce::Graphics& g) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;
    void mouseMove (const juce::MouseEvent& e) override;
    void mouseExit (const juce::MouseEvent& e) override;

private:
    void onVblank (double t);
    bool loadFromParams();
    void commitToParams();
    int stepsTotal() const;
    juce::Rectangle<float> gridArea() const;
    juce::Rectangle<float> laneArea (int lane) const;
    int laneAt (juce::Point<float> p) const;
    int cellAt (juce::Point<float> p) const;
    float cellW() const;

    ModFxAudioProcessor& proc;
    juce::VBlankAttachment vblank;

    uint8_t working[kNumSlots][64] {};
    int dragMode = 0;       // 0 none, 1 draw, 2 resize right, 3 resize left, 4 move
    int dragLane = -1, dragStartCell = -1, dragCurCell = -1;
    int dragLen = 0, dragOffset = 0;
    bool dragMoved = false;
    uint8_t moveOrig[64] {};                 // lane backup taken at mouseDown (per-block editing)
    int dragOrigStart = -1, dragOrigLen = 0;
    int hoverLane = -1, hoverCell = -1;
    float hoverX = -1.0f;
    double lastT = 0.0, lastPos = -1.0e9;
    bool playingNow = false;
};

// ===========================================================================
// LevelMeter — two-channel segmented LED ladder with peak hold.
// ===========================================================================
class LevelMeter : public juce::Component
{
public:
    LevelMeter (ModFxAudioProcessor& p, bool isOutput);
    ~LevelMeter() override;
    void paint (juce::Graphics& g) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    void onVblank (double t);
    ModFxAudioProcessor& proc;
    bool output;
    float levelL = 0.0f, levelR = 0.0f, holdL = 0.0f, holdR = 0.0f;
    double holdTL = 0.0, holdTR = 0.0, lastT = 0.0;
    double clipUntil = 0.0;
    juce::VBlankAttachment vblank;
};

// ===========================================================================
// StatusDisplay — the amber VFD in the header (BPM / position / glitch state).
// ===========================================================================
class StatusDisplay : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit StatusDisplay (ModFxAudioProcessor& p);
    ~StatusDisplay() override;
    void paint (juce::Graphics& g) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;
    void mouseDown (const juce::MouseEvent& e) override;

    // Clicking the readout opens a small BPM entry: the free-running tempo used
    // whenever no host transport is playing.
    std::function<void (double)> onBpmEdited;

private:
    void onVblank (double t);
    juce::String computeLine() const;
    void beginBpmEdit();
    void commitBpmEdit (bool apply);
    ModFxAudioProcessor& proc;
    juce::VBlankAttachment vblank;
    double lastT = 0.0;
    juce::String cachedLine;
    std::unique_ptr<juce::TextEditor> bpmEditor;
};

// ===========================================================================
// XyPad — four-way blend pad bound to xy_x / xy_y.
// ===========================================================================
class XyPad : public juce::Component
{
public:
    explicit XyPad (ModFxAudioProcessor& p);
    ~XyPad() override;
    void paint (juce::Graphics& g) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;
    bool keyPressed (const juce::KeyPress& k) override;      // arrows nudge FX X / GLITCH Y
    void focusGained (juce::Component::FocusChangeType) override { repaint(); }
    void focusLost (juce::Component::FocusChangeType) override { repaint(); }

private:
    void onVblank (double t);
    juce::Rectangle<float> padArea() const;
    void apply (juce::Point<float> p);

    ModFxAudioProcessor& proc;
    ParamBinding bx, by, bon;
    juce::VBlankAttachment vblank;
    float dx = 0.5f, dy = 0.5f;
    bool dragging = false;
};

// ===========================================================================
// MfxMenuButton — small console key with a three-bar menu glyph.
// ===========================================================================
class MfxMenuButton : public juce::Component, public juce::SettableTooltipClient
{
public:
    MfxMenuButton();
    std::function<void()> onClick;

    void paint (juce::Graphics& g) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;
    void mouseEnter (const juce::MouseEvent&) override { hover = true; repaint(); }
    void mouseExit (const juce::MouseEvent&) override { hover = false; pressed = false; repaint(); }
    void mouseDown (const juce::MouseEvent&) override { pressed = true; repaint(); }
    void mouseUp (const juce::MouseEvent& e) override
    {
        pressed = false; repaint();
        if (e.mouseWasClicked() && onClick) onClick();
    }
    bool keyPressed (const juce::KeyPress& k) override;      // Space / Return opens the menu
    void focusGained (juce::Component::FocusChangeType) override { repaint(); }
    void focusLost (juce::Component::FocusChangeType) override { repaint(); }

private:
    bool hover = false, pressed = false;
};

} // namespace mfx::ui
