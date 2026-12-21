#include "Widgets.h"
#include <cmath>

namespace mfx::ui
{

using namespace mfx::theme;

UiHooks* findHooks (const juce::Component* c)
{
    for (const auto* p = c; p != nullptr; p = p->getParentComponent())
        if (auto* host = dynamic_cast<const UiHooksHost*> (p))
            return &const_cast<UiHooksHost*> (host)->uiHooks();
    return nullptr;
}

// ---------------------------------------------------------------------------
// MfxKnob
// ---------------------------------------------------------------------------
MfxKnob::MfxKnob()
{
    setWantsKeyboardFocus (true);    // arrow keys nudge, Home/End go to the ends
    setRepaintsOnMouseActivity (false);
    vblank = juce::VBlankAttachment (this, [this] (double t) { onVblank (t); });
}

MfxKnob::~MfxKnob() = default;

void MfxKnob::bind (juce::AudioProcessorValueTreeState& s, const juce::String& paramId,
                    const juce::String& labelTxt, std::function<juce::String (float)> text,
                    juce::Colour accentCol, const juce::String& tip)
{
    b.bind (s, paramId);
    labelText = labelTxt;
    textFn = std::move (text);
    accent = accentCol;
    tipText = tip;
    setTooltip (tip.isNotEmpty() ? tip : (b.p ? b.p->getName (64) : paramId));
    if (b.valid())
        display = b.value01();
    repaint();
}

void MfxKnob::setLabelAndText (const juce::String& l, std::function<juce::String (float)> fn)
{
    labelText = l;
    textFn = std::move (fn);
    setTooltip (l);        // the a11y / hover name follows the label (was left at "Slot N P1")
    repaint();
}

juce::String MfxKnob::currentText() const
{
    if (textFn)
        return textFn (display);
    if (b.p)
        return b.p->getCurrentValueAsText();
    return {};
}

void MfxKnob::onVblank (double t)
{
    if (! b.valid())
        return;

    // MIDI CC badge (learned / default map, or LEARN while armed): repaint on change
    const auto badge = midiBadgeFor (this, b.paramId);
    if (badge != lastBadge)
    {
        lastBadge = badge;
        repaint();
    }

    const float tgt = b.value01();

    if (auto* hk = findHooks (this); hk != nullptr && hk->reduceMotion)
    {
        if (std::abs (display - tgt) > 1.0e-5f)
        {
            display = tgt;
            repaint();
        }
        return;
    }

    if (std::abs (tgt - display) > 0.0005f)
    {
        const double dt = lastT > 0.0 ? juce::jlimit (0.001, 0.05, t - lastT) : 0.016;
        lastT = t;
        const float a = 1.0f - std::exp (-(float) dt / 0.040f);
        display += (tgt - display) * a;
        if (std::abs (tgt - display) < 0.0005f)
            display = tgt;
        if (! dragging)
            repaint();
        else
            repaint();
    }
    else if (display != tgt)
    {
        display = tgt;
        repaint();
    }
}

void MfxKnob::paint (juce::Graphics& g)
{
    if (hasKeyboardFocus (true))
    {
        g.setColour (accent.withAlpha (0.95f));
        g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (1.5f), 6.0f, 2.0f);
    }
    const float w = (float) getWidth();
    const float h = (float) getHeight();
    if (w < 8.0f || h < 8.0f)
        return;

    const float k = h / 104.0f;                     // design unit
    const float labelH = compact ? 0.0f : 15.0f * k;
    const float readH  = compact ? 12.0f * k : 17.0f * k;
    const float dia = juce::jmax (10.0f, juce::jmin (w - 6.0f * k, h - labelH - readH - 7.0f * k));
    const float cx = w * 0.5f;
    const float knobTop = labelH + (h - labelH - readH - dia) * 0.5f;
    const float cy = knobTop + dia * 0.5f;
    const float R = dia * 0.5f;

    // ---- MIDI CC badge ("CC 74" mapped, "LEARN" armed for learn) ----
    const juce::String badge = midiBadgeFor (this, b.paramId);
    lastBadge = badge;
    const bool showBadge = ! compact && badge.isNotEmpty();

    // Pill geometry comes from the text, not the knob scale: on short knobs
    // (rack 60 px, OUTPUT 62 px) the pill must still be readable (>= 8 pt).
    const auto badgeFont = labelBold (juce::jlimit (8.0f, 10.5f, 9.5f * k), 0.05f);
    const float badgeTextW = showBadge ? juce::GlyphArrangement::getStringWidth (badgeFont, badge) : 0.0f;
    const float badgeW = badgeTextW + 6.0f;
    const float badgeH = juce::jmax (11.0f, badgeFont.getHeight() * 1.35f);

    // ---- label (screen print): full words, shrunk to fit beside a badge ----
    if (! compact && labelText.isNotEmpty())
    {
        auto f = label (juce::jlimit (9.0f, 15.5f, 13.5f * k), 0.09f);
        float labelW = w;
        if (showBadge)
        {
            const float tw = juce::GlyphArrangement::getStringWidth (f, labelText);
            if (tw > w - 2.0f * badgeW - 8.0f)        // centring in full width would touch the pill
            {
                labelW = juce::jmax (w * 0.45f, w - badgeW - 3.0f);
                if (tw > labelW - 2.0f)
                    f = label (juce::jlimit (8.0f, 15.5f, f.getHeight() * ((labelW - 4.0f) / tw)), 0.09f);
            }
        }
        g.setColour (ivory.withAlpha (0.86f));
        g.setFont (f);
        g.drawText (labelText, juce::Rectangle<float> (0.0f, 0.0f, labelW, labelH - 1.0f * k),
                    juce::Justification::centred, false);
    }

    // ---- value arc ----
    const float RA = R * 0.965f;
    {
        juce::Path track;
        track.addCentredArc (cx, cy, RA, RA, 0.0f, juce::degreesToRadians (-135.0f), juce::degreesToRadians (270.0f), true);
        g.setColour (juce::Colours::black.withAlpha (0.55f));
        g.strokePath (track, juce::PathStrokeType (3.0f * k, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (juce::Colours::white.withAlpha (0.05f));
        g.strokePath (track, juce::PathStrokeType (1.0f * k));
    }

    float arcStart = -135.0f;
    float arcAmount = display;

    if (display > 0.003f)
    {
        juce::Path val;
        val.addCentredArc (cx, cy, RA, RA, 0.0f, juce::degreesToRadians (arcStart),
                           juce::degreesToRadians (270.0f * arcAmount), true);
        g.setColour (accent.withAlpha (dragging || hover ? 0.30f : 0.17f));
        g.strokePath (val, juce::PathStrokeType (7.5f * k, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (accent);
        g.strokePath (val, juce::PathStrokeType (3.0f * k, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // ---- knob body ----
    const float Br = R * 0.80f;

    // soft drop shadow
    g.setColour (juce::Colours::black.withAlpha (0.18f));
    g.fillEllipse (cx - Br * 1.04f, cy - Br * 0.92f + 3.2f * k, Br * 2.08f, Br * 2.0f);
    g.setColour (juce::Colours::black.withAlpha (0.38f));
    g.fillEllipse (cx - Br * 1.0f, cy - Br * 0.96f + 1.6f * k, Br * 2.0f, Br * 2.0f);

    // machined skirt ring
    {
        juce::ColourGradient skirt (brassMid.darker (0.15f), cx - Br * 0.5f, cy - Br * 0.6f,
                                    brassLo, cx + Br * 0.5f, cy + Br * 0.7f, true);
        g.setGradientFill (skirt);
        g.fillEllipse (cx - Br, cy - Br, 2.0f * Br, 2.0f * Br);
    }

    // brass body
    {
        const float Bb = Br * 0.94f;
        juce::ColourGradient grad (brassHi, cx - Bb * 0.38f, cy - Bb * 0.50f, brassLo, cx + Bb * 0.58f, cy + Bb * 0.74f, true);
        grad.addColour (0.32, brass);
        grad.addColour (0.68, brassMid);
        g.setGradientFill (grad);
        g.fillEllipse (cx - Bb, cy - Bb, 2.0f * Bb, 2.0f * Bb);

        // knurling
        const int knurls = 44;
        for (int i = 0; i < knurls; ++i)
        {
            const float a = (float) i * (juce::MathConstants<float>::twoPi / (float) knurls);
            const float ca = std::cos (a), sa = std::sin (a);
            g.setColour ((i & 1) ? juce::Colours::white.withAlpha (0.16f) : juce::Colours::black.withAlpha (0.26f));
            g.drawLine (cx + ca * Bb * 0.795f, cy + sa * Bb * 0.795f,
                        cx + ca * Bb * 0.975f, cy + sa * Bb * 0.975f,
                        juce::jmax (1.0f, 1.15f * k));
        }

        // top-left rim highlight
        juce::Path hi;
        hi.addCentredArc (cx, cy, Bb * 0.93f, Bb * 0.93f, 0.0f, juce::degreesToRadians (-168.0f),
                          juce::degreesToRadians (60.0f), true);
        g.setColour (juce::Colours::white.withAlpha (0.22f));
        g.strokePath (hi, juce::PathStrokeType (juce::jmax (1.0f, 1.2f * k)));

        g.setColour (juce::Colours::black.withAlpha (0.55f));
        g.drawEllipse (cx - Bb, cy - Bb, 2.0f * Bb, 2.0f * Bb, juce::jmax (1.0f, 1.1f * k));
    }

    // inner cap
    const float Cr = Br * 0.60f;
    {
        juce::ColourGradient cg (brassHi.interpolatedWith (juce::Colours::white, 0.25f), cx - Cr * 0.32f, cy - Cr * 0.4f,
                                 brassMid, cx + Cr * 0.62f, cy + Cr * 0.7f, true);
        cg.addColour (0.42, brass);
        g.setGradientFill (cg);
        g.fillEllipse (cx - Cr, cy - Cr, 2.0f * Cr, 2.0f * Cr);

        g.setColour (juce::Colours::black.withAlpha (0.50f));
        g.drawEllipse (cx - Cr, cy - Cr, 2.0f * Cr, 2.0f * Cr, juce::jmax (1.0f, 1.1f * k));
        g.setColour (juce::Colours::white.withAlpha (0.14f));
        g.drawEllipse (cx - Cr + 1.0f * k, cy - Cr + 1.0f * k, 2.0f * (Cr - 1.0f * k), 2.0f * (Cr - 1.0f * k), juce::jmax (1.0f, 0.8f * k));
    }

    // pointer
    {
        const float deg = arcStart + 270.0f * display;
        g.saveState();
        g.addTransform (juce::AffineTransform::rotation (juce::degreesToRadians (deg), cx, cy));
        const float pw = juce::jmax (1.8f, 2.8f * k);
        const juce::Rectangle<float> pr (cx - pw * 0.5f, cy - Cr * 0.90f, pw, Cr * 0.78f);
        g.setColour (juce::Colours::black.withAlpha (0.40f));
        g.fillRoundedRectangle (pr.translated (0.7f * k, 0.7f * k), pw * 0.5f);
        g.setColour (knobPointer);
        g.fillRoundedRectangle (pr, pw * 0.5f);
        g.restoreState();
    }

    // hover ring
    if ((hover || dragging) && ! compact)
    {
        g.setColour (accent.withAlpha (0.30f));
        g.drawEllipse (cx - R - 1.0f * k, cy - R - 1.0f * k, 2.0f * (R + 1.0f * k), 2.0f * (R + 1.0f * k),
                       juce::jmax (1.0f, 1.3f * k));
    }

    // ---- value readout ----
    const float rw = juce::jmin (w - 2.0f, juce::jmax (34.0f * k, dia * 0.86f));
    const juce::Rectangle<float> rr (cx - rw * 0.5f, h - readH, rw, readH - 0.5f * k);
    drawWell (g, rr, 3.5f * k);
    g.setColour (accent.withAlpha (hover || dragging ? 0.60f : 0.28f));
    g.drawRoundedRectangle (rr.reduced (0.5f), 3.5f * k, juce::jmax (1.0f, 1.0f * k));
    if (! editor)
    {
        // readout font: scale with the knob, but never let the text overflow
        // its well - at small UI scales (75 %) the 9 pt floor was wider than the
        // well and clipped the last glyph ("0.0 d", "1.01 kH").
        auto rf = monoSemi (juce::jlimit (9.0f, 14.5f, 11.5f * k));
        const auto rt = currentText();
        const float avail = juce::jmax (1.0f, rw - 4.0f * k);
        const float tw = juce::GlyphArrangement::getStringWidth (rf, rt);
        if (tw > avail)
            rf = rf.withHeight (juce::jmax (6.5f, rf.getHeight() * avail / tw));
        drawGlowText (g, rt, rr.reduced (2.0f * k, 0.0f), rf, amberHot);
    }

    // ---- MIDI CC badge pill (top-right) ----
    if (showBadge)
    {
        const juce::Rectangle<float> br (w - badgeW - 2.0f, 0.5f, badgeW, badgeH);
        const auto pill = midiBadgePill (badge);
        g.setColour (pill);
        g.fillRoundedRectangle (br, juce::jlimit (2.0f, 3.5f, badgeH * 0.28f));
        g.setColour (midiBadgeInk (pill));
        g.setFont (badgeFont);
        g.drawText (badge, br, juce::Justification::centred, false);
    }
}

void MfxKnob::mouseDown (const juce::MouseEvent& e)
{
    if (! b.valid() || editor)
        return;

    if (e.mods.isPopupMenu())
    {
        juce::PopupMenu m;
        m.addItem (1, "Reset to default");
        m.addItem (2, "Type value...");
        m.addItem (3, "Randomise");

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
                             if (r == 1) { userGesture (this); resetToDefault(); }
                             else if (r == 2) { userGesture (this); startEditing(); }
                             else if (r == 3) { userGesture (this); b.setNormalised (juce::Random::getSystemRandom().nextFloat()); }
                             else if (r == 10) { if (auto* hk = findHooks (this); hk != nullptr && hk->onMidiLearn) hk->onMidiLearn (b.paramId); }
                             else if (r == 11) { if (auto* hk = findHooks (this); hk != nullptr && hk->onMidiClear) hk->onMidiClear (b.paramId); }
                         });
        return;
    }

    b.p->beginChangeGesture();
    dragStartNorm = b.value01();
    dragMoved = false;               // undo snapshot is pushed on the first real movement (mouseDrag)
    dragging = true;
    repaint();
}

void MfxKnob::mouseDrag (const juce::MouseEvent& e)
{
    if (! b.valid() || ! dragging)
        return;

    const float dy = (float) (e.mouseDownPosition.y - e.position.y);
    const float sens = e.mods.isShiftDown() ? 900.0f : 230.0f;
    const float n = juce::jlimit (0.0f, 1.0f, dragStartNorm + dy / sens);
    if (! dragMoved && std::abs (n - dragStartNorm) > 1.0e-6f)
    {
        dragMoved = true;
        userGesture (this);          // one undo snapshot per drag, not per mouse-down (a plain click cost an undo step)
    }
    b.setNormalisedNoGesture (n);

    if (labelText.isNotEmpty())
    {
        // feedback via tooltip window is unreliable; the readout updates in place
    }
}

bool MfxKnob::keyPressed (const juce::KeyPress& k)
{
    if (! b.valid())
        return false;
    const float step = k.getModifiers().isShiftDown() ? 0.05f : 0.01f;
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

void MfxKnob::mouseUp (const juce::MouseEvent&)
{
    if (dragging && b.valid())
        b.p->endChangeGesture();
    dragging = false;
    repaint();
}

void MfxKnob::mouseDoubleClick (const juce::MouseEvent&)
{
    userGesture (this);
    resetToDefault();
}

void MfxKnob::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (! b.valid())
        return;
    userGesture (this);
    const float step = e.mods.isShiftDown() ? 0.005f : 0.02f;
    const float dir = (w.deltaY > 0.0f) != w.isReversed ? 1.0f : -1.0f;
    b.setNormalised (b.value01() + dir * step);
}

void MfxKnob::mouseMove (const juce::MouseEvent&)
{
    if (! hover) { hover = true; repaint(); }
}

void MfxKnob::mouseExit (const juce::MouseEvent&)
{
    if (hover) { hover = false; repaint(); }
}

void MfxKnob::resetToDefault()
{
    if (b.valid())
        b.setDefault();
}

void MfxKnob::startEditing()
{
    if (! b.valid() || editor)
        return;

    editor = std::make_unique<juce::TextEditor>();
    editor->setFont (mono (juce::jlimit (10.0f, 16.0f, getHeight() * 0.13f)));
    editor->setColour (juce::TextEditor::backgroundColourId, well);
    editor->setColour (juce::TextEditor::textColourId, amberHot);
    editor->setColour (juce::TextEditor::outlineColourId, accent.withAlpha (0.7f));
    editor->setColour (juce::TextEditor::focusedOutlineColourId, accent);
    editor->setJustification (juce::Justification::centred);
    editor->setText (textFn ? textFn (b.value01()) : b.p->getCurrentValueAsText(), false);
    editor->selectAll();

    const float readH = juce::jmax (16.0f, getHeight() * 0.16f);
    editor->setBounds (0, getHeight() - (int) readH, getWidth(), (int) readH);
    addAndMakeVisible (*editor);
    editor->grabKeyboardFocus();

    editor->onReturnKey = [this] { commitEdit(); };
    editor->onFocusLost = [this] { commitEdit(); };
    // removeChildComponent fires onFocusLost -> commitEdit; release the pointer
    // into a local first so the re-entrant call bails out on editor == nullptr.
    editor->onEscapeKey = [this]
    {
        if (auto ed = std::move (editor))
        {
            ed->setVisible (false);
            removeChildComponent (ed.get());
            repaint();
        }
    };
}

void MfxKnob::commitEdit()
{
    if (! editor || ! b.valid())
        return;

    const auto txt = editor->getText().trim();
    bool ok = false;
    float norm = 0.0f;

    if (parseFn)
        ok = parseFn (txt, norm);
    if (! ok)
    {
        // RangedAudioParameter::getValueForText already returns a normalised 0..1
        // value (AudioParameterFloat converts its parser's result), so do not
        // convert it a second time here.
        const float v = b.p->getValueForText (txt);
        // a value box needs at least one digit: "abc" used to parse as 0 and slam
        // the parameter to its minimum
        if (std::isfinite (v) && txt.containsAnyOf ("0123456789"))
        {
            norm = juce::jlimit (0.0f, 1.0f, v);
            ok = true;
        }
    }
    if (ok)
        b.setNormalised (norm);

    auto ed = std::move (editor);          // re-entrant onFocusLost sees editor == nullptr
    removeChildComponent (ed.get());
    repaint();
}

// ---------------------------------------------------------------------------
// MfxButton
// ---------------------------------------------------------------------------
MfxButton::MfxButton (const juce::String& textIn, Style s)
    : text (textIn), style (s)
{
    setMouseClickGrabsKeyboardFocus (false);
    setWantsKeyboardFocus (true);    // Tab reaches every key; Space / Return presses it
    showLed = (s == Style::Key);
    vblank = juce::VBlankAttachment (this, [this] (double t) { onVblank (t); });
}

MfxButton::~MfxButton() = default;

MfxButton& MfxButton::bindToggle (juce::AudioProcessorValueTreeState& s, const juce::String& paramId)
{
    b.bind (s, paramId);
    hasParam = true;
    lastState = isOn();
    if (b.p)
        setTooltip (b.p->getName (64));
    return *this;
}

bool MfxButton::isOn() const
{
    if (hasParam)
        return b.value() > 0.5f;
    if (momentary)
        return juce::Time::getMillisecondCounterHiRes() * 0.001 < flashUntil;
    return forcedOn || selected;
}

void MfxButton::onVblank (double)
{
    if (hasParam)
    {
        const bool st = b.value() > 0.5f;
        if (st != lastState) { lastState = st; repaint(); }
    }
    if (momentary && flashUntil > 0.0 && juce::Time::getMillisecondCounterHiRes() * 0.001 > flashUntil)
    {
        flashUntil = 0.0;
        repaint();
    }
}

void MfxButton::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    if (r.getWidth() < 4.0f || r.getHeight() < 4.0f)
        return;

    const bool on = isOn();
    const float radius = style == Style::Tab ? r.getHeight() * 0.24f : r.getHeight() * 0.27f;

    // plate
    juce::Colour top = keyTop, bot = keyBot;
    if (pressed) { top = keyTop.darker (0.30f); bot = keyBot.darker (0.10f); }
    else if (hover) { top = top.brighter (0.10f); bot = bot.brighter (0.08f); }
    if (hasParam && on) { top = top.interpolatedWith (accent, 0.14f); bot = bot.interpolatedWith (accent, 0.08f); }
    if (style == Style::Tab && selected) { top = top.interpolatedWith (accent, 0.16f); }

    juce::ColourGradient grad (top, r.getX(), r.getY(), bot, r.getX(), r.getBottom(), false);
    g.setGradientFill (grad);
    g.fillRoundedRectangle (r, radius);

    // bevel
    g.setColour (juce::Colours::white.withAlpha (lightPlate ? 0.50f : 0.13f));
    g.drawLine (r.getX() + radius, r.getY() + 1.0f, r.getRight() - radius, r.getY() + 1.0f, 1.0f);
    g.setColour (juce::Colours::black.withAlpha (lightPlate ? 0.35f : 0.60f));
    g.drawRoundedRectangle (r, radius, 1.3f);
    g.setColour (juce::Colours::white.withAlpha (lightPlate ? 0.25f : 0.05f));
    g.drawRoundedRectangle (r.reduced (1.5f), juce::jmax (1.0f, radius - 1.5f), 1.0f);

    // LED
    float textX = r.getX();
    float textW = r.getWidth();
    if (showLed && style == Style::Key)
    {
        const float lr = juce::jlimit (2.4f, 4.2f, r.getHeight() * 0.15f);
        const float lx = r.getX() + r.getHeight() * 0.62f;
        drawLed (g, { lx, r.getCentreY() }, lr, accent, on || (style == Style::Key && selected), 1.0f);
        textX = lx + lr * 2.2f;
        textW = r.getRight() - textX - 2.0f;
    }

    // label
    juce::String t = text;
    if (on && textOn.isNotEmpty()) t = textOn;
    else if (! on && textOff.isNotEmpty()) t = textOff;

    const float fh = juce::jlimit (9.0f, 17.0f, r.getHeight() * (style == Style::Tab ? 0.36f : 0.40f));
    g.setFont (label (fh, 0.085f));
    g.setColour ((hasParam && on) ? ivory : (style == Style::Tab ? (selected ? ivory : ivoryDim) : ivory.withAlpha (0.9f)));
    if (! on && hasParam) g.setColour (ivoryDim);
    g.drawText (t, juce::Rectangle<float> (textX, r.getY(), textW, r.getHeight()), juce::Justification::centred, false);

    // tab underline
    if (style == Style::Tab && selected)
    {
        const juce::Rectangle<float> bar (r.getX() + r.getWidth() * 0.22f, r.getBottom() - 3.5f, r.getWidth() * 0.56f, 2.4f);
        g.setColour (accent.withAlpha (0.30f));
        g.fillRoundedRectangle (bar.expanded (0.0f, 2.0f), 2.0f);
        g.setColour (accent);
        g.fillRoundedRectangle (bar, 1.2f);
    }
    else if (style == Style::Key && selected)
    {
        // key-style "armed" state (corner snap keys): lit accent edge
        g.setColour (accent.withAlpha (0.28f));
        g.drawRoundedRectangle (r.reduced (0.8f), radius, 3.2f);
        g.setColour (accent);
        g.drawRoundedRectangle (r.reduced (0.8f), radius, 1.5f);
    }

    // keyboard focus ring (same accent ring the knobs draw)
    if (hasKeyboardFocus (true))
    {
        g.setColour (accent.withAlpha (0.20f));
        g.drawRoundedRectangle (r.reduced (0.8f), radius, 4.0f);
        g.setColour (accent.withAlpha (0.95f));
        g.drawRoundedRectangle (r.reduced (0.8f), radius, 2.0f);
    }
}

bool MfxButton::keyPressed (const juce::KeyPress& k)
{
    const int c = k.getKeyCode();
    if (c != juce::KeyPress::spaceKey && c != juce::KeyPress::returnKey)
        return false;

    if (hasParam && ! momentary)
    {
        if (! b.valid())
            return false;
        userGesture (this);
        b.setValue (b.value() > 0.5f ? 0.0f : 1.0f);
        lastState = isOn();
        repaint();
        return true;
    }
    if (momentary)
    {
        flashUntil = juce::Time::getMillisecondCounterHiRes() * 0.001 + 0.20;
        if (onClick) onClick();
        repaint();
        return true;
    }
    if (onClick)
    {
        userGesture (this);
        onClick();
        return true;
    }
    return false;
}

void MfxButton::mouseDown (const juce::MouseEvent&)
{
    pressed = true;
    repaint();

    if (momentary)
    {
        // momentary keys fire on mouse-up so a press can be cancelled by dragging off
    }
    else if (hasParam && b.valid())
    {
        userGesture (this);
        b.setValue (b.value() > 0.5f ? 0.0f : 1.0f);
        lastState = isOn();
    }
    else if (onClick)
    {
        // Momentary actions (roll glitch / fx / steps / random all) push their
        // own single undo step inside the processor; only plain bound actions
        // take the generic gesture snapshot here.
        userGesture (this);
        onClick();
    }
}

void MfxButton::mouseUp (const juce::MouseEvent& e)
{
    const bool fire = pressed && momentary && getLocalBounds().contains (e.getPosition());
    pressed = false;
    if (fire)
    {
        flashUntil = juce::Time::getMillisecondCounterHiRes() * 0.001 + 0.20;
        if (onClick) onClick();
    }
    repaint();
}

// ---------------------------------------------------------------------------
// MfxChoice
// ---------------------------------------------------------------------------
MfxChoice::MfxChoice() : vblank (this, [this] (double) { poll(); })
{
    setWantsKeyboardFocus (true);    // arrows / Home / End step the selector
}

void MfxChoice::poll()
{
    if (! b.valid()) return;
    const float v = b.value();
    if (std::abs (v - lastSeen) > 1.0e-4f) { lastSeen = v; repaint(); }
    const auto badge = midiBadgeFor (this, b.paramId);
    if (badge != lastBadge) { lastBadge = badge; repaint(); }
}

void MfxChoice::bind (juce::AudioProcessorValueTreeState& s, const juce::String& paramId,
                      juce::StringArray itemList, std::function<juce::String (int)> display)
{
    b.bind (s, paramId);
    items = std::move (itemList);
    displayFn = std::move (display);
    if (b.p)
        setTooltip (b.p->getName (64));
    repaint();
}

int MfxChoice::currentIndex() const
{
    if (! b.valid() || items.isEmpty())
        return 0;
    return juce::jlimit (0, items.size() - 1, (int) std::lround (b.value()));
}

void MfxChoice::setIndex (int idx)
{
    idx = juce::jlimit (0, juce::jmax (0, items.size() - 1), idx);
    b.setValue ((float) idx);
    repaint();
}

juce::Rectangle<float> MfxChoice::leftRect() const
{
    return { 0.0f, 0.0f, getHeight() * 0.85f, (float) getHeight() };
}

juce::Rectangle<float> MfxChoice::rightRect() const
{
    // When a MIDI CC badge is shown it sits where the right arrow would be
    // (the whole middle still opens the list on click) - no overlap.
    if (isBadgeShown())
        return {};
    return { (float) getWidth() - getHeight() * 0.85f, 0.0f, getHeight() * 0.85f, (float) getHeight() };
}

bool MfxChoice::isBadgeShown() const
{
    return midiBadgeFor (this, b.paramId).isNotEmpty() && getWidth() > 44 && getHeight() > 6;
}

void MfxChoice::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat();
    if (r.getWidth() < 6.0f || r.getHeight() < 6.0f)
        return;

    const float rad = r.getHeight() * 0.22f;
    drawWell (g, r, rad);
    g.setColour (accent.withAlpha (0.30f));
    g.drawRoundedRectangle (r.reduced (0.5f), rad, 1.0f);

    const int idx = currentIndex();
    const juce::String txt = displayFn ? displayFn (idx) : (idx < items.size() ? items[idx] : juce::String());

    // MIDI CC badge text ("CC 74" mapped, "LEARN" armed for learn)
    const juce::String badge = midiBadgeFor (this, b.paramId);
    lastBadge = badge;
    const bool badgeOn = isBadgeShown();
    const auto bf = labelBold (juce::jlimit (8.0f, 10.5f, r.getHeight() * 0.36f), 0.04f);
    const float badgeW = badgeOn ? juce::GlyphArrangement::getStringWidth (bf, badge) + 6.0f : 0.0f;

    g.setColour (amberHot);
    g.setFont (mono (juce::jlimit (10.0f, 17.0f, r.getHeight() * 0.42f)));
    auto textR = r.withTrimmedLeft (r.getHeight() * 0.42f);
    textR = textR.withTrimmedRight (badgeOn ? badgeW + 7.0f : r.getHeight() * 0.42f);
    g.drawText (txt, textR, juce::Justification::centred, false);

    if (showArrows)
    {
        const float ah = r.getHeight() * 0.20f;
        const float aw = r.getHeight() * 0.22f;
        const auto lr = leftRect().getCentre();
        const auto rr = rightRect().getCentre();

        auto tri = [&] (juce::Point<float> c, bool right, bool bright)
        {
            juce::Path p;
            if (right) p.addTriangle (c.x - aw * 0.35f, c.y - ah, c.x - aw * 0.35f, c.y + ah, c.x + aw * 0.45f, c.y);
            else       p.addTriangle (c.x + aw * 0.35f, c.y - ah, c.x + aw * 0.35f, c.y + ah, c.x - aw * 0.45f, c.y);
            g.setColour (bright ? accent : onWellDim.withAlpha (0.70f));
            g.fillPath (p);
        };
        tri (lr, false, hoverArrow == -1);
        if (! badgeOn)
            tri (rr, true, hoverArrow == 1);
    }

    // MIDI CC badge pill, vertically centred at the right end (replaces the arrow)
    if (badgeOn)
    {
        const float bh = juce::jmax (11.5f, bf.getHeight() * 1.35f);
        const juce::Rectangle<float> br (r.getRight() - badgeW - 5.0f, r.getCentreY() - bh * 0.5f, badgeW, bh);
        const auto pill = midiBadgePill (badge);
        g.setColour (pill);
        g.fillRoundedRectangle (br, juce::jlimit (2.0f, 3.5f, bh * 0.28f));
        g.setColour (midiBadgeInk (pill));
        g.setFont (bf);
        g.drawText (badge, br, juce::Justification::centred, false);
    }

    if (hasKeyboardFocus (true))
    {
        g.setColour (accent.withAlpha (0.95f));
        g.drawRoundedRectangle (r.reduced (1.0f), rad, 2.0f);
    }
}

void MfxChoice::mouseDown (const juce::MouseEvent& e)
{
    if (! b.valid())
        return;

    if (! e.mods.isPopupMenu())
    {
        if (showArrows && leftRect().contains (e.position))
        {
            userGesture (this);
            setIndex (currentIndex() - 1);
            return;
        }
        if (showArrows && rightRect().contains (e.position))
        {
            userGesture (this);
            setIndex (currentIndex() + 1);
            return;
        }
    }

    juce::PopupMenu m;
    const int cur = currentIndex();
    for (int i = 0; i < items.size(); ++i)
        m.addItem (i + 1, displayFn ? displayFn (i) : items[i], true, i == cur);

    if (auto* hk = findHooks (this); hk != nullptr && hk->onMidiLearn != nullptr && b.paramId.isNotEmpty())
    {
        const auto badge = midiBadgeFor (this, b.paramId);
        const bool armed = badge == "LEARN";
        const int learned = hk->midiLearnedCc ? hk->midiLearnedCc (b.paramId) : -1;
        m.addSeparator();
        m.addItem (1000, armed ? "MIDI Learn: waiting for a CC (click to cancel)"
                               : "MIDI Learn: move a controller",
                   true, armed);
        if (hk->onMidiClear != nullptr && learned >= 0 && hk->midiHasLearned && hk->midiHasLearned (b.paramId))
            m.addItem (1001, "Clear learned CC " + juce::String (learned));
    }

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMinimumWidth (juce::jmax (120, getWidth())),
                     [this] (int r)
                     {
                         if (r == 1000) { if (auto* hk = findHooks (this); hk != nullptr && hk->onMidiLearn) hk->onMidiLearn (b.paramId); }
                         else if (r == 1001) { if (auto* hk = findHooks (this); hk != nullptr && hk->onMidiClear) hk->onMidiClear (b.paramId); }
                         else if (r > 0) { userGesture (this); setIndex (r - 1); }
                     });
}

void MfxChoice::mouseMove (const juce::MouseEvent& e)
{
    int h = 0;
    if (showArrows && leftRect().contains (e.position)) h = -1;
    else if (showArrows && rightRect().contains (e.position)) h = 1;
    if (h != hoverArrow) { hoverArrow = h; repaint(); }
}

void MfxChoice::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const int dir = (w.deltaY > 0.0f) != w.isReversed ? 1 : -1;
    userGesture (this);
    setIndex (currentIndex() + dir);
    juce::ignoreUnused (e);
}

// ---------------------------------------------------------------------------
// StepLeds
// ---------------------------------------------------------------------------
StepLeds::StepLeds()
{
    setWantsKeyboardFocus (true);    // arrows move the cell cursor, Space / Return toggles it
}

void StepLeds::bind (juce::AudioProcessorValueTreeState& s, const juce::String& paramId)
{
    b.bind (s, paramId);
    if (b.p)
        setTooltip (b.p->getName (64));
}

int StepLeds::cellAt (juce::Point<float> p) const
{
    const float cw = (float) getWidth() / 16.0f;
    return juce::jlimit (0, 15, (int) std::floor (p.x / cw));
}

void StepLeds::applyAt (int cell, bool lit)
{
    int mask = (int) std::lround (b.value());
    const int bit = 1 << cell;
    const int newMask = lit ? (mask | bit) : (mask & ~bit);
    if (newMask != mask)
        b.setValue ((float) newMask);
}

void StepLeds::mouseDown (const juce::MouseEvent& e)
{
    if (! b.valid())
        return;
    userGesture (this);
    const int cell = cellAt (e.position);
    cursor = cell;                   // the keyboard cursor follows the last clicked step
    const int mask = (int) std::lround (b.value());
    dragLit = ((mask >> cell) & 1) == 0;
    dragging = true;
    applyAt (cell, dragLit);
    repaint();
}

void StepLeds::mouseDrag (const juce::MouseEvent& e)
{
    if (! dragging || ! b.valid())
        return;
    applyAt (cellAt (e.position), dragLit);
}

bool StepLeds::keyPressed (const juce::KeyPress& k)
{
    if (! b.valid())
        return false;
    const int c = k.getKeyCode();
    if (c == juce::KeyPress::leftKey)  { cursor = (cursor + 15) & 15; repaint(); return true; }
    if (c == juce::KeyPress::rightKey) { cursor = (cursor + 1) & 15; repaint(); return true; }
    if (c == juce::KeyPress::homeKey)  { cursor = 0; repaint(); return true; }
    if (c == juce::KeyPress::endKey)   { cursor = 15; repaint(); return true; }
    if (c == juce::KeyPress::spaceKey || c == juce::KeyPress::returnKey)
    {
        const int mask = (int) std::lround (b.value());
        userGesture (this);
        applyAt (cursor, ((mask >> cursor) & 1) == 0);
        repaint();
        return true;
    }
    return false;
}

void StepLeds::paint (juce::Graphics& g)
{
    const float w = (float) getWidth();
    const float h = (float) getHeight();
    if (w < 32.0f || h < 6.0f)
        return;

    const int mask = b.valid() ? (int) std::lround (b.value()) : 0;
    const float gap = juce::jmax (2.0f, w * 0.008f);
    const float cw = (w - gap * 15.0f) / 16.0f;
    const float rad = juce::jmin (h * 0.22f, cw * 0.28f);

    for (int i = 0; i < 16; ++i)
    {
        const juce::Rectangle<float> r (i * (cw + gap), 1.0f, cw, h - 2.0f);
        const bool lit = ((mask >> i) & 1) != 0;
        const bool beat = (i % 4) == 0;

        // socket
        g.setColour (well);
        g.fillRoundedRectangle (r, rad);
        g.setColour (beat ? juce::Colours::white.withAlpha (0.14f) : juce::Colours::white.withAlpha (0.06f));
        g.drawRoundedRectangle (r.reduced (0.5f), rad, 1.0f);

        if (lit)
        {
            g.setColour (accent.withAlpha (0.22f));
            g.fillRoundedRectangle (r.expanded (1.5f, 1.5f), rad + 1.5f);

            juce::ColourGradient grad (accent.brighter (0.35f), r.getX(), r.getY(),
                                       accent.darker (0.25f), r.getX(), r.getBottom(), false);
            g.setGradientFill (grad);
            g.fillRoundedRectangle (r.reduced (1.0f), juce::jmax (1.0f, rad - 1.0f));

            g.setColour (juce::Colours::white.withAlpha (0.45f));
            g.fillRoundedRectangle (r.getX() + 2.0f, r.getY() + 2.0f, r.getWidth() - 4.0f, juce::jmax (1.0f, h * 0.14f), rad * 0.5f);
        }
        else
        {
            g.setColour (accent.withAlpha (0.07f));
            g.fillRoundedRectangle (r.reduced (1.0f), juce::jmax (1.0f, rad - 1.0f));
        }

        if (i == playStep)
        {
            g.setColour (ivory.withAlpha (0.9f));
            g.drawRoundedRectangle (r.expanded (1.2f, 1.2f), rad + 1.0f, 1.6f);
        }

        if (hasKeyboardFocus (true) && i == cursor)
        {
            // keyboard cursor cell: white outline so arrows + Space have a visible target
            g.setColour (juce::Colours::white.withAlpha (0.92f));
            g.drawRoundedRectangle (r.expanded (1.6f, 1.6f), rad + 1.6f, 1.8f);
        }
    }

    if (hasKeyboardFocus (true))
    {
        g.setColour (accent.withAlpha (0.95f));
        g.drawRoundedRectangle (juce::Rectangle<float> (0.0f, 0.0f, w, h).reduced (1.0f), rad + 1.5f, 2.0f);
    }
}

// ---------------------------------------------------------------------------
// LevelMeter
// ---------------------------------------------------------------------------
LevelMeter::LevelMeter (ModFxAudioProcessor& p, bool isOut)
    : proc (p), output (isOut)
{
    vblank = juce::VBlankAttachment (this, [this] (double t) { onVblank (t); });
}

LevelMeter::~LevelMeter() = default;

void LevelMeter::onVblank (double t)
{
    if (! isShowing())
        return;

    const float pkL = output ? proc.takeOutPeakL() : proc.takeInPeakL();
    const float pkR = output ? proc.takeOutPeakR() : proc.takeInPeakR();
    const float prePeak = output ? proc.takeOutPrePeak() : 0.0f;   // pre clip-guard peak

    auto to01 = [] (float peak)
    {
        const float db = juce::Decibels::gainToDecibels (peak, -72.0f);
        return juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f);
    };

    const float l = to01 (pkL), r = to01 (pkR);
    const bool firstFrame = lastT <= 0.0;
    const double dt = firstFrame ? 0.016 : juce::jlimit (0.001, 0.1, t - lastT);
    lastT = t;

    const float decay = (float) (dt * 1.6);
    levelL = juce::jmax (l, levelL - decay);
    levelR = juce::jmax (r, levelR - decay);

    if (l >= holdL || t > holdTL) { holdL = levelL; holdTL = t + 1.2; }
    if (r >= holdR || t > holdTR) { holdR = levelR; holdTR = t + 1.2; }
    holdL = juce::jmax (levelL, holdL - decay * 0.35f);
    holdR = juce::jmax (levelR, holdR - decay * 0.35f);

    // the pre-guard accumulator also collects peaks while no editor is open - the
    // first frame (which drains that history) must not light the clip LED
    if (! firstFrame && (pkL > 0.999f || pkR > 0.999f || prePeak > 0.999f))
        clipUntil = t + 1.5;

    repaint();
}

void LevelMeter::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat();
    if (r.getWidth() < 10.0f || r.getHeight() < 10.0f)
        return;

    const int segs = 14;
    const float gap = juce::jmax (1.0f, r.getHeight() * 0.014f);
    const float segH = (r.getHeight() - gap * (segs - 1)) / (float) segs;
    const float barW = (r.getWidth() - 4.0f) * 0.5f;

    for (int ch = 0; ch < 2; ++ch)
    {
        const float lvl = ch == 0 ? levelL : levelR;
        const float hold = ch == 0 ? holdL : holdR;
        const float x = r.getX() + ch * (barW + 4.0f);

        for (int s = 0; s < segs; ++s)
        {
            const float frac = (float) (s + 1) / (float) segs;
            const juce::Rectangle<float> sr (x, r.getBottom() - (s + 1) * segH - s * gap, barW, segH);
            const juce::Colour col = frac > 0.90f ? red : frac > 0.72f ? amber : green;
            const bool lit = lvl >= frac - 0.5f / (float) segs;

            g.setColour (well);
            g.fillRoundedRectangle (sr, 1.2f);

            if (lit)
            {
                g.setColour (col.withAlpha (0.30f));
                g.fillRoundedRectangle (sr.expanded (0.8f), 1.5f);
                g.setColour (col);
                g.fillRoundedRectangle (sr.reduced (0.6f), 1.0f);
            }

            if (hold >= frac - 0.5f / (float) segs && ! lit)
            {
                g.setColour (col.withAlpha (0.65f));
                g.fillRoundedRectangle (sr.reduced (0.6f), 1.0f);
            }
        }
    }

    if (juce::Time::getMillisecondCounterHiRes() * 0.001 < clipUntil)
    {
        g.setColour (red);
        g.fillRoundedRectangle (r.getX(), r.getY() - 1.0f, r.getWidth(), 2.0f, 1.0f);
    }
}

// ---------------------------------------------------------------------------
// StatusDisplay (header VFD)
// ---------------------------------------------------------------------------
StatusDisplay::StatusDisplay (ModFxAudioProcessor& p) : proc (p)
{
    vblank = juce::VBlankAttachment (this, [this] (double t) { onVblank (t); });
}

StatusDisplay::~StatusDisplay() = default;

juce::String StatusDisplay::computeLine() const
{
    const double bpm = proc.uiBpm.load();
    const double pos = proc.uiPos16.load();
    const bool playing = proc.uiPlaying.load();
    const bool gl = proc.uiGlitchActive.load();

    const int bar = (int) (pos / 16.0) + 1;
    const int beat = ((int) (pos / 4.0) % 4) + 1;
    const int st = ((int) std::floor (pos)) % 16 + 1;

    auto pad2 = [] (int v) { return juce::String (v).paddedLeft ('0', 2); };
    return juce::String (bpm, 1) + " BPM   " + pad2 (bar) + "." + juce::String (beat) + "." + pad2 (st)
           + "   " + (playing ? "PLAY" : "FREE") + "   " + (gl ? "GLITCH" : "IDLE");
}

void StatusDisplay::onVblank (double t)
{
    if (! isShowing())
        return;
    if (t - lastT > 0.05)
    {
        lastT = t;
        juce::String line = computeLine();
        if (line != cachedLine) { cachedLine = line; repaint(); }
    }
}

void StatusDisplay::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat();
    if (r.getWidth() < 20.0f)
        return;

    if (cachedLine.isEmpty())
        cachedLine = computeLine();

    const float rad = r.getHeight() * 0.22f;
    drawWell (g, r, rad);
    g.setColour (amber.withAlpha (0.22f));
    g.drawRoundedRectangle (r.reduced (0.5f), rad, 1.0f);

    // subtle scanlines
    g.setColour (juce::Colours::black.withAlpha (0.18f));
    for (float y = r.getY() + 3.0f; y < r.getBottom() - 2.0f; y += 3.0f)
        g.drawLine (r.getX() + 4.0f, y, r.getRight() - 4.0f, y, 1.0f);

    drawGlowText (g, cachedLine, r.reduced (r.getHeight() * 0.3f, 0.0f),
                  monoSemi (juce::jlimit (11.0f, 19.0f, r.getHeight() * 0.36f)), amberHot);
}

void StatusDisplay::mouseDown (const juce::MouseEvent&)
{
    beginBpmEdit();
}

void StatusDisplay::beginBpmEdit()
{
    if (bpmEditor != nullptr)
        return;

    bpmEditor = std::make_unique<juce::TextEditor>();
    bpmEditor->setFont (monoSemi (juce::jlimit (11.0f, 19.0f, (float) getHeight() * 0.36f)));
    bpmEditor->setColour (juce::TextEditor::backgroundColourId, well);
    bpmEditor->setColour (juce::TextEditor::textColourId, amberHot);
    bpmEditor->setColour (juce::TextEditor::outlineColourId, amber.withAlpha (0.7f));
    bpmEditor->setColour (juce::TextEditor::highlightColourId, amber.withAlpha (0.35f));
    bpmEditor->setJustification (juce::Justification::centredLeft);
    bpmEditor->setInputRestrictions (6, "0123456789.");
    bpmEditor->setText (juce::String (juce::roundToInt (proc.getFreeBpm())), false);   // the free tempo this box edits, not the host's
    bpmEditor->selectAll();
    bpmEditor->setBounds (getLocalBounds().reduced (8, 4));
    addAndMakeVisible (*bpmEditor);
    bpmEditor->grabKeyboardFocus();
    bpmEditor->onReturnKey = [this] { commitBpmEdit (true); };
    bpmEditor->onFocusLost = [this] { commitBpmEdit (true); };
    bpmEditor->onEscapeKey = [this] { commitBpmEdit (false); };
}

void StatusDisplay::commitBpmEdit (bool apply)
{
    if (bpmEditor == nullptr)
        return;

    auto ed = std::move (bpmEditor);   // moved out first so focus-lost cannot re-enter
    if (apply)
    {
        const auto txt = ed->getText().trim();
        if (txt.containsAnyOf ("0123456789"))
        {
            const double v = juce::jlimit (30.0, 300.0, txt.getDoubleValue());   // out-of-range is clamped, not dropped
            proc.setFreeBpm (v);
            if (onBpmEdited)
                onBpmEdited (v);
        }
    }
    removeChildComponent (ed.get());
    ed.reset();
    cachedLine.clear();
    repaint();
}

// ---------------------------------------------------------------------------
// XyPad
// ---------------------------------------------------------------------------
XyPad::XyPad (ModFxAudioProcessor& p) : proc (p)
{
    setWantsKeyboardFocus (true);    // arrow keys nudge FX X / GLITCH Y
    bx.bind (proc.state(), ids::xy_x);
    by.bind (proc.state(), ids::xy_y);
    bon.bind (proc.state(), ids::xy_on);
    // Start the puck on the current blend values (no first-frame glide from
    // the centre when the editor opens onto a saved/undone XY position, and
    // correct in off-screen renders where VBlank never ticks).
    if (bx.valid()) dx = bx.value01();
    if (by.valid()) dy = by.value01();
    vblank = juce::VBlankAttachment (this, [this] (double t) { onVblank (t); });
}

XyPad::~XyPad() = default;

juce::Rectangle<float> XyPad::padArea() const
{
    const float s = (float) getWidth();
    const float sz = juce::jmin (s, (float) getHeight());
    const float pad = sz * 0.06f;
    return juce::Rectangle<float> ((getWidth() - sz) * 0.5f + pad, (getHeight() - sz) * 0.5f + pad, sz - 2.0f * pad, sz - 2.0f * pad);
}

void XyPad::onVblank (double)
{
    const float tx = bx.valid() ? bx.value01() : 0.5f;
    const float ty = by.valid() ? by.value01() : 0.5f;

    if (auto* hk = findHooks (this); hk != nullptr && hk->reduceMotion)
    {
        if (dx != tx || dy != ty) { dx = tx; dy = ty; repaint(); }
        return;
    }

    if (std::abs (tx - dx) > 0.001f || std::abs (ty - dy) > 0.001f)
    {
        dx += (tx - dx) * 0.30f;
        dy += (ty - dy) * 0.30f;
        if (std::abs (tx - dx) < 0.001f) dx = tx;
        if (std::abs (ty - dy) < 0.001f) dy = ty;
        repaint();
    }
}

void XyPad::apply (juce::Point<float> p)
{
    const auto a = padArea();
    if (a.getWidth() < 4.0f)
        return;
    const float nx = juce::jlimit (0.0f, 1.0f, (p.x - a.getX()) / a.getWidth());
    // y is "glitch amount": 1 at the top of the pad (the puck is drawn at 1 - dy)
    const float ny = 1.0f - juce::jlimit (0.0f, 1.0f, (p.y - a.getY()) / a.getHeight());
    bx.setValue (nx);
    by.setValue (ny);
}

void XyPad::mouseDown (const juce::MouseEvent& e)
{
    userGesture (this);
    dragging = true;
    apply (e.position);
}

void XyPad::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging) apply (e.position);
}

void XyPad::mouseUp (const juce::MouseEvent&)
{
    dragging = false;
}

bool XyPad::keyPressed (const juce::KeyPress& k)
{
    if (! bx.valid() || ! by.valid())
        return false;
    const float step = k.getModifiers().isShiftDown() ? 0.05f : 0.01f;
    const int c = k.getKeyCode();
    float nx = bx.value01(), ny = by.value01();
    if (c == juce::KeyPress::leftKey)       nx -= step;
    else if (c == juce::KeyPress::rightKey) nx += step;
    else if (c == juce::KeyPress::downKey)  ny -= step;
    else if (c == juce::KeyPress::upKey)    ny += step;
    else return false;
    userGesture (this);
    bx.setNormalised (nx);
    by.setNormalised (ny);
    repaint();
    return true;
}

void XyPad::paint (juce::Graphics& g)
{
    const auto a = padArea();
    if (a.getWidth() < 10.0f)
        return;

    const float rad = a.getWidth() * 0.03f;
    const bool on = bon.valid() && bon.value() > 0.5f;

    // pad well
    juce::ColourGradient bg (well, a.getX(), a.getY(), wellMid, a.getX(), a.getBottom(), false);
    g.setGradientFill (bg);
    g.fillRoundedRectangle (a, rad);

    // quadrant tints (clipped to the pad's rounded shape so the pad stays one surface)
    const auto tl = a.withWidth (a.getWidth() * 0.5f).withHeight (a.getHeight() * 0.5f);
    const auto tr = tl.translated (a.getWidth() * 0.5f, 0.0f);
    const auto bl = tl.translated (0.0f, a.getHeight() * 0.5f);
    const auto br = tl.translated (a.getWidth() * 0.5f, a.getHeight() * 0.5f);

    {
        juce::Path clip;
        clip.addRoundedRectangle (a, rad);
        juce::Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (clip);
        g.setColour (jade.withAlpha (0.15f));      g.fillRect (tl);
        g.setColour (amber.withAlpha (0.15f));     g.fillRect (tr);
        g.setColour (ivoryDim.withAlpha (0.13f));  g.fillRect (bl);
        g.setColour (green.withAlpha (0.15f));     g.fillRect (br);

        // grid lines
        g.setColour (juce::Colours::white.withAlpha (0.06f));
        for (int i = 1; i < 4; ++i)
        {
            const float fx = a.getX() + a.getWidth() * (float) i / 4.0f;
            const float fy = a.getY() + a.getHeight() * (float) i / 4.0f;
            g.drawLine (fx, a.getY(), fx, a.getBottom(), 1.0f);
            g.drawLine (a.getX(), fy, a.getRight(), fy, 1.0f);
        }
        g.setColour (juce::Colours::white.withAlpha (0.16f));
        g.drawLine (a.getCentreX(), a.getY(), a.getCentreX(), a.getBottom(), 1.0f);
        g.drawLine (a.getX(), a.getCentreY(), a.getRight(), a.getCentreY(), 1.0f);
    }

    // border
    g.setColour (juce::Colours::black.withAlpha (0.65f));
    g.drawRoundedRectangle (a, rad, 1.6f);
    g.setColour (on ? amber.withAlpha (0.5f) : juce::Colours::white.withAlpha (0.10f));
    g.drawRoundedRectangle (a.reduced (0.6f), rad, 1.0f);

    // puck position - clamped by its own radius so the body never hangs outside
    // the well at 0% / 100% (the readout still reports the true value)
    const float pr = juce::jmax (7.0f, a.getWidth() * 0.042f);
    const float edge = pr * 1.12f;
    const float px = juce::jlimit (a.getX() + edge, a.getRight() - edge, a.getX() + dx * a.getWidth());
    const float py = juce::jlimit (a.getY() + edge, a.getBottom() - edge, a.getY() + (1.0f - dy) * a.getHeight());

    // crosshair (under the labels, so a corner-snapped puck's crosshair never
    // strikes through a caption)
    g.setColour (amber.withAlpha (on ? 0.30f : 0.16f));
    g.drawLine (a.getX() + 2.0f, py, a.getRight() - 2.0f, py, 1.0f);
    g.drawLine (px, a.getY() + 2.0f, px, a.getBottom() - 2.0f, 1.0f);

    // corner labels - centred along the outer edge of each quadrant, so a
    // corner-snapped puck (which sits in the pad's own corner) never covers them
    const float lf = juce::jlimit (9.0f, 14.0f, a.getWidth() * 0.032f);
    g.setFont (label (lf, 0.09f));
    g.setColour (onWell.withAlpha (0.72f));
    const float inset = a.getWidth() * 0.035f;
    const float lh = lf * 1.5f;
    auto cornerRect = [&] (bool rightSide, bool bottomSide) -> juce::Rectangle<float>
    {
        const float x = rightSide ? a.getCentreX() : a.getX();
        const float y = bottomSide ? a.getBottom() - lh - inset * 0.7f : a.getY() + inset * 0.7f;
        return { x, y, a.getWidth() * 0.5f, lh };
    };
    g.drawText ("GLITCH ONLY", cornerRect (false, false), juce::Justification::centred, false);
    g.drawText ("FX + GLITCH", cornerRect (true, false),  juce::Justification::centred, false);
    g.drawText ("DRY",         cornerRect (false, true),  juce::Justification::centred, false);
    g.drawText ("FX ONLY",     cornerRect (true, true),   juce::Justification::centred, false);

    // glow
    g.setColour (amber.withAlpha (on ? 0.22f : 0.10f));
    g.fillEllipse (px - pr * 2.6f, py - pr * 2.6f, pr * 5.2f, pr * 5.2f);
    g.setColour (amber.withAlpha (on ? 0.34f : 0.16f));
    g.fillEllipse (px - pr * 1.6f, py - pr * 1.6f, pr * 3.2f, pr * 3.2f);

    // puck body
    juce::ColourGradient puck (on ? amberHot : brassHi, px - pr * 0.4f, py - pr * 0.5f,
                               on ? amber.darker (0.35f) : brassMid, px + pr * 0.5f, py + pr * 0.6f, true);
    g.setGradientFill (puck);
    g.fillEllipse (px - pr, py - pr, pr * 2.0f, pr * 2.0f);
    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.drawEllipse (px - pr, py - pr, pr * 2.0f, pr * 2.0f, 1.3f);
    g.setColour (juce::Colours::white.withAlpha (0.55f));
    g.fillEllipse (px - pr * 0.42f, py - pr * 0.48f, pr * 0.5f, pr * 0.5f);

    // keyboard focus ring, drawn just outside the pad well
    if (hasKeyboardFocus (true))
    {
        g.setColour (amber.withAlpha (0.95f));
        g.drawRoundedRectangle (a.expanded (2.5f).constrainedWithin (getLocalBounds().toFloat().reduced (0.5f)), rad + 2.5f, 2.0f);
    }
}

// ---------------------------------------------------------------------------
// MfxMenuButton
// ---------------------------------------------------------------------------
MfxMenuButton::MfxMenuButton()
{
    setMouseClickGrabsKeyboardFocus (false);
    setWantsKeyboardFocus (true);    // Tab reaches it; Space / Return opens the menu
}

bool MfxMenuButton::keyPressed (const juce::KeyPress& k)
{
    const int c = k.getKeyCode();
    if (c != juce::KeyPress::spaceKey && c != juce::KeyPress::returnKey)
        return false;
    if (onClick == nullptr)
        return false;
    onClick();
    return true;
}

void MfxMenuButton::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat();
    if (r.getWidth() < 8.0f) return;

    const float rad = r.getHeight() * 0.27f;
    juce::Colour top = keyTop, bot = keyBot;
    if (pressed) { top = keyTop.darker (0.30f); bot = keyBot.darker (0.10f); }
    else if (hover) { top = top.brighter (0.10f); bot = bot.brighter (0.08f); }

    juce::ColourGradient grad (top, r.getX(), r.getY(), bot, r.getX(), r.getBottom(), false);
    g.setGradientFill (grad);
    g.fillRoundedRectangle (r, rad);

    g.setColour (juce::Colours::white.withAlpha (lightPlate ? 0.50f : 0.13f));
    g.drawLine (r.getX() + rad, r.getY() + 1.0f, r.getRight() - rad, r.getY() + 1.0f, 1.0f);
    g.setColour (juce::Colours::black.withAlpha (lightPlate ? 0.35f : 0.60f));
    g.drawRoundedRectangle (r, rad, 1.3f);

    const float cy = r.getCentreY();
    const float x0 = r.getCentreX() - r.getWidth() * 0.24f;
    const float x1 = r.getCentreX() + r.getWidth() * 0.24f;
    const float th = juce::jmax (1.6f, r.getHeight() * 0.075f);
    g.setColour (hover ? amber : ivory.withAlpha (0.85f));
    for (int i = -1; i <= 1; ++i)
    {
        const float y = cy + (float) i * r.getHeight() * 0.20f;
        g.fillRoundedRectangle (x0, y - th * 0.5f, x1 - x0, th, th * 0.5f);
    }

    if (hasKeyboardFocus (true))
    {
        g.setColour (amber.withAlpha (0.95f));
        g.drawRoundedRectangle (r.reduced (1.0f), rad, 2.0f);
    }
}


// ---------------------------------------------------------------------------
// Accessibility (G9): roles, titles and value interfaces for the custom widgets.
// Titles/descriptions come from the bound parameter label and tooltip, so a
// screen reader announces e.g. "MIX, slider, 50%" and can set the value.
// ---------------------------------------------------------------------------
std::unique_ptr<juce::AccessibilityHandler> MfxKnob::createAccessibilityHandler()
{
    setTitle (labelText);
    if (tipText.isNotEmpty())
        setDescription (tipText);
    return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::slider,
        juce::AccessibilityActions(),
        juce::AccessibilityHandler::Interfaces (std::make_unique<ParamAccessibilityValue> (b, [this] { return currentText(); })));
}

namespace
{
    // Toggle buttons announce their state in the accessible name ("GLITCH (on)"),
    // so a screen reader knows whether the button is latched without a hover.
    struct ToggleHandler final : public juce::AccessibilityHandler
    {
        ToggleHandler (MfxButton& b, juce::AccessibilityActions a)
            : juce::AccessibilityHandler (b, juce::AccessibilityRole::toggleButton, a), btn (b) {}
        juce::String getTitle() const override { return btn.getTitle() + (btn.getState() ? " (on)" : " (off)"); }
        MfxButton& btn;
    };
}

std::unique_ptr<juce::AccessibilityHandler> MfxButton::createAccessibilityHandler()
{
    setTitle (text);
    juce::AccessibilityActions actions;
    actions.addAction (juce::AccessibilityActionType::press, [this]
    {
        if (hasParam && ! momentary)
            b.setNormalised (isOn() ? 0.0f : 1.0f);
        else if (onClick != nullptr)
            onClick();
    });
    if (hasParam && ! momentary)
        return std::make_unique<ToggleHandler> (*this, actions);
    return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::button, actions);
}

namespace
{
    struct ChoiceAccessibilityValue final : public juce::AccessibilityValueInterface
    {
        explicit ChoiceAccessibilityValue (MfxChoice& c) : choice (c) {}
        bool isReadOnly() const override { return false; }
        double getCurrentValue() const override { return (double) choice.getSelectedIndex(); }
        juce::String getCurrentValueAsString() const override { return choice.getSelectedText(); }
        void setValue (double v) override { choice.setSelectedIndex ((int) juce::roundToInt (v)); }
        void setValueAsString (const juce::String& t) override { choice.setSelectedText (t); }
        AccessibleValueRange getRange() const override
        {
            return { { 0.0, (double) juce::jmax (0, choice.getNumItems() - 1) }, 1.0 };
        }
        MfxChoice& choice;
    };
}

std::unique_ptr<juce::AccessibilityHandler> MfxChoice::createAccessibilityHandler()
{
    if (getTitle().isEmpty() && b.paramId.isNotEmpty())
        setTitle (b.paramId);
    return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::comboBox,
        juce::AccessibilityActions(),
        juce::AccessibilityHandler::Interfaces (std::make_unique<ChoiceAccessibilityValue> (*this)));
}
bool MfxChoice::keyPressed (const juce::KeyPress& k)
{
    if (! b.valid() || items.isEmpty())
        return false;
    const int c = k.getKeyCode();
    const int cur = currentIndex();
    int next = cur;
    if (c == juce::KeyPress::leftKey || c == juce::KeyPress::downKey)        next = cur - 1;
    else if (c == juce::KeyPress::rightKey || c == juce::KeyPress::upKey)    next = cur + 1;
    else if (c == juce::KeyPress::homeKey)                                   next = 0;
    else if (c == juce::KeyPress::endKey)                                    next = items.size() - 1;
    else return false;
    next = juce::jlimit (0, juce::jmax (0, items.size() - 1), next);
    // Keyboard edits are user gestures just like mouse clicks and wheel moves.
    // Without this, Ctrl+Z skipped a selector change and reverted an earlier edit.
    if (next != cur)
    {
        userGesture (this);
        setIndex (next);
    }
    return true;
}

juce::String StepLeds::patternText() const
{
    return "0x" + juce::String::toHexString ((juce::int64) std::lround (b.value())).toUpperCase().paddedLeft ('0', 4);
}

std::unique_ptr<juce::AccessibilityHandler> StepLeds::createAccessibilityHandler()
{
    // Six of these are FX-slot gate strips (mask1..maskN), one is the glitch
    // trigger pattern (g_mask): name them by the parameter they are bound to.
    const bool slotGate = b.paramId.startsWith ("mask");
    setTitle (slotGate ? "Slot gate pattern" : "Trigger pattern");
    setDescription (slotGate ? "16-step gate pattern for this FX slot; filled steps open the gate. Arrow keys move a cursor, Space or Return toggles the step under it"
                             : "16-step glitch trigger pattern; filled steps fire the glitch engine. Arrow keys move a cursor, Space or Return toggles the step under it");
    return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::group,
        juce::AccessibilityActions(),
        juce::AccessibilityHandler::Interfaces (std::make_unique<ReadOnlyTextValue> ([this] { return patternText(); })));
}

std::unique_ptr<juce::AccessibilityHandler> SequencerView::createAccessibilityHandler()
{
    setTitle ("FX sequencer");
    setDescription ("6-lane gate sequencer: drag to draw, drag the ends to stretch, the middle to move, click to delete");
    return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::group);
}

std::unique_ptr<juce::AccessibilityHandler> LevelMeter::createAccessibilityHandler()
{
    setTitle (output ? "Output level" : "Input level");
    return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::progressBar,
        juce::AccessibilityActions(),
        juce::AccessibilityHandler::Interfaces (std::make_unique<ReadOnlyTextValue> ([this]
        {
            return juce::String (juce::Decibels::gainToDecibels (juce::jmax (levelL, levelR), -60.0f), 1) + " dB";
        })));
}

std::unique_ptr<juce::AccessibilityHandler> StatusDisplay::createAccessibilityHandler()
{
    setTitle ("Status display");
    setDescription ("Free tempo, transport position and glitch state; click to type the BPM");
    return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::staticText,
        juce::AccessibilityActions(),
        juce::AccessibilityHandler::Interfaces (std::make_unique<ReadOnlyTextValue> ([this] { return computeLine(); })));
}

std::unique_ptr<juce::AccessibilityHandler> XyPad::createAccessibilityHandler()
{
    setTitle ("XY blend pad");
    setDescription ("Drag to set FX wet level (horizontal) and glitch amount (vertical)");
    return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::group);
}

std::unique_ptr<juce::AccessibilityHandler> MfxMenuButton::createAccessibilityHandler()
{
    setTitle ("Menu");
    setDescription ("Themes, UI scale, presets, undo / redo, motion, about");
    juce::AccessibilityActions actions;
    actions.addAction (juce::AccessibilityActionType::press, [this] { if (onClick != nullptr) onClick(); });
    return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::button, actions);
}

} // namespace mfx::ui
