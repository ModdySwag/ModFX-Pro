#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include "ui/Widgets.h"
#include "ui/Panels.h"

namespace mfx
{

class ModFxEditor : public juce::AudioProcessorEditor,
                    public juce::DragAndDropContainer,
                    public mfx::ui::UiHooksHost,
                    private juce::KeyListener
{
public:
    explicit ModFxEditor (ModFxAudioProcessor&);
    ~ModFxEditor() override;

    // Per-editor hooks (undo, MIDI badge/learn, reduce motion) - widgets find
    // this via their parent chain, so two editors never share them.
    mfx::ui::UiHooks& uiHooks() override { return hooks; }

    void paint (juce::Graphics& g) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void parentHierarchyChanged() override;

    // Ctrl+Z = undo, Ctrl+Shift+Z / Ctrl+Y = redo. The editor's own keyPressed
    // only sees keys while the editor holds focus; the KeyListener attached to
    // the top-level window component (see parentHierarchyChanged) catches them
    // wherever focus sits inside the window - including the standalone shell.
    bool keyPressed (const juce::KeyPress&) override;
    bool keyPressed (const juce::KeyPress&, juce::Component*) override;

    void applyTheme (int index);
    void applyUiScale (int pct, bool remember);
    void stepPreset (int delta);
    void showMenu();
    void showPage (int index);
    void applyPreset (int index);
    void openPresetBrowser (const juce::String& query = {});   // search overlay (Ctrl+F)
    void closePresetBrowser();
    void loadUserPresetByName (const juce::String& name);
    void savePresetDialog();
    void loadPresetDialog();
    bool doUndo();
    bool doRedo();

    // MIDI drag-out: write the step pattern to a temp file and start an external
    // drag (the DRAG MIDI handle); the file chooser is the right-click fallback.
    void dragPatternOut (juce::Component* source);
    void savePatternDialog();
    bool exportPatternToFile (const juce::File& file);
    void midiMapChanged();
    mfx::ui::UiHooks hooks;

private:
    void buildUi();
    bool handleUndoKeys (const juce::KeyPress& key);
    bool handleNavKeys (const juce::KeyPress& key);
    bool handleTabKey (const juce::KeyPress& key);
    void toggleReduceMotion();
    void resetAllParams();
    void showAbout();
    bool handleFindKey (const juce::KeyPress& key);
    void paintHeader (juce::Graphics& g, float s);
    void paintNav (juce::Graphics& g, float s);
    void paintFooter (juce::Graphics& g, float s);

    ModFxAudioProcessor& proc;
    juce::Component::SafePointer<juce::Component> keyHost;   // window component we listen on

    std::unique_ptr<ui::StatusDisplay> status;
    std::unique_ptr<ui::LevelMeter> meterIn, meterOut;
    std::unique_ptr<ui::MfxKnob> kOut;

    std::unique_ptr<ui::MfxButton> tabPerform, tabRack, tabMorph;
    std::unique_ptr<ui::MfxButton> bFxOn, bRollAll, bRollGlitch, bRollFx, bRollSteps;
    std::unique_ptr<ui::MfxButton> themeChip0, themeChip1, themeChip2;
    std::unique_ptr<ui::MfxMenuButton> bMenu;

    std::unique_ptr<ui::PerformPage> performPage;
    std::unique_ptr<ui::RackPage> rackPage;
    std::unique_ptr<ui::MorphPage> morphPage;
    struct PresetBrowser;
    std::unique_ptr<PresetBrowser> browser;       // searchable preset list overlay

    juce::TooltipWindow tooltip { this, 700 };
    std::unique_ptr<juce::FileChooser> presetChooser;

    int currentPage = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ModFxEditor)
};

} // namespace mfx
