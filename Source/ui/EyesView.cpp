#include "ui/EyesView.h"
#include "ui/Locale.h"
#include "ui/TooltipText.h"

#include "state/Parameters.h"

namespace mm::ui
{
namespace
{
int lightKind (analysis::Light l)
{
    switch (l)
    {
        case analysis::Light::ok: return 0;
        case analysis::Light::warn: return 1;
        case analysis::Light::bad: return 2;
        default: return 3;
    }
}

juce::String noteName (double f)
{
    static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const int r = juce::roundToInt (12.0 * std::log2 (f / 440.0) + 69.0);
    return juce::String (names[((r % 12) + 12) % 12]) + juce::String (r / 12 - 1);
}

void drawStatBox (juce::Graphics& g, juce::Rectangle<float> r, const juce::String& label, const juce::String& value, const juce::String& unit, juce::Colour c = col::text,
                  float barFrac = -1.0f, BarStyle barStyle = BarStyle::blue)
{
    drawScreen (g, r); // mockup v36
    auto in = r.reduced (8.0f, 4.0f);
    if (barFrac >= 0.0f && in.getHeight() >= 40.0f)
    {
        // mockup v38: a thin glowing bar along the bottom of the cell
        drawMiniBar (g, in.removeFromBottom (7.0f).withSizeKeepingCentre (in.getWidth(), 3.0f), barFrac, barStyle);
        in.removeFromBottom (2.0f);
    }
    g.setColour (col::text3);
    g.setFont (font (12.0f));
    g.drawText (label, in.removeFromTop (16), juce::Justification::left);
    const float vs = in.getHeight() >= 30.0f ? 20.0f : 15.0f;
    g.setColour (c);
    g.setFont (font (vs, true));
    const float vw = juce::GlyphArrangement::getStringWidth (font (vs, true), value) + 4;
    g.drawText (value, in.withWidth (vw), juce::Justification::left);
    g.setColour (col::text3);
    g.setFont (font (12.0f));
    g.drawText (unit, in.withTrimmedLeft (vw), juce::Justification::left);
}
} // namespace

juce::String trDetail (const juce::String& d) { return d; } // D-064: the interface is English

const analysis::TapView& viewTap (const Context& c) { return c.tap == 0 ? c.snap.in : c.snap.out; }

void drawVectorscope (juce::Graphics& g, juce::Rectangle<float> r, const std::vector<std::pair<float, float>>& pts)
{
    g.setColour (col::sunk);
    g.fillRoundedRectangle (r, 6.0f);
    const auto c = r.getCentre();
    const float rad = r.getWidth() * 0.5f - 6;
    g.setColour (juce::Colour (0xff262b34));
    g.drawEllipse (juce::Rectangle<float> (2 * rad, 2 * rad).withCentre (c), 1.0f);
    g.drawLine (c.x, r.getY() + 6, c.x, r.getBottom() - 6);
    g.drawLine (r.getX() + 6, c.y, r.getRight() - 6, c.y);
    g.drawLine (c.x - rad * 0.707f, c.y - rad * 0.707f, c.x + rad * 0.707f, c.y + rad * 0.707f);
    g.drawLine (c.x + rad * 0.707f, c.y - rad * 0.707f, c.x - rad * 0.707f, c.y + rad * 0.707f);
    g.setColour (col::text3);
    g.setFont (font (12.0f));
    g.drawText ("M", juce::Rectangle<float> (c.x - 10, r.getY() + 2, 20, 14), juce::Justification::centred);
    g.drawText ("L", juce::Rectangle<float> (c.x - rad * 0.74f - 14, c.y - rad * 0.74f - 2, 14, 14), juce::Justification::centred);
    g.drawText ("R", juce::Rectangle<float> (c.x + rad * 0.74f, c.y - rad * 0.74f - 2, 14, 14), juce::Justification::centred);
    g.drawText ("-S", juce::Rectangle<float> (r.getX() + 4, c.y - 7, 20, 14), juce::Justification::left);
    g.drawText ("+S", juce::Rectangle<float> (r.getRight() - 24, c.y - 7, 20, 14), juce::Justification::right);
    // auto gain so quiet material is visible
    float peak = 0.05f;
    for (const auto& [m, s] : pts)
        peak = std::max (peak, std::max (std::abs (m), std::abs (s)));
    const float k = rad / peak * 0.9f;
    for (size_t i = 0; i < pts.size(); ++i)
    {
        const float x = c.x + pts[i].second * k, y = c.y - pts[i].first * k;
        g.setColour (col::orange.withAlpha (0.15f + 0.55f * (float) i / (float) pts.size()));
        g.fillRect (x, y, 1.6f, 1.6f);
    }
}

void drawCorrelation (juce::Graphics& g, juce::Rectangle<float> r, double corr)
{
    juce::ColourGradient grad (col::bad.withAlpha (0.35f), r.getX(), 0, col::ok.withAlpha (0.35f), r.getRight(), 0, false);
    grad.addColour (0.5, col::warn.withAlpha (0.25f));
    g.setGradientFill (grad);
    g.fillRoundedRectangle (r, 4.0f);
    g.setColour (col::line2);
    g.drawRoundedRectangle (r, 4.0f, 1.0f);
    const float x = r.getX() + (float) (corr + 1.0) * 0.5f * r.getWidth();
    g.setColour (juce::Colours::white);
    g.fillRoundedRectangle (x - 1.5f, r.getY() - 3, 3.0f, r.getHeight() + 6, 1.5f);
}

// ---- Tonal --------------------------------------------------------------------------------------------
juce::String tonalEqStep (const Context& c, int band, double dev)
{
    // D-051: the Pultec knob that pushes this band the wrong way (Sub and Bass: Low, Presence and Air: High)
    if (c.param ("eq_on") < 0.5f)
        return {};
    const auto ru = [] (const char* t) { return tips::u (t); }; // D-064: follows the tip flag
    const bool low = band <= 1, high = band >= 4;
    const int lb = juce::roundToInt (c.param ("pq_lo_boost")), la = juce::roundToInt (c.param ("pq_lo_atten"));
    const int hb = juce::roundToInt (c.param ("pq_hi_boost")), ha = juce::roundToInt (c.param ("pq_hi_atten"));
    if (low && dev < 0.0 && la > 0)
        return ru ("\x50\x75\x6c\x74\x65\x63\x3a\x20\x4c\x6f\x77\x20\x41\x74\x74\x65\x6e\x20") + juce::String (la) + ru (" убавляет низ. Уменьшите Atten.");
    if (low && dev > 0.0 && lb > 0)
        return ru ("\x50\x75\x6c\x74\x65\x63\x3a\x20\x4c\x6f\x77\x20\x42\x6f\x6f\x73\x74\x20") + juce::String (lb) + ru (" поднимает низ. Уменьшите Boost.");
    if (high && dev < 0.0 && ha > 0)
        return ru ("\x50\x75\x6c\x74\x65\x63\x3a\x20\x48\x69\x67\x68\x20\x41\x74\x74\x65\x6e\x20") + juce::String (ha) + ru (" убавляет верх. Уменьшите Atten.");
    if (high && dev > 0.0 && hb > 0)
        return ru ("\x50\x75\x6c\x74\x65\x63\x3a\x20\x48\x69\x67\x68\x20\x42\x6f\x6f\x73\x74\x20") + juce::String (hb) + ru (" поднимает верх. Уменьшите Boost.");
    return {};
}

juce::String tonalTip (const Context& c, int band, int kind, double dev, double corridor)
{
    if (kind != 1 && kind != 2)
        return {};
    return tonalAdviceTip (band, dev, corridor, tonalEqStep (c, band, dev));
}

TonalPanel::TonalPanel (Context& c, bool comp) : ctx (c), compact (comp)
{
    addAndMakeVisible (basis);
    setTip (basis, "c:tb.mode");
    basis.setSelected (ctx.engine.tonalLast10s.load() ? 1 : 0, false);
    basis.onChange = [this] (int i) { ctx.engine.tonalLast10s = i == 1; };
    // D-064: Reset of the analysis, joined to the Integrated / 10 s switch
    basis.setAction ("Reset", [this]
    {
        ctx.engine.requestReset();
        ctx.proc.getChain().resetOvers();
    }, "c:an.reset");
}

void TonalPanel::resized()
{
    auto head = getLocalBounds().removeFromTop (32).reduced (8, 4);
    basis.setBounds (head.removeFromRight (compact ? 168 : 206));
    rowsArea = getLocalBounds().withTrimmedTop (32).reduced (compact ? 10 : 12, compact ? 4 : 6);
}

void TonalPanel::paint (juce::Graphics& g)
{
    markPanel (*this);
    drawPanel (g, getLocalBounds().toFloat());
    const auto& tg = ctx.snap.targets;
    const bool hasRef = tg.referenceCount > 0;
    // D-056: the target is the selected reference or the average; its name stands in the header
    paintPanelHeader (g, getLocalBounds(), tr ("Tonal balance"), hasRef ? (compact ? juce::String ("vs ") + tg.name.upToFirstOccurrenceOf (":", false, false) : "vs " + tg.name) : juce::String(),
                      compact ? 182 : 222, Icon::tonal);
    basis.setOptions ({ tr ("Integrated##tonal"), compact ? tr ("10 s") : tr ("Last 10 s") });
    const auto& tap = viewTap (ctx);
    // without a reference nothing is measured against anything: no numbers, no lights
    struct NoSignalView
    {
        const analysis::TapView& tap;
        bool hasSignal;
    } t { tap, tap.hasSignal && hasRef };
    const auto& tonal = basis.getSelected() == 1 ? tap.tonalRecent : tap.tonalIntegrated;

    auto r = rowsArea;
    auto scale = compact ? r.withHeight (0) : r.removeFromTop (18);
    const int nameW = compact ? 70 : 76, valW = compact ? 62 : 66, lightW = compact ? 22 : 24;
    auto track = scale.withTrimmedLeft (nameW).withTrimmedRight (valW + lightW);
    const double range = 6.0;
    const auto xOf = [&] (double v) { return track.getX() + (float) ((v + range) / (2 * range)) * track.getWidth(); };
    g.setFont (font (12.0f));
    g.setColour (col::text3);
    for (double v : { -6.0, -3.0, 0.0, 3.0, 6.0 })
        if (! compact)
            g.drawText (v == 0 ? juce::String ("target") : fmtSigned (v, 0) + (std::abs (v) == 6 ? " dB" : ""), juce::Rectangle<float> (xOf (v) - 30, (float) scale.getY(), 60, 16), juce::Justification::centred);

    const int rowH = compact ? std::max (22, r.getHeight() / analysis::numTonalBands) : std::max (22, (r.getHeight() - 34) / analysis::numTonalBands);
    juce::StringArray sentence;
    for (int b = 0; b < analysis::numTonalBands; ++b)
    {
        auto row = r.removeFromTop (rowH);
        const double dev = t.hasSignal ? tonal[(size_t) b] - tg.tonal[(size_t) b] : 0.0;
        const double green = std::max (1.0, tg.corridor[(size_t) b]), yellow = green + 1.5; // D-056: the corridor of the references
        const int kind = ! t.hasSignal ? 3 : (std::abs (dev) <= green ? 0 : (std::abs (dev) <= yellow ? 1 : 2));
        rows[(size_t) b] = { row, kind, dev, tg.corridor[(size_t) b] };
        const auto c = lightColour (kind);
        auto name = row.removeFromLeft (nameW);
        g.setColour (col::text);
        g.setFont (semibold (13.0f));
        g.drawText (analysis::tonalBandName (b), name.removeFromTop (name.getHeight() / 2 + 2), juce::Justification::bottomLeft);
        g.setColour (col::text3);
        g.setFont (font (12.0f));
        g.drawText (juce::String (juce::CharPointer_UTF8 (analysis::tonalBandRange (b))), name, juce::Justification::topLeft);

        auto lightR = row.removeFromRight (lightW);
        auto valR = row.removeFromRight (valW);
        // mockup v38 (D-066): a thin sunk track, the corridor of the reference as a soft green zone, ticks at +-3 dB,
        // the deviation as a glowing bar from the target that ends in a round cap
        const float th = compact ? 10.0f : 14.0f;
        const auto tr = juce::Rectangle<float> ((float) track.getX(), row.getCentreY() - th / 2, (float) track.getWidth(), th);
        g.setColour (col::sunk);
        g.fillRoundedRectangle (tr, th / 2);
        g.setColour (juce::Colour (0xff222731));
        g.drawRoundedRectangle (tr, th / 2, 1.0f);
        const double cor = hasRef ? tg.corridor[(size_t) b] : 0.0;
        g.setColour (col::ok.withAlpha (0.09f));
        g.fillRect (juce::Rectangle<float> (xOf (-cor), tr.getY() + 1, xOf (cor) - xOf (-cor), tr.getHeight() - 2));
        g.setColour (juce::Colours::white.withAlpha (0.07f));
        for (double tk : { -3.0, 3.0 })
            g.fillRect (xOf (tk), tr.getY() + 1, 1.0f, tr.getHeight() - 2);
        if (t.hasSignal)
        {
            const float x0 = xOf (0), x1 = xOf (juce::jlimit (-range, range, dev));
            const auto bar = juce::Rectangle<float> (std::min (x0, x1), tr.getCentreY() - th * 0.2f, std::abs (x1 - x0), th * 0.4f);
            if (bar.getWidth() > 1.0f)
            {
                g.setGradientFill (juce::ColourGradient (c.withAlpha (0.0f), x0, 0.0f, c.withAlpha (0.3f), x1, 0.0f, false));
                g.fillRoundedRectangle (bar.expanded (0.0f, 2.5f), 3.0f);
                juce::ColourGradient grad (c.withAlpha (0.0f), x0, 0.0f, c, x1, 0.0f, false);
                grad.addColour (0.7, c);
                g.setGradientFill (grad);
                g.fillRoundedRectangle (bar, bar.getHeight() / 2);
            }
        }
        g.setColour (juce::Colour (0xffcfd4dc));
        g.fillRoundedRectangle (xOf (0) - 1, tr.getY() - 3, 2.0f, tr.getHeight() + 6, 1.0f);
        if (t.hasSignal)
        {
            const float x1 = xOf (juce::jlimit (-range, range, dev)), cr = compact ? 4.5f : 5.5f;
            g.setColour (c.withAlpha (0.25f));
            g.fillEllipse (x1 - cr - 2.5f, tr.getCentreY() - cr - 2.5f, 2 * cr + 5, 2 * cr + 5);
            g.setColour (c);
            g.fillEllipse (x1 - cr, tr.getCentreY() - cr, 2 * cr, 2 * cr);
            g.setColour (juce::Colour (0xff0d0f13));
            g.drawEllipse (x1 - cr + 1.2f, tr.getCentreY() - cr + 1.2f, 2 * cr - 2.4f, 2 * cr - 2.4f, 1.4f);
        }
        g.setColour (c);
        g.setFont (font (compact ? 13.0f : 14.0f, true));
        g.drawText (t.hasSignal ? fmtSigned (dev) + " dB" : juce::String (juce::CharPointer_UTF8 ("\xe2\x80\x93")), valR, juce::Justification::centredRight);
        drawLight (g, lightR.toFloat().withSizeKeepingCentre (18, 18).translated (4, 0), kind);
        if (t.hasSignal && std::abs (dev) > green)
            sentence.add (analysis::tonalLabel (b, dev));
    }
    if (compact)
        return;
    r.removeFromTop (6);
    auto sbox = r.removeFromTop (30).toFloat();
    drawScreen (g, sbox);
    g.setColour (col::text);
    g.setFont (font (12.5f));
    g.drawFittedText (! hasRef ? tr ("Choose a reference: the buttons 1-6 at the top or the References tab.")
                                : sentence.isEmpty() ? (t.hasSignal ? tr ("All six bands are within the corridor of the reference") : tr ("Play audio to measure"))
                                                     : sentence.joinIntoString (juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 "))),
                      sbox.reduced (10, 2).toNearestInt(), juce::Justification::centredLeft, 2);
}

void TonalPanel::mouseMove (const juce::MouseEvent& e)
{
    for (int b = 0; b < analysis::numTonalBands; ++b)
        if (rows[(size_t) b].area.contains (e.getPosition()))
        {
            const auto& row = rows[(size_t) b];
            setTipRow (*this, row.area); // D-058: the advice opens under the row
            setTip (*this, tonalTip (ctx, b, row.kind, row.dev, row.corridor));
            return;
        }
    setTip (*this, {});
}

// ---- Loudness ------------------------------------------------------------------------------------------
LoudnessPanel::LoudnessPanel (Context& c) : ctx (c)
{
    juce::ignoreUnused (target); // D-056: no loudness target button
    target.onClick = [this]
    {
        juce::PopupMenu m;
        auto t = ctx.engine.getTargets();
        m.addItem (1, "Streaming reference (-14 LUFS, -1 dBTP)", true, std::abs (t.integratedLufs + 14.0) < 0.01);
        for (int v : { -12, -10, -9, -8, -7, -6, -5 })
            m.addItem (100 - v, "Custom " + fmtMinus (v, 0) + " LUFS", true, std::abs (t.integratedLufs - v) < 0.01);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target), [this] (int r)
        {
            if (r <= 0)
                return;
            auto t2 = ctx.engine.getTargets();
            t2.integratedLufs = r == 1 ? -14.0 : -(double) (r - 100);
            ctx.engine.setTargets (t2);
            ctx.settings.set ("loudnessTarget", t2.integratedLufs);
        });
    };
}

void LoudnessPanel::resized()
{

}

void LoudnessPanel::paint (juce::Graphics& g)
{
    markPanel (*this);
    drawPanel (g, getLocalBounds().toFloat());
    paintPanelHeader (g, getLocalBounds(), tr ("Loudness"), "BS.1770 / EBU R128", 0, Icon::loudness);
    const auto& t = viewTap (ctx);
    const double tgt = ctx.snap.targets.integratedLufs;
    juce::ignoreUnused (tgt);
    auto r = getLocalBounds().withTrimmedTop (36).reduced (10, 4);

    // big values
    auto top = r.removeFromTop (70);
    const auto big = [&] (juce::Rectangle<int> cell, const juce::String& label, double v, bool main)
    {
        drawScreen (g, cell.toFloat().reduced (2)); // mockup v36
        g.setColour (col::text3);
        g.setFont (font (12.0f));
        g.drawText (label, cell.reduced (10, 4).removeFromTop (16), juce::Justification::left);
        g.setColour (col::text);
        g.setFont (font (main ? 34.0f : 22.0f, true));
        g.drawText (fmtLufs (v), cell.reduced (10, 4).withTrimmedTop (16).withTrimmedRight (40), juce::Justification::left);
        g.setColour (col::text3);
        g.setFont (font (12.0f));
        g.drawText ("LUFS", cell.reduced (10, 4).withTrimmedTop (16), juce::Justification::bottomRight);
    };
    big (top.removeFromLeft (top.getWidth() * 2 / 5), tr ("Integrated##loudness"), t.integrated, true);
    big (top.removeFromLeft (top.getWidth() / 2), tr ("Short-term"), t.shortTerm, false);
    big (top, tr ("Momentary"), t.momentary, false);

    // statistics grid
    r.removeFromTop (6);
    const double ceiling = ctx.param ("lim_ceiling");
    struct Stat
    {
        juce::String label, value, unit;
        juce::Colour c;
    };
    const auto tpCol = t.truePeak <= ceiling ? col::ok : (t.truePeak <= ceiling + 0.5 ? col::warn : col::bad);
    const Stat stats[] = {
        { "LRA", juce::String (t.lra, 1), "LU", col::text },
        { "True peak", fmtLufs (t.truePeak), "dBTP", tpCol },
        { "PLR", juce::String (t.plr, 1), "LU", t.plr >= 8 ? col::text : (t.plr >= 6 ? col::warn : col::bad) },
        { "PSR", juce::String (t.psr, 1), "LU", col::text },
        { tr ("Sample peak"), fmtLufs (t.samplePeak), "dBFS", col::text },
        { tr ("Crest"), juce::String (t.crest, 1), "dB", col::text },
        { tr ("Overs"), juce::String ((juce::int64) t.sampleOvers), "", t.sampleOvers > 0 ? col::warn : col::text },
        { tr ("TP overs"), juce::String ((juce::int64) t.truePeakOvers), "", t.truePeakOvers > 0 ? col::warn : col::text },
    };
    const int cols = 4, sh = 46;
    for (int i = 0; i < 8; ++i)
    {
        const int cx = i % cols, cy = i / cols;
        const float w = (r.getWidth() - 6.0f * (cols - 1)) / cols;
        drawStatBox (g, juce::Rectangle<float> (r.getX() + cx * (w + 6), (float) r.getY() + cy * (sh + 6), w, (float) sh), stats[i].label, stats[i].value, stats[i].unit, stats[i].c);
    }
    r.removeFromTop (2 * sh + 14);

    // short-term history (last 60 s) with the information-only target line
    g.setColour (col::text3);
    g.setFont (font (12.0f));
    g.drawText (tr ("Short-term history"), r.removeFromTop (16), juce::Justification::left);
    auto hr = r.toFloat().withTrimmedRight (34).withTrimmedBottom (14);
    if (hr.getHeight() < 30)
        return;
    g.setColour (col::sunk);
    g.fillRoundedRectangle (hr, 6.0f);
    const float top0 = -4.0f, bot0 = -30.0f;
    const auto yOf = [&] (double v) { return hr.getY() + (float) ((top0 - v) / (top0 - bot0)) * hr.getHeight(); };
    g.setFont (font (12.0f));
    for (int v : { -8, -14, -20, -26 })
    {
        g.setColour (juce::Colour (0xff1c2128));
        g.drawHorizontalLine ((int) yOf (v), hr.getX(), hr.getRight());
        g.setColour (col::text2);
        g.drawText (fmtMinus (v, 0), juce::Rectangle<float> (hr.getRight() + 4, yOf (v) - 7, 30, 14), juce::Justification::left);
    }
    const float dash[] = { 4.0f, 4.0f };
    g.setColour (col::info);
    g.drawDashedLine (juce::Line<float> (hr.getX(), yOf (tgt), hr.getRight(), yOf (tgt)), dash, 2, 1.0f);
    g.drawText (fmtMinus (tgt, 0) + " " + tr ("LUFS reference (info only)"), juce::Rectangle<float> (hr.getX() + 6, yOf (tgt) - 16, 260, 14), juce::Justification::left);
    if (t.history.size() > 1)
    {
        juce::Path p;
        const size_t n = t.history.size();
        for (size_t i = 0; i < n; ++i)
        {
            const float x = hr.getRight() - (float) (n - 1 - i) / 600.0f * hr.getWidth();
            const float y = juce::jlimit (hr.getY(), hr.getBottom(), yOf (std::max (-60.0f, t.history[i])));
            i == 0 ? p.startNewSubPath (x, y) : p.lineTo (x, y);
        }
        g.setColour (col::orange);
        g.strokePath (p, juce::PathStrokeType (1.5f));
    }
    g.setColour (col::text3);
    g.drawText ("-60 s", juce::Rectangle<float> (hr.getX(), hr.getBottom() + 1, 60, 13), juce::Justification::left);
    g.drawText ("now", juce::Rectangle<float> (hr.getRight() - 60, hr.getBottom() + 1, 60, 13), juce::Justification::right);
}

// ---- Checks --------------------------------------------------------------------------------------------
ChecksPanel::ChecksPanel (Context& c, bool comp, bool skip) : ctx (c), compact (comp), skipTonal (skip) {}

void ChecksPanel::paint (juce::Graphics& g)
{
    markPanel (*this);
    drawPanel (g, getLocalBounds().toFloat());
    paintPanelHeader (g, getLocalBounds(), tr ("Checks"), compact ? juce::String() : (skipTonal ? tr ("hover for advice") : tr ("independent checks, hover for advice")), 0, Icon::checks);
    listArea = getLocalBounds().withTrimmedTop (34).reduced (6, 2);
    const auto& checks = ctx.snap.checks;
    const size_t first = skipTonal ? (size_t) analysis::numTonalBands : 0;
    if (checks.size() <= first)
        return;
    // without room for the detail line the rows show one line (small windows)
    const bool details = ! compact && listArea.getHeight() / (int) (checks.size() - first) >= 30;
    const int rowH = std::max (details ? 30 : 18, listArea.getHeight() / (int) (checks.size() - first));
    auto r = listArea;
    for (size_t i = first; i < checks.size(); ++i)
    {
        const auto& c = checks[i];
        auto row = r.removeFromTop (rowH);
        const int kind = lightKind (c.light);
        // mockup v38 (D-066): every check is a small card tinted by its light, with a glowing accent on the left edge
        const auto cc = lightColour (kind);
        const auto card = row.toFloat().reduced (2.0f, details ? 2.5f : 1.0f);
        {
            juce::ColourGradient tint (cc.withAlpha ((int) i == hover ? 0.18f : 0.10f), card.getX(), 0.0f, cc.withAlpha (0.0f), card.getRight(), 0.0f, false);
            tint.addColour (0.6, cc.withAlpha (0.03f));
            g.setGradientFill (tint);
            g.fillRoundedRectangle (card, 7.0f);
            g.setColour (cc.withAlpha (0.16f));
            g.drawRoundedRectangle (card.reduced (0.5f), 7.0f, 1.0f);
            const auto accent = juce::Rectangle<float> (card.getX() - 0.5f, card.getY() + card.getHeight() * 0.2f, 2.0f, card.getHeight() * 0.6f);
            g.setColour (cc.withAlpha (0.3f));
            g.fillRoundedRectangle (accent.expanded (1.5f), 2.0f);
            g.setColour (cc);
            g.fillRoundedRectangle (accent, 1.0f);
        }
        auto in = card.toNearestInt().reduced (9, 1);
        const float bs = details ? 18.0f : 14.0f;
        drawLight (g, in.removeFromLeft ((int) bs + 2).toFloat().withSizeKeepingCentre (bs, bs), kind);
        in.removeFromLeft (9);
        g.setColour (cc);
        g.setFont (font (13.0f, true));
        auto top = details ? in.removeFromTop (in.getHeight() / 2 + 1) : in;
        g.drawText (c.value, details ? in.withTop (top.getY()) : top, juce::Justification::centredRight);
        g.setColour (col::text);
        g.setFont (semibold (13.0f));
        g.drawText (tr (c.title + "##check"), top, juce::Justification::bottomLeft);
        if (details)
        {
            g.setColour (col::text3);
            g.setFont (font (12.0f));
            g.drawText (trDetail (c.detail), in, juce::Justification::topLeft);
        }
    }
}

void ChecksPanel::mouseMove (const juce::MouseEvent& e)
{
    const auto& checks = ctx.snap.checks;
    const int first = skipTonal ? analysis::numTonalBands : 0;
    const int count = (int) checks.size() - first;
    const bool details = ! compact && count > 0 && listArea.getHeight() / count >= 30;
    const int rowH = count <= 0 ? 1 : std::max (details ? 30 : 18, listArea.getHeight() / count);
    const int i = (e.y - listArea.getY()) / rowH + first;
    const int h = (i >= first && i < (int) checks.size() && listArea.contains (e.getPosition())) ? i : -1;
    if (h != hover)
    {
        hover = h;
        juce::String tip;
        if (h >= 0 && h < analysis::numTonalBands)
        {
            // tonal rows: the same advice as the tonal balance panel (mockup v7)
            const auto& t = viewTap (ctx);
            const double dev = t.tonalIntegrated[(size_t) h] - ctx.snap.targets.tonal[(size_t) h];
            const int kind = lightKind (checks[(size_t) h].light);
            tip = tonalTip (ctx, h, kind, dev, ctx.snap.targets.corridor[(size_t) h]);
        }
        else if (h >= 0)
            tip = "t:" + checks[(size_t) h].title + " " + checks[(size_t) h].value + "\n" + checks[(size_t) h].tooltip;
        // D-058: the advice opens under the row (the panel stays under the mouse)
        if (h >= 0)
            setTipRow (*this, { listArea.getX(), listArea.getY() + (h - first) * rowH, listArea.getWidth(), rowH });
        setTip (*this, tip);
        repaint();
    }
}

void ChecksPanel::mouseExit (const juce::MouseEvent&)
{
    hover = -1;
    repaint();
}

// ---- Low end -------------------------------------------------------------------------------------------
LowEndPanel::LowEndPanel (Context& c, bool lg) : ctx (c), large (lg)
{
    if (! large)
    {
        addAndMakeVisible (open);
        setTip (open, "c:le.open");
        open.onClick = [this] { if (ctx.showTab) ctx.showTab ("Low-End"); };
    }
    else
    {
        addAndMakeVisible (channel);
        channel.setSelected (juce::jlimit (0, 3, ctx.engine.lowChannel.load()), false);
        channel.onChange = [this] (int i) { ctx.engine.lowChannel = i; };
        setTip (channel, "c:le.chan");
    }
}

void LowEndPanel::resized()
{
    auto head = getLocalBounds().removeFromTop (32).reduced (8, 4);
    if (large)
        channel.setBounds (head.removeFromRight (170));
    else
        open.setBounds (head.removeFromRight (136));
}

void LowEndPanel::paint (juce::Graphics& g)
{
    markPanel (*this);
    drawPanel (g, getLocalBounds().toFloat());
    const float mono = ctx.param ("lem_mono_freq");
    paintPanelHeader (g, getLocalBounds(), tr ("Low end"), juce::String (juce::CharPointer_UTF8 ("20\xe2\x80\x93" "200 Hz, 1/12 oct")), 0, Icon::lowEnd);
    open.setButtonText (tr ("Open Low-End tab"));
    const auto& t = viewTap (ctx);
    auto r = getLocalBounds().withTrimmedTop (36).reduced (10, 4);
    auto stats = r.removeFromBottom (large ? 82 : 50);
    auto wave = r.removeFromBottom (large ? std::max (60, r.getHeight() / 3) : 52);
    r.removeFromBottom (6);

    // spectrum 20-200 Hz: Mid and Side (or the selected channel in the large view)
    auto plot = r.toFloat().withTrimmedRight (36).withTrimmedBottom (16);
    drawScreen (g, plot, 6.0f); // mockup v38
    const auto xOf = [&] (double f) { return plot.getX() + (float) (std::log (f / 20.0) / std::log (10.0)) * plot.getWidth(); };
    // vertical range from the data
    float top = -12.0f;
    for (const auto& v : { t.lowMid, t.lowSide, t.lowSpec })
        for (auto x : v)
            top = std::max (top, x + 3.0f);
    top = std::ceil (top / 6.0f) * 6.0f;
    const float bottom = top - 36.0f;
    const auto yOf = [&] (float db) { return plot.getY() + (top - db) / (top - bottom) * plot.getHeight(); };
    g.setFont (font (12.0f));
    for (double f : { 20.0, 30.0, 40.0, 50.0, 60.0, 80.0, 100.0, 150.0, 200.0 })
    {
        g.setColour (juce::Colour (0xff1c2128));
        g.drawVerticalLine ((int) xOf (f), plot.getY(), plot.getBottom());
        g.setColour (col::text2);
        g.drawText (juce::String ((int) f), juce::Rectangle<float> (xOf (f) - 15, plot.getBottom() + 2, 30, 13), juce::Justification::centred);
    }
    for (float db = top - 6.0f; db > bottom; db -= 12.0f)
    {
        g.setColour (col::text2);
        g.drawText (fmtMinus (db, 0), juce::Rectangle<float> (plot.getRight() + 4, yOf (db) - 7, 32, 14), juce::Justification::left);
    }
    // mono-maker frequency marker
    if (ctx.param ("lem_on") >= 0.5f && ctx.param ("lem_mono_on") >= 0.5f)
    {
        const float dash[] = { 3.0f, 3.0f };
        g.setColour (col::blue);
        g.drawDashedLine (juce::Line<float> (xOf (mono), plot.getY(), xOf (mono), plot.getBottom()), dash, 2, 1.0f);
        g.drawText (tr ("mono below") + " " + juce::String (juce::roundToInt (mono)) + " Hz", juce::Rectangle<float> (xOf (mono) + 4, plot.getY() + 2, 130, 14), juce::Justification::left);
    }
    const auto draw = [&] (const std::vector<float>& v, juce::Colour c, bool fill)
    {
        if (v.size() != ctx.snap.lowFreqs.size() || v.empty())
            return;
        juce::Path p;
        for (size_t i = 0; i < v.size(); ++i)
        {
            const float x = xOf (ctx.snap.lowFreqs[i]), y = juce::jlimit (plot.getY(), plot.getBottom(), yOf (v[i]));
            i == 0 ? p.startNewSubPath (x, y) : p.lineTo (x, y);
        }
        if (fill)
        {
            auto f = p;
            f.lineTo (plot.getRight(), plot.getBottom());
            f.lineTo (plot.getX(), plot.getBottom());
            f.closeSubPath();
            g.setGradientFill (juce::ColourGradient (c.withAlpha (0.22f), 0.0f, plot.getY(), c.withAlpha (0.02f), 0.0f, plot.getBottom(), false));
            g.fillPath (f);
        }
        // mockup v38: the curve glows
        g.setColour (c.withAlpha (0.18f));
        g.strokePath (p, juce::PathStrokeType (5.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (c);
        g.strokePath (p, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    };
    if (large)
        draw (t.lowSpec, col::orange, true);
    else
    {
        draw (t.lowMid, col::orange, true);
        draw (t.lowSide, col::magenta, false);
    }
    // the two strongest peaks with note names
    const auto& v = large ? t.lowSpec : t.lowMid;
    if (v.size() == ctx.snap.lowFreqs.size() && ! v.empty())
    {
        std::vector<size_t> peaks;
        for (size_t i = 2; i + 2 < v.size(); ++i)
            if (v[i] >= v[i - 1] && v[i] >= v[i + 1] && v[i] >= v[i - 2] && v[i] >= v[i + 2])
                peaks.push_back (i);
        std::sort (peaks.begin(), peaks.end(), [&] (size_t a, size_t b) { return v[a] > v[b]; });
        for (size_t k = 0; k < std::min<size_t> (peaks.size(), large ? 4 : 2); ++k)
        {
            const auto i = peaks[k];
            const float x = xOf (ctx.snap.lowFreqs[i]), y = yOf (v[i]);
            g.setColour (juce::Colours::white);
            g.fillEllipse (x - 3, y - 3, 6, 6);
            g.setFont (font (12.0f, true));
            g.drawText (noteName (ctx.snap.lowFreqs[i]) + " " + juce::String (juce::roundToInt (ctx.snap.lowFreqs[i])) + " Hz", juce::Rectangle<float> (x - 50, y - 18, 100, 14), juce::Justification::centred);
        }
    }
    if (! large)
    {
        g.setFont (font (12.0f));
        g.setColour (col::orange);
        g.drawText ("Mid", juce::Rectangle<float> (plot.getX() + 8, plot.getY() + 4, 30, 14), juce::Justification::left);
        g.setColour (col::magenta);
        g.drawText ("Side", juce::Rectangle<float> (plot.getX() + 40, plot.getY() + 4, 36, 14), juce::Justification::left);
    }

    // low-band waveform, last 2 s
    auto wr = wave.toFloat();
    g.setColour (col::text3);
    g.setFont (font (12.0f));
    g.drawText (juce::String (juce::CharPointer_UTF8 ("Low band 20\xe2\x80\x93" "150 Hz, last 2 s")), wr.removeFromTop (15), juce::Justification::left);
    drawScreen (g, wr, 6.0f);
    if (! t.lowWave.empty())
    {
        float peak = 1.0e-4f;
        for (auto s : t.lowWave)
            peak = std::max (peak, std::abs (s));
        const int cols = (int) wr.getWidth();
        const size_t per = std::max<size_t> (1, t.lowWave.size() / (size_t) std::max (1, cols));
        g.setColour (col::blue.withAlpha (0.8f));
        for (int x = 0; x < cols; ++x)
        {
            float mn = 0, mx = 0;
            for (size_t i = (size_t) x * per; i < std::min (t.lowWave.size(), (size_t) (x + 1) * per); ++i)
            {
                mn = std::min (mn, t.lowWave[i]);
                mx = std::max (mx, t.lowWave[i]);
            }
            const float cy = wr.getCentreY(), h = wr.getHeight() * 0.45f / peak;
            g.drawVerticalLine ((int) wr.getX() + x, cy - mx * h, cy - mn * h + 1);
        }
    }

    // readouts
    const auto lm = t.lowMono;
    const double subRef = ctx.refs.target().count > 0 ? ctx.refs.target().subToBass : std::numeric_limits<double>::quiet_NaN();
    const float w = (stats.getWidth() - 18.0f) / 4.0f;
    auto s = stats.toFloat().withTrimmedTop (6);
    const auto bar = [this] (float f) { return large ? f : -1.0f; }; // the bars only in the big view (mockup v38)
    drawStatBox (g, s.removeFromLeft (w), tr ("Correlation") + " <" + juce::String (juce::roundToInt (mono)), juce::String (lm.correlation, 2), "", lm.correlation >= 0.8 ? col::ok : (lm.correlation >= 0.5 ? col::warn : col::bad),
                 bar ((float) (lm.correlation + 1.0) * 0.5f), BarStyle::ok);
    s.removeFromLeft (6);
    drawStatBox (g, s.removeFromLeft (w), tr ("Mono loss") + " <" + juce::String (juce::roundToInt (mono)), fmtMinus (lm.monoLossDb), "dB", lm.monoLossDb >= -1 ? col::ok : col::warn,
                 bar ((float) -lm.monoLossDb / 6.0f), BarStyle::ok);
    s.removeFromLeft (6);
    drawStatBox (g, s.removeFromLeft (w), "Sub / Bass", fmtSigned (std::isnan (subRef) ? t.subToBass : t.subToBass - subRef), std::isnan (subRef) ? "dB" : "dB vs ref", std::isnan (subRef) ? col::text : col::warn,
                 bar ((float) (t.subToBass + 6.0) / 30.0f), BarStyle::blue);
    s.removeFromLeft (6);
    drawStatBox (g, s, tr ("Peak asymmetry"), fmtSigned (t.asymmetry, 0), "%", col::text, bar ((float) std::abs (t.asymmetry) / 20.0f), BarStyle::blue);
}

// ---- Stereo ---------------------------------------------------------------------------------------------
StereoPanel::StereoPanel (Context& c, bool lg) : ctx (c), large (lg) {}

void StereoPanel::paint (juce::Graphics& g)
{
    markPanel (*this);
    drawPanel (g, getLocalBounds().toFloat());
    const auto& t = viewTap (ctx);
    paintPanelHeader (g, getLocalBounds(), tr ("Stereo##panel"), {}, 0, Icon::stereo);
    g.setColour (col::text3);
    g.setFont (font (12.5f));
    const auto bal = t.balanceDb;
    g.drawText (tr ("Balance L/R") + "  " + juce::String (std::abs (bal), 1) + " dB " + (bal >= 0 ? "R" : "L"), getLocalBounds().removeFromTop (32).reduced (12, 0), juce::Justification::centredRight);

    auto r = getLocalBounds().withTrimmedTop (36).reduced (10, 6);
    const float sz = std::min ((float) r.getHeight(), large ? r.getWidth() * 0.5f : r.getWidth() * 0.42f);
    drawVectorscope (g, r.removeFromLeft ((int) sz).toFloat().withHeight (sz), t.scope);
    r.removeFromLeft (12);

    g.setColour (col::text3);
    g.setFont (font (12.0f));
    if (large)
        r.removeFromTop (4);
    auto corrHead = r.removeFromTop (large ? 20 : 16);
    g.drawText (large ? tr ("Correlation, whole band") : tr ("Correlation"), corrHead, juce::Justification::left);
    const double bc = t.broadShort.correlation;
    g.setColour (large ? (bc >= 0.5 ? col::ok : (bc >= 0.0 ? col::warn : col::bad)) : col::text);
    g.setFont (font (large ? 14.0f : 13.0f, true));
    g.drawText (fmtSigned (bc, 2), corrHead, juce::Justification::right);
    if (large)
        r.removeFromTop (4);
    drawCorrelation (g, r.removeFromTop (16).toFloat(), bc);
    g.setColour (col::text3);
    g.setFont (font (12.0f));
    auto scale = r.removeFromTop (14);
    g.drawText (fmtMinus (-1, 0), scale, juce::Justification::left);
    g.drawText ("0", scale, juce::Justification::centred);
    g.drawText ("+1", scale, juce::Justification::right);
    r.removeFromTop (large ? 18 : 6);

    // per-band table (mockup v38: larger numbers in the big view)
    static const char* names[] = { "< 150 Hz", "150\xe2\x80\x93" "500", "0.5\xe2\x80\x93" "4 kHz", "> 4 kHz" };
    const int colW[] = { r.getWidth() - 52 - 56 - 72, 52, 56, 72 };
    auto head = r.removeFromTop (20);
    g.setColour (col::text3);
    const char* heads[] = { "Band", "Corr", "Width", "Mono loss##table" };
    for (int c = 0; c < 4; ++c)
        g.drawText (tr (heads[c]), head.removeFromLeft (colW[c]), c == 0 ? juce::Justification::left : juce::Justification::right);
    g.setColour (col::line);
    g.drawHorizontalLine (head.getBottom(), (float) r.getX(), (float) r.getRight());
    const int rowH = std::max (20, std::min (large ? 32 : 28, r.getHeight() / 4));
    for (int b = 0; b < analysis::numStereoBands; ++b)
    {
        const auto& s = t.bandsShort[(size_t) b];
        auto row = r.removeFromTop (rowH);
        g.setColour (col::text);
        g.setFont (font (large ? 13.5f : 12.5f, true));
        g.drawText (juce::String (juce::CharPointer_UTF8 (names[b])), row.removeFromLeft (colW[0]), juce::Justification::left);
        g.setColour (s.correlation >= 0.5 ? col::ok : (s.correlation >= 0.0 ? col::warn : col::bad));
        g.drawText (fmtSigned (s.correlation, 2), row.removeFromLeft (colW[1]), juce::Justification::right);
        g.setColour (col::text);
        g.drawText (juce::String (juce::roundToInt (s.widthPercent)) + "%", row.removeFromLeft (colW[2]), juce::Justification::right);
        g.setColour (s.monoLossDb >= -1.0 ? col::ok : (s.monoLossDb >= -3.0 ? col::warn : col::bad));
        g.drawText (fmtMinus (s.monoLossDb) + " dB", row.removeFromLeft (colW[3]), juce::Justification::right);
        g.setColour (col::line);
        g.drawHorizontalLine (row.getBottom(), (float) r.getX(), (float) r.getRight());
    }
}

// ---- Eyes view -------------------------------------------------------------------------------------------
EyesView::EyesView (Context& c) : ctx (c), autoMatch (c), tonal (c), loudness (c), checks (c, false), lowEnd (c, false), stereo (c, false)
{
    for (auto* p : std::initializer_list<juce::Component*> { &autoMatch, &tonal, &loudness, &checks, &lowEnd, &stereo })
        addAndMakeVisible (p);
}

void EyesView::setMedium (bool m)
{
    medium = m;
    lowEnd.setVisible (! m);
    stereo.setVisible (! m);
    resized();
}

void EyesView::resized()
{
    auto r = getLocalBounds();
    const int gap = 8;
    // Auto match strip with the current reference (mockup v11)
    autoMatch.setBounds (r.removeFromTop (42));
    r.removeFromTop (gap);
    if (medium)
    {
        auto right = r.removeFromRight (r.getWidth() * 30 / 100);
        checks.setBounds (right.withTrimmedLeft (gap));
        tonal.setBounds (r.removeFromTop (r.getHeight() / 2 - gap / 2));
        r.removeFromTop (gap);
        loudness.setBounds (r);
        return;
    }
    auto right = r.removeFromRight (r.getWidth() * 245 / 1000);
    checks.setBounds (right.withTrimmedLeft (gap));
    auto top = r.removeFromTop (r.getHeight() * 54 / 100);
    r.removeFromTop (gap);
    tonal.setBounds (top.removeFromLeft (top.getWidth() / 2 - gap / 2));
    top.removeFromLeft (gap);
    loudness.setBounds (top);
    lowEnd.setBounds (r.removeFromLeft (r.getWidth() / 2 - gap / 2));
    r.removeFromLeft (gap);
    stereo.setBounds (r);
}

void EyesView::update()
{
    for (auto* p : std::initializer_list<juce::Component*> { &tonal, &loudness, &checks, &lowEnd, &stereo })
        p->repaint();
}
} // namespace mm::ui
