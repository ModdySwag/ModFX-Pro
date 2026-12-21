#include "Theme.h"
#include "BinaryData.h"
#include <cmath>

namespace mfx::theme
{

// ---------------------------------------------------------------------------
// Theme definitions
// ---------------------------------------------------------------------------
namespace
{
    struct Spec
    {
        const char* name;
        const char* shortName;
        const char* tagline;
        juce::uint32 plateTop, plateMid, plateBot, plateEdge;
        juce::uint32 well, wellMid, wellLine;
        juce::uint32 cardTop, cardBot;
        juce::uint32 ivory, ivoryDim, ivoryFaint, ink;
        juce::uint32 onWell, onWellDim, onWellFaint;
        juce::uint32 brassHi, brass, brassMid, brassLo;
        juce::uint32 amber, amberHot, amberDim;
        juce::uint32 jade, green, red;
        juce::uint32 keyTop, keyBot;
        juce::uint32 knobPointer, glyph;
        juce::uint32 trimHi, trimLo;
        juce::uint32 slots[6];
        float texture;
        bool light;
        int knobStyle;
    };

    const Spec specs[3] = {
        // 0 — TEAL ANODISE
        {
            "Teal Anodise", "TEAL", "Teal anodised faceplate, brass hardware, amber VFD",
            0xff15393c, 0xff103034, 0xff0b2225, 0xff061416,
            0xff05100f, 0xff0a1d1e, 0xff20413f,
            0xff102f31, 0xff0a2023,
            0xffece4d2, 0xff93aaa4, 0xff809a94, 0xff04100e,
            0xffece4d2, 0xffb3c6c0, 0xff7a938d,
            0xfff7e6b0, 0xffcba352, 0xff94742f, 0xff42320f,
            0xffffb454, 0xffffd28a, 0xff6b4620,
            0xff3fb9a4, 0xff66d98a, 0xffff5f4d,
            0xff1b4345, 0xff0a2022,
            0xffece4d2, 0xff04100e,
            0xff2f6f6b, 0xff17403f,
            { 0xffffb454, 0xff5fe0b4, 0xffe88b5a, 0xff7cc6e8, 0xffd8c35a, 0xffe57c9c },
            0.85f, false, 0
        },
        // 1 — BONE & WALNUT
        {
            "Bone & Walnut", "BONE", "Cream enamel faceplate, walnut inlays, bakelite knobs",
            0xffefe8d6, 0xffe6dcc4, 0xffd6c9ac, 0xff8c7a5c,
            0xff221a14, 0xff33271d, 0xff4a3a2c,
            0xfff6efdf, 0xffe5dbbe,
            0xff2a2018, 0xff59462f, 0xff6f5c44, 0xff17110c,
            0xfff1e6cf, 0xffc9b593, 0xff99876d,
            0xff6e6459, 0xff3a332d, 0xff1f1a17, 0xff0b0908,
            0xffb0651a, 0xffffd27a, 0xff7c4a14,
            0xff1f7f6b, 0xff2f9e57, 0xffc8392b,
            0xfffcf6e8, 0xffd9ccae,
            0xfff3e8cf, 0xfff3e8cf,
            0xff8a5a33, 0xff4a2a14,
            { 0xffd07a1f, 0xff1f9a7c, 0xffc55a2a, 0xff3576a8, 0xffa8871a, 0xffb34f6e },
            0.40f, true, 1
        },
        // 2 — ONYX & STEEL
        {
            "Onyx & Steel", "ONYX", "Graphite anodise, brushed steel hardware, ice VFD",
            0xff2a2f35, 0xff1e2228, 0xff12151a, 0xff090b0d,
            0xff05070a, 0xff0d1014, 0xff2c353c,
            0xff1f242a, 0xff13171c,
            0xffeef2f5, 0xff9ca9b2, 0xff7f8e99, 0xff07090b,
            0xffeef2f5, 0xff9ca9b2, 0xff6b7c88,
            0xffffffff, 0xffb9c4cb, 0xff6d7a82, 0xff222930,
            0xff4fd2ff, 0xffc9f2ff, 0xff1f5b70,
            0xffffb454, 0xff5fe08a, 0xffff5a4a,
            0xff2f363d, 0xff15191e,
            0xffeef3f6, 0xff0a1014,
            0xff4a565f, 0xff202830,
            { 0xff4fd2ff, 0xffffb454, 0xffe8eef2, 0xffff7a5c, 0xffa78bfa, 0xff5fe0a8 },
            0.90f, false, 2
        }
    };

    int currentIndex = 0;
}

void setTheme (int index)
{
    currentIndex = juce::jlimit (0, 2, index);
    const auto& s = specs[currentIndex];

    plateTop = juce::Colour (s.plateTop);   plateMid = juce::Colour (s.plateMid);
    plateBot = juce::Colour (s.plateBot);   plateEdge = juce::Colour (s.plateEdge);
    well = juce::Colour (s.well);           wellMid = juce::Colour (s.wellMid);
    wellLine = juce::Colour (s.wellLine);
    cardTop = juce::Colour (s.cardTop);     cardBot = juce::Colour (s.cardBot);
    ivory = juce::Colour (s.ivory);         ivoryDim = juce::Colour (s.ivoryDim);
    ivoryFaint = juce::Colour (s.ivoryFaint); ink = juce::Colour (s.ink);
    onWell = juce::Colour (s.onWell); onWellDim = juce::Colour (s.onWellDim); onWellFaint = juce::Colour (s.onWellFaint);
    brassHi = juce::Colour (s.brassHi);     brass = juce::Colour (s.brass);
    brassMid = juce::Colour (s.brassMid);   brassLo = juce::Colour (s.brassLo);
    amber = juce::Colour (s.amber);         amberHot = juce::Colour (s.amberHot);
    amberDim = juce::Colour (s.amberDim);
    jade = juce::Colour (s.jade);           green = juce::Colour (s.green);
    red = juce::Colour (s.red);
    keyTop = juce::Colour (s.keyTop);       keyBot = juce::Colour (s.keyBot);
    knobPointer = juce::Colour (s.knobPointer); glyph = juce::Colour (s.glyph);
    trimHi = juce::Colour (s.trimHi);       trimLo = juce::Colour (s.trimLo);
    for (int i = 0; i < 6; ++i) slotColours[i] = juce::Colour (s.slots[i]);
    textureStrength = s.texture;
    lightPlate = s.light;
    knobStyle = s.knobStyle;
}

int getTheme() noexcept   { return currentIndex; }
int numThemes() noexcept  { return 3; }

juce::String themeName (int i)      { return specs[juce::jlimit (0, 2, i)].name; }
juce::String themeShortName (int i) { return specs[juce::jlimit (0, 2, i)].shortName; }
juce::String themeTag (int i)       { return specs[juce::jlimit (0, 2, i)].tagline; }

namespace { struct ThemeBootstrap { ThemeBootstrap() { setTheme (0); } } themeBootstrapInstance; }

// ---------------------------------------------------------------------------
// Fonts
// ---------------------------------------------------------------------------
static juce::Typeface::Ptr makeFace (const void* data, int size)
{
    return juce::Typeface::createSystemTypefaceFor (data, (size_t) size);
}

juce::Typeface::Ptr typeBarlowMed()  { static auto t = makeFace (MFXAssets::BarlowCondensedMedium_ttf, MFXAssets::BarlowCondensedMedium_ttfSize); return t; }
juce::Typeface::Ptr typeBarlowSemi() { static auto t = makeFace (MFXAssets::BarlowCondensedSemiBold_ttf, MFXAssets::BarlowCondensedSemiBold_ttfSize); return t; }
juce::Typeface::Ptr typeBarlowBold() { static auto t = makeFace (MFXAssets::BarlowCondensedBold_ttf, MFXAssets::BarlowCondensedBold_ttfSize); return t; }
juce::Typeface::Ptr typeMonoMed()    { static auto t = makeFace (MFXAssets::IBMPlexMonoMedium_ttf, MFXAssets::IBMPlexMonoMedium_ttfSize); return t; }
juce::Typeface::Ptr typeMonoSemi()   { static auto t = makeFace (MFXAssets::IBMPlexMonoSemiBold_ttf, MFXAssets::IBMPlexMonoSemiBold_ttfSize); return t; }

static juce::Font makeFont (juce::Typeface::Ptr tp, float h, float kern)
{
    return juce::Font (juce::FontOptions().withTypeface (tp).withHeight (juce::jmax (1.0f, h)))
        .withExtraKerningFactor (kern);
}

juce::Font label (float h, float k)      { return makeFont (typeBarlowSemi(), h, k); }
juce::Font labelMed (float h, float k)   { return makeFont (typeBarlowMed(), h, k); }
juce::Font labelBold (float h, float k)  { return makeFont (typeBarlowBold(), h, k); }
juce::Font mono (float h)                { return makeFont (typeMonoMed(), h, 0.0f); }
juce::Font monoSemi (float h)            { return makeFont (typeMonoSemi(), h, 0.0f); }

// ---------------------------------------------------------------------------
// Primitives
// ---------------------------------------------------------------------------
void drawGlowText (juce::Graphics& g, const juce::String& text, const juce::Rectangle<float>& area,
                   const juce::Font& font, juce::Colour colour, juce::Justification just)
{
    const float h = font.getHeight();
    g.setFont (font);
    g.setColour (colour.withAlpha (0.16f));
    g.drawText (text, area.translated (0.0f, -0.7f), just, false);
    g.drawText (text, area.translated (0.0f, 0.7f), just, false);
    g.drawText (text, area.translated (-0.7f, 0.0f), just, false);
    g.drawText (text, area.translated (0.7f, 0.0f), just, false);
    g.setColour (colour);
    g.drawText (text, area, just, false);
    g.setColour (colour.interpolatedWith (juce::Colours::white, 0.45f));
    g.drawText (text, area.translated (0.0f, -0.5f * (h / 14.0f)), just, false);
}

void drawCard (juce::Graphics& g, juce::Rectangle<float> r, float radius, bool raised)
{
    if (raised)
    {
        g.setColour (juce::Colours::black.withAlpha (lightPlate ? 0.16f : 0.30f));
        g.fillRoundedRectangle (r.translated (0.0f, 2.0f).expanded (1.0f), radius + 1.0f);
    }

    juce::ColourGradient grad (raised ? cardTop : wellMid, r.getX(), r.getY(),
                               raised ? cardBot : well, r.getX(), r.getBottom(), false);
    g.setGradientFill (grad);
    g.fillRoundedRectangle (r, radius);

    g.setColour (juce::Colours::white.withAlpha (raised ? (lightPlate ? 0.45f : 0.10f) : 0.06f));
    g.drawLine (r.getX() + radius, r.getY() + 0.5f, r.getRight() - radius, r.getY() + 0.5f, 1.0f);
    g.setColour (juce::Colours::black.withAlpha (lightPlate ? 0.28f : 0.55f));
    g.drawRoundedRectangle (r.reduced (0.5f), radius, 1.2f);
}

void drawWell (juce::Graphics& g, juce::Rectangle<float> r, float radius)
{
    juce::ColourGradient grad (well, r.getX(), r.getY(), wellMid, r.getX(), r.getBottom(), false);
    g.setGradientFill (grad);
    g.fillRoundedRectangle (r, radius);

    g.setColour (juce::Colours::black.withAlpha (0.65f));
    g.drawRoundedRectangle (r.reduced (0.5f), radius, 1.4f);
    g.setColour (juce::Colours::white.withAlpha (0.05f));
    g.drawLine (r.getX() + radius, r.getBottom() - 0.5f, r.getRight() - radius, r.getBottom() - 0.5f, 1.0f);
}

void drawBevelLine (juce::Graphics& g, float x1, float y1, float x2, float y2)
{
    g.setColour (juce::Colours::black.withAlpha (lightPlate ? 0.35f : 0.55f));
    g.drawLine (x1, y1, x2, y2, 1.0f);
    g.setColour (juce::Colours::white.withAlpha (lightPlate ? 0.55f : 0.07f));
    g.drawLine (x1, y1 + 1.0f, x2, y2 + 1.0f, 1.0f);
}

void drawScrew (juce::Graphics& g, juce::Point<float> c, float r)
{
    g.setColour (juce::Colours::black.withAlpha (0.45f));
    g.fillEllipse (juce::Rectangle<float> (c.x - r - 1.0f, c.y - r - 1.0f, 2.0f * r + 2.0f, 2.0f * r + 2.0f));

    juce::ColourGradient grad (juce::Colour (0xff9aa3a6), c.x - r * 0.4f, c.y - r * 0.5f,
                               juce::Colour (0xff2b3336), c.x + r * 0.6f, c.y + r * 0.7f, true);
    g.setGradientFill (grad);
    g.fillEllipse (juce::Rectangle<float> (c.x - r, c.y - r, 2.0f * r, 2.0f * r));

    g.setColour (juce::Colours::black.withAlpha (0.55f));
    g.drawEllipse (juce::Rectangle<float> (c.x - r, c.y - r, 2.0f * r, 2.0f * r), 1.0f);

    const float a = 0.6f;
    g.setColour (juce::Colours::black.withAlpha (0.75f));
    g.drawLine (c.x - std::cos (a) * r * 0.72f, c.y - std::sin (a) * r * 0.72f,
                c.x + std::cos (a) * r * 0.72f, c.y + std::sin (a) * r * 0.72f, juce::jmax (1.0f, r * 0.22f));
}

void drawLed (juce::Graphics& g, juce::Point<float> c, float r, juce::Colour col, bool lit, float glow)
{
    if (lit)
    {
        g.setColour (col.withAlpha (0.16f * glow));
        g.fillEllipse (c.x - r * 3.0f, c.y - r * 3.0f, r * 6.0f, r * 6.0f);
        g.setColour (col.withAlpha (0.30f * glow));
        g.fillEllipse (c.x - r * 1.9f, c.y - r * 1.9f, r * 3.8f, r * 3.8f);
    }

    g.setColour (juce::Colour (0xff020908));
    g.fillEllipse (c.x - r * 1.15f, c.y - r * 1.15f, r * 2.3f, r * 2.3f);
    g.setColour (juce::Colours::white.withAlpha (lightPlate ? 0.22f : 0.06f));
    g.drawEllipse (c.x - r * 1.15f, c.y - r * 1.15f, r * 2.3f, r * 2.3f, 1.0f);

    if (lit)
    {
        juce::ColourGradient grad (col.interpolatedWith (juce::Colours::white, 0.75f), c.x - r * 0.3f, c.y - r * 0.35f,
                                   col.darker (0.25f), c.x + r * 0.4f, c.y + r * 0.5f, true);
        g.setGradientFill (grad);
    }
    else
    {
        g.setColour (col.withAlpha (0.22f).interpolatedWith (juce::Colour (0xff0a1a1a), 0.65f));
    }
    g.fillEllipse (c.x - r, c.y - r, r * 2.0f, r * 2.0f);
}

juce::Image& brushedTexture()
{
    static juce::Image img;
    if (! img.isValid())
    {
        const int w = 512, h = 256;
        img = juce::Image (juce::Image::ARGB, w, h, true);
        juce::Random r (0x51ee7u);

        std::vector<float> row (h);
        float base = 0.0f;
        for (int y = 0; y < h; ++y)
        {
            base = base * 0.82f + (r.nextFloat() * 2.0f - 1.0f) * 0.18f;
            row[(size_t) y] = 0.5f + base + (r.nextFloat() - 0.5f) * 0.22f;
        }
        std::vector<float> band (h, 0.0f);
        for (int y = 0; y < h; ++y)
            band[(size_t) y] = std::sin ((float) y * 0.045f + 1.3f) * 0.07f + std::sin ((float) y * 0.17f + 0.4f) * 0.04f;

        juce::Image::BitmapData bd (img, juce::Image::BitmapData::writeOnly);
        for (int y = 0; y < h; ++y)
        {
            for (int x = 0; x < w; ++x)
            {
                const float fine = ((float) ((x * 2654435761u + (uint32_t) y * 40503u) >> 24) / 255.0f - 0.5f) * 0.06f;
                float v = row[(size_t) y] + band[(size_t) y] + fine;
                v = juce::jlimit (0.0f, 1.0f, v);
                const int a = (int) (v * 70.0f);
                bd.setPixelColour (x, y, juce::Colour ((juce::uint8) 255, (juce::uint8) 255, (juce::uint8) 255, (juce::uint8) a));
            }
        }
    }
    return img;
}

juce::Image& vignetteTile()
{
    static juce::Image img;
    if (! img.isValid())
    {
        img = juce::Image (juce::Image::ARGB, 64, 64, true);
        juce::Image::BitmapData bd (img, juce::Image::BitmapData::writeOnly);
        for (int y = 0; y < 64; ++y)
            for (int x = 0; x < 64; ++x)
            {
                const float dx = (float) x / 63.0f * 2.0f - 1.0f;
                const float dy = (float) y / 63.0f * 2.0f - 1.0f;
                const float d = juce::jlimit (0.0f, 1.0f, std::sqrt (dx * dx + dy * dy) / 1.4142f);
                bd.setPixelColour (x, y, juce::Colour ((juce::uint8) 0, (juce::uint8) 0, (juce::uint8) 0, (juce::uint8) (d * d * 190.0f)));
            }
    }
    return img;
}

juce::String auditContrast()
{
    const int restore = getTheme();
    juce::String fails;
    auto check = [&fails] (const juce::String& tn, const char* what, juce::Colour fg, juce::Colour bg, float minRatio)
    {
        const float r = contrastRatio (fg, bg);
        if (r < minRatio)
            fails << tn << ": " << what << " " << juce::String (r, 2) << " < " << juce::String (minRatio, 1) << "\n";
    };
    for (int i = 0; i < numThemes(); ++i)
    {
        setTheme (i);
        const auto tn = themeShortName (i);
        check (tn, "ivory on card", ivory, cardTop, 7.0f);
        check (tn, "ivory on plate", ivory, plateMid, 7.0f);
        check (tn, "ivoryDim on card", ivoryDim, cardTop, 4.5f);
        check (tn, "ivoryDim on plate", ivoryDim, plateMid, 4.5f);
        check (tn, "ivoryFaint on card", ivoryFaint, cardTop, 4.5f);
        check (tn, "ivoryFaint on plate", ivoryFaint, plateMid, 4.5f);
        check (tn, "onWell on well", onWell, well, 7.0f);
        check (tn, "onWellDim on well", onWellDim, well, 4.5f);
        check (tn, "onWellFaint on well", onWellFaint, well, 4.5f);
        check (tn, "amber on well (arc/icon, 3:1)", amber, well, 3.0f);   // text on wells uses amberHot
        check (tn, "amberHot on well", amberHot, well, 4.5f);
        check (tn, "one-shot tag on card", lightPlate ? amberDim : amber, cardTop, 4.5f);
        check (tn, "accent amber on card (3:1)", amber, cardTop, 3.0f);
    }
    setTheme (restore);
    return fails;
}

} // namespace mfx::theme
