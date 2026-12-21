#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "../dsp/Params.h"

namespace mfx::theme
{

// ---------------------------------------------------------------------------
// Live palette. setTheme() rewrites these; every paint routine reads them at
// paint time, so a theme switch is a repaint.
//
//   THEME 0  Teal Anodise  - teal anodised faceplate, brass hardware, amber VFD
//   THEME 1  Bone & Walnut - cream enamel, walnut inlays, bakelite knobs, green-lit wells
//   THEME 2  Onyx & Steel  - graphite anodise, brushed steel hardware, ice VFD
// ---------------------------------------------------------------------------
inline juce::Colour plateTop, plateMid, plateBot, plateEdge;
inline juce::Colour well, wellMid, wellLine;
inline juce::Colour cardTop, cardBot;
inline juce::Colour ivory, ivoryDim, ivoryFaint, ink;
inline juce::Colour onWell, onWellDim, onWellFaint;   // text drawn on dark wells (all themes)
inline juce::Colour brassHi, brass, brassMid, brassLo;
inline juce::Colour amber, amberHot, amberDim;
inline juce::Colour jade;
inline juce::Colour green, red;
inline juce::Colour keyTop, keyBot;
inline juce::Colour knobPointer, glyph;
inline juce::Colour trimHi, trimLo;
inline juce::Colour slotColours[6];
inline float textureStrength = 0.85f;
inline bool  lightPlate = false;
inline int   knobStyle = 0;

void setTheme (int index);
int  getTheme() noexcept;
int  numThemes() noexcept;
juce::String themeName (int i);
juce::String themeShortName (int i);
juce::String themeTag (int i);

inline juce::Colour slotColour (int idx) noexcept
{
    return slotColours[juce::jlimit (0, 5, idx)];
}

// JUCE's String(const char*) assumes Latin-1: wrap UTF-8 literals with this.
inline juce::String utf8 (const char* s) { return juce::String::fromUTF8 (s); }

// Fonts (embedded OFL faces)
juce::Typeface::Ptr typeBarlowMed();
juce::Typeface::Ptr typeBarlowSemi();
juce::Typeface::Ptr typeBarlowBold();
juce::Typeface::Ptr typeMonoMed();
juce::Typeface::Ptr typeMonoSemi();

juce::Font label (float height, float kerning = 0.06f);       // Barlow SemiBold
juce::Font labelMed (float height, float kerning = 0.05f);    // Barlow Medium
juce::Font labelBold (float height, float kerning = 0.06f);   // Barlow Bold
juce::Font mono (float height);                               // IBM Plex Mono Medium
juce::Font monoSemi (float height);                           // IBM Plex Mono SemiBold

// Text with a soft glow underneath (VFD / LED look).
void drawGlowText (juce::Graphics& g, const juce::String& text, const juce::Rectangle<float>& area,
                   const juce::Font& font, juce::Colour colour, juce::Justification just = juce::Justification::centred);

// Panel / card primitives
void drawCard (juce::Graphics& g, juce::Rectangle<float> r, float radius = 10.0f, bool raised = true);
void drawWell (juce::Graphics& g, juce::Rectangle<float> r, float radius = 6.0f);
void drawBevelLine (juce::Graphics& g, float x1, float y1, float x2, float y2);
void drawScrew (juce::Graphics& g, juce::Point<float> c, float r);
void drawLed (juce::Graphics& g, juce::Point<float> c, float r, juce::Colour col, bool lit, float glow = 1.0f);

// WCAG contrast helpers + a palette audit (G9). auditContrast() returns an
// empty string when every text pair in all three themes reaches its target
// ratio; SnapMain runs it so a theme tweak cannot silently break legibility.
inline float relativeLuminance (juce::Colour c)
{
    const auto lin = [] (float v) { return v <= 0.04045f ? v / 12.92f : std::pow ((v + 0.055f) / 1.055f, 2.4f); };
    return 0.2126f * lin (c.getRed() / 255.0f) + 0.7152f * lin (c.getGreen() / 255.0f) + 0.0722f * lin (c.getBlue() / 255.0f);
}

inline float contrastRatio (juce::Colour a, juce::Colour b)
{
    const float la = relativeLuminance (a), lb = relativeLuminance (b);
    return (juce::jmax (la, lb) + 0.05f) / (juce::jmin (la, lb) + 0.05f);
}

juce::String auditContrast();          // "" = pass

// Brushed metal tile (cached, generated once)
juce::Image& brushedTexture();
juce::Image& vignetteTile();

} // namespace mfx::theme
