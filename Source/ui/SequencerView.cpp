#include "Widgets.h"
#include <cmath>
#include <cstring>

namespace mfx::ui
{

using namespace mfx::theme;

SequencerView::SequencerView (ModFxAudioProcessor& p) : proc (p)
{
    loadFromParams();
    vblank = juce::VBlankAttachment (this, [this] (double t) { onVblank (t); });
}

SequencerView::~SequencerView() = default;

int SequencerView::stepsTotal() const
{
    const int idx = juce::jlimit (0, 4, (int) std::lround (proc.raw (ids::seq_bars)));
    return seqBars16ths[idx];
}

juce::Rectangle<float> SequencerView::gridArea() const
{
    const float s = (float) getHeight() / 188.0f;
    const float labelW = 124.0f * s;
    const float rulerH = 18.0f * s;
    return { labelW, rulerH, (float) getWidth() - labelW - 2.0f, (float) getHeight() - rulerH };
}

float SequencerView::cellW() const
{
    return gridArea().getWidth() / (float) stepsTotal();
}

juce::Rectangle<float> SequencerView::laneArea (int lane) const
{
    const float s = (float) getHeight() / 188.0f;
    const float rulerH = 18.0f * s;
    const float laneH = ((float) getHeight() - rulerH) / (float) kNumSlots;
    return { 0.0f, rulerH + lane * laneH, (float) getWidth(), laneH };
}

int SequencerView::laneAt (juce::Point<float> p) const
{
    const float s = (float) getHeight() / 188.0f;
    const float rulerH = 18.0f * s;
    if (p.y < rulerH) return -1;
    const int lane = (int) ((p.y - rulerH) / (((float) getHeight() - rulerH) / (float) kNumSlots));
    return juce::jlimit (0, kNumSlots - 1, lane);
}

int SequencerView::cellAt (juce::Point<float> p) const
{
    const auto ga = gridArea();
    if (p.x < ga.getX()) return -1;
    const int c = (int) std::floor ((p.x - ga.getX()) / juce::jmax (1.0f, cellW()));
    return juce::jlimit (0, stepsTotal() - 1, c);
}

bool SequencerView::loadFromParams()
{
    // Rebuild each lane in a scratch buffer and only touch `working` when it
    // differs, so onVblank can poll cheaply: presets, ROLL STEPS and undo/redo
    // change the mask parameters behind this view's back.
    const int steps = stepsTotal();
    bool changed = false;
    for (int s = 0; s < kNumSlots; ++s)
    {
        uint8_t fresh[64] {};
        for (int i = 0; i < steps; ++i)
        {
            const int bar = i / 16, bit = i % 16;
            const int m = (int) std::lround (proc.raw (ids::mask (s + 1, bar).toRawUTF8()));
            if (((m >> bit) & 1) != 0)
                fresh[i] = 1;
        }
        if (std::memcmp (working[s], fresh, sizeof (fresh)) != 0)
        {
            std::memcpy (working[s], fresh, sizeof (fresh));
            changed = true;
        }
    }
    return changed;
}

void SequencerView::commitToParams()
{
    const int steps = stepsTotal();
    for (int s = 0; s < kNumSlots; ++s)
    {
        for (int bar = 0; bar < kMaxBars; ++bar)
        {
            auto* p = proc.state().getParameter (ids::mask (s + 1, bar));
            if (p == nullptr)
                continue;
            const int cur = (int) std::lround (p->convertFrom0to1 (p->getValue()));
            // Only bits inside the current loop length are edited; the rest of the
            // stored mask (bars beyond LOOP BARS, tail of a short bar) is kept, so
            // editing at 1 bar no longer wipes the sequence you built at 4 bars.
            int nm = cur;
            for (int bit = 0; bit < 16; ++bit)
            {
                const int i = bar * 16 + bit;
                if (i >= steps)
                    break;
                if (working[s][i] != 0) nm |= (1 << bit);
                else                    nm &= ~(1 << bit);
            }
            if (cur != nm)
                p->setValueNotifyingHost (p->convertTo0to1 ((float) nm));
        }
    }
}

void SequencerView::onVblank (double)
{
    if (! isShowing())
        return;

    if (dragMode == 0 && loadFromParams())
        repaint();

    const double pos = proc.uiPos16.load();
    const bool playing = proc.uiPlaying.load();

    if (dragMode == 0 && std::abs (pos - lastPos) > 0.008)
    {
        lastPos = pos;
        repaint();
    }
    if (dragMode != 0 && std::abs (pos - lastPos) > 0.02)
    {
        lastPos = pos;
        repaint();
    }
    juce::ignoreUnused (playing);
}

void SequencerView::paint (juce::Graphics& g)
{
    const float w = (float) getWidth(), h = (float) getHeight();
    if (w < 40.0f || h < 30.0f)
        return;

    const float s = h / 188.0f;
    const auto r = juce::Rectangle<float> (0.0f, 0.0f, w, h);
    const int steps = stepsTotal();
    const float labelW = 124.0f * s;
    const float rulerH = 18.0f * s;
    const float x0 = labelW;
    const float gw = w - labelW - 2.0f;
    const float laneH = (h - rulerH) / (float) kNumSlots;
    const float cw = gw / (float) steps;

    // ---- well + grid ----
    drawWell (g, r, 6.0f * s);

    // lane stripes
    for (int lane = 0; lane < kNumSlots; ++lane)
    {
        const float y = rulerH + lane * laneH;
        if ((lane & 1) == 0)
        {
            g.setColour (juce::Colours::white.withAlpha (0.018f));
            g.fillRect (x0, y, gw - 2.0f, laneH - 1.0f);
        }
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.drawLine (4.0f, y + laneH - 0.5f, w - 6.0f, y + laneH - 0.5f, 1.0f);
    }

    // vertical step lines
    for (int i = 0; i <= steps; ++i)
    {
        const float x = x0 + i * cw;
        const bool barLine = (i % 16) == 0;
        const bool beatLine = (i % 4) == 0;
        if (barLine) g.setColour (juce::Colours::white.withAlpha (0.16f));
        else if (beatLine) g.setColour (juce::Colours::white.withAlpha (0.08f));
        else g.setColour (juce::Colours::white.withAlpha (0.035f));
        g.drawLine (x, i % 4 == 0 ? rulerH - 2.0f * s : rulerH + 1.0f, x, h - 4.0f, 1.0f);
    }

    // ruler labels
    g.setFont (label (juce::jlimit (8.0f, 12.0f, 10.5f * s), 0.12f));
    for (int i = 0; i < steps; i += (steps >= 32 ? 16 : 4))
    {
        const float x = x0 + i * cw;
        g.setColour (onWellDim.withAlpha (0.85f));
        const juce::String t = (steps >= 32) ? ("BAR " + juce::String (i / 16 + 1))
                                             : ("STEP " + juce::String (i + 1));
        g.drawText (t, juce::Rectangle<float> (x + 4.0f * s, 1.0f, 80.0f * s, rulerH - 2.0f),
                    juce::Justification::centredLeft, false);
    }

    // ---- lanes: labels + blocks ----
    for (int lane = 0; lane < kNumSlots; ++lane)
    {
        const float ly = rulerH + lane * laneH;
        const juce::Colour col = slotColour (lane);
        const int type = juce::jlimit (0, kNumFxTypes - 1, (int) std::lround (proc.raw (ids::type (lane + 1).toRawUTF8())));
        const bool off = (type == 0);

        // label
        drawLed (g, { 16.0f * s, ly + laneH * 0.5f }, juce::jmax (2.2f, 3.4f * s), col, working[lane][0] != 0 || ! off, 0.8f);

        g.setFont (labelBold (juce::jlimit (9.0f, 14.0f, 11.5f * s), 0.08f));
        g.setColour (onWell.withAlpha (0.92f));
        g.drawText ("FX " + juce::String (lane + 1), juce::Rectangle<float> (26.0f * s, ly, 44.0f * s, laneH),
                    juce::Justification::centredLeft, false);

        g.setFont (labelMed (juce::jlimit (8.5f, 13.0f, 11.0f * s), 0.05f));
        g.setColour (off ? onWellFaint : col.withAlpha (0.95f));
        g.drawText (juce::String (fxMeta (type).name).toUpperCase(), juce::Rectangle<float> (68.0f * s, ly, 58.0f * s, laneH),
                    juce::Justification::centredLeft, false);

        // runs of active steps -> blocks
        int i = 0;
        while (i < steps)
        {
            if (working[lane][i] == 0) { ++i; continue; }
            int j = i;
            while (j + 1 < steps && working[lane][j + 1] != 0) ++j;

            const float bx = x0 + i * cw + 1.0f;
            const float bw = (j - i + 1) * cw - 2.0f;
            const juce::Rectangle<float> br (bx, ly + 3.0f * s, juce::jmax (2.0f, bw), laneH - 6.0f * s);
            const float rad = juce::jmin (4.0f * s, br.getHeight() * 0.28f);

            // glow
            g.setColour (col.withAlpha (0.16f));
            g.fillRoundedRectangle (br.expanded (2.0f * s, 1.5f * s), rad + 1.5f * s);

            juce::ColourGradient grad (col.brighter (0.28f), br.getX(), br.getY(),
                                       col.darker (0.28f), br.getX(), br.getBottom(), false);
            g.setGradientFill (grad);
            g.fillRoundedRectangle (br, rad);

            g.setColour (juce::Colours::white.withAlpha (0.30f));
            g.fillRoundedRectangle (br.getX() + 2.0f, br.getY() + 1.5f * s, br.getWidth() - 4.0f, juce::jmax (1.0f, 1.4f * s), rad * 0.5f);

            if (br.getWidth() > 22.0f * s)
            {
                g.setColour (ink.withAlpha (0.85f));
                g.setFont (monoSemi (juce::jlimit (8.5f, 13.0f, 10.0f * s)));
                g.drawText (juce::String (j - i + 1), br, juce::Justification::centred, false);
            }
            i = j + 1;
        }
    }

    // ---- hover feedback ----
    if (hoverLane >= 0 && hoverCell >= 0 && dragMode == 0)
    {
        const float hx = x0 + hoverCell * cw;
        const float hy = rulerH + hoverLane * laneH;
        g.setColour (juce::Colours::white.withAlpha (0.07f));
        g.fillRect (hx + 1.0f, hy + 2.0f, cw - 2.0f, laneH - 4.0f);
    }

    // ---- playhead ----
    {
        double pos = proc.uiPos16.load();
        double rel = std::fmod (pos, (double) steps);
        if (rel < 0.0) rel += (double) steps;
        const float px = x0 + (float) (rel / (double) steps) * gw;

        g.setColour (amberHot.withAlpha (0.20f));
        g.fillRect (px - 1.5f, rulerH - 1.0f, 3.0f, h - rulerH - 1.0f);
        g.setColour (amberHot);
        g.fillRect (px - 0.6f, rulerH - 1.0f, 1.2f, h - rulerH - 1.0f);

        juce::Path tri;
        tri.addTriangle (px - 4.0f, rulerH - 5.0f, px + 4.0f, rulerH - 5.0f, px, rulerH + 1.0f);
        g.setColour (amberHot);
        g.fillPath (tri);
    }
}

void SequencerView::mouseMove (const juce::MouseEvent& e)
{
    const int lane = laneAt (e.position);
    const int cell = cellAt (e.position);
    if (lane != hoverLane || cell != hoverCell || std::abs (e.position.x - hoverX) > 0.5f)
    {
        hoverLane = lane;
        hoverCell = cell;
        hoverX = e.position.x;
        repaint();
    }
}

void SequencerView::mouseExit (const juce::MouseEvent&)
{
    hoverLane = hoverCell = -1;
    repaint();
}

void SequencerView::mouseDown (const juce::MouseEvent& e)
{
    const int lane = laneAt (e.position);
    const int cell = cellAt (e.position);
    if (lane < 0 || cell < 0)
        return;

    userGesture (this);
    loadFromParams();

    const int steps = stepsTotal();
    const auto ga = gridArea();
    const float cw = cellW();
    const float x0 = ga.getX();

    if (working[lane][cell] == 0)
    {
        // draw new block
        dragMode = 1;
        dragLane = lane;
        dragStartCell = dragCurCell = cell;
        dragLen = 0;
        working[lane][cell] = 1;
    }
    else
    {
        int a = cell, b = cell;
        while (a > 0 && working[lane][a - 1] != 0) --a;
        while (b + 1 < steps && working[lane][b + 1] != 0) ++b;

        const float leftX = x0 + a * cw;
        const float rightX = x0 + (b + 1) * cw;
        const float edge = juce::jmin (9.0f, cw * 0.36f);

        dragLane = lane;
        dragStartCell = a;
        dragCurCell = b;
        dragLen = b - a + 1;
        dragMoved = false;
        dragOffset = cell - a;

        if (e.position.x <= leftX + edge && cw > 6.0f)
            dragMode = 3; // resize left
        else if (e.position.x >= rightX - edge && cw > 6.0f)
            dragMode = 2; // resize right
        else
            dragMode = 4; // move (or click = delete)
    }

    // Backup of the lane before this gesture: every edit below rebuilds the lane
    // from this copy so the other blocks in the lane survive.
    std::memcpy (moveOrig, working[lane], sizeof (moveOrig));
    dragOrigStart = dragMode == 1 ? -1 : dragStartCell;
    dragOrigLen = dragMode == 1 ? 0 : dragLen;

    repaint();
}

void SequencerView::mouseDrag (const juce::MouseEvent& e)
{
    if (dragMode == 0)
        return;

    const int steps = stepsTotal();
    const int cell = juce::jlimit (0, steps - 1, cellAt (e.position));
    if (e.getDistanceFromDragStart() > 3)
        dragMoved = true;

    switch (dragMode)
    {
        case 1: // draw: add cells over the backed-up lane (other blocks stay)
        {
            const int a = juce::jmin (dragStartCell, cell);
            const int b = juce::jmax (dragStartCell, cell);
            std::memcpy (working[dragLane], moveOrig, sizeof (moveOrig));
            for (int k = a; k <= b; ++k) working[dragLane][k] = 1;
            dragCurCell = b;
            break;
        }
        case 2: // resize right: clear the original span, then draw the new one
        {
            const int b = juce::jlimit (dragStartCell, steps - 1, cell);
            std::memcpy (working[dragLane], moveOrig, sizeof (moveOrig));
            for (int k = dragStartCell; k < dragStartCell + dragOrigLen && k < steps; ++k) working[dragLane][k] = 0;
            for (int k = dragStartCell; k <= b; ++k) working[dragLane][k] = 1;
            dragCurCell = b;
            dragLen = b - dragStartCell + 1;
            break;
        }
        case 3: // resize left: right edge fixed at the original end
        {
            const int fixedEnd = dragOrigStart + dragOrigLen - 1;
            const int a = juce::jlimit (0, fixedEnd, cell);
            std::memcpy (working[dragLane], moveOrig, sizeof (moveOrig));
            for (int k = dragOrigStart; k <= fixedEnd && k < steps; ++k) working[dragLane][k] = 0;
            for (int k = a; k <= fixedEnd; ++k) working[dragLane][k] = 1;
            dragCurCell = a;
            break;
        }
        case 4: // move: remove the original span, place it at the new start
        {
            const int newStart = juce::jlimit (0, steps - dragOrigLen, cell - dragOffset);
            if (newStart != dragStartCell)
            {
                std::memcpy (working[dragLane], moveOrig, sizeof (moveOrig));
                for (int k = dragOrigStart; k < dragOrigStart + dragOrigLen && k < steps; ++k) working[dragLane][k] = 0;
                for (int k = 0; k < dragOrigLen; ++k)
                    working[dragLane][newStart + k] = 1;
                dragStartCell = newStart;
            }
            break;
        }
        default: break;
    }

    repaint();
}

void SequencerView::mouseUp (const juce::MouseEvent&)
{
    if (dragMode == 0)
        return;

    if (dragMode == 4 && ! dragMoved)
    {
        // click on a block = delete that block only (the lane's other blocks stay)
        std::memcpy (working[dragLane], moveOrig, sizeof (moveOrig));
        for (int k = dragOrigStart; k < dragOrigStart + dragOrigLen && k < stepsTotal(); ++k)
            working[dragLane][k] = 0;
    }

    commitToParams();
    dragMode = 0;
    dragLane = -1;
    dragMoved = false;
    repaint();
}

} // namespace mfx::ui
