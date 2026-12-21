#include "Panels.h"
#include <cmath>

namespace mfx::ui
{

using namespace mfx::theme;

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------
static juce::StringArray fxTypeNames()
{
    juce::StringArray a;
    for (int i = 0; i < kNumFxTypes; ++i)
        a.add (fxMeta (i).name);
    return a;
}

static juce::String stepsText (float v)
{
    return stepsToText (1 + (int) std::lround (juce::jlimit (0.0f, 1.0f, v) * 15.0f));
}

static juce::String guardText (float v)
{
    return juce::String (v * 40.0f, 1) + " ms";
}

static float logNorm (float phys, float lo, float hi)
{
    return juce::jlimit (0.0f, 1.0f, std::log (juce::jmax (lo, phys) / lo) / std::log (hi / lo));
}

// ---------------------------------------------------------------------------
// MfxMiniBar
// ---------------------------------------------------------------------------
MfxMiniBar::MfxMiniBar() : vblank (this, [this] (double) { poll(); })
{
    setWantsKeyboardFocus (true);    // arrow keys nudge, Home/End go to the ends
}

void MfxMiniBar::bind (juce::AudioProcessorValueTreeState& s, const juce::String& paramId,
                       const juce::String& cap, std::function<juce::String (float)> text,
                       juce::Colour accentCol)
{
    b.bind (s, paramId);
    caption = cap;
    textFn = std::move (text);
    accent = accentCol;
    if (b.p) setTooltip (b.p->getName (64));
    updateLayout();
    repaint();
}

void MfxMiniBar::poll()
{
    if (! b.valid()) return;
    const float n = b.value01();
    if (std::abs (n - lastSeen) > 1.0e-4f) { lastSeen = n; repaint(); }
    const auto badge = midiBadgeFor (this, b.paramId);
    if (badge != lastBadge) { lastBadge = badge; repaint(); }
}

void MfxMiniBar::resized() { updateLayout(); }

// Columns are sized from the measured text: caption width, a value column wide
// enough for the longest readout (so the track never jumps), and the track takes
// the rest - a 158 px SWING slot gives a ~75 px track instead of a 10 px nub.
void MfxMiniBar::updateLayout()
{
    const float w = (float) getWidth(), h = (float) getHeight();
    if (w < 20.0f || h < 6.0f) { bar = {}; capBox = {}; valBox = {}; return; }

    const auto capFont = label (juce::jlimit (9.0f, 12.5f, h * 0.42f), 0.08f);
    const auto valFont = monoSemi (juce::jlimit (9.5f, 13.0f, h * 0.42f));
    const float n = b.valid() ? b.value01() : 0.0f;
    const juce::String t = textFn ? textFn (n) : juce::String (juce::roundToInt (n * 100.0f)) + "%";

    // width of the value column: the widest readout this bar can show (its own text
    // function at 0 / 50 / 100%) so a percentage bar does not reserve room for dB text
    float valW = 0.0f;
    for (const float sample : { 0.0f, 0.5f, 1.0f })
    {
        const juce::String s = textFn ? textFn (sample) : juce::String (juce::roundToInt (sample * 100.0f)) + "%";
        valW = juce::jmax (valW, juce::GlyphArrangement::getStringWidth (valFont, s));
    }
    valW = juce::jmax (valW, juce::GlyphArrangement::getStringWidth (valFont, t)) + 4.0f;

    float capW = 0.0f;
    if (caption.isNotEmpty())
        capW = juce::GlyphArrangement::getStringWidth (capFont, caption) + juce::jmax (5.0f, h * 0.22f);

    // MIDI CC badge (CC n / LEARN) sits after the caption; the track gives up
    // the width for it (the wide XY bars hardly notice; a mapped 100 px bar
    // keeps a usable track).
    badgeText = midiBadgeFor (this, b.paramId);
    lastBadge = badgeText;
    badgeW = 0.0f;
    pillBox = {};
    badgeFontSz = 0.0f;
    if (badgeText.isNotEmpty())
    {
        // narrow bars (SWING 158, DEPTH 112) get a compact pill and tighter gaps
        // so the track keeps its width; the wide XY bars use the full size.
        const bool narrow = w < 160.0f;
        badgeFontSz = narrow ? 7.5f : juce::jlimit (8.0f, 10.5f, h * 0.36f);
        const auto bf = labelBold (badgeFontSz, 0.04f);
        const float pad = narrow ? 4.0f : 6.0f;
        const float gap = narrow ? 3.0f : 4.0f;
        badgeW = juce::GlyphArrangement::getStringWidth (bf, badgeText) + pad;
        capW += badgeW + gap;
        const float bh = juce::jmax (11.5f, bf.getHeight() * 1.35f);
        pillBox = { capW - gap - badgeW, (h - bh) * 0.5f, badgeW, bh };
    }

    bar = { capW, h * 0.42f, juce::jmax (10.0f, w - capW - valW - 2.0f), h * 0.22f };
    capBox = { 0.0f, 0.0f, capW, h };
    valBox = { w - valW, 0.0f, valW, h };
}

bool MfxMiniBar::keyPressed (const juce::KeyPress& k)
{
    if (! b.valid())
        return false;
    const float step = k.getModifiers().isShiftDown() ? 0.05f : 0.02f;
    const int c = k.getKeyCode();
    float n = b.value01();
    if (c == juce::KeyPress::leftKey || c == juce::KeyPress::downKey)        n -= step;
    else if (c == juce::KeyPress::rightKey || c == juce::KeyPress::upKey)    n += step;
    else if (c == juce::KeyPress::pageDownKey)                               n -= 0.1f;
    else if (c == juce::KeyPress::pageUpKey)                                 n += 0.1f;
    else if (c == juce::KeyPress::homeKey)                                   n = 0.0f;
    else if (c == juce::KeyPress::endKey)                                    n = 1.0f;
    else return false;
    userGesture (this);
    b.setNormalised (n);
    repaint();
    return true;
}

void MfxMiniBar::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat();
    if (r.getWidth() < 20.0f)
        return;

    updateLayout();
    const float h = r.getHeight();
    const auto br = bar;
    const float n = b.valid() ? b.value01() : 0.0f;

    if (caption.isNotEmpty())
    {
        g.setFont (label (juce::jlimit (9.0f, 12.5f, h * 0.42f), 0.08f));
        g.setColour (ivoryDim);
        const float capAvail = badgeW > 0.0f ? juce::jmax (0.0f, pillBox.getX() - 2.0f) : capBox.getWidth();
        g.drawText (caption, juce::Rectangle<float> (0.0f, 0.0f, capAvail, h),
                    juce::Justification::centredLeft, false);
    }

    // MIDI CC badge pill, right after the caption
    if (badgeW > 0.0f && badgeText.isNotEmpty())
    {
        const auto pill = midiBadgePill (badgeText);
        g.setColour (pill);
        g.fillRoundedRectangle (pillBox, juce::jlimit (2.0f, 3.5f, pillBox.getHeight() * 0.28f));
        g.setColour (midiBadgeInk (pill));
        g.setFont (labelBold (badgeFontSz, 0.04f));
        g.drawText (badgeText, pillBox, juce::Justification::centred, false);
    }

    // track
    g.setColour (well);
    g.fillRoundedRectangle (br.expanded (0.0f, 1.5f), 2.0f);
    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.drawRoundedRectangle (br.expanded (0.0f, 1.5f), 2.0f, 1.0f);

    // fill
    if (n > 0.005f)
    {
        const juce::Rectangle<float> fill (br.getX(), br.getY(), br.getWidth() * n, br.getHeight());
        g.setColour (accent.withAlpha (0.28f));
        g.fillRoundedRectangle (fill.expanded (0.0f, 2.0f), 2.5f);
        juce::ColourGradient grad (amberHot, br.getX(), br.getY(), accent, br.getX(), br.getBottom(), false);
        g.setGradientFill (grad);
        g.fillRoundedRectangle (fill, 1.5f);
    }

    // value text
    const juce::String t = textFn ? textFn (n) : juce::String (juce::roundToInt (n * 100.0f)) + "%";
    g.setFont (monoSemi (juce::jlimit (9.5f, 13.0f, h * 0.42f)));
    g.setColour (accent.interpolatedWith (ivory, 0.35f));
    g.drawText (t, valBox, juce::Justification::centredRight, false);

    // keyboard focus ring (same accent ring the knobs and keys draw)
    if (hasKeyboardFocus (true))
    {
        g.setColour (accent.withAlpha (0.95f));
        g.drawRoundedRectangle (r.reduced (1.0f), 3.0f, 2.0f);
    }
}

void MfxMiniBar::setFromX (float x)
{
    b.setNormalised (juce::jlimit (0.0f, 1.0f, (x - bar.getX()) / juce::jmax (1.0f, bar.getWidth())));
    repaint();
}

void MfxMiniBar::mouseDown (const juce::MouseEvent& e)
{
    if (! b.valid()) return;

    if (e.mods.isPopupMenu())
    {
        juce::PopupMenu m;
        m.addItem (1, "Reset to default");
        if (auto* hk = findHooks (this); hk != nullptr && hk->onMidiLearn != nullptr && b.paramId.isNotEmpty())
        {
            const auto badge = midiBadgeFor (this, b.paramId);
            const bool armed = badge == "LEARN";
            const int learned = hk->midiLearnedCc ? hk->midiLearnedCc (b.paramId) : -1;
            m.addSeparator();
            m.addItem (10, armed ? "MIDI Learn: waiting for a CC (click to cancel)"
                                 : "MIDI Learn: move a controller",
                       true, armed);
            if (hk->onMidiClear != nullptr && learned >= 0 && hk->midiHasLearned && hk->midiHasLearned (b.paramId))
                m.addItem (11, "Clear learned CC " + juce::String (learned));
        }
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this),
                         [this] (int r)
                         {
                             if (r == 1) { userGesture (this); b.setDefault(); repaint(); }
                             else if (r == 10) { if (auto* hk = findHooks (this); hk != nullptr && hk->onMidiLearn) hk->onMidiLearn (b.paramId); }
                             else if (r == 11) { if (auto* hk = findHooks (this); hk != nullptr && hk->onMidiClear) hk->onMidiClear (b.paramId); }
                         });
        return;
    }

    // Left-drag only on the track itself: a click on the caption or the value
    // readout must not jump the parameter to 0 / 1.
    if (! bar.contains (e.position))
        return;

    userGesture (this);
    dragging = true;
    b.beginGesture();
    setFromX (e.position.x);
}

void MfxMiniBar::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging) setFromX (e.position.x);
}

void MfxMiniBar::mouseUp (const juce::MouseEvent&)
{
    if (dragging) b.endGesture();
    dragging = false;
}

void MfxMiniBar::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (! b.valid())
        return;
    userGesture (this);
    const float step = e.mods.isShiftDown() ? 0.005f : 0.02f;
    const float dir = (w.deltaY > 0.0f) != w.isReversed ? 1.0f : -1.0f;
    b.setNormalised (b.value01() + dir * step);
    repaint();
}

void MfxMiniBar::mouseMove (const juce::MouseEvent& e)
{
    // the track is a horizontal drag target - show the left/right resize cursor
    setMouseCursor (bar.contains (e.position) ? juce::MouseCursor::LeftRightResizeCursor
                                              : juce::MouseCursor::NormalCursor);
}

void MfxMiniBar::mouseExit (const juce::MouseEvent&)
{
    setMouseCursor (juce::MouseCursor::NormalCursor);
}

void MfxMiniBar::mouseDoubleClick (const juce::MouseEvent&)
{
    if (! b.valid()) return;
    userGesture (this);
    b.setDefault();
    repaint();
}

// ---------------------------------------------------------------------------
// SeedBox
// ---------------------------------------------------------------------------
SeedBox::SeedBox (ModFxAudioProcessor& p) : proc (p)
{
    b.bind (proc.state(), ids::g_seed);
    setTooltip ("Glitch pattern seed - the deterministic pattern key");
}

SeedBox::~SeedBox() = default;

void SeedBox::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat();
    if (r.getWidth() < 10.0f)
        return;

    const float rad = r.getHeight() * 0.24f;
    drawWell (g, r, rad);
    g.setColour (amber.withAlpha (0.28f));
    g.drawRoundedRectangle (r.reduced (0.5f), rad, 1.0f);

    const float h = r.getHeight();
    g.setFont (label (juce::jlimit (9.0f, 12.0f, h * 0.42f), 0.08f));
    g.setColour (onWellDim);
    g.drawText ("SEED", r.withWidth (h * 1.65f).reduced (h * 0.3f, 0.0f), juce::Justification::centredLeft, false);

    g.setFont (monoSemi (juce::jlimit (10.0f, 14.0f, h * 0.46f)));
    g.setColour (amberHot);
    g.drawText (juce::String ((int) std::lround (b.value())),
                r.withTrimmedLeft (h * 1.7f).reduced (h * 0.2f, 0.0f), juce::Justification::centredRight, false);
}

void SeedBox::mouseDown (const juce::MouseEvent&)
{
    userGesture (this);
    startEdit();
}

void SeedBox::startEdit()
{
    if (editor) return;
    editor = std::make_unique<juce::TextEditor>();
    editor->setFont (mono (juce::jlimit (10.0f, 15.0f, getHeight() * 0.45f)));
    editor->setColour (juce::TextEditor::backgroundColourId, well);
    editor->setColour (juce::TextEditor::textColourId, amberHot);
    editor->setColour (juce::TextEditor::outlineColourId, amber.withAlpha (0.7f));
    editor->setJustification (juce::Justification::centred);
    editor->setText (juce::String ((int) std::lround (b.value())), false);
    editor->selectAll();
    editor->setBounds (getLocalBounds());
    addAndMakeVisible (*editor);
    editor->grabKeyboardFocus();
    editor->onReturnKey = [this] { commitEdit(); };
    editor->onFocusLost = [this] { commitEdit(); };
    // removeChildComponent fires onFocusLost -> commitEdit; move the pointer to
    // a local first so the re-entrant call sees editor == nullptr.
    editor->onEscapeKey = [this] { if (auto ed = std::move (editor)) { removeChildComponent (ed.get()); repaint(); } };
}

void SeedBox::commitEdit()
{
    if (! editor) return;
    const auto txt = editor->getText().trim();
    if (txt.containsAnyOf ("0123456789"))
        b.setValue ((float) juce::jlimit (0, 99999, txt.getIntValue()));   // junk text keeps the old seed
    auto ed = std::move (editor);          // re-entrant onFocusLost sees editor == nullptr
    removeChildComponent (ed.get());
    repaint();
}

// ---------------------------------------------------------------------------
// MidiDragButton
// ---------------------------------------------------------------------------
MidiDragButton::MidiDragButton()
{
    setTooltip ("Drag into your DAW or onto the desktop to drop this step pattern as a .mid file - right-click to save it");
}

void MidiDragButton::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    if (r.getWidth() < 8.0f || r.getHeight() < 6.0f)
        return;

    const float radius = juce::jlimit (3.0f, 6.0f, r.getHeight() * 0.22f);
    auto top = keyTop, bot = keyBot;
    if (pressed) { top = top.darker (0.25f); bot = bot.darker (0.10f); }
    else if (hover) { top = top.brighter (0.10f); bot = bot.brighter (0.08f); }
    top = top.interpolatedWith (jade, 0.12f);
    bot = bot.interpolatedWith (jade, 0.06f);

    juce::ColourGradient grad (top, r.getX(), r.getY(), bot, r.getX(), r.getBottom(), false);
    g.setGradientFill (grad);
    g.fillRoundedRectangle (r, radius);

    g.setColour (juce::Colours::white.withAlpha (lightPlate ? 0.50f : 0.13f));
    g.drawLine (r.getX() + radius, r.getY() + 1.0f, r.getRight() - radius, r.getY() + 1.0f, 1.0f);
    g.setColour (juce::Colours::black.withAlpha (lightPlate ? 0.35f : 0.60f));
    g.drawRoundedRectangle (r, radius, 1.3f);
    g.setColour (jade.withAlpha (0.75f));
    g.drawRoundedRectangle (r.reduced (1.4f), juce::jmax (1.0f, radius - 1.4f), 1.0f);

    // caption + down-arrow-into-tray glyph
    const float fh = juce::jlimit (8.5f, 12.0f, r.getHeight() * 0.44f);
    const auto f = label (fh, 0.06f);
    g.setFont (f);
    const juce::String caption = "DRAG MIDI";
    const float tw = juce::GlyphArrangement::getStringWidth (f, caption);
    const float arrowW = fh * 0.95f;
    const float totalW = tw + 4.0f + arrowW;
    const float x0 = r.getCentreX() - totalW * 0.5f;

    g.setColour (ivory);
    g.drawText (caption, juce::Rectangle<float> (x0, r.getY(), tw, r.getHeight()), juce::Justification::centredLeft, false);

    const float ax = x0 + tw + 4.0f + arrowW * 0.5f;
    const float ay = r.getCentreY();
    const float s = fh * 0.34f;
    juce::Path arrow;
    arrow.startNewSubPath (ax, ay - s * 1.25f);
    arrow.lineTo (ax, ay + s * 0.40f);
    arrow.startNewSubPath (ax - s * 0.72f, ay - s * 0.12f);
    arrow.lineTo (ax, ay + s * 0.52f);
    arrow.lineTo (ax + s * 0.72f, ay - s * 0.12f);
    arrow.startNewSubPath (ax - s * 0.95f, ay + s * 1.02f);
    arrow.lineTo (ax + s * 0.95f, ay + s * 1.02f);
    g.setColour (jade);
    g.strokePath (arrow, juce::PathStrokeType (juce::jmax (1.1f, fh * 0.11f),
                                               juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void MidiDragButton::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
    {
        juce::PopupMenu m;
        m.addItem (1, "Save MIDI file...");
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this),
                         [this] (int r) { if (r == 1 && onSave) onSave(); });
        return;
    }
    dragStarted = false;
    pressed = true;
    repaint();
}

void MidiDragButton::mouseDrag (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu() || dragStarted)
        return;
    if (e.getDistanceFromDragStart() > 6)
    {
        dragStarted = true;
        pressed = false;
        repaint();
        if (onDragOut)
            onDragOut (this);
    }
}

void MidiDragButton::mouseUp (const juce::MouseEvent&)
{
    pressed = false;
    dragStarted = false;
    repaint();
}

// ---------------------------------------------------------------------------
// PerformPage
// ---------------------------------------------------------------------------
PerformPage::PerformPage (ModFxAudioProcessor& p)
    : proc (p),
      vblank (this, [this] (double) { updateDynamic(); }),
      seed (p),
      seq (p)
{
    auto& st = proc.state();

    kMix.bind (st, ids::g_mix, "MIX", [] (float v) { return pctText (v); }, amber, "Glitch mix - wet level of the glitch engine");
    kFire.bind (st, ids::g_fire, "FIRE", [] (float v) { return pctText (v); }, amber, "Fire probability - chance that an armed step actually triggers");
    kRandpos.bind (st, ids::g_randpos, "RANDOM POS", [] (float v) { return pctText (v); }, amber, "Chance to jump to a random spot in the captured buffer instead of the last slice");
    kReverse.bind (st, ids::g_reverse, "REVERSE", [] (float v) { return pctText (v); }, amber, "Chance that a glitch plays backwards");
    kRepeat.bind (st, ids::g_repeat, "REPEAT", [] (float v) { return pctText (v); }, amber, "Chance that the glitch loops a slice instead of playing through");
    kRepeatLen.bind (st, ids::g_repeatlen, "REPEAT LEN", [] (float v) { return stepsText (v); }, amber, "Length of the looped slice");
    kGuard.bind (st, ids::g_fade, "CLICK GUARD", [] (float v) { return guardText (v); }, amber, "De-click crossfade at the start and end of every glitch");

    for (auto* k : { &kMix, &kFire, &kRandpos, &kReverse, &kRepeat, &kRepeatLen, &kGuard })
        addAndMakeVisible (k);

    for (int i = 0; i < 8; ++i)
    {
        const juce::String lbl = repeatLenChoices()[i];
        kProb[i].bind (st, ids::glProb (i), lbl, [] (float v) { return juce::String (v, 2); }, jade,
                       "Chance of choosing " + lbl + " as the glitch length");
        addAndMakeVisible (kProb[i]);
    }

    bGlitchOn.setText ("GLITCH ON").bindToggle (st, ids::g_on);
    bGlitchOn.setAccent (amber);
    bGlitchOn.setOnText ("GLITCH");          // the LED shows on/off: "GLITCH OFF" lit off read as a command to turn it off
    bGlitchOn.setOffText ("GLITCH");
    bDet.setText ("DETERMINISTIC").bindToggle (st, ids::g_det);
    bDet.setAccent (jade);
    bMidiOnly.setText ("MIDI ONLY").bindToggle (st, ids::g_midionly);
    bMidiOnly.setAccent (jade);
    bXyBlend.setText ("XY BLEND").bindToggle (st, ids::xy_on);
    bXyBlend.setAccent (amber);
    for (auto* b : { &bGlitchOn, &bDet, &bMidiOnly, &bXyBlend })
        addAndMakeVisible (b);

    cTiming.bind (st, ids::g_grid, gridChoices());
    cTiming.setTitle ("Grid / timing");
    cTiming.setAccent (amber);
    addAndMakeVisible (cTiming);

    pattern.bind (st, ids::g_mask);
    pattern.setAccent (amberHot);
    addAndMakeVisible (pattern);

    addAndMakeVisible (seed);

    // ---- FX summary cells ----
    for (int s = 0; s < kNumSlots; ++s)
    {
        auto& c = cells[(size_t) s];
        const juce::String sn = juce::String (s + 1);
        c.type.bind (st, ids::type (s + 1), fxTypeNames());
        c.type.setTitle ("Slot " + juce::String (s + 1) + " effect");
        c.type.setAccent (slotColour (s));
        c.mix.bind (st, ids::mix (s + 1), "MIX", [] (float v) { return pctText (v); }, slotColour (s), "Slot " + sn + " mix");
        c.p1.bind (st, ids::p1 (s + 1), "P1", [] (float v) { return juce::String (v, 2); }, slotColour (s), "Slot " + sn + " parameter 1");
        c.p2.bind (st, ids::p2 (s + 1), "P2", [] (float v) { return juce::String (v, 2); }, slotColour (s), "Slot " + sn + " parameter 2");
        addAndMakeVisible (c.type);
        addAndMakeVisible (c.mix);
        addAndMakeVisible (c.p1);
        addAndMakeVisible (c.p2);
        lastTypes[s] = -1;
    }

    // ---- sequencer ----
    addAndMakeVisible (seq);
    cSeqBars.bind (st, ids::seq_bars, seqBarsChoices());
    cSeqBars.setTitle ("Loop bars");
    cSeqBars.setAccent (amber);
    cAuto.bind (st, ids::r_auto, autoRateChoices());
    cAuto.setTitle ("Auto-mutate rate");
    cAuto.setAccent (green);
    depthBar.bind (st, ids::r_depth, "DEPTH", [] (float v) { return pctText (v); }, green);
    addAndMakeVisible (cSeqBars);
    addAndMakeVisible (cAuto);
    addAndMakeVisible (depthBar);

    // ---- groove + randomise 2.0 -------------------------------------------
    swingBar.bind (st, ids::swing, "SWING", [] (float v) { return pctText (v); }, amber);
    swingBar.setTooltip ("16th-note swing - odd 16ths land late (0% straight, 100% hard swing)");
    addAndMakeVisible (swingBar);

    cRandInt.bind (st, ids::r_int, juce::StringArray { "SUBTLE", "BOLD", "TOTAL" });
    cRandInt.setTitle ("Random intensity");
    cRandInt.setAccent (green);
    cRandInt.setTooltip ("Roll intensity: SUBTLE keeps 60% of the current sound, BOLD 15%, TOTAL re-rolls everything");
    addAndMakeVisible (cRandInt);

    bLockG.setText ("G").bindToggle (st, ids::lock_g);
    bLockG.setAccent (jade);
    bLockG.setTooltip ("Lock glitch: ROLL GLITCH and RANDOM ALL keep the glitch engine and trigger pattern");
    bLockFx.setText ("FX").bindToggle (st, ids::lock_fx);
    bLockFx.setAccent (jade);
    bLockFx.setTooltip ("Lock FX: rolls keep every slot's effect type and parameters");
    bLockSeq.setText ("SEQ").bindToggle (st, ids::lock_seq);
    bLockSeq.setAccent (jade);
    bLockSeq.setTooltip ("Lock steps: rolls keep the FX step patterns");
    for (auto* b : { &bLockG, &bLockFx, &bLockSeq })
        addAndMakeVisible (b);


    // ---- MIDI drag-out handle (FX SEQUENCER header) ----
    midiDrag.onDragOut = [this] (juce::Component* src) { if (onDragMidi) onDragMidi (src); };
    midiDrag.onSave = [this] { if (onSaveMidi) onSaveMidi(); };
    addAndMakeVisible (midiDrag);

    refreshSlotLabels();
}

PerformPage::~PerformPage() = default;

void PerformPage::refreshSlotLabels()
{
    auto& st = proc.state();
    for (int s = 0; s < kNumSlots; ++s)
    {
        const int type = juce::jlimit (0, kNumFxTypes - 1, (int) std::lround (st.getRawParameterValue (ids::type (s + 1))->load()));
        if (type == lastTypes[s])
            continue;
        lastTypes[s] = type;
        auto& c = cells[(size_t) s];
        const auto& m = fxMeta (type);
        const auto col = slotColour (s);
        const juce::String sn = juce::String (s + 1);

        c.p1.setLabelAndText (m.p1, [type] (float n) { return fxParamText (type, 1, n); });
        c.p1.setParseFn ([type] (const juce::String& t, float& n) { return parseFxNorm (type, 1, t, n); });
        c.p1.setAccent (col);
        c.p2.setLabelAndText (m.p2, [type] (float n) { return fxParamText (type, 2, n); });
        c.p2.setParseFn ([type] (const juce::String& t, float& n) { return parseFxNorm (type, 2, t, n); });
        c.p2.setAccent (col);
        const bool act = type != 0;
        c.p1.setVisible (act);
        c.p2.setVisible (act);
        c.mix.setVisible (act);
        juce::ignoreUnused (sn);
        repaint();
    }
}

void PerformPage::resized()
{
    kScale = (float) getWidth() / 1120.0f;
    if (kScale <= 0.0f) return;
    layoutControls (kScale);
}

void PerformPage::layoutControls (float k)
{
    auto R = [k] (float x, float y, float w, float h) -> juce::Rectangle<int>
    {
        return { juce::roundToInt (x * k), juce::roundToInt (y * k), juce::roundToInt (w * k), juce::roundToInt (h * k) };
    };

    // ---- glitch card (0,0,572,330) ----
    const float knobW = 78.0f;
    const float gap = (572.0f - 12.0f - 7.0f * knobW) / 6.0f;
    for (int i = 0; i < 7; ++i)
    {
        MfxKnob* ks[7] = { &kMix, &kFire, &kRandpos, &kReverse, &kRepeat, &kRepeatLen, &kGuard };
        ks[i]->setBounds (R (6.0f + i * (knobW + gap), 32.0f, knobW, 96.0f));
    }

    bGlitchOn.setBounds (R (14, 134, 96, 28));
    bDet.setBounds (R (116, 134, 108, 28));
    bMidiOnly.setBounds (R (230, 134, 92, 28));
    bXyBlend.setBounds (R (328, 134, 88, 28));
    seed.setBounds (R (430, 134, 126, 28));

    pattern.setBounds (R (128, 168, 430, 30));

    const float pw = 64.0f;
    const float pgap = (572.0f - 16.0f - 8.0f * pw) / 7.0f;
    for (int i = 0; i < 8; ++i)
        kProb[i].setBounds (R (8.0f + i * (pw + pgap), 222.0f, pw, 100.0f));

    cTiming.setBounds (R (470, 4, 96, 26));

    // ---- fx rack card (588,0,532,330) ----
    const float cx0 = 596.0f, cy0 = 34.0f;
    const float cw = 252.0f, ch = 94.0f, gx = 12.0f, gy = 4.0f;
    for (int s = 0; s < kNumSlots; ++s)
    {
        const float cx = cx0 + (s % 2) * (cw + gx);
        const float cy = cy0 + (s / 2) * (ch + gy);
        auto& c = cells[(size_t) s];
        c.type.setBounds (R (cx + 40, cy + 4, 206, 26));
        const float kw = 80.0f;
        c.mix.setBounds (R (cx + 2, cy + 32, kw, 60));
        c.p1.setBounds (R (cx + 2 + kw + 3, cy + 32, kw, 60));
        c.p2.setBounds (R (cx + 2 + 2 * (kw + 3), cy + 32, kw, 60));
    }

    // ---- sequencer card (0,342,1120,232) ----
    // header row: title 16..132, hint 136..330, RAND 334..460, LOCKS 464..640,
    // LOOP BARS 644..696, LOOP 698..786, AUTO caption 788..820, AUTO 824..906,
    // DEPTH 918..1030, DRAG MIDI 1036..1108.
    cRandInt.setBounds (R (364, 348, 96, 26));
    cSeqBars.setBounds (R (698, 348, 88, 26));
    cAuto.setBounds (R (824, 348, 82, 26));
    depthBar.setBounds (R (918, 348, 112, 26));
    midiDrag.setBounds (R (1036, 348, 72, 26));
    seq.setBounds (R (12, 380, 1096, 188));

    swingBar.setBounds (R (247, 4, 158, 26));
    bLockG.setBounds (R (498, 348, 38, 26));
    bLockFx.setBounds (R (540, 348, 44, 26));
    bLockSeq.setBounds (R (588, 348, 52, 26));

}

void PerformPage::updateDynamic()
{
    if (! isShowing())
        return;
    const int step = proc.uiTriggerStep.load();
    pattern.setPlayStep (proc.uiGlitchActive.load() ? step : -1);
    refreshSlotLabels();

    // gate LEDs drawn in paint(): repaint only when the gate mask changes
    const uint32_t gm = proc.uiGateMask.load();
    if (gm != lastGates)
    {
        lastGates = gm;
        repaint();
    }
}

void PerformPage::paint (juce::Graphics& g)
{
    const float k = kScale;
    if (k <= 0.0f)
        return;

    auto R = [k] (float x, float y, float w, float h) -> juce::Rectangle<float>
    {
        return { x * k, y * k, w * k, h * k };
    };

    const uint32_t gates = proc.uiGateMask.load();

    // ======================= GLITCH ENGINE CARD =======================
    drawCard (g, R (0, 0, 572, 330), 10.0f * k);

    g.setColour (ivory);
    g.setFont (labelBold (15.5f * k, 0.14f));
    g.drawText ("GLITCH ENGINE", R (16, 6, 260, 22), juce::Justification::centredLeft, false);
    g.setColour (amber);
    g.fillRect (R (16, 27, 30, 2));

    g.setFont (label (10.5f * k, 0.10f));
    g.setColour (ivoryDim);
    g.drawText ("TIMING", R (394, 4, 70, 26), juce::Justification::centredRight, false);

    // toggles / seed painted (components handle their own paint)

    // trigger pattern caption
    g.setFont (label (11.5f * k, 0.10f));
    g.setColour (ivory.withAlpha (0.85f));
    g.drawText ("TRIGGER PATTERN", R (14, 168, 116, 30), juce::Justification::centredLeft, false);
    g.setFont (label (9.5f * k, 0.06f));
    g.setColour (ivoryFaint);
    g.drawText ("16 STEPS", R (14, 184, 116, 14), juce::Justification::centredLeft, false);

    // repeat lengths caption
    g.setFont (label (11.5f * k, 0.10f));
    g.setColour (ivory.withAlpha (0.85f));
    g.drawText ("REPEAT LENGTHS", R (14, 204, 140, 16), juce::Justification::centredLeft, false);
    g.setFont (label (9.5f * k, 0.05f));
    g.setColour (ivoryFaint);
    g.drawText (utf8 ("chance of each repeat length  \xc2\xb7  0 = never  \xc2\xb7  1 = always"), R (160, 204, 398, 16),
                juce::Justification::centredRight, false);

    // ======================= FX RACK CARD =======================
    drawCard (g, R (588, 0, 532, 330), 10.0f * k);

    g.setColour (ivory);
    g.setFont (labelBold (15.5f * k, 0.14f));
    g.drawText ("FX RACK", R (604, 6, 200, 22), juce::Justification::centredLeft, false);
    g.setColour (amber);
    g.fillRect (R (604, 27, 24, 2));
    g.setFont (label (9.5f * k, 0.08f));
    g.setColour (ivoryFaint);
    g.drawText (utf8 ("6 SERIAL SLOTS  \xc2\xb7  detail on the FX RACK page"), R (740, 6, 368, 22), juce::Justification::centredRight, false);

    const float cx0 = 596.0f, cy0 = 34.0f, cw = 252.0f, ch = 94.0f;
    for (int s = 0; s < kNumSlots; ++s)
    {
        const float cx = cx0 + (s % 2) * (cw + 12.0f);
        const float cy = cy0 + (s / 2) * (ch + 4.0f);
        const juce::Colour col = slotColour (s);

        // cell well
        const auto cell = R (cx, cy, cw, ch);
        g.setColour (juce::Colours::black.withAlpha (0.20f));
        g.fillRoundedRectangle (cell, 7.0f * k);
        g.setColour (juce::Colours::white.withAlpha (0.05f));
        g.drawRoundedRectangle (cell.reduced (0.5f), 7.0f * k, 1.0f);

        // badge + LED
        const auto br = R (cx + 4, cy + 4, 32, 26);
        g.setColour (well);
        g.fillRoundedRectangle (br, 5.0f * k);
        g.setColour (col.withAlpha (0.35f));
        g.drawRoundedRectangle (br.reduced (0.5f), 5.0f * k, 1.0f);
        g.setColour (col);
        g.setFont (labelBold (14.0f * k, 0.04f));
        g.drawText (juce::String (s + 1), br, juce::Justification::centred, false);

        drawLed (g, { (cx + cw - 10.0f) * k, (cy + 17.0f) * k }, 3.4f * k, col, ((gates >> s) & 1u) != 0u, 1.0f);

        // idle bay caption (knobs hidden while the slot is Off)
        const int stype = juce::jlimit (0, kNumFxTypes - 1, (int) std::lround (proc.state().getRawParameterValue (ids::type (s + 1))->load()));
        if (stype == 0)
        {
            g.setFont (label (11.5f * k, 0.16f));
            g.setColour (ivoryDim);
            g.drawText ("SLOT IDLE", R (cx + 40, cy + 44, 206, 18), juce::Justification::centred, false);
            g.setFont (label (9.5f * k, 0.08f));
            g.setColour (ivoryFaint);
            g.drawText ("pick an effect from the list", R (cx + 40, cy + 62, 206, 14), juce::Justification::centred, false);
        }
    }

    // ======================= SEQUENCER CARD =======================
    drawCard (g, R (0, 342, 1120, 232), 10.0f * k);

    g.setColour (ivory);
    g.setFont (labelBold (15.5f * k, 0.14f));
    g.drawText ("FX SEQUENCER", R (16, 342, 180, 40), juce::Justification::centredLeft, false);
    g.setColour (amber);
    g.fillRect (R (16, 370, 26, 2));

    g.setFont (label (9.0f * k, 0.03f));
    g.setColour (ivoryFaint);
    g.drawText (utf8 ("drag to draw   \xc2\xb7   ends stretch   \xc2\xb7   middle moves   \xc2\xb7   click deletes"),
                R (136, 342, 194, 40), juce::Justification::centredLeft, false);

    g.setFont (label (10.0f * k, 0.10f));
    g.setColour (ivoryDim);
    g.drawText ("RAND", R (334, 348, 28, 26), juce::Justification::centredRight, false);
    g.drawText ("LOCKS", R (464, 348, 32, 26), juce::Justification::centredRight, false);
    g.drawText ("LOOP BARS", R (644, 348, 52, 26), juce::Justification::centredRight, false);
    g.drawText ("AUTO", R (788, 348, 32, 26), juce::Justification::centredRight, false);
}

// ---------------------------------------------------------------------------
// RackPage
// ---------------------------------------------------------------------------
RackPage::RackPage (ModFxAudioProcessor& p)
    : proc (p), vblank (this, [this] (double) { updateDynamic(); })
{
    auto& st = proc.state();
    for (int s = 0; s < kNumSlots; ++s)
    {
        auto& strip = strips[(size_t) s];
        strip.type.bind (st, ids::type (s + 1), fxTypeNames());
        strip.type.setTitle ("Slot " + juce::String (s + 1) + " effect");
        strip.type.setAccent (slotColour (s));
        strip.mix.bind (st, ids::mix (s + 1), "MIX", [] (float v) { return pctText (v); }, slotColour (s), "Slot " + juce::String (s + 1) + " mix");
        strip.p1.bind (st, ids::p1 (s + 1), "P1", [] (float v) { return juce::String (v, 2); }, slotColour (s), "Slot " + juce::String (s + 1) + " P1");
        strip.p2.bind (st, ids::p2 (s + 1), "P2", [] (float v) { return juce::String (v, 2); }, slotColour (s), "Slot " + juce::String (s + 1) + " P2");
        strip.gate.bind (st, ids::mask (s + 1, 0));
        strip.gate.setAccent (slotColour (s));
        strip.gate.setTooltip ("Slot " + juce::String (s + 1) + " gate - 16 steps for bar 1. Draw the rhythm here; "
                               "longer patterns live on the FX SEQUENCER (PERFORM page).");
        addAndMakeVisible (strip.type);
        addAndMakeVisible (strip.mix);
        addAndMakeVisible (strip.p1);
        addAndMakeVisible (strip.p2);
        addAndMakeVisible (strip.gate);
    }

    updateDynamic();
}

RackPage::~RackPage() = default;

void RackPage::resized()
{
    const float k = (float) getWidth() / 1120.0f;
    if (k <= 0.0f) return;
    auto R = [k] (float x, float y, float w, float h) -> juce::Rectangle<int>
    {
        return { juce::roundToInt (x * k), juce::roundToInt (y * k), juce::roundToInt (w * k), juce::roundToInt (h * k) };
    };

    int order[kNumSlots];
    readOrder (order);
    for (int pos = 0; pos < kNumSlots; ++pos)
    {
        const int s = order[pos];
        const float y = 14.0f + pos * 94.0f;
        auto& strip = strips[(size_t) s];
        strip.type.setBounds (R (86, y + 25, 214, 34));
        strip.mix.setBounds (R (318, y + 4, 84, 80));
        strip.p1.setBounds (R (404, y + 4, 84, 80));
        strip.p2.setBounds (R (490, y + 4, 84, 80));
        strip.gate.setBounds (R (654, y + 47, 442, 28));
    }
}

void RackPage::updateDynamic()
{
    auto& st = proc.state();
    // Chain order can change from host automation, presets or undo: re-lay the rows.
    {
        int ordNow[kNumSlots];
        readOrder (ordNow);
        if (std::memcmp (ordNow, shownOrder, sizeof ordNow) != 0)
        {
            std::memcpy (shownOrder, ordNow, sizeof ordNow);
            resized();
            repaint();
        }
    }
    const int playStep = (int) (proc.uiStep16.load() & 15);   // sequencer is free-running: no uiPlaying gate
    for (int s = 0; s < kNumSlots; ++s)
    {
        auto& strip = strips[(size_t) s];
        strip.gate.setPlayStep (playStep);
        const int type = juce::jlimit (0, kNumFxTypes - 1, (int) std::lround (st.getRawParameterValue (ids::type (s + 1))->load()));
        if (type == strip.metaType)
            continue;
        strip.metaType = type;

        const auto& m = fxMeta (type);
        strip.p1.setLabelAndText (m.p1, [type] (float n) { return fxParamText (type, 1, n); });
        strip.p1.setParseFn ([type] (const juce::String& t, float& n) { return parseFxNorm (type, 1, t, n); });
        strip.p2.setLabelAndText (m.p2, [type] (float n) { return fxParamText (type, 2, n); });
        strip.p2.setParseFn ([type] (const juce::String& t, float& n) { return parseFxNorm (type, 2, t, n); });
        const bool act = type != 0;
        strip.p1.setVisible (act);
        strip.p2.setVisible (act);
        strip.mix.setVisible (act);
        repaint();
    }
}

void RackPage::paint (juce::Graphics& g)
{
    const float k = (float) getWidth() / 1120.0f;
    auto R = [k] (float x, float y, float w, float h) -> juce::Rectangle<float>
    {
        return { x * k, y * k, w * k, h * k };
    };

    const uint32_t gates = proc.uiGateMask.load();
    auto& st = proc.state();

    // column captions
    g.setFont (label (10.0f * k, 0.12f));
    g.setColour (ivoryDim);
    g.drawText ("DRAG GRIP TO REORDER", R (86, 0, 240, 14), juce::Justification::centredLeft, false);

    int order[kNumSlots];
    readOrder (order);
    for (int pos = 0; pos < kNumSlots; ++pos)
    {
        const int s = order[pos];
        const float y = 14.0f + pos * 94.0f;
        const auto strip = R (0, y, 1120, 88);
        const juce::Colour col = slotColour (s);

        drawCard (g, strip, 9.0f * k, true);
        g.setColour (col.withAlpha (0.55f));
        g.fillRect (R (0, y + 14, 3.0f, 60));

        // drag grip - the left block (grip + slot number) is the reorder handle
        g.setColour (col.withAlpha (0.50f));
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 2; ++c)
                g.fillRoundedRectangle (R (5.0f + c * 5.0f, y + 39.0f + r * 5.0f, 2.4f, 2.4f), 1.0f * k);

        // big number
        g.setColour (col);
        g.setFont (labelBold (30.0f * k, 0.02f));
        g.drawText ("0" + juce::String (s + 1), R (20, y + 22, 46, 44), juce::Justification::centredLeft, false);

        drawLed (g, { 68.0f * k, (y + 44.0f) * k }, 4.2f * k, col, ((gates >> s) & 1u) != 0u, 1.0f);

        const int type = juce::jlimit (0, kNumFxTypes - 1, (int) std::lround (st.getRawParameterValue (ids::type (s + 1))->load()));
        const auto& m = fxMeta (type);

        // description (one line, fitted if long) + one-shot tag
        g.setColour (type == 0 ? ivoryDim : ivory.withAlpha (0.92f));
        g.setFont (labelMed (13.5f * k, 0.01f));
        g.drawFittedText (m.desc, R (600, y + 6, 500, 24).toNearestInt(), juce::Justification::centredLeft, 1);

        if (type != 0 && isOneShot (type))
        {
            g.setFont (label (9.5f * k, 0.12f));
            g.setColour (lightPlate ? amberDim : amber);      // readable on light and dark plates
            g.drawText ("ONE-SHOT EFFECT", R (600, y + 29, 500, 14), juce::Justification::centredLeft, false);
        }

        // gate caption (the 16-step strip itself is a StepLeds component)
        g.setFont (label (10.0f * k, 0.14f));
        g.setColour (ivoryDim);
        g.drawText ("GATE", R (600, y + 48, 48, 26), juce::Justification::centredLeft, false);
    }

    if (dragSlot >= 0 && dragTo >= 0)
    {
        // drop target outline while a row is being dragged
        g.setColour (amber);
        g.drawRoundedRectangle (R (0, 14.0f + dragTo * 94.0f, 1120, 88).reduced (1.0f * k), 9.0f * k, 2.0f * k);
    }
}

void RackPage::readOrder (int ordOut[kNumSlots]) const
{
    bool used[kNumSlots] = {};
    for (int pos = 0; pos < kNumSlots; ++pos)
    {
        const auto* raw = proc.state().getRawParameterValue (ids::ord (pos));
        int s = juce::jlimit (0, kNumSlots - 1, (int) std::lround (raw != nullptr ? raw->load() : (float) pos));
        if (used[s])
            for (int alt = 0; alt < kNumSlots; ++alt)
                if (! used[alt]) { s = alt; break; }
        used[s] = true;
        ordOut[pos] = s;
    }
}

void RackPage::writeOrder (const int ord[kNumSlots])
{
    userGesture (this);                      // one undo step for the whole reorder
    auto& st = proc.state();
    for (int pos = 0; pos < kNumSlots; ++pos)
        if (auto* p = st.getParameter (ids::ord (pos)))
            p->setValueNotifyingHost (p->convertTo0to1 ((float) ord[pos]));
    resized();
    repaint();
}

void RackPage::mouseDown (const juce::MouseEvent& e)
{
    const float k = (float) getWidth() / 1120.0f;
    if (k <= 0.0f) return;
    if (e.position.x / k > 86.0f) return;          // the left block is the drag handle
    const float y = e.position.y / k;
    if (y < 14.0f) return;                         // header strip above the first slot
    const int pos = juce::jlimit (0, kNumSlots - 1, (int) std::floor ((y - 14.0f) / 94.0f));
    int order[kNumSlots];
    readOrder (order);
    dragSlot = order[pos];
    dragFrom = pos;
    dragTo = pos;
    repaint();
}

void RackPage::mouseDrag (const juce::MouseEvent& e)
{
    if (dragSlot < 0) return;
    const float k = (float) getWidth() / 1120.0f;
    if (k <= 0.0f) return;
    const float y = e.position.y / k;
    const int pos = juce::jlimit (0, kNumSlots - 1, (int) std::floor ((y - 11.0f) / 94.0f));
    if (pos != dragTo) { dragTo = pos; repaint(); }
}

void RackPage::mouseUp (const juce::MouseEvent&)
{
    if (dragSlot < 0) return;
    const int slot = dragSlot, from = dragFrom, to = dragTo;
    dragSlot = dragFrom = dragTo = -1;
    if (to == from) { repaint(); return; }

    int order[kNumSlots], rest[kNumSlots], n = 0;
    readOrder (order);
    for (int pos = 0; pos < kNumSlots; ++pos)
        if (order[pos] != slot) rest[n++] = order[pos];
    int finalOrder[kNumSlots];
    for (int pos = 0, j = 0; pos < kNumSlots; ++pos)
        finalOrder[pos] = (pos == to) ? slot : rest[j++];
    writeOrder (finalOrder);
}

// ---------------------------------------------------------------------------
// MorphPage
// ---------------------------------------------------------------------------
// Quadrant index: 0 = TL GLITCH ONLY, 1 = TR FX + GLITCH, 2 = BL DRY, 3 = BR FX ONLY.
// Shared by the corner-key highlight and the XY POSITION readout so they agree.
static int quadIndex (float x, float y)
{
    return (x >= 0.5f ? 1 : 0) + (y >= 0.5f ? 0 : 2);
}

static const char* quadName (int q)
{
    static const char* names[4] = { "GLITCH ONLY", "FX + GLITCH", "DRY", "FX ONLY" };
    return names[juce::jlimit (0, 3, q)];
}

MorphPage::MorphPage (ModFxAudioProcessor& p)
    : proc (p), pad (p), vblank (this, [this] (double) { updateDynamic(); })
{
    auto& st = proc.state();
    bXyOn.setText ("XY BLEND").setOnText ("XY BLEND ON").setOffText ("XY BLEND OFF");
    bXyOn.bindToggle (st, ids::xy_on);
    bXyOn.setAccent (amber);
    addAndMakeVisible (bXyOn);

    barX.bind (st, ids::xy_x, "X  FX AMOUNT", [] (float v) { return pctText (v); }, amber);
    barY.bind (st, ids::xy_y, "Y  GLITCH AMOUNT", [] (float v) { return pctText (v); }, jade);
    addAndMakeVisible (barX);
    addAndMakeVisible (barY);
    addAndMakeVisible (pad);

    // Corner snap keys: jump the puck straight to one of the four blends.
    static const char* cornerNames[4] = { "GLITCH ONLY", "FX + GLITCH", "DRY", "FX ONLY" };
    const juce::Colour cornerCols[4] = { jade, amber, ivory.withAlpha (0.55f), green };   // matches the pad quadrants
    for (int i = 0; i < 4; ++i)
    {
        corners[(size_t) i].setText (cornerNames[i]);
        corners[(size_t) i].setShowLed (true);
        corners[(size_t) i].setAccent (cornerCols[i]);
        corners[(size_t) i].setMomentary ([this, i] { setCorner (i); });
        corners[(size_t) i].setTooltip (juce::String ("Snap the puck to this corner: ") + cornerNames[i] + " (sets X and Y)");
        addAndMakeVisible (corners[(size_t) i]);
    }

    // ---- scenes: 8 MIDI-recallable setups; click a key to recall ----
    for (int i = 0; i < kNumScenes; ++i)
    {
        sceneKeys[(size_t) i].setText (juce::String (i + 1));
        sceneKeys[(size_t) i].setShowLed (true);
        sceneKeys[(size_t) i].setAccent (amber);
        sceneKeys[(size_t) i].setMomentary ([this, i] { selectScene (i); });
        sceneKeys[(size_t) i].setTooltip ("Select scene " + juce::String (i + 1) + " (the lit key is the selected scene; the sound is not changed). "
                                          "RECALL loads it, STORE captures the current sound into it.");
        addAndMakeVisible (sceneKeys[(size_t) i]);
    }
    bSceneStore.setText ("STORE").setAccent (green);
    bSceneStore.setMomentary ([this] { storeSelectedScene(); });
    bSceneStore.setTooltip ("Store the current sound into the selected scene (undo brings the previous scene back)");
    addAndMakeVisible (bSceneStore);
    bSceneRecall.setText ("RECALL").setAccent (amber);
    bSceneRecall.setMomentary ([this] { proc.recallScene (selectedSceneIndex()); updateDynamic(); });
    bSceneRecall.setTooltip ("Load the selected scene - undoes tweaks since it was stored or recalled");
    addAndMakeVisible (bSceneRecall);

    // Sync the lit corner key once now: VBlank is the only other caller of
    // updateDynamic(), and it never ticks in off-screen renders.
    updateDynamic();
}

void MorphPage::selectScene (int index)
{
    // Selection only: the lit key picks the target for STORE / RECALL without
    // overwriting the sound you are listening to (selecting used to recall, so
    // "store into the selected scene" could only ever save in place).
    proc.selectSceneOnly (index);
    updateDynamic();
    repaint();
}

void MorphPage::storeSelectedScene()
{
    ui::userGesture (this);             // snapshot (old scene bank) before the store
    proc.storeScene (selectedSceneIndex());
}

int MorphPage::selectedSceneIndex() const
{
    const auto* p = proc.state().getRawParameterValue (ids::scene_sel);
    return juce::jlimit (0, kNumScenes - 1, (int) std::lround (p != nullptr ? p->load() : 0.0f));
}

void MorphPage::setCorner (int index)
{
    static const float xs[4] = { 0.0f, 1.0f, 0.0f, 1.0f };
    static const float ys[4] = { 1.0f, 1.0f, 0.0f, 0.0f };
    auto& st = proc.state();
    ui::userGesture (this);      // snapping a corner is one undoable edit (the keys are momentary)
    if (auto* px = st.getParameter (ids::xy_x)) px->setValueNotifyingHost (xs[index]);
    if (auto* py = st.getParameter (ids::xy_y)) py->setValueNotifyingHost (ys[index]);
}

MorphPage::~MorphPage() = default;

void MorphPage::resized()
{
    const float k = (float) getWidth() / 1120.0f;
    if (k <= 0.0f) return;
    auto R = [k] (float x, float y, float w, float h) -> juce::Rectangle<int>
    {
        return { juce::roundToInt (x * k), juce::roundToInt (y * k), juce::roundToInt (w * k), juce::roundToInt (h * k) };
    };

    pad.setBounds (R (30, 44, 500, 500));
    corners[0].setBounds (R (600, 100, 244, 44));
    corners[1].setBounds (R (856, 100, 244, 44));
    corners[2].setBounds (R (600, 152, 244, 44));
    corners[3].setBounds (R (856, 152, 244, 44));
    bXyOn.setBounds (R (600, 226, 330, 42));
    barX.setBounds (R (600, 306, 500, 34));
    barY.setBounds (R (600, 350, 500, 34));

    // scenes strip (bottom right)
    for (int i = 0; i < kNumScenes; ++i)
        sceneKeys[(size_t) i].setBounds (R (600.0f + i * 63.0f, 486, 59, 32));
    bSceneStore.setBounds (R (600, 526, 110, 32));
    bSceneRecall.setBounds (R (718, 526, 110, 32));
}

void MorphPage::updateDynamic()
{
    auto& st = proc.state();
    const float x = st.getRawParameterValue (ids::xy_x)->load();
    const float y = st.getRawParameterValue (ids::xy_y)->load();
    const int on = st.getRawParameterValue (ids::xy_on)->load() > 0.5f ? 1 : 0;
    if (std::abs (x - lastX) > 1.0e-4f || std::abs (y - lastY) > 1.0e-4f || on != lastOn)
    {
        lastX = x; lastY = y; lastOn = on;
        repaint();
    }

    const int quad = on ? quadIndex (x, y) : -1;
    if (quad != lastQuad)
    {
        lastQuad = quad;
        for (int i = 0; i < 4; ++i)
            corners[(size_t) i].setSelected (i == quad);
    }

    // scenes: lit key follows scn_sel (UI click, automation, MIDI note recall or undo)
    const int scn = selectedSceneIndex();
    const float baseF = st.getRawParameterValue (ids::scene_base)->load();
    const int baseN = (int) std::lround (baseF);
    if (scn != lastScene)
    {
        lastScene = scn;
        for (int i = 0; i < kNumScenes; ++i)
            sceneKeys[(size_t) i].setSelected (i == scn);
    }
    if (baseN != lastSceneBase)
    {
        lastSceneBase = baseN;
        repaint();
    }
}

void MorphPage::paint (juce::Graphics& g)
{
    const float k = (float) getWidth() / 1120.0f;
    auto R = [k] (float x, float y, float w, float h) -> juce::Rectangle<float>
    {
        return { x * k, y * k, w * k, h * k };
    };

    drawCard (g, R (0, 0, 1120, 574), 10.0f * k);

    g.setColour (ivory);
    g.setFont (labelBold (17.0f * k, 0.14f));
    g.drawText ("4-WAY XY BLEND PAD", R (600, 44, 440, 26), juce::Justification::centredLeft, false);
    g.setColour (amber);
    g.fillRect (R (600, 72, 32, 2));

    // section captions
    g.setFont (label (10.0f * k, 0.12f));
    g.setColour (ivoryDim);
    g.drawText (utf8 ("CORNER SNAP  \xc2\xb7  DRAG THE PUCK OR JUMP TO A BLEND"), R (600, 80, 500, 16), juce::Justification::centredLeft, false);
    g.drawText ("XY BLEND SWITCH", R (600, 204, 330, 18), juce::Justification::centredLeft, false);
    g.drawText ("LIVE AMOUNTS", R (600, 282, 330, 18), juce::Justification::centredLeft, false);

    // legend under the bars: two lines at full size (a single fitted line was squashed illegibly)
    g.setFont (labelMed (11.0f * k, 0.02f));
    g.setColour (ivory.withAlpha (0.78f));
    g.drawFittedText ("X scales the mix of every active FX slot. Y scales the glitch engine's wet amount.",
                      R (600, 394, 500, 15).toNearestInt(), juce::Justification::centredLeft, 1);
    g.drawFittedText ("With XY BLEND off, the MIX knobs apply unchanged; X / Y are just saved with the preset.",
                      R (600, 410, 500, 15).toNearestInt(), juce::Justification::centredLeft, 1);

    // scenes strip caption + MIDI range
    {
        const auto* bp = proc.state().getRawParameterValue (ids::scene_base);
        const int baseNote = (int) std::lround (bp != nullptr ? bp->load() : 60.0f);
        g.setFont (label (10.0f * k, 0.08f));
        g.setColour (ivoryDim);
        g.drawText (utf8 ("SCENES  \xc2\xb7  CLICK A KEY TO SELECT  \xc2\xb7  RECALL LOADS IT  \xc2\xb7  STORE SAVES INTO IT"),
                    R (600, 468, 500, 14), juce::Justification::centredLeft, false);
        g.drawText ("MIDI " + juce::String (baseNote) + "-" + juce::String (baseNote + kNumScenes - 1)
                        + " = SCENES 1-" + juce::String (kNumScenes),
                    R (836, 526, 264, 32), juce::Justification::centredRight, false);
    }

    // live blend readout (a small VFD window over the well)
    {
        auto& st = proc.state();
        const float x = st.getRawParameterValue (ids::xy_x)->load();
        const float y = st.getRawParameterValue (ids::xy_y)->load();
        const bool on = st.getRawParameterValue (ids::xy_on)->load() > 0.5f;

        // The same quadrant boundary rule the corner keys highlight with (>=),
        // so the readout and the lit key can never disagree at the mid lines.
        const int quad = quadIndex (x, y);
        const juce::String blend = on ? quadName (quad) : juce::String ("BYPASSED - MIX KNOBS APPLY");

        const auto wr = R (600, 430, 500, 36);
        drawWell (g, wr, wr.getHeight() * 0.26f);
        g.setColour (amber.withAlpha (0.22f));
        g.drawRoundedRectangle (wr.reduced (0.5f), wr.getHeight() * 0.26f, 1.0f);

        g.setFont (label (10.0f * k, 0.12f));
        g.setColour (onWellDim);
        g.drawText ("XY POSITION", wr.withTrimmedLeft (14.0f * k).withWidth (90.0f * k), juce::Justification::centredLeft, false);

        const juce::String line = juce::String (juce::roundToInt (x * 100.0f)) + "% / "
                                + juce::String (juce::roundToInt (y * 100.0f)) + "%   " + blend;
        drawGlowText (g, line, wr.withTrimmedLeft (104.0f * k).withTrimmedRight (10.0f * k),
                      monoSemi (juce::jlimit (09.5f, 16.0f, wr.getHeight() * 0.34f)), amberHot, juce::Justification::centredRight);
    }

    // pad caption
    g.setFont (label (10.5f * k, 0.10f));
    g.setColour (ivoryDim);
    g.drawText ("X  ->  FX AMOUNT        Y  ^  GLITCH AMOUNT", R (30, 16, 500, 24), juce::Justification::centredLeft, false);
}


std::unique_ptr<juce::AccessibilityHandler> MfxMiniBar::createAccessibilityHandler()
{
    setTitle (caption);
    return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::slider,
        juce::AccessibilityActions(),
        juce::AccessibilityHandler::Interfaces (std::make_unique<ParamAccessibilityValue> (b, [this]
        {
            return textFn ? textFn (b.value()) : juce::String();
        })));
}

} // namespace mfx::ui
