#include "PluginEditor.h"

#ifdef _WIN32
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif

namespace mfx
{

#ifndef MFX_VERSION
 #define MFX_VERSION "1.0.0"
#endif

using namespace mfx::ui;
using namespace mfx::theme;

// ---------------------------------------------------------------------------
// Persistent UI settings (theme, reduce-motion, free tempo, MIDI map): one
// shared PropertiesFile with the processor (appSettings() in PluginProcessor).
// ---------------------------------------------------------------------------
// appProps: under the test/snapshot harness (MFX_TEST_HARNESS) the editor reads
// and writes a throwaway file in the temp directory instead of the user's real
// settings - rendering snapshots never touches %APPDATA%.
constexpr int kMaxUserPresetItems = 100;   // menu ids 400..499
// Glitch length range menu (ids 700..715 = min, 720..735 = max): every integer
// sixteenth count 1..16 (the full resolution of the parameter - tryFire resolves
// g_minlen / g_maxlen with 1 + lround(norm * 15)), written as (steps - 1) / 15.
static constexpr int kLenStepCount = 16;
static juce::String lenStepName (int steps)      // steps = 1..16 sixteenths
{
    if (steps >= 16) return "1 bar";
    if (steps == 12) return "3/4";
    if (steps == 8)  return "1/2";
    if (steps == 6)  return "3/8";
    if (steps == 4)  return "1/4";
    if (steps == 2)  return "1/8";
    return juce::String (steps) + "/16";
}

static juce::PropertiesFile& appProps()
{
#ifdef MFX_TEST_HARNESS
    static std::unique_ptr<juce::PropertiesFile> snapProps;
    if (snapProps == nullptr)
    {
        juce::PropertiesFile::Options o;
        o.storageFormat = juce::PropertiesFile::storeAsXML;
        snapProps = std::make_unique<juce::PropertiesFile> (
            juce::File::getSpecialLocation (juce::File::tempDirectory)
                .getChildFile ("ModFXPro-snap-settings.xml"), o);   // one fixed throwaway file, overwritten each run (was one per run: thousands of leftovers)
    }
    return *snapProps;
#else
    return appSettings();
#endif
}

static bool systemReduceMotion()
{
#ifdef _WIN32
    BOOL anim = TRUE;
    if (SystemParametersInfoW (SPI_GETCLIENTAREAANIMATION, 0, &anim, 0))
        return anim == FALSE;
#endif
    return false;
}

static void repaintTree (juce::Component& c)
{
    c.repaint();
    for (auto* child : c.getChildren())
        repaintTree (*child);
}

// ===========================================================================
// ---------------------------------------------------------------------------
// Preset browser overlay: type to filter the factory presets by name, category,
// search tags or blurb (the tags were previously carried but never used).
// Single click auditions a preset and keeps the list open, double-click or
// Enter loads and closes, Esc closes. Opened from the menu or Ctrl+F.
// ---------------------------------------------------------------------------
// Search box that lets Up / Down walk the result list while the text box keeps
// the keyboard focus (so typing and choosing never need a click).
struct BrowserSearchEditor : public juce::TextEditor
{
    std::function<bool (const juce::KeyPress&)> onNavKey;

    bool keyPressed (const juce::KeyPress& k) override
    {
        if (onNavKey && onNavKey (k))
            return true;
        return juce::TextEditor::keyPressed (k);
    }
};

struct ModFxEditor::PresetBrowser : public juce::Component,
                                    private juce::ListBoxModel
{
    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k == juce::KeyPress::escapeKey)
        {
            if (onClose) onClose();     // Esc closes even after a row click moved focus out of the search box
            return true;
        }
        return false;
    }

    explicit PresetBrowser (ModFxAudioProcessor& p) : proc (p)
    {
        setOpaque (false);
        setWantsKeyboardFocus (true);

        ed.onNavKey = [this] (const juce::KeyPress& k)
        {
            const int kc = k.getKeyCode();
            if (kc == juce::KeyPress::upKey || kc == juce::KeyPress::downKey)
            {
                moveSelection (kc == juce::KeyPress::downKey ? 1 : -1);
                return true;
            }
            return false;
        };
        ed.setMultiLine (false);
        ed.setReturnKeyStartsNewLine (false);
        applyThemeColours();
        ed.setFont (mono (15.0f));
        ed.setTextToShowWhenEmpty ("name, category, tag or blurb word...", onWellDim);
        ed.onTextChange = [this] { refresh(); };
        ed.onEscapeKey  = [this] { if (onClose) onClose(); };
        ed.onReturnKey  = [this] { load (juce::jmax (0, lb.getSelectedRow()), true); };
        addAndMakeVisible (ed);

        lb.setModel (this);
        lb.setRowHeight (28);
        lb.setOutlineThickness (1);
        addAndMakeVisible (lb);

        refresh();
    }

    // Text / well colours come from the live palette; re-applied when the theme
    // changes while the overlay is open.
    void applyThemeColours()
    {
        using namespace mfx::theme;
        ed.setColour (juce::TextEditor::backgroundColourId, well);
        ed.setColour (juce::TextEditor::textColourId, onWell);
        ed.setColour (juce::TextEditor::outlineColourId, wellLine);
        ed.setColour (juce::TextEditor::focusedOutlineColourId, brass);
        ed.setColour (juce::TextEditor::highlightColourId, brass.withAlpha (0.35f));
        ed.setColour (juce::CaretComponent::caretColourId, amber);
        lb.setColour (juce::ListBox::backgroundColourId, well);
        lb.setColour (juce::ListBox::outlineColourId, wellLine);
        repaint();
    }

    ~PresetBrowser() override { lb.setModel (nullptr); }

    std::function<void (int)> onLoad;
    std::function<void()> onClose;

    void focusSearch() { ed.grabKeyboardFocus(); ed.selectAll(); }
    // Paint-side callers (ModFXSnap) render without pumping the message queue, so
    // TextEditor's posted onTextChange never runs before the image is taken. Set
    // the text without posting and refresh synchronously; the live editor still
    // arrives here through its ordinary onTextChange while the user types.
    void setQuery (const juce::String& q) { ed.setText (q, false); refresh(); }
    int numMatches() const { return matches.size(); }

    void refresh()
    {
        matches.clear();
        const int n = proc.getNumPresets();
        for (int i = 0; i < n; ++i)
            if (presetSearchMatches (proc.getPresetName (i), proc.getPresetCategory (i),
                                     proc.getPresetTags (i), proc.getPresetBlurb (i), ed.getText()))
                matches.add (i);
        lb.updateContent();
        if (! matches.isEmpty())
            lb.selectRow (0, true, true);
        resized();
        repaint();
    }

    void moveSelection (int delta)
    {
        if (matches.isEmpty())
            return;
        const int row = lb.getSelectedRow();
        const int next = juce::jlimit (0, matches.size() - 1, (row < 0 ? 0 : row) + delta);
        lb.selectRow (next);          // scrolls the list so the row is visible
    }

    void load (int row, bool closeAfter)
    {
        if (row < 0 || row >= matches.size())
            return;
        if (onLoad)
            onLoad (matches[row]);
        if (closeAfter && onClose)
            onClose();
    }

    // ---- ListBoxModel
    int getNumRows() override { return matches.size(); }

    juce::String getNameForRow (int row) override
    {
        return row >= 0 && row < matches.size() ? proc.getPresetName (matches[row]) : juce::String();
    }

    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override
    {
        using namespace mfx::theme;
        if (row < 0 || row >= matches.size())
            return;
        const int idx = matches[row];
        const auto r = juce::Rectangle<float> (0.0f, 0.0f, (float) w, (float) h);
        if (selected)
            g.fillAll (brass.withAlpha (0.26f));

        const juce::String right = proc.getPresetCategory (idx) + "  " + proc.getPresetTags (idx);
        g.setFont (mono (11.0f));
        g.setColour (onWellDim);
        g.drawText (right, r.withTrimmedRight (10.0f), juce::Justification::centredRight, true);

        const int rw = juce::GlyphArrangement::getStringWidthInt (mono (11.0f), right);
        g.setFont (label (14.0f));
        g.setColour (selected ? ivory : onWell);
        g.drawText (proc.getPresetName (idx),
                    r.withTrimmedLeft (10.0f).withTrimmedRight ((float) rw + 18.0f),
                    juce::Justification::centredLeft, true);
    }

    void listBoxItemClicked (int row, const juce::MouseEvent&) override { load (row, false); }   // audition, stay open
    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override { load (row, true); }
    void returnKeyPressed (int row) override { load (row, true); }
    void selectedRowsChanged (int) override { repaint(); }

    // ---- painting
    juce::Rectangle<float> panelRect (float s) const
    {
        const float w = 700.0f * s, h = 500.0f * s;
        return { ((float) getWidth() - w) * 0.5f, ((float) getHeight() - h) * 0.5f, w, h };
    }

    void paint (juce::Graphics& g) override
    {
        using namespace mfx::theme;
        const float s = (float) getWidth() / 1160.0f;
        g.fillAll (juce::Colours::black.withAlpha (0.55f));

        const auto panel = panelRect (s);
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.fillRoundedRectangle (panel.translated (0.0f, 3.0f * s), 12.0f * s);
        g.setColour (well);
        g.fillRoundedRectangle (panel, 12.0f * s);
        g.setColour (brass);
        g.drawRoundedRectangle (panel, 12.0f * s, juce::jmax (1.0f, 1.5f * s));

        auto head = panel.reduced (18.0f * s, 0.0f).withTop (panel.getY() + 12.0f * s).withHeight (24.0f * s);
        g.setFont (labelBold (13.0f * s));
        g.setColour (brassHi);
        g.drawText ("PRESET BROWSER", head, juce::Justification::centredLeft, false);
        g.setFont (mono (12.0f * s));
        g.setColour (onWellDim);
        g.drawText (juce::String (matches.size()) + " / " + juce::String (proc.getNumPresets()) + " presets",
                    head, juce::Justification::centredRight, false);

        auto foot = panel.reduced (18.0f * s, 0.0f).withTop (panel.getBottom() - 34.0f * s).withHeight (24.0f * s);
        const int sel = lb.getSelectedRow();
        g.setFont (mono (12.0f * s));
        if (sel >= 0 && sel < matches.size())
        {
            g.setColour (onWell);
            g.drawText (proc.getPresetBlurb (matches[sel]), foot, juce::Justification::centredLeft, true);
        }
        else
        {
            g.setColour (onWellDim);
            g.drawText ("no preset matches", foot, juce::Justification::centredLeft, true);
        }
    }

    void resized() override
    {
        const float s = (float) getWidth() / 1160.0f;
        const auto panel = panelRect (s);
        const auto inner = panel.reduced (18.0f * s, 0.0f);
        ed.setBounds (inner.withTop (panel.getY() + 44.0f * s).withHeight (30.0f * s).toNearestInt());
        lb.setBounds (inner.withTop (panel.getY() + 86.0f * s).withBottom (panel.getBottom() - 42.0f * s).toNearestInt());
    }

    ModFxAudioProcessor& proc;
    BrowserSearchEditor ed;
    juce::ListBox lb;
    juce::Array<int> matches;
};

void ModFxEditor::openPresetBrowser (const juce::String& query)
{
    if (browser == nullptr)
    {
        browser = std::make_unique<PresetBrowser> (proc);
        addAndMakeVisible (*browser);
        browser->onLoad  = [this] (int index) { applyPreset (index); };
        browser->onClose = [this] { closePresetBrowser(); };
    }
    browser->setBounds (getLocalBounds());
    browser->toFront (true);
    if (query.isNotEmpty())
        browser->setQuery (query);
    browser->focusSearch();
}

void ModFxEditor::closePresetBrowser()
{
    browser.reset();
    grabKeyboardFocus();
}

bool ModFxEditor::handleFindKey (const juce::KeyPress& key)
{
    const auto mods = key.getModifiers();
    if (mods.isCommandDown() && ! mods.isAltDown() && (key.getKeyCode() == 'F' || key.getKeyCode() == 'f'))
    {
        openPresetBrowser();
        return true;
    }
    return false;
}

ModFxEditor::ModFxEditor (ModFxAudioProcessor& p)
    : AudioProcessorEditor (&p), proc (p)
{
    setOpaque (true);
    // The editor is the keyboard-focus owner for the whole window, so Ctrl+Z
    // reaches keyPressed() wherever the last click landed (JUCE bubbles keys
    // from the focused component up its parent chain).
    setWantsKeyboardFocus (true);
    hooks.onUserGesture = [this] { proc.pushUndo(); };

    // MIDI CC learn hooks: badge text, right-click menu entries, map refresh.
    hooks.midiBadgeText = [this] (const juce::String& id) -> juce::String
    {
        if (proc.midiLearnArmedFor (id))
            return "LEARN";
        const int cc = proc.effectiveCcForParam (id);
        return cc >= 0 ? "CC " + juce::String (cc) : juce::String();
    };
    hooks.midiHasLearned = [this] (const juce::String& id) { return proc.learnedCcForParam (id) >= 0; };
    hooks.midiLearnedCc = [this] (const juce::String& id) { return proc.learnedCcForParam (id); };
    hooks.onMidiLearn = [this] (const juce::String& id)
    {
        proc.armMidiLearn (id);
        repaintTree (*this);
    };
    hooks.onMidiClear = [this] (const juce::String& id)
    {
        proc.setParamCcMapping (id, -1);
        proc.flushMidiMapToSettings();
        repaintTree (*this);
    };
    proc.addMidiMapChangedListener (this, [this] { midiMapChanged(); });

    auto& props = appProps();
    theme::setTheme (props.getIntValue ("theme", 0));
    const int rm = props.getIntValue ("reduceMotion", -1);
    hooks.reduceMotion = rm < 0 ? systemReduceMotion() : rm != 0;
    proc.setFreeBpm (props.getDoubleValue ("freeBpm", 120.0));

    tooltip.setAlwaysOnTop (true);

    buildUi();
    showPage (0);

    setResizable (true, true);
    setResizeLimits (870, 540, 2320, 1440);            // 75 % .. 200 % UI scale
    if (getConstrainer() != nullptr)
        getConstrainer()->setFixedAspectRatio (1160.0 / 720.0);
    const int savedScale = props.getIntValue ("uiScale", 100);
    applyUiScale (savedScale, false);
    // clampUiScaleToDisplay can only probe the real monitor once the peer exists
    // (in the constructor getPeer() is null, so the first pass measured the primary
    // display). Re-check shortly after placement - a no-op when the scale fits.
    juce::Component::SafePointer<ModFxEditor> safeThis (this);
    juce::Timer::callAfterDelay (120, [safeThis, savedScale]
    {
        if (safeThis != nullptr)
            safeThis->applyUiScale (savedScale, false);
    });
}

ModFxEditor::~ModFxEditor()
{
    if (keyHost != nullptr)
        keyHost->removeKeyListener (this);
    proc.removeMidiMapChangedListener (this);
    proc.cancelMidiLearn();
    auto& props = appProps();
    props.setValue ("theme", theme::getTheme());
    props.setValue ("reduceMotion", hooks.reduceMotion ? 1 : 0);
    props.saveIfNeeded();
}

// ---------------------------------------------------------------------------
// buildUi — (re)creates the whole widget tree for the current theme.
// ---------------------------------------------------------------------------
void ModFxEditor::buildUi()
{
    {
        auto kids = getChildren();
        for (auto* c : kids)
            removeChildComponent (c);
    }

    status.reset(); meterIn.reset(); meterOut.reset(); kOut.reset();
    tabPerform.reset(); tabRack.reset(); tabMorph.reset();
    bFxOn.reset(); bRollAll.reset(); bRollGlitch.reset(); bRollFx.reset(); bRollSteps.reset();
    themeChip0.reset(); themeChip1.reset(); themeChip2.reset(); bMenu.reset();
    performPage.reset(); rackPage.reset(); morphPage.reset();

    tooltip.setColour (juce::TooltipWindow::backgroundColourId, well);
    tooltip.setColour (juce::TooltipWindow::textColourId, onWell);   // ivory on well was ~1:1 in BONE
    tooltip.setColour (juce::TooltipWindow::outlineColourId, amber.withAlpha (0.45f));

    // ---- header ----
    status = std::make_unique<ui::StatusDisplay> (proc);
    status->setTooltip ("Click the readout to type the free-running tempo (BPM) used when no host transport is playing");
    status->onBpmEdited = [this] (double bpm)
    {
        proc.setFreeBpm (bpm);
        auto& p = appProps();
        p.setValue ("freeBpm", bpm);
        p.saveIfNeeded();
    };
    meterIn = std::make_unique<ui::LevelMeter> (proc, false);
    meterOut = std::make_unique<ui::LevelMeter> (proc, true);
    addAndMakeVisible (*status);
    addAndMakeVisible (*meterIn);
    addAndMakeVisible (*meterOut);

    kOut = std::make_unique<ui::MfxKnob>();
    kOut->bind (proc.state(), ids::out_gain, "OUTPUT",
                [] (float n) { return juce::String (-24.0f + n * 36.0f, 1) + " dB"; }, amber,
                "Master output level");
    kOut->setParseFn ([] (const juce::String& t, float& n)
    {
        const float v = t.retainCharacters ("0123456789.-+").getFloatValue();
        n = juce::jlimit (0.0f, 1.0f, (v + 24.0f) / 36.0f);
        return true;
    });
    addAndMakeVisible (*kOut);

    bMenu = std::make_unique<ui::MfxMenuButton>();
    bMenu->setTooltip ("Menu - presets (search, save, load), undo/redo, A/B, MIDI export, themes, UI scale, reduce motion, reset, about");
    bMenu->onClick = [this] { showMenu(); };
    addAndMakeVisible (*bMenu);

    // ---- page tabs ----
    tabPerform = std::make_unique<ui::MfxButton> ("PERFORM", ui::MfxButton::Style::Tab);
    tabRack = std::make_unique<ui::MfxButton> ("FX RACK", ui::MfxButton::Style::Tab);
    tabMorph = std::make_unique<ui::MfxButton> ("MORPH", ui::MfxButton::Style::Tab);
    tabPerform->setAccent (amber).setMomentary ([this] { showPage (0); });
    tabRack->setAccent (amber).setMomentary ([this] { showPage (1); });
    tabMorph->setAccent (amber).setMomentary ([this] { showPage (2); });
    for (auto* t : { tabPerform.get(), tabRack.get(), tabMorph.get() })
        addAndMakeVisible (*t);

    // ---- theme chips ----
    std::unique_ptr<ui::MfxButton>* chipHolders[3] = { &themeChip0, &themeChip1, &themeChip2 };
    for (int i = 0; i < 3 && i < theme::numThemes(); ++i)
    {
        auto chip = std::make_unique<ui::MfxButton> (theme::themeShortName (i), ui::MfxButton::Style::Tab);
        chip->setShowLed (false);
        chip->setAccent (amber);
        chip->setSelected (theme::getTheme() == i);
        chip->setTooltip (theme::themeName (i) + " - " + theme::themeTag (i));
        chip->setMomentary ([this, i]
        {
            juce::Component::SafePointer<ModFxEditor> safe (this);
            juce::MessageManager::callAsync ([safe, i] { if (safe != nullptr) safe->applyTheme (i); });
        });
        *chipHolders[i] = std::move (chip);
        addAndMakeVisible (**chipHolders[i]);
    }

    // ---- FX on/off + roll buttons ----
    bFxOn = std::make_unique<ui::MfxButton> ("FX ON");
    bFxOn->bindToggle (proc.state(), ids::fx_on);
    bFxOn->setOnText ("FX").setOffText ("FX").setAccent (amber);   // LED = on/off (was "FX OFF" while off)
    bFxOn->setTooltip ("FX section power - switch off to hear only the glitch engine");
    addAndMakeVisible (*bFxOn);

    bRollAll = std::make_unique<ui::MfxButton> ("RANDOM ALL");
    bRollGlitch = std::make_unique<ui::MfxButton> ("ROLL GLITCH");
    bRollFx = std::make_unique<ui::MfxButton> ("ROLL FX");
    bRollSteps = std::make_unique<ui::MfxButton> ("ROLL STEPS");
    bRollAll->setMomentary ([this] { proc.randomiseAll(); });
    bRollGlitch->setMomentary ([this] { proc.rollGlitch(); });
    bRollFx->setMomentary ([this] { proc.rollFx(); });
    bRollSteps->setMomentary ([this] { proc.rollSteps(); });
    bRollAll->setAccent (amber);
    bRollGlitch->setAccent (jade);
    bRollFx->setAccent (jade);
    bRollSteps->setAccent (green);
    bRollAll->setTooltip ("Roll glitch, FX settings and step patterns");
    bRollGlitch->setTooltip ("Roll new glitch engine settings");
    bRollFx->setTooltip ("Roll new effect types and parameters");
    bRollSteps->setTooltip ("Roll new step patterns");
    for (auto* b : { bRollAll.get(), bRollGlitch.get(), bRollFx.get(), bRollSteps.get() })
        addAndMakeVisible (*b);

    // ---- pages ----
    performPage = std::make_unique<ui::PerformPage> (proc);
    rackPage = std::make_unique<ui::RackPage> (proc);
    morphPage = std::make_unique<ui::MorphPage> (proc);
    performPage->onDragMidi = [this] (juce::Component* src) { dragPatternOut (src); };
    performPage->onSaveMidi = [this] { savePatternDialog(); };
    addAndMakeVisible (*performPage);
    addChildComponent (*rackPage);
    addChildComponent (*morphPage);

    showPage (currentPage);
    resized();
    repaint();
}

// ---------------------------------------------------------------------------
void ModFxEditor::applyTheme (int index)
{
    theme::setTheme (index);
    auto& props = appProps();
    props.setValue ("theme", index);
    props.saveIfNeeded();

    buildUi();
    if (browser != nullptr)
    {
        // buildUi detaches every child (including the overlay): re-attach it on top
        addAndMakeVisible (*browser);
        browser->setBounds (getLocalBounds());
        browser->toFront (true);
        browser->applyThemeColours();
    }
    repaintTree (*this);
}

// One true UI scale: the whole editor is a 1160 x 720 design space drawn at
// width / 1160, so every font, knob, row and hit target scales together. The
// menu offers 75..200 %; the choice is remembered per user ("uiScale" in the
// settings file). Dragging the window corner scales freely within 75..200 %.
static const int kUiScalePcts[] = { 75, 100, 125, 150, 175, 200 };
static constexpr int kNumUiScales = (int) (sizeof (kUiScalePcts) / sizeof (kUiScalePcts[0]));

// A UI scale that would put the editor (plus a title bar / window chrome) past
// the display's work area is stepped down to the largest preset size that
// fits - 200 % on a 1440p screen used to open with the title bar off-screen.
static int clampUiScaleToDisplay (juce::Component* editor, int pct)
{
    const auto& displays = juce::Desktop::getInstance().getDisplays();
    // Probe at the editor's own position (multi-monitor / mixed DPI: the old
    // probe always started at 0,0 and therefore always measured the primary).
    const auto origin = editor != nullptr && editor->getPeer() != nullptr ? editor->getScreenPosition()
                                                                          : juce::Point<int> (0, 0);
    const auto probe = juce::Rectangle<int> (origin.x, origin.y, juce::roundToInt (1160.0 * pct / 100.0),
                                             juce::roundToInt (720.0 * pct / 100.0));
    const auto* d = displays.getDisplayForRect (probe);
    if (d == nullptr)
        d = displays.getDisplayForPoint (origin.toFloat());
    if (d == nullptr)
        d = displays.getPrimaryDisplay();
    if (d == nullptr)
        return pct;
    const auto area = d->userBounds.toNearestInt();
    for (int i = kNumUiScales - 1; i >= 0; --i)
    {
        const int c = kUiScalePcts[i];
        if (c > pct)
            continue;
        const int w = juce::roundToInt (1160.0 * c / 100.0), h = juce::roundToInt (720.0 * c / 100.0);
        if (w + 24 <= area.getWidth() && h + 64 <= area.getHeight())
            return c;
    }
    return 75;
}

void ModFxEditor::applyUiScale (int pct, bool remember)
{
    pct = clampUiScaleToDisplay (this, juce::jlimit (75, 200, pct));
    const int w = juce::roundToInt (1160.0 * pct / 100.0), h = juce::roundToInt (720.0 * pct / 100.0);
    if (w != getWidth() || h != getHeight())
        setSize (w, h);                 // triggers resized()
    else
        resized();
    if (remember)
    {
        auto& props = appProps();
        props.setValue ("uiScale", pct);
        props.saveIfNeeded();
    }
    repaint();
}

void ModFxEditor::stepPreset (int delta)
{
    const int n = proc.getNumPresets();
    if (n <= 0)
        return;
    const int cur = proc.currentPreset();
    const int next = cur < 0 ? (delta > 0 ? 0 : n - 1) : (cur + delta + n) % n;
    applyPreset (next);
}

void ModFxEditor::toggleReduceMotion()
{
    hooks.reduceMotion = ! hooks.reduceMotion;
    appProps().setValue ("reduceMotion", hooks.reduceMotion ? 1 : 0);
    appProps().saveIfNeeded();
    repaintTree (*this);
}

bool ModFxEditor::doUndo()
{
    if (proc.undo())
    {
        repaintTree (*this);
        return true;
    }
    return false;
}

bool ModFxEditor::doRedo()
{
    if (proc.redo())
    {
        repaintTree (*this);
        return true;
    }
    return false;
}

void ModFxEditor::mouseDown (const juce::MouseEvent&)
{
    grabKeyboardFocus();
}

void ModFxEditor::parentHierarchyChanged()
{
    // Listen for keys on whatever window component hosts us (the standalone's
    // DocumentWindow, or this editor itself when a DAW hosts the plugin).
    auto* top = getTopLevelComponent();
    if (top == keyHost.getComponent())
        return;
    if (keyHost != nullptr)
        keyHost->removeKeyListener (this);
    keyHost = top;
    if (top != nullptr)
        top->addKeyListener (this);
}

bool ModFxEditor::handleUndoKeys (const juce::KeyPress& key)
{
    const auto mods = key.getModifiers();
    if (! mods.isCommandDown() || mods.isAltDown())
        return false;
    // A focused text box (BPM readout, typed value, preset search) owns Ctrl+Z / Ctrl+Y
    if (dynamic_cast<juce::TextEditor*> (juce::Component::getCurrentlyFocusedComponent()) != nullptr)
        return false;

    // A real Ctrl+Z arrives on Windows as key code 'Z' (the peer maps the scan
    // code back to the character), but a control character can also come
    // through (26 = ^Z / 25 = ^Y) - accept both spellings. Shift+Ctrl+Z and
    // Ctrl+Y are redo.
    const int kc = key.getKeyCode();
    if (kc == 'Z' || kc == 'z' || kc == 26)
    {
        // consume Ctrl+Z only when an undo actually happened, so the host's own
        // Undo still fires when this instance has nothing to undo
        return mods.isShiftDown() ? doRedo() : doUndo();
    }
    if (kc == 'Y' || kc == 'y' || kc == 25)
        return doRedo();
    return false;
}

// Navigation keys (no modifier): [ / ] step the factory presets, B flips A/B,
// M jumps to the MORPH page. Never while a text box has focus (BPM readout,
// typed values).
bool ModFxEditor::handleNavKeys (const juce::KeyPress& key)
{
    const auto mods = key.getModifiers();
    if (mods.isCommandDown() || mods.isCtrlDown() || mods.isAltDown() || mods.isShiftDown())
        return false;
    if (dynamic_cast<juce::TextEditor*> (juce::Component::getCurrentlyFocusedComponent()) != nullptr)
        return false;
    // Unmodified single-key shortcuts ([ ] B M) only in the standalone editor: in a
    // DAW's plugin window they would swallow plain keys the host gives the plugin.
    // Hosted, the same actions stay available from the UI; Ctrl+Z / Ctrl+Y still work.
    if (proc.wrapperType != juce::AudioProcessor::wrapperType_Standalone
        && proc.wrapperType != juce::AudioProcessor::wrapperType_Undefined)
        return false;

    const int kc = key.getKeyCode();
    if (kc == '[' || kc == ']')
    {
        stepPreset (kc == '[' ? -1 : 1);
        return true;
    }
    if (kc == 'B' || kc == 'b')
    {
        // only consume the key when the switch actually happens
        if (proc.hasOtherABSlot() && proc.toggleAB())
        {
            repaintTree (*this);
            return true;
        }
        return false;
    }
    if (kc == 'M' || kc == 'm')
    {
        if (currentPage == 2)
            return false;
        showPage (2);
        return true;
    }
    return false;
}

// Tab / Shift+Tab: move keyboard focus through every visible focusable control
// in tree order (wrapping). JUCE's own Tab handling only walks *siblings* of the
// focused component, so with the editor itself holding the focus (the startup
// state) or with a control on a page boundary Tab went nowhere; this walks the
// whole editor instead and skips hidden pages. Widgets consume their own arrows
// / Space / Return, so those never reach here.
static void collectFocusables (juce::Component& c, std::vector<juce::Component*>& out)
{
    for (auto* ch : c.getChildren())
    {
        if (ch->getWantsKeyboardFocus() && ch->isVisible() && ch->isEnabled())
            out.push_back (ch);
        collectFocusables (*ch, out);
    }
}

bool ModFxEditor::handleTabKey (const juce::KeyPress& key)
{
    if (! key.isKeyCode (juce::KeyPress::tabKey))
        return false;
    const auto mods = key.getModifiers();
    if (mods.isCtrlDown() || mods.isAltDown() || mods.isCommandDown())
        return false;                    // Ctrl+Tab and friends belong to the host

    std::vector<juce::Component*> focusables;
    collectFocusables (*this, focusables);
    if (focusables.empty())
        return true;

    const bool back = mods.isShiftDown();
    auto* cur = juce::Component::getCurrentlyFocusedComponent();
    int idx = -1;
    for (int i = 0; i < (int) focusables.size(); ++i)
        if (focusables[(size_t) i] == cur || focusables[(size_t) i]->isParentOf (cur))
            idx = i;

    const int n = (int) focusables.size();
    const int next = idx < 0 ? (back ? n - 1 : 0) : (idx + (back ? -1 : 1) + n) % n;
    focusables[(size_t) next]->grabKeyboardFocus();
    return true;
}

bool ModFxEditor::keyPressed (const juce::KeyPress& key)
{
    return handleTabKey (key) || handleFindKey (key) || handleUndoKeys (key) || handleNavKeys (key);
}

bool ModFxEditor::keyPressed (const juce::KeyPress& key, juce::Component*)
{
    return handleTabKey (key) || handleFindKey (key) || handleUndoKeys (key) || handleNavKeys (key);
}

void ModFxEditor::resetAllParams()
{
    proc.loadFactoryPreset (0);          // "Init Patch" = every parameter at its default
    repaintTree (*this);
}

void ModFxEditor::applyPreset (int index)
{
    proc.loadFactoryPreset (index);
    repaintTree (*this);
}

void ModFxEditor::loadUserPresetByName (const juce::String& name)
{
    if (proc.loadUserPreset (name))
        repaintTree (*this);
    else
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
            "ModFX Pro", "Could not load preset \"" + name + "\".", "OK", this);
}

void ModFxEditor::savePresetDialog()
{
    auto folder = proc.userPresetFolder();
    folder.createDirectory();
    presetChooser = std::make_unique<juce::FileChooser> ("Save ModFX preset",
        folder.getChildFile ("My Preset.mfxp"), "*.mfxp");

    juce::Component::SafePointer<ModFxEditor> safe (this);
    presetChooser->launchAsync (juce::FileBrowserComponent::saveMode
                                    | juce::FileBrowserComponent::canSelectFiles
                                    | juce::FileBrowserComponent::warnAboutOverwriting,
        [safe] (const juce::FileChooser& fc)
        {
            if (safe == nullptr)
                return;
            auto f = fc.getResult();
            if (f == juce::File())
                return;
            if (! f.hasFileExtension ("mfxp"))
                f = f.getSiblingFile (f.getFileName() + ".mfxp");   // append: withFileExtension replaced a dotted name ("V2.1")
            if (! safe->proc.savePresetToFile (f))
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
                    "ModFX Pro", "Could not write " + f.getFullPathName(), "OK", safe.getComponent());
        });
}

// ---------------------------------------------------------------------------
// MIDI drag-out + MIDI map refresh
// ---------------------------------------------------------------------------
void ModFxEditor::midiMapChanged()
{
    repaintTree (*this);          // CC badges update; learning finished in the timer
}

bool ModFxEditor::exportPatternToFile (const juce::File& file)
{
    const double bpm = juce::jlimit (20.0, 400.0, proc.uiBpm.load());
    return proc.exportPatternMidi (file, bpm);
}

void ModFxEditor::dragPatternOut (juce::Component* source)
{
    auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("ModFX Pro");
    dir.createDirectory();
    // unique per-instance / per-drag name: two instances used to overwrite each
    // other's fixed "ModFX Pattern.mid" (and the file was never cleaned up).
    static std::atomic<int> dragSerial { 0 };
    const auto file = dir.getChildFile ("ModFX Pattern " + juce::String (juce::Time::currentTimeMillis())
                                        + "-" + juce::String ((int) dragSerial.fetch_add (1)) + ".mid");
    if (! exportPatternToFile (file))
        return;
    // native OLE drag of the .mid file. The drag runs asynchronously (it is queued
    // on a thread pool), so the file is deleted from the finish callback - deleting
    // it here removed it before the drop target could read the path.
    juce::DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, source,
        [file] { file.deleteFile(); });
}

void ModFxEditor::savePatternDialog()
{
    auto folder = proc.userPresetFolder();
    folder.createDirectory();
    presetChooser = std::make_unique<juce::FileChooser> ("Save ModFX pattern as MIDI",
        folder.getChildFile ("ModFX Pattern.mid"), "*.mid");

    juce::Component::SafePointer<ModFxEditor> safe (this);
    presetChooser->launchAsync (juce::FileBrowserComponent::saveMode
                                    | juce::FileBrowserComponent::canSelectFiles
                                    | juce::FileBrowserComponent::warnAboutOverwriting,
        [safe] (const juce::FileChooser& fc)
        {
            if (safe == nullptr)
                return;
            auto f = fc.getResult();
            if (f == juce::File())
                return;
            if (! f.hasFileExtension ("mid"))
                f = f.withFileExtension ("mid");
            if (! safe->exportPatternToFile (f))
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
                    "ModFX Pro", "Could not write " + f.getFullPathName(), "OK", safe.getComponent());
        });
}

void ModFxEditor::loadPresetDialog()
{
    auto folder = proc.userPresetFolder();
    folder.createDirectory();
    presetChooser = std::make_unique<juce::FileChooser> ("Load ModFX preset", folder, "*.mfxp");

    juce::Component::SafePointer<ModFxEditor> safe (this);
    presetChooser->launchAsync (juce::FileBrowserComponent::openMode
                                    | juce::FileBrowserComponent::canSelectFiles,
        [safe] (const juce::FileChooser& fc)
        {
            if (safe == nullptr)
                return;
            auto f = fc.getResult();
            if (f == juce::File())
                return;
            if (! safe->proc.loadPresetFile (f))
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
                    "ModFX Pro", f.getFileName() + " is not a ModFX preset.", "OK", safe.getComponent());
            else
                repaintTree (*safe);
        });
}

void ModFxEditor::showAbout()
{
    juce::AlertWindow::showMessageBoxAsync (
        juce::MessageBoxIconType::InfoIcon,
        juce::String ("ModFX Pro ") + MFX_VERSION,
        "Glitch engine + six-slot sequenced multi-FX.\n\n"
        "Moddy Audio  -  Model MFP-01\n"
        "VST3 + Standalone  -  Windows x64  -  built with JUCE 9",
        "Close", this);
}

void ModFxEditor::showMenu()
{
    juce::PopupMenu themes;
    for (int i = 0; i < theme::numThemes(); ++i)
        themes.addItem (100 + i, theme::themeName (i), true, theme::getTheme() == i);

    // ---- Preset submenu: factory list (grouped by category), user list, save / load ----
    juce::PopupMenu presets;
    const int nPresets = proc.getNumPresets();
    const int cur = proc.currentPreset();
    const bool unmodified = proc.isLoadedPresetUnmodified();
    {
        // menu ids stay 200 + factory index; the category submenus are presentation only
        presets.addItem (302, "Search presets...  (Ctrl+F)");
        presets.addSeparator();
        static const char* cats[7] = { "Utility", "Stutter", "Lo-Fi", "Filter", "Glitch", "Space", "Rhythm" };
        for (const char* c : cats)
        {
            juce::PopupMenu sub;
            for (int i = 0; i < nPresets; ++i)
                if (proc.getPresetCategory (i) == c)
                    sub.addItem (200 + i, proc.getPresetName (i), true, unmodified && cur == i);
            if (sub.getNumItems() > 0)
                presets.addSubMenu (c, sub);
        }
        juce::StringArray known;
        for (const char* c : cats)
            known.add (c);
        for (int i = 0; i < nPresets; ++i)
            if (! known.contains (proc.getPresetCategory (i)))
                presets.addItem (200 + i, proc.getPresetName (i), true, unmodified && cur == i);
    }
    const auto userNames = proc.getUserPresetNames();
    if (! userNames.isEmpty())
    {
        presets.addSeparator();
        for (int i = 0; i < userNames.size() && i < kMaxUserPresetItems; ++i)
            presets.addItem (400 + i, userNames[i]);
    }
    presets.addSeparator();
    presets.addItem (300, "Save preset...");
    presets.addItem (301, "Load preset file...");

    const bool onA = proc.abSlot() == 0;
    const juce::String header = juce::String ("MODFX PRO  ") + MFX_VERSION;

    juce::PopupMenu m;
    m.addSectionHeader (header);
    m.addItem (7, "Undo", proc.canUndo());
    m.addItem (8, "Redo", proc.canRedo());
    m.addSeparator();
    m.addSubMenu ("Preset", presets);
    m.addItem (5, onA ? "Copy A to B" : "Copy B to A", true);
    m.addItem (6, "Switch A / B  (B)", proc.hasOtherABSlot(), ! onA);
    m.addItem (9, "Export MIDI pattern...");
    {
        const auto isOn = [this] (const char* id)
        {
            auto* v = proc.state().getRawParameterValue (id);
            return v != nullptr && v->load() > 0.5f;
        };
        m.addSeparator();
        m.addItem (600, "MIDI CC control  (cc_on)", true, isOn (ids::cc_on));
        m.addItem (601, "MIDI scene recall  (scn_midi)", true, isOn (ids::scn_midi));
        m.addItem (602, "Output clip guard  (out_lim)", true, isOn (ids::out_lim));

        // g_minlen / g_maxlen have no knob on the Perform page (it is full); they cap
        // which of the 8 REPEAT LENGTHS knobs can win. Offer the seven musical steps.
        juce::PopupMenu lenMin, lenMax;
        for (int i = 0; i < kLenStepCount; ++i)
        {
            const float norm = (float) i / 15.0f;
            auto isNear = [this] (const char* id, float want)
            {
                auto* v = proc.state().getRawParameterValue (id);
                return v != nullptr && std::abs (v->load() - want) < 0.5f / 15.0f;
            };
            const auto nm = lenStepName (i + 1);
            lenMin.addItem (700 + i, nm, true, isNear (ids::g_minlen, norm));
            lenMax.addItem (720 + i, nm, true, isNear (ids::g_maxlen, norm));
        }
        juce::PopupMenu range;
        range.addSubMenu ("Minimum", lenMin);
        range.addSubMenu ("Maximum", lenMax);
        m.addSubMenu ("Glitch length range", range);
    }
    m.addSeparator();
    m.addSubMenu ("Theme", themes);
    {
        juce::PopupMenu scales;
        const int curPct = juce::roundToInt (100.0 * getWidth() / 1160.0);
        for (int i = 0; i < kNumUiScales; ++i)
            scales.addItem (500 + i, juce::String (kUiScalePcts[i]) + " %", true, kUiScalePcts[i] == curPct);
        m.addSubMenu ("UI scale", scales);
    }
    m.addItem (2, "Reduce motion", true, hooks.reduceMotion);
    m.addSeparator();
    m.addItem (3, "Reset all parameters");
    m.addItem (4, "About ModFX Pro...");

    juce::Component::SafePointer<ModFxEditor> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (bMenu.get()).withMinimumWidth (240),
                     [safe, userNames] (int result)
                     {
                         if (safe == nullptr || result == 0)
                             return;
                         // Exact ids first, then the index ranges, and each range is
                         // clamped to what was actually added: with 101+ user presets
                         // id 500 (UI scale 75 %) used to load the 101st user preset,
                         // because the user branch was unbounded.
                         if (result == 300)
                             safe->savePresetDialog();
                         else if (result == 301)
                             safe->loadPresetDialog();
                         else if (result == 302)
                             safe->openPresetBrowser();
                         else if (result >= 100 && result < 100 + theme::numThemes())
                             safe->applyTheme (result - 100);
                         else if (result == 7)
                             safe->doUndo();
                         else if (result == 8)
                             safe->doRedo();
                         else if (result >= 200 && result < 200 + juce::jmin (100, safe->proc.getNumPresets()))
                             safe->applyPreset (result - 200);
                         else if (result >= 400 && result < 400 + juce::jmin (kMaxUserPresetItems, userNames.size()))
                             safe->loadUserPresetByName (userNames[result - 400]);
                         else if (result == 5)
                             safe->proc.copyToOtherABSlot();
                         else if (result == 9)
                             safe->savePatternDialog();
                         else if (result == 6)
                         {
                             if (safe->proc.toggleAB())
                                 repaintTree (*safe);
                         }
                         else if (result == 2)
                             safe->toggleReduceMotion();
                         else if (result >= 500 && result < 500 + kNumUiScales)
                             safe->applyUiScale (kUiScalePcts[result - 500], true);
                         else if (result == 3)
                             safe->resetAllParams();
                         else if (result == 4)
                             safe->showAbout();
                         else if (result == 600 || result == 601 || result == 602)
                         {
                             const char* id = result == 600 ? ids::cc_on : (result == 601 ? ids::scn_midi : ids::out_lim);
                             if (auto* prm = safe->proc.state().getParameter (id))
                                 prm->setValueNotifyingHost (prm->getValue() > 0.5f ? 0.0f : 1.0f);
                             repaintTree (*safe);
                         }
                         else if (result >= 700 && result < 740)
                         {
                             const int i = juce::jlimit (0, kLenStepCount - 1, (result >= 720 ? result - 720 : result - 700));
                             const char* id = result >= 720 ? ids::g_maxlen : ids::g_minlen;
                             if (auto* prm = safe->proc.state().getParameter (id))
                                 prm->setValueNotifyingHost ((float) i / 15.0f);
                             repaintTree (*safe);
                         }
                     });
}

// ---------------------------------------------------------------------------
void ModFxEditor::showPage (int index)
{
    currentPage = juce::jlimit (0, 2, index);
    if (performPage) performPage->setVisible (currentPage == 0);
    if (rackPage)    rackPage->setVisible (currentPage == 1);
    if (morphPage)   morphPage->setVisible (currentPage == 2);
    if (tabPerform)  tabPerform->setSelected (currentPage == 0);
    if (tabRack)     tabRack->setSelected (currentPage == 1);
    if (tabMorph)    tabMorph->setSelected (currentPage == 2);
    repaint();
}

void ModFxEditor::resized()
{
    const float s = (float) getWidth() / 1160.0f;
    auto R = [s] (float x, float y, float w, float h) -> juce::Rectangle<int>
    {
        return { juce::roundToInt (x * s), juce::roundToInt (y * s), juce::roundToInt (w * s), juce::roundToInt (h * s) };
    };

    if (status)   status->setBounds (R (418, 17, 340, 38));
    if (meterIn)  meterIn->setBounds (R (880, 14, 40, 40));
    if (meterOut) meterOut->setBounds (R (928, 14, 40, 40));
    if (kOut)     kOut->setBounds (R (1004, 8, 76, 62));
    if (bMenu)    bMenu->setBounds (R (1100, 16, 36, 36));

    if (tabPerform) tabPerform->setBounds (R (20, 82, 130, 34));
    if (tabRack)    tabRack->setBounds (R (156, 82, 124, 34));
    if (tabMorph)   tabMorph->setBounds (R (286, 82, 108, 34));

    if (themeChip0) themeChip0->setBounds (R (398, 85, 54, 28));
    if (themeChip1) themeChip1->setBounds (R (456, 85, 54, 28));
    if (themeChip2) themeChip2->setBounds (R (514, 85, 54, 28));

    if (bRollSteps)  bRollSteps->setBounds (R (574, 82, 100, 34));
    if (bRollFx)     bRollFx->setBounds (R (680, 82, 88, 34));
    if (bRollGlitch) bRollGlitch->setBounds (R (774, 82, 108, 34));
    if (bRollAll)    bRollAll->setBounds (R (888, 82, 112, 34));
    if (bFxOn)       bFxOn->setBounds (R (1006, 82, 134, 34));

    const auto content = R (20, 122, 1120, 574);
    if (performPage) performPage->setBounds (content);
    if (rackPage)    rackPage->setBounds (content);
    if (morphPage)   morphPage->setBounds (content);
    if (browser != nullptr) browser->setBounds (getLocalBounds());
}

// ---------------------------------------------------------------------------
void ModFxEditor::paint (juce::Graphics& g)
{
    const float s = (float) getWidth() / 1160.0f;
    const float w = (float) getWidth(), h = (float) getHeight();

    // anodised base
    {
        juce::ColourGradient grad (plateTop, 0.0f, 0.0f, plateBot, 0.0f, h, false);
        grad.addColour (0.45, plateMid);
        g.setGradientFill (grad);
        g.fillRect (getLocalBounds());
    }

    // brushed texture (tiled vertically, stretched across the width)
    {
        auto& tex = brushedTexture();
        const float th = (float) tex.getHeight() * (w / (float) tex.getWidth());
        g.setOpacity (textureStrength);
        for (float y = 0.0f; y < h; y += th)
            g.drawImage (tex, 0, (int) y, (int) w, (int) (th + 1.0f), 0, 0, tex.getWidth(), tex.getHeight(), false);
        g.setOpacity (1.0f);
    }

    // vignette
    {
        auto& v = vignetteTile();
        g.setOpacity (lightPlate ? 0.45f : 1.0f);
        g.drawImage (v, 0, 0, getWidth(), getHeight(), 0, 0, v.getWidth(), v.getHeight(), false);
        g.setOpacity (1.0f);
    }

    paintHeader (g, s);
    paintNav (g, s);
    paintFooter (g, s);
}

void ModFxEditor::paintHeader (juce::Graphics& g, float s)
{
    const float w = (float) getWidth();

    // emblem: hardware badge with a step-wave glyph
    {
        const juce::Point<float> c (48.0f * s, 37.0f * s);
        const float r = 19.0f * s;

        g.setColour (juce::Colours::black.withAlpha (0.40f));
        g.fillEllipse (c.x - r - 1.5f * s, c.y - r + 1.5f * s, 2.0f * (r + 1.5f * s), 2.0f * (r + 1.5f * s));

        juce::ColourGradient grad (brassHi, c.x - r * 0.4f, c.y - r * 0.5f, brassLo, c.x + r * 0.55f, c.y + r * 0.7f, true);
        grad.addColour (0.35, brass);
        grad.addColour (0.70, brassMid);
        g.setGradientFill (grad);
        g.fillEllipse (c.x - r, c.y - r, 2.0f * r, 2.0f * r);

        g.setColour (juce::Colours::black.withAlpha (0.55f));
        g.drawEllipse (c.x - r, c.y - r, 2.0f * r, 2.0f * r, 1.3f * s);
        g.setColour (juce::Colours::white.withAlpha (lightPlate ? 0.40f : 0.26f));
        juce::Path hi;
        hi.addCentredArc (c.x, c.y, r * 0.9f, r * 0.9f, 0.0f, juce::degreesToRadians (-165.0f), juce::degreesToRadians (60.0f), true);
        g.strokePath (hi, juce::PathStrokeType (1.2f * s));

        // glyph
        juce::Path glyphPath;
        const float gx = c.x, gy = c.y, u = r * 0.5f;
        glyphPath.startNewSubPath (gx - u * 1.15f, gy + u * 0.45f);
        glyphPath.lineTo (gx - u * 0.5f, gy + u * 0.45f);
        glyphPath.lineTo (gx - u * 0.5f, gy - u * 0.55f);
        glyphPath.lineTo (gx + u * 0.1f, gy - u * 0.55f);
        glyphPath.lineTo (gx + u * 0.1f, gy + u * 0.45f);
        glyphPath.lineTo (gx + u * 0.75f, gy + u * 0.45f);
        glyphPath.lineTo (gx + u * 0.75f, gy - u * 0.55f);
        glyphPath.lineTo (gx + u * 1.15f, gy - u * 0.55f);
        g.setColour (glyph);
        g.strokePath (glyphPath, juce::PathStrokeType (2.4f * s, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (glyph.withAlpha (0.35f));
        g.strokePath (glyphPath, juce::PathStrokeType (1.2f * s));
    }

    // brand
    {
        const auto f = labelBold (31.0f * s, 0.10f);
        g.setFont (f);
        const juce::String a = "MODFX", b = "PRO";
        const float x = 82.0f * s;
        const float aw = juce::GlyphArrangement::getStringWidth (f, a);
        const float bw = juce::GlyphArrangement::getStringWidth (f, b);

        auto ra = juce::Rectangle<float> (x, 5.0f * s, aw + 12.0f * s, 36.0f * s);
        auto rb = juce::Rectangle<float> (x + aw + 12.0f * s, 5.0f * s, bw + 12.0f * s, 36.0f * s);

        g.setColour (juce::Colours::black.withAlpha (lightPlate ? 0.16f : 0.45f));
        g.drawText (a, ra.translated (1.5f * s, 1.5f * s), juce::Justification::centredLeft, false);
        g.drawText (b, rb.translated (1.5f * s, 1.5f * s), juce::Justification::centredLeft, false);
        g.setColour (ivory);
        g.drawText (a, ra, juce::Justification::centredLeft, false);
        g.setColour (amber);
        g.drawText (b, rb, juce::Justification::centredLeft, false);

        g.setFont (labelMed (10.5f * s, 0.26f));
        g.setColour (ivoryDim);
        g.drawText (utf8 ("MODDY AUDIO   \xc2\xb7   MODEL MFP-01"), juce::Rectangle<float> (x + 1.0f * s, 41.0f * s, 320.0f * s, 16.0f * s),
                    juce::Justification::centredLeft, false);
    }

    // meter captions
    g.setFont (label (10.0f * s, 0.14f));
    g.setColour (ivoryDim);
    g.drawText ("IN", juce::Rectangle<float> (880.0f * s, 55.0f * s, 40.0f * s, 14.0f * s), juce::Justification::centred, false);
    g.drawText ("OUT", juce::Rectangle<float> (928.0f * s, 55.0f * s, 40.0f * s, 14.0f * s), juce::Justification::centred, false);
    g.setFont (label (8.5f * s, 0.10f));
    g.setColour (ivoryFaint);
    g.drawText ("-60   -24   -12   -6   0", juce::Rectangle<float> (872.0f * s, 67.0f * s, 104.0f * s, 10.0f * s), juce::Justification::centred, false);

    // header bevel + inlay trim
    drawBevelLine (g, 0.0f, 76.0f * s, w, 76.0f * s);

    // corner screws
    drawScrew (g, { 16.0f * s, 38.0f * s }, 4.2f * s);
    drawScrew (g, { w - 16.0f * s, 38.0f * s }, 4.2f * s);
}

void ModFxEditor::paintNav (juce::Graphics& g, float s)
{
    const float w = (float) getWidth();
    const float y = 76.5f * s;
    const float h = 45.5f * s;

    g.setColour (juce::Colours::black.withAlpha (lightPlate ? 0.05f : 0.20f));
    g.fillRect (0.0f, y, w, h);

    // inlay trim lines (walnut on Bone, metal inlay elsewhere)
    {
        juce::ColourGradient t1 (trimHi, 0.0f, y, trimLo, 0.0f, y + 3.0f * s, false);
        g.setGradientFill (t1);
        g.fillRect (0.0f, y, w, 3.0f * s);
        juce::ColourGradient t2 (trimHi, 0.0f, y + h - 2.0f * s, trimLo, 0.0f, y + h, false);
        g.setGradientFill (t2);
        g.fillRect (0.0f, y + h - 2.0f * s, w, 2.0f * s);
    }

    drawBevelLine (g, 0.0f, y + h, w, y + h);
}

void ModFxEditor::paintFooter (juce::Graphics& g, float s)
{
    const float w = (float) getWidth();

    g.setFont (label (10.0f * s, 0.12f));
    g.setColour (ivoryDim.withAlpha (0.80f));
    g.drawText (utf8 ("LEFT-CLICK + DRAG A KNOB  \xc2\xb7  SHIFT = FINE  \xc2\xb7  DOUBLE-CLICK = RESET  \xc2\xb7  RIGHT-CLICK = MENU"),
                juce::Rectangle<float> (0.0f, 699.0f * s, w, 16.0f * s), juce::Justification::centred, false);

    g.setFont (label (10.0f * s, 0.12f));
    g.setColour (ivoryDim.withAlpha (0.55f));
    g.drawText (juce::String ("MODFX PRO ") + MFX_VERSION, juce::Rectangle<float> (w - 150.0f * s, 699.0f * s, 130.0f * s, 16.0f * s),
                juce::Justification::centredRight, false);
}

// ---------------------------------------------------------------------------
juce::AudioProcessorEditor* ModFxAudioProcessor::createEditor()
{
    return new ModFxEditor (*this);
}

} // namespace mfx
