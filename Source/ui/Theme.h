#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

/** Colours, fonts and drawing helpers of the approved mockup v4 (docs/mockups). All sizes are in
    reference units of the current layout mode; the editor scales the whole tree uniformly. */
namespace mm::ui
{
namespace col
{
inline const juce::Colour bg { 0xff111317 }, panel { 0xff171a20 }, panel2 { 0xff1d2129 }, sunk { 0xff0d0f13 };
inline const juce::Colour line { 0xff272c35 }, line2 { 0xff343a46 };
inline const juce::Colour text { 0xffe8eaee }, text2 { 0xffa4acb9 }, text3 { 0xff6f7786 };
inline const juce::Colour blue { 0xff4ea1ff }, orange { 0xffff9f43 }, yellow { 0xffffd84d }, magenta { 0xffe35bd8 };
inline const juce::Colour ok { 0xff3ccf91 }, warn { 0xfff2c23a }, bad { 0xffff5468 }, info { 0xff7fb3ff }, mon { 0xffe3262f };
inline const juce::Colour tipBg { 0xfff2f4f7 }, tipText { 0xff15171b }, tipLabel { 0xff5b6370 }, tipWarn { 0xffb3261e };
inline const juce::Colour selBlue { 0xff2b4a73 };
} // namespace col

/** UI font (Segoe UI on Windows, see D-020). Never smaller than 11 px on screen. */
inline juce::Font font (float px, bool bold = false)
{
    auto opts = juce::FontOptions ("Segoe UI", px, bold ? juce::Font::bold : juce::Font::plain);
    return juce::Font (opts);
}

inline juce::Font semibold (float px) { return juce::Font (juce::FontOptions ("Segoe UI Semibold", px, juce::Font::plain)); }

/** U+2212 minus and other typographic helpers. */
inline juce::String minusSign() { return juce::String (juce::CharPointer_UTF8 ("\xe2\x88\x92")); }
inline juce::String fmtNumber (double v, int decimals)
{
    return decimals <= 0 ? juce::String (juce::roundToInt (v)) : juce::String (v, decimals);
}
inline juce::String fmtSigned (double v, int decimals = 1)
{
    const auto s = fmtNumber (std::abs (v), decimals);
    if (std::abs (v) < 0.5 * std::pow (10.0, -decimals))
        return s;
    return (v < 0 ? minusSign() : juce::String ("+")) + s;
}
inline juce::String fmtMinus (double v, int decimals = 1)
{
    return (v < -0.5 * std::pow (10.0, -decimals) ? minusSign() : juce::String()) + fmtNumber (std::abs (v), decimals);
}
inline juce::String fmtLufs (double v) { return v <= -70.0 ? juce::String (juce::CharPointer_UTF8 ("\xe2\x80\x93")) : fmtMinus (v); }

/** Rounded panel (mockup v36, D-065): a soft vertical gradient around the fill colour, a hairline border and a faint
    light on the top edge. The drop shadow is painted by the parent (drawPanelShadow) because it lies outside the panel. */
inline void drawPanel (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour fill = col::panel, float radius = 10.0f)
{
    juce::ColourGradient grad (fill.brighter (0.09f), 0.0f, r.getY(), fill.darker (0.12f), 0.0f, r.getBottom(), false);
    grad.addColour (0.4, fill);
    g.setGradientFill (grad);
    g.fillRoundedRectangle (r, radius);
    g.setColour (juce::Colour (0xff252a33));
    g.drawRoundedRectangle (r.reduced (0.5f), radius, 1.0f);
    g.setColour (juce::Colours::white.withAlpha (0.045f));
    g.drawHorizontalLine (juce::roundToInt (r.getY() + 1.0f), r.getX() + radius, r.getRight() - radius);
}

/** Soft drop shadow under a panel (mockup v36: 0 8px 20px black at 35 %), painted by the parent behind the panel. */
inline void drawPanelShadow (juce::Graphics& g, juce::Rectangle<float> r, float radius = 10.0f)
{
    for (int i = 0; i < 4; ++i)
    {
        const float grow = 2.0f + 3.0f * (float) i;
        g.setColour (juce::Colours::black.withAlpha (0.09f - 0.018f * (float) i));
        g.fillRoundedRectangle (r.translated (0.0f, 4.0f + (float) i).expanded (grow - 2.0f, grow - 4.0f), radius + grow);
    }
}

/** Marks a component as a panel so that the editor root paints its drop shadow (D-065). Cheap to call in paint(). */
inline void markPanel (juce::Component& c) { c.getProperties().set ("mmPanel", true); }

/** A card inside a panel (band cards, module tiles; mockup v36): radius 8, gradient #1c2028 to #181b22, border #2a2f39. */
inline void drawCard (juce::Graphics& g, juce::Rectangle<float> r, float radius = 8.0f)
{
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff1c2028), 0.0f, r.getY(), juce::Colour (0xff181b22), 0.0f, r.getBottom(), false));
    g.fillRoundedRectangle (r, radius);
    g.setColour (juce::Colour (0xff2a2f39));
    g.drawRoundedRectangle (r.reduced (0.5f), radius, 1.0f);
    g.setColour (juce::Colours::white.withAlpha (0.04f));
    g.drawHorizontalLine (juce::roundToInt (r.getY() + 1.0f), r.getX() + radius, r.getRight() - radius);
}

/** A card with a coloured accent (mockup v38, D-066): the card gradient faintly tinted by the colour at the top and
    a short glowing bar in the colour along the top edge. */
inline void drawAccentCard (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour accent, float radius = 8.0f)
{
    juce::ColourGradient grad (juce::Colour (0xff1c2028).interpolatedWith (accent, 0.09f), 0.0f, r.getY(), juce::Colour (0xff181b22), 0.0f, r.getBottom(), false);
    grad.addColour (0.24, juce::Colour (0xff1b1f27));
    g.setGradientFill (grad);
    g.fillRoundedRectangle (r, radius);
    g.setColour (juce::Colour (0xff2a2f39));
    g.drawRoundedRectangle (r.reduced (0.5f), radius, 1.0f);
    const auto bar = juce::Rectangle<float> (r.getX() + 10.0f, r.getY(), r.getWidth() - 20.0f, 2.0f);
    g.setColour (accent.withAlpha (0.16f));
    g.fillRoundedRectangle (bar.withHeight (6.0f), 3.0f);
    g.setColour (accent.withAlpha (0.3f));
    g.fillRoundedRectangle (bar.withHeight (3.5f), 1.75f);
    g.setColour (accent);
    g.fillRoundedRectangle (bar, 1.0f);
}

/** Sunk screen behind a graph or a number (mockup v36): #0f1216 to #12151a, border #20252d, radius 8. */
inline void drawScreen (juce::Graphics& g, juce::Rectangle<float> r, float radius = 8.0f)
{
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff12151a), 0.0f, r.getY(), juce::Colour (0xff0f1216), 0.0f, r.getBottom(), false));
    g.fillRoundedRectangle (r, radius);
    g.setColour (juce::Colour (0xff20252d));
    g.drawRoundedRectangle (r.reduced (0.5f), radius, 1.0f);
}

/** A thin glowing meter bar (mockup v38, D-066): a sunk track and a gradient fill from the left. */
enum class BarStyle { ok, blue, orange };
inline void drawMiniBar (juce::Graphics& g, juce::Rectangle<float> r, float frac, BarStyle style = BarStyle::blue)
{
    g.setColour (juce::Colour (0xff0b0d10));
    g.fillRoundedRectangle (r, r.getHeight() / 2);
    frac = juce::jlimit (0.0f, 1.0f, frac);
    if (frac <= 0.0f)
        return;
    auto f = r.withWidth (std::max (r.getHeight(), r.getWidth() * frac));
    juce::Colour a, b, c;
    switch (style)
    {
        case BarStyle::ok: a = juce::Colour (0xff2f8f6a); b = juce::Colour (0xff3ccf91); c = juce::Colour (0xfff2c23a); break;
        case BarStyle::orange: a = juce::Colour (0xffc26a22); b = juce::Colour (0xffff9f43); c = juce::Colour (0xffffb35c); break;
        case BarStyle::blue: a = juce::Colour (0xff3a6fb0); b = juce::Colour (0xff4ea1ff); c = b; break;
    }
    g.setColour (b.withAlpha (0.22f));
    g.fillRoundedRectangle (f.expanded (1.5f), r.getHeight());
    juce::ColourGradient grad (a, r.getX(), 0.0f, c, r.getRight(), 0.0f, false);
    grad.addColour (0.75, b);
    g.setGradientFill (grad);
    g.fillRoundedRectangle (f, r.getHeight() / 2);
}

/** Band colours (mockup v36): Sub, Low-mid, High-mid, Air. */
inline juce::Colour bandColour (int band)
{
    static const juce::Colour c[] { juce::Colour (0xff4ea1ff), juce::Colour (0xff3ccf91), juce::Colour (0xffff9f43), juce::Colour (0xffb07cff) };
    return c[juce::jlimit (0, 3, band)];
}

/** Six tonal band colours (mockup v38, D-066): Sub, Bass, Low-mid, Mid, Presence, Air. */
inline juce::Colour tonalColour (int band)
{
    static const juce::Colour c[] { juce::Colour (0xff4ea1ff), juce::Colour (0xff3fd0e0), juce::Colour (0xff3ccf91),
                                    juce::Colour (0xffff9f43), juce::Colour (0xffe35bd8), juce::Colour (0xffb07cff) };
    return c[juce::jlimit (0, 5, band)];
}

/** Traffic light with shape + colour (circle ok, triangle warn, square bad, circle i info). */
void drawLight (juce::Graphics& g, juce::Rectangle<float> r, int kind /* 0 ok 1 warn 2 bad 3 info */);
juce::Colour lightColour (int kind);
} // namespace mm::ui
