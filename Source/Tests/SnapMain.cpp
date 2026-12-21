// Headless GUI snapshot renderer.
//
// Renders the ModFxEditor off-screen (no window is ever created on the
// desktop) and writes PNGs so the GUI can be reviewed without stealing focus
// or popping anything onto the user's screen.
//
// usage: ModFXSnap <outDir> [themeMask] [scale] [extra]
//   themeMask: bitmask of themes to render (default = every theme)
//   scale:     pixel scale, default 1
//   extra:     one of:
//              "blend"   - also renders the MORPH page with XY BLEND ON snapped to
//                          the FX + GLITCH corner (snap-t<theme>-morph-blend.png)
//              "browser" - also renders the preset browser opened with query "delay"
//              "map=<cc=id;cc=id>" - installs a MIDI CC learn map for the render
//                          (hermetic since MFX_TEST_HARNESS - never reads the user settings)
//              (one extra per run: map= is exclusive of the snapshot modes; run again for the others)

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "../PluginProcessor.h"
#include "../PluginEditor.h"
#include <algorithm>
#include <functional>
#include <cstdio>

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;

    // G9 palette gate: every text pair in every theme must reach its WCAG ratio
    {
        const auto audit = mfx::theme::auditContrast();
        if (audit.isNotEmpty())
        {
            std::printf ("contrast audit FAILED:\n%s", audit.toRawUTF8());
            return 2;
        }
        std::printf ("contrast audit: pass\n");
    }

    juce::File outDir = juce::File::getCurrentWorkingDirectory();
    if (argc > 1)
        outDir = juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]);
    outDir.createDirectory();

    const int themeMask = argc > 2 ? juce::String (argv[2]).getIntValue()
                                   : ((1 << mfx::theme::numThemes()) - 1);
    const float scale = argc > 3 ? juce::String (argv[3]).getFloatValue() : 1.0f;
    const juce::String extra = argc > 4 ? juce::String (argv[4]) : juce::String();

    // Per-editor hooks isolation: two instances + two editors alive at once in
    // one process. Widgets must resolve their own editor's hooks (undo, MIDI
    // badge/learn, reduce motion) via the parent chain, and closing one editor
    // must not unhook the other. (These were process-global before.)
    {
        mfx::ModFxAudioProcessor pa, pb;
        pa.prepareToPlay (48000.0, 512);
        pb.prepareToPlay (48000.0, 512);
        auto* edA = new mfx::ModFxEditor (pa);
        auto* edB = new mfx::ModFxEditor (pb);
        edA->setSize (1160, 720);
        edB->setSize (1160, 720);
        std::function<juce::Component* (juce::Component&)> firstKnob = [&] (juce::Component& root) -> juce::Component*
        {
            for (auto* c : root.getChildren())
            {
                if (dynamic_cast<mfx::ui::MfxKnob*> (c) != nullptr)
                    return c;
                if (auto* deeper = firstKnob (*c))
                    return deeper;
            }
            return nullptr;
        };
        auto* ka = firstKnob (*edA);
        auto* kb = firstKnob (*edB);
        bool ok = ka != nullptr && kb != nullptr
                  && mfx::ui::findHooks (ka) == &edA->uiHooks()
                  && mfx::ui::findHooks (kb) == &edB->uiHooks()
                  && mfx::ui::findHooks (ka) != mfx::ui::findHooks (kb);
        if (ok)
        {
            mfx::ui::userGesture (ka);                 // gesture in A pushes A's undo, not B's
            ok = pa.undo() && ! pb.undo();
        }
        delete edA;                                    // closing A must not unhook B
        ok = ok && kb != nullptr && mfx::ui::findHooks (kb) == &edB->uiHooks();
        delete edB;
        std::printf ("hooks isolation: %s\n", ok ? "pass" : "FAIL");
        if (! ok)
            return 3;
    }

    mfx::ModFxAudioProcessor proc;
    proc.prepareToPlay (48000.0, 512);

    if (extra.startsWith ("map="))
        proc.restoreMidiMap (extra.substring (4));   // CC badges for the render

    // Feed a short burst so the meters / status atoms carry live-looking values.
    {
        juce::AudioBuffer<float> buf (2, 512);
        juce::MidiBuffer midi;
        for (int block = 0; block < 40; ++block)
        {
            for (int ch = 0; ch < 2; ++ch)
            {
                auto* d = buf.getWritePointer (ch);
                for (int i = 0; i < 512; ++i)
                    d[i] = (float) ((ch == 0 ? 0.30 : 0.24) * std::sin (2.0 * juce::MathConstants<double>::pi * 220.0 * (block * 512 + i) / 48000.0));
            }
            proc.processBlock (buf, midi);
        }
        buf.clear();
        proc.processBlock (buf, midi);
    }

    {
    mfx::ModFxEditor ed (proc);
    ed.setSize (juce::roundToInt (1160.0f * scale), juce::roundToInt (720.0f * scale));

    // G9 accessibility smoke: walk the live editor tree, build every handler
    // and report how many widgets answer with a role + title (no crash).
    {
        int handlers = 0, titled = 0, withValue = 0;
        std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
        {
            if (auto h = c.createAccessibilityHandler())
            {
                ++handlers;
                if (h->getTitle().isNotEmpty())
                    ++titled;
                if (h->getValueInterface() != nullptr)
                    ++withValue;
            }
            for (auto* k : c.getChildren())
                walk (*k);
        };
        walk (ed);
        std::printf ("a11y smoke: %d handlers, %d titled, %d with a value interface\n", handlers, titled, withValue);
    }

    static const char* pageNames[3] = { "perform", "rack", "morph" };

    for (int theme = 0; theme < mfx::theme::numThemes(); ++theme)
    {
        if (((themeMask >> theme) & 1) == 0)
            continue;

        ed.applyTheme (theme);

        for (int page = 0; page < 3; ++page)
        {
            ed.showPage (page);

            juce::Image img (juce::Image::ARGB, ed.getWidth(), ed.getHeight(), true);
            {
                juce::Graphics g (img);
                ed.paintEntireComponent (g, true);
            }

            const juce::File f = outDir.getChildFile ("snap-t" + juce::String (theme) + "-" + pageNames[page] + ".png");
            f.deleteFile();
            if (auto os = std::make_unique<juce::FileOutputStream> (f))
            {
                juce::PNGImageFormat png;
                png.writeImageToStream (img, *os);
            }
            std::printf ("wrote %s\n", f.getFullPathName().toRawUTF8());
        }
    }
    } // first editor (normal render pass) out of scope

    if (extra == "blend")
    {
        // XY BLEND on, puck snapped to the FX + GLITCH corner (100% / 100%)
        auto setP = [&proc] (const juce::String& id, float inRange)
        {
            if (auto* p = proc.state().getParameter (id))
                p->setValueNotifyingHost (p->convertTo0to1 (inRange));
        };
        setP (mfx::ids::xy_on, 1.0f);
        setP (mfx::ids::xy_x, 1.0f);
        setP (mfx::ids::xy_y, 1.0f);

        // Fresh editor: the pad's puck starts on the bound XY values, and the
        // first editor was built while XY was still 50/50 (VBlank does not tick
        // in an off-screen render, so it would keep showing its centre).
        mfx::ModFxEditor ed2 (proc);
        ed2.setSize (juce::roundToInt (1160.0f * scale), juce::roundToInt (720.0f * scale));

        for (int theme = 0; theme < mfx::theme::numThemes(); ++theme)
        {
            if (((themeMask >> theme) & 1) == 0)
                continue;
            ed2.applyTheme (theme);
            ed2.showPage (2);

            juce::Image img (juce::Image::ARGB, ed2.getWidth(), ed2.getHeight(), true);
            {
                juce::Graphics g (img);
                ed2.paintEntireComponent (g, true);
            }
            const juce::File f = outDir.getChildFile ("snap-t" + juce::String (theme) + "-morph-blend.png");
            f.deleteFile();
            if (auto os = std::make_unique<juce::FileOutputStream> (f))
            {
                juce::PNGImageFormat png;
                png.writeImageToStream (img, *os);
            }
            std::printf ("wrote %s\n", f.getFullPathName().toRawUTF8());
        }
    }

    if (extra == "browser")
    {
        // Searchable preset browser overlay opened with a query ("delay")
        mfx::ModFxEditor ed3 (proc);
        ed3.setSize (juce::roundToInt (1160.0f * scale), juce::roundToInt (720.0f * scale));
        for (int theme = 0; theme < mfx::theme::numThemes(); ++theme)
        {
            if (((themeMask >> theme) & 1) == 0)
                continue;
            ed3.applyTheme (theme);
            ed3.openPresetBrowser ("delay");   // after buildUi: overlay goes to the front
            juce::Image img (juce::Image::ARGB, ed3.getWidth(), ed3.getHeight(), true);
            {
                juce::Graphics g (img);
                ed3.paintEntireComponent (g, true);
            }
            const juce::File f = outDir.getChildFile ("snap-t" + juce::String (theme) + "-preset-browser.png");
            f.deleteFile();
            if (auto os = std::make_unique<juce::FileOutputStream> (f))
            {
                juce::PNGImageFormat png;
                png.writeImageToStream (img, *os);
            }
            std::printf ("wrote %s\n", f.getFullPathName().toRawUTF8());
        }
    }

    if (extra == "keys")
    {
        // Keyboard self-test (off-screen, no peer focus): drives the key handlers
        // added for XyPad, StepLeds, MfxButton and MfxChoice directly and checks
        // the parameter they move; also checks every one of them can take focus.
        mfx::ModFxEditor edK (proc);
        edK.setSize (1160, 720);

        std::vector<juce::Component*> all;
        std::function<void (juce::Component&)> collect = [&] (juce::Component& c)
        {
            all.push_back (&c);
            for (auto* k : c.getChildren())
                collect (*k);
        };
        collect (edK);

        int pass = 0, fail = 0;
        auto chk = [&] (bool ok, const juce::String& what)
        {
            if (ok) ++pass; else ++fail;
            std::printf ("keys: %s %s\n", ok ? "ok  " : "FAIL", what.toRawUTF8());
        };
        auto rawVal = [&proc] (const juce::String& id)
        {
            auto* raw = proc.state().getRawParameterValue (id);
            return raw != nullptr ? raw->load() : -1000.0f;
        };
        // every parameter's raw value, to see which one a key press moved
        struct Snap { juce::String id; float v; };
        auto snapshot = [&proc] ()
        {
            std::vector<Snap> s;
            for (auto* p : proc.getParameters())
                if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p))
                    if (auto* raw = proc.state().getRawParameterValue (rp->paramID))
                        s.push_back ({ rp->paramID, raw->load() });
            return s;
        };
        auto diffOf = [] (const std::vector<Snap>& a, const std::vector<Snap>& b, std::vector<juce::String>& ids)
        {
            ids.clear();
            for (size_t i = 0; i < a.size() && i < b.size(); ++i)
                if (std::abs (a[i].v - b[i].v) > 1.0e-7f) ids.push_back (a[i].id);
        };

        const juce::KeyPress kLeft (juce::KeyPress::leftKey), kRight (juce::KeyPress::rightKey);
        const juce::KeyPress kUp (juce::KeyPress::upKey), kSpace (juce::KeyPress::spaceKey);

        mfx::ui::XyPad* pad = nullptr;
        mfx::ui::StepLeds* steps = nullptr;
        std::vector<mfx::ui::MfxButton*> buttons;
        std::vector<mfx::ui::MfxChoice*> choices;
        for (auto* c : all)
        {
            if (auto* p = dynamic_cast<mfx::ui::XyPad*> (c))       { if (pad == nullptr) pad = p; }
            if (auto* s = dynamic_cast<mfx::ui::StepLeds*> (c))    { if (steps == nullptr) steps = s; }
            if (auto* b = dynamic_cast<mfx::ui::MfxButton*> (c))   buttons.push_back (b);
            if (auto* ch = dynamic_cast<mfx::ui::MfxChoice*> (c))  choices.push_back (ch);
        }
        chk (pad != nullptr && steps != nullptr && ! buttons.empty() && ! choices.empty(),
             "widgets found: XyPad, StepLeds, MfxButton x" + juce::String ((int) buttons.size())
                 + ", MfxChoice x" + juce::String ((int) choices.size()));

        // ---- XyPad: arrows nudge FX X (left/right) and GLITCH Y (up/down) --------
        if (pad != nullptr)
        {
            chk (pad->getWantsKeyboardFocus(), "XyPad takes keyboard focus");
            const float x0 = rawVal (mfx::ids::xy_x), y0 = rawVal (mfx::ids::xy_y);
            const bool kr = pad->keyPressed (kRight);
            const float x1 = rawVal (mfx::ids::xy_x);
            chk (kr && std::abs (x1 - (x0 + 0.01f)) < 1.0e-4f, "XyPad: Right nudges xy_x by 0.01 (" + juce::String (x0, 3) + " -> " + juce::String (x1, 3) + ")");
            const bool ku = pad->keyPressed (kUp);
            const float y1 = rawVal (mfx::ids::xy_y);
            chk (ku && std::abs (y1 - (y0 + 0.01f)) < 1.0e-4f, "XyPad: Up nudges xy_y by 0.01 (" + juce::String (y0, 3) + " -> " + juce::String (y1, 3) + ")");
            pad->keyPressed (kLeft);
            chk (std::abs (rawVal (mfx::ids::xy_x) - x0) < 1.0e-4f, "XyPad: Left nudges xy_x back");
        }

        // ---- StepLeds: arrows move the cursor, Space toggles that step bit --------
        if (steps != nullptr)
        {
            chk (steps->getWantsKeyboardFocus(), "StepLeds takes keyboard focus");
            chk (steps->getCursor() == 0, "StepLeds: cursor starts on step 0");
            const auto b0 = snapshot();
            steps->keyPressed (kRight);
            chk (steps->getCursor() == 1, "StepLeds: Right moves the cursor to step 1");
            std::vector<juce::String> changed;
            const bool ks = steps->keyPressed (kSpace);
            const auto b1 = snapshot();
            diffOf (b0, b1, changed);
            bool bitOk = changed.size() == 1;
            if (bitOk)
            {
                const float m0 = (*std::find_if (b0.begin(), b0.end(), [&] (const Snap& s) { return s.id == changed[0]; })).v;
                const float m1 = rawVal (changed[0]);
                bitOk = (int) std::lround (m1) == ((int) std::lround (m0) ^ 2);   // bit 1 toggled
            }
            chk (ks && bitOk, "StepLeds: Space toggles step 1's bit (" + (changed.empty() ? juce::String ("no param changed") : changed[0]) + ")");
            steps->keyPressed (kSpace);                                     // toggle back
            const auto b2 = snapshot();
            double backErr = 0.0;
            for (size_t i = 0; i < b0.size() && i < b2.size(); ++i)
                backErr = juce::jmax (backErr, (double) std::abs (b0[i].v - b2[i].v));
            chk (backErr == 0.0, "StepLeds: Space again restores the pattern (diff " + juce::String (backErr, 6) + ")");
            steps->keyPressed (kLeft);
            chk (steps->getCursor() == 0, "StepLeds: Left moves the cursor back to step 0");
        }

        // ---- MfxButton: Space / Return presses the key it draws ------------------
        {
            int toggled = 0;
            for (auto* b : buttons)
            {
                const float fxBefore = rawVal (mfx::ids::fx_on);
                const auto b0 = snapshot();
                const bool kp = b->keyPressed (kSpace);
                const auto b1 = snapshot();
                std::vector<juce::String> changed;
                diffOf (b0, b1, changed);
                if (std::find (changed.begin(), changed.end(), juce::String (mfx::ids::fx_on)) != changed.end())
                {
                    ++toggled;
                    const float v = rawVal (mfx::ids::fx_on);
                    chk (kp && changed.size() == 1 && (v == 0.0f || v == 1.0f) && v != fxBefore,
                        "MfxButton: Space toggles FX ON (fx_on " + juce::String (fxBefore, 0) + " -> " + juce::String (v, 0) + ")");
                    b->keyPressed (kSpace);                            // restore
                    chk (rawVal (mfx::ids::fx_on) == fxBefore, "MfxButton: Space again restores FX ON");
                }
            }
            int focusable = 0;
            for (auto* b : buttons)
                if (b->getWantsKeyboardFocus()) ++focusable;
            chk (toggled == 1, "MfxButton: exactly one button drives fx_on from the keyboard (found " + juce::String (toggled) + ")");
            chk (focusable == (int) buttons.size(), "MfxButton: every key can take focus (" + juce::String (focusable) + "/" + juce::String ((int) buttons.size()) + ")");
        }

        // ---- MfxChoice: arrows step the selector ----------------------------------
        {
            int stepped = 0;
            for (auto* ch : choices)
            {
                const auto b0 = snapshot();
                const bool kp = ch->keyPressed (kRight);
                const auto b1 = snapshot();
                std::vector<juce::String> changed;
                diffOf (b0, b1, changed);
                if (std::find (changed.begin(), changed.end(), juce::String (mfx::ids::type (1))) != changed.end())
                {
                    ++stepped;
                    const float before = b0.empty() ? 0.0f : (*std::find_if (b0.begin(), b0.end(), [&] (const Snap& s) { return s.id == mfx::ids::type (1); })).v;
                    const float v = rawVal (mfx::ids::type (1));
                    chk (kp && changed.size() == 1, "MfxChoice: Right steps Slot 1 Type (type1 -> " + juce::String (v, 0) + ")");
                    const bool undone = proc.undo();
                    const float back = rawVal (mfx::ids::type (1));
                    const bool redone = proc.redo();
                    const float again = rawVal (mfx::ids::type (1));
                    chk (undone && redone && std::abs (back - before) < 1.0e-3f && std::abs (again - v) < 1.0e-3f,
                         "MfxChoice: keyboard step is one undo/redo step (" + juce::String (v, 0) + " -> " + juce::String (back, 0) + " -> " + juce::String (again, 0) + ")");
                    ch->keyPressed (kLeft);                            // restore
                }
            }
            int focusable = 0;
            for (auto* ch : choices)
                if (ch->getWantsKeyboardFocus()) ++focusable;
            chk (stepped >= 1, "MfxChoice: Slot 1 Type steps from the keyboard (" + juce::String (stepped) + " selector(s) bound to type1)");
            chk (focusable == (int) choices.size(), "MfxChoice: every selector can take focus (" + juce::String (focusable) + "/" + juce::String ((int) choices.size()) + ")");
        }

        // ---- MfxMiniBar: focusable, arrows nudge its parameter, ring painted -----
        {
            std::vector<mfx::ui::MfxMiniBar*> bars;
            for (auto* c : all)
                if (auto* m = dynamic_cast<mfx::ui::MfxMiniBar*> (c)) bars.push_back (m);
            int focusable = 0, moved = 0;
            for (auto* m : bars)
            {
                if (m->getWantsKeyboardFocus()) ++focusable;
                auto b0 = snapshot();
                bool ok = m->keyPressed (kRight);
                auto b1 = snapshot();
                std::vector<juce::String> changed;
                diffOf (b0, b1, changed);
                if (! (ok && changed.size() == 1))
                {
                    // a bar sitting at its maximum does not move right: try left
                    b0 = b1;
                    ok = m->keyPressed (kLeft);
                    b1 = snapshot();
                    diffOf (b0, b1, changed);
                }
                if (ok && changed.size() == 1) ++moved;
                else std::printf ("keys: mini bar not moved: %s (changed %d)\n", m->getTooltip().toRawUTF8(), (int) changed.size());
            }
            chk (! bars.empty() && focusable == (int) bars.size(),
                 "MfxMiniBar: every bar can take focus (" + juce::String (focusable) + "/" + juce::String ((int) bars.size()) + ")");
            chk (moved == (int) bars.size(), "MfxMiniBar: Right nudges the bound parameter (" + juce::String (moved) + "/" + juce::String ((int) bars.size()) + ")");
        }

        // ---- MfxMenuButton: focusable, Space / Return fire its action ------------
        {
            std::vector<mfx::ui::MfxMenuButton*> menus;
            for (auto* c : all)
                if (auto* m = dynamic_cast<mfx::ui::MfxMenuButton*> (c)) menus.push_back (m);
            int focusable = 0, fired = 0;
            for (auto* m : menus)
            {
                if (m->getWantsKeyboardFocus()) ++focusable;
                auto saved = m->onClick;                             // count the action instead of opening the menu
                m->onClick = [&fired] { ++fired; };
                const bool kp = m->keyPressed (kSpace);
                const bool kp2 = m->keyPressed (juce::KeyPress (juce::KeyPress::returnKey));
                const bool kq = m->keyPressed (juce::KeyPress ('q'));
                m->onClick = saved;
                chk (kp && kp2 && ! kq, "MfxMenuButton: Space and Return fire the action, other keys do not");
            }
            chk (! menus.empty() && focusable == (int) menus.size(),
                 "MfxMenuButton: all menu keys can take focus (" + juce::String (focusable) + "/" + juce::String ((int) menus.size()) + ")");
            chk (fired == (int) menus.size() * 2, "MfxMenuButton: action fired twice per menu key (" + juce::String (fired) + ")");
        }

        std::printf ("keys: %d pass, %d fail\n", pass, fail);
        return fail == 0 ? 0 : 4;
    }

    std::printf ("snap: done\n");
    return 0;
}
