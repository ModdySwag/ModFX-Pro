// Custom themed standalone shell for ModFX Pro.
//
// Replaces the stock JUCE StandaloneFilterWindow chrome (default title bar and
// the pale-yellow "Audio input is muted" strip) with the plugin's own theme:
// a faceplate title bar in the active theme with the brand legend, round
// backlit window keys, and a dark notice strip that carries an "Audio / MIDI
// settings" key. Everything reads the live mfx::theme palette, so switching
// theme in the editor re-skins the window chrome too.

#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
#include "../ui/Theme.h"

namespace mfx::standalone
{
namespace
{
int loadThemePreference()
{
    juce::PropertiesFile::Options o;
    o.applicationName     = "ModFX Pro";
    o.filenameSuffix      = ".settings.ini";
    o.folderName          = "Moddy Audio";
    o.osxLibrarySubFolder = "Application Support";
    o.commonToAllUsers    = false;
    juce::PropertiesFile pf (o);
    return juce::jlimit (0, theme::numThemes() - 1, (int) pf.getIntValue ("theme", 0));
}

// ---------------------------------------------------------------------------
// Round window keys (minimise / close) painted in the live theme.
// ---------------------------------------------------------------------------
class MfxWindowButton final : public juce::Button
{
public:
    explicit MfxWindowButton (int buttonType)
        : juce::Button (buttonType == juce::DocumentWindow::closeButton ? "close" : "minimise"),
          kind (buttonType)
    {
        setWantsKeyboardFocus (false);
    }

    void paintButton (juce::Graphics& g, bool hover, bool down) override
    {
        auto b = getLocalBounds().toFloat();
        const float d = juce::jmin (b.getWidth(), b.getHeight()) * 0.60f;
        const auto c = b.getCentre();
        const auto disc = juce::Rectangle<float> (d, d).withCentre (c);

        g.setColour (theme::keyTop.interpolatedWith (theme::keyBot, down ? 0.85f : (hover ? 0.3f : 0.0f)));
        g.fillEllipse (disc);
        g.setColour (theme::keyBot.darker (0.45f).withAlpha (0.9f));
        g.drawEllipse (disc.reduced (0.5f), 1.0f);

        const bool close = (kind == juce::DocumentWindow::closeButton);
        g.setColour ((hover || down) ? (close ? theme::red.brighter (0.25f) : theme::amberHot)
                                     : theme::ivory.withAlpha (0.82f));
        const float s = d * 0.19f;
        if (close)
        {
            g.drawLine (c.x - s, c.y - s, c.x + s, c.y + s, 1.7f);
            g.drawLine (c.x + s, c.y - s, c.x - s, c.y + s, 1.7f);
        }
        else
        {
            g.drawLine (c.x - s * 1.25f, c.y, c.x + s * 1.25f, c.y, 1.7f);
        }
    }

private:
    int kind;
};

// ---------------------------------------------------------------------------
// Look & feel for the standalone window only (the audio settings dialog keeps
// the stock JUCE look).
// ---------------------------------------------------------------------------
class MfxStandaloneLnF final : public juce::LookAndFeel_V4
{
public:
    juce::Button* createDocumentWindowButton (int buttonType) override
    {
        return new MfxWindowButton (buttonType);
    }

    void drawDocumentWindowTitleBar (juce::DocumentWindow&, juce::Graphics& g, int width, int height,
                                     int titleSpaceX, int titleSpaceW,
                                     const juce::Image*, bool) override
    {
        if (width * height == 0)
            return;

        g.setGradientFill (juce::ColourGradient (theme::plateTop, 0.0f, 0.0f,
                                                 theme::plateBot, 0.0f, (float) height, false));
        g.fillRect (0, 0, width, height);
        g.setColour (theme::plateEdge);
        g.fillRect (0, height - 1, width, 1);

        const float fh = juce::jlimit (9.5f, 15.0f, (float) height * 0.36f);
        const auto fTitle = theme::labelBold (fh * 1.30f, 0.16f);
        const auto fSub   = theme::label (fh * 0.92f, 0.20f);

        const juce::String title = "MODFX PRO";
        const juce::String sub   = theme::utf8 ("MODDY AUDIO   \xc2\xb7   MODEL MFP-01   \xc2\xb7   STANDALONE");

        const int wT  = juce::GlyphArrangement::getStringWidthInt (fTitle, title);
        const int wS  = juce::GlyphArrangement::getStringWidthInt (fSub, sub);
        const int gap = 16;
        const int total = 14 + wT + gap + wS;
        const int x = juce::jlimit (titleSpaceX, juce::jmax (titleSpaceX, titleSpaceX + titleSpaceW - total),
                                    titleSpaceX + (titleSpaceW - total) / 2);

        g.setColour (theme::amberHot);
        g.fillEllipse ((float) x, (float) height * 0.5f - 3.0f, 6.5f, 6.5f);
        g.setColour (theme::ivory);
        g.setFont (fTitle);
        g.drawText (title, x + 14, 0, wT, height, juce::Justification::centredLeft, false);
        g.setColour (theme::ivoryDim);
        g.setFont (fSub);
        g.drawText (sub, x + 14 + wT + gap, 0, wS, height, juce::Justification::centredLeft, false);
    }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&,
                               bool hover, bool down) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (0.5f);
        const float rad = r.getHeight() * 0.30f;
        g.setColour (theme::well.withAlpha (0.94f));
        g.fillRoundedRectangle (r, rad);
        g.setColour ((down ? theme::amberHot : theme::amber).withAlpha (hover ? 0.9f : 0.45f));
        g.drawRoundedRectangle (r, rad, 1.0f);
    }

    void drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool) override
    {
        g.setFont (theme::label (juce::jlimit (9.0f, 12.0f, (float) b.getHeight() * 0.40f), 0.12f));
        g.setColour (b.isMouseOver() ? theme::amberHot : theme::onWell.withAlpha (0.92f));
        g.drawText (b.getButtonText().toUpperCase(), b.getLocalBounds(), juce::Justification::centred, false);
    }
};

// ---------------------------------------------------------------------------
// Notice strip shown while the audio input is muted (replaces JUCE's yellow
// NotificationArea with a dark well strip in the live theme).
// ---------------------------------------------------------------------------
class MfxNoticeBar final : public juce::Component
{
public:
    MfxNoticeBar() { setInterceptsMouseClicks (false, false); }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds();
        g.setColour (theme::well);
        g.fillRect (r);
        g.setColour (theme::wellLine);
        g.fillRect (0, getHeight() - 1, getWidth(), 1);

        const float h = (float) getHeight();
        theme::drawLed (g, { 18.0f, h * 0.5f }, 4.0f, theme::amberHot, true, 1.0f);

        const float fh = juce::jlimit (9.5f, 12.5f, h * 0.36f);
        g.setFont (theme::label (fh, 0.14f));
        g.setColour (theme::amberHot);
        g.drawText ("AUDIO INPUT IS MUTED", 30, 0, 180, getHeight(), juce::Justification::centredLeft, false);

        g.setFont (theme::labelMed (fh, 0.04f));
        g.setColour (theme::onWellDim);
        g.drawText (theme::utf8 ("to avoid a feedback loop  \xc2\xb7  the effect runs on the audio that plays  \xc2\xb7  audio device: AUDIO / MIDI SETTINGS, top left"),
                    212, 0, getWidth() - 212 - 14, getHeight(), juce::Justification::centredLeft, false);
    }
};

// ---------------------------------------------------------------------------
class MfxStandaloneWindow final : public juce::StandaloneFilterWindow,
                                  private juce::Timer
{
public:
    explicit MfxStandaloneWindow (juce::PropertySet* settingsToUse)
        : juce::StandaloneFilterWindow ("ModFX Pro", theme::well, createHolder (settingsToUse))
    {
        setLookAndFeel (&lnf);

        for (auto* c : getChildren())
        {
            if (auto* tb = dynamic_cast<juce::TextButton*> (c))
            {
                optionsButton = tb;
                tb->setButtonText ("Audio / MIDI settings");
                tb->setTooltip ("Audio / MIDI settings, save or load a state, reset to default");
            }
        }

        if (auto* content = getContentComponent())
        {
            for (auto* c : content->getChildren())
            {
                if (auto* lbl = dynamic_cast<juce::Label*> (c))
                {
                    if (lbl->getName() == "notification")
                    {
                        wrapperNotice = lbl->getParentComponent();
                        if (wrapperNotice != nullptr)
                            wrapperNotice->setVisible (false);
                    }
                }
            }

            notice = std::make_unique<MfxNoticeBar>();
            content->addChildComponent (*notice);
            notice->setVisible (false);
        }

        lastTheme = theme::getTheme();
        startTimerHz (6);
    }

    ~MfxStandaloneWindow() override
    {
        stopTimer();
        setLookAndFeel (nullptr);
    }

    void resized() override
    {
        juce::StandaloneFilterWindow::resized();

        if (optionsButton != nullptr)
        {
            const int th = juce::jmax (26, getTitleBarHeight());
            optionsButton->setBounds (10, 5, juce::jmax (140, th * 5), th - 10);
        }
    }

    void timerCallback() override
    {
        // theme switched in the editor: re-skin the chrome
        if (theme::getTheme() != lastTheme)
        {
            lastTheme = theme::getTheme();
            repaint (0, 0, getWidth(), getTitleBarHeight());
            for (auto* c : getChildren())
                c->repaint();
            if (notice != nullptr)
                notice->repaint();
        }

        // JUCE re-shows its pale notice strip whenever the mute value fires
        if (wrapperNotice != nullptr && wrapperNotice->isVisible())
            wrapperNotice->setVisible (false);

        auto* holder = getPluginHolder();
        const bool muted = holder != nullptr && (bool) holder->getMuteInputValue().getValue();
        auto* content = getContentComponent();

        if (content != nullptr && notice != nullptr)
        {
            const auto want = juce::Rectangle<int> (0, 0, content->getWidth(), 30);
            if (notice->getBounds() != want)
                notice->setBounds (want);
            if (notice->isVisible() != muted)
                notice->setVisible (muted);
        }
    }

private:
    static std::unique_ptr<juce::StandalonePluginHolder> createHolder (juce::PropertySet* settingsToUse)
    {
        const juce::Array<juce::StandalonePluginHolder::PluginInOuts> channelConfig;
        return std::make_unique<juce::StandalonePluginHolder> (settingsToUse, false, juce::String(), nullptr, channelConfig, false);
    }

    MfxStandaloneLnF lnf;
    juce::TextButton* optionsButton = nullptr;
    juce::Component* wrapperNotice = nullptr;
    std::unique_ptr<MfxNoticeBar> notice;
    int lastTheme = -1;
};

// ---------------------------------------------------------------------------
class MfxStandaloneApp final : public juce::JUCEApplication
{
public:
    MfxStandaloneApp()
    {
        juce::PropertiesFile::Options options;
        options.applicationName     = juce::CharPointer_UTF8 ("ModFX Pro");
        options.filenameSuffix      = ".settings";
        options.osxLibrarySubFolder = "Application Support";
        options.folderName          = "";
        appProperties.setStorageParameters (options);
    }

    const juce::String getApplicationName() override    { return "ModFX Pro"; }
    const juce::String getApplicationVersion() override { return JucePlugin_VersionString; }
    bool moreThanOneInstanceAllowed() override          { return false; }
    void anotherInstanceStarted (const juce::String&) override
    {
        // A second launch wakes the existing single window instead of vanishing.
        if (mainWindow != nullptr)
        {
            mainWindow->setMinimised (false);
            mainWindow->setVisible (true);
            mainWindow->toFront (true);
        }
    }

    void initialise (const juce::String&) override
    {
        theme::setTheme (loadThemePreference());
        mainWindow = std::make_unique<MfxStandaloneWindow> (appProperties.getUserSettings());
        mainWindow->setVisible (true);
    }

    void shutdown() override
    {
        mainWindow = nullptr;
        appProperties.saveIfNeeded();
    }

    void systemRequestedQuit() override
    {
        if (mainWindow != nullptr)
            mainWindow->pluginHolder->savePluginState();
        quit();
    }

private:
    juce::ApplicationProperties appProperties;
    std::unique_ptr<MfxStandaloneWindow> mainWindow;
};

} // namespace
} // namespace mfx::standalone

juce::JUCEApplicationBase* juce_CreateApplication()
{
    return new mfx::standalone::MfxStandaloneApp();
}
