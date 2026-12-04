#include "ui/SpectrumPanel.h"
#include "ui/Locale.h"
#include "ui/ModuleEditors.h"
#include "ui/PreCleanUi.h"

#include "reference/TrackAnalysis.h"
#include "state/Parameters.h"

namespace mm::ui
{
namespace
{
constexpr double fMin = 20.0, fMax = 20000.0;
constexpr float specTop = -6.0f, specBottom = -90.0f, eqRange = 18.0f;

juce::String noteName (double f)
{
    static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const double n = 12.0 * std::log2 (f / 440.0) + 69.0;
    const int r = juce::roundToInt (n);
    const int cents = juce::roundToInt ((n - r) * 100.0);
    return juce::String (names[((r % 12) + 12) % 12]) + juce::String (r / 12 - 1) + " " + fmtSigned (cents, 0).replace ("+", "+") + " ct";
}

juce::String hz (double f) { return f >= 1000.0 ? juce::String (f / 1000.0, f >= 10000.0 ? 1 : 2) + " kHz" : juce::String (f, 1) + " Hz"; }

/** Interpolates a curve given at the stored 1/24-octave grid. */
float atGrid (const std::vector<float>& v, double f)
{
    const auto& g = reference::spectrumFreqs();
    if (v.size() != g.size())
        return 0.0f;
    const double pos = std::log (f / g.front()) / std::log (g.back() / g.front()) * (double) (g.size() - 1);
    const int i = juce::jlimit (0, (int) g.size() - 2, (int) pos);
    const double t = juce::jlimit (0.0, 1.0, pos - i);
    return (float) (v[(size_t) i] * (1.0 - t) + v[(size_t) i + 1] * t);
}
} // namespace

// ==================================================================================================
class SpectrumPanel::Plot final : public juce::Component
{
public:
    explicit Plot (Context& c, bool comp) : ctx (c), compact (comp) { setRepaintsOnMouseActivity (false); }

    float xOf (double f) const { return (float) (std::log (f / fMin) / std::log (fMax / fMin)) * plotArea().getWidth() + plotArea().getX(); }
    double fOf (float x) const { return fMin * std::pow (fMax / fMin, (x - plotArea().getX()) / plotArea().getWidth()); }
    float ySpec (float db) const { auto p = plotArea(); return p.getY() + (specTop - db) / (specTop - specBottom) * p.getHeight(); }
    float yEq (double db) const { auto p = plotArea(); return p.getCentreY() - (float) db / eqRange * p.getHeight() * 0.5f; }
    double eqOfY (float y) const { auto p = plotArea(); return (p.getCentreY() - y) / (p.getHeight() * 0.5f) * eqRange; }

    juce::Rectangle<float> plotArea() const
    {
        auto r = getLocalBounds().toFloat();
        r.removeFromLeft (compact ? 4.0f : 34.0f);
        r.removeFromRight (compact ? 30.0f : 36.0f);
        r.removeFromBottom (compact ? 16.0f : 34.0f);
        r.removeFromTop (4.0f);
        return r;
    }

    void update()
    {
        if (++normCounter >= 15 || ourNorm.empty())
        {
            normCounter = 0;
            ourNorm = ctx.engine.outSpectrumNormalised();
        }
        target = ctx.refs.target();
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        if (inPreView())
        {
            paintPreClean (g);
            return;
        }
        const auto p = plotArea();
        g.setColour (col::sunk);
        g.fillRect (p);

        // grid and labels
        g.setFont (font (12.0f));
        for (double f : { 20.0, 30.0, 40.0, 50.0, 60.0, 80.0, 100.0, 200.0, 300.0, 400.0, 500.0, 600.0, 800.0, 1000.0, 2000.0, 3000.0, 4000.0, 5000.0, 6000.0, 8000.0, 10000.0, 20000.0 })
        {
            const float x = xOf (f);
            const bool major = f == 20.0 || f == 50.0 || f == 100.0 || f == 200.0 || f == 500.0 || f == 1000.0 || f == 2000.0 || f == 5000.0 || f == 10000.0 || f == 20000.0;
            g.setColour (major ? juce::Colour (0xff20252d) : juce::Colour (0xff181c22));
            g.drawVerticalLine ((int) x, p.getY(), p.getBottom());
            if (major && ! compact)
            {
                g.setColour (col::text2);
                const auto label = f >= 1000.0 ? juce::String ((int) (f / 1000.0)) + "k" : juce::String ((int) f);
                g.drawText (label, juce::Rectangle<float> (x - 20, p.getBottom() + 2, 40, 14), f == 20.0 ? juce::Justification::left : (f == 20000.0 ? juce::Justification::right : juce::Justification::centred));
            }
            else if (major && compact && (f == 20.0 || f == 100.0 || f == 1000.0 || f == 10000.0))
            {
                g.setColour (col::text2);
                g.drawText (f >= 1000.0 ? juce::String ((int) (f / 1000.0)) + "k" : juce::String ((int) f), juce::Rectangle<float> (x - 18, p.getBottom() + 1, 36, 14), juce::Justification::centred);
            }
        }
        const bool deltaView = ctx.delta && target.count > 0;
        for (int db = -84; db <= -12; db += 12)
        {
            const float y = ySpec ((float) db);
            g.setColour (juce::Colour (0xff1c2128));
            g.drawHorizontalLine ((int) y, p.getX(), p.getRight());
            if (! deltaView)
            {
                g.setColour (col::text2);
                g.drawText (fmtMinus (db, 0), juce::Rectangle<float> (p.getRight() + 3, y - 7, 32, 14), juce::Justification::left);
            }
        }
        // D-051: the spectrum shows the real signal only; the dB scale on the left belongs to the delta view
        if (! compact && deltaView)
            for (int db = -12; db <= 12; db += 6)
            {
                g.setColour (col::text2.withAlpha (db == 0 ? 1.0f : 0.8f));
                g.drawText (db == 0 ? juce::String ("0") : fmtSigned (db, 0), juce::Rectangle<float> (0, yEq (db) - 7, 30, 14), juce::Justification::right);
                if (deltaView)
                    g.drawText (db == 0 ? juce::String ("0") : fmtSigned (db, 0), juce::Rectangle<float> (p.getRight() + 3, yEq (db) - 7, 32, 14), juce::Justification::left);
            }

        g.saveState();
        g.reduceClipRegion (p.toNearestInt());
        const auto& snap = ctx.snap;
        const auto curve = [&] (const std::vector<float>& v, auto&& yf)
        {
            juce::Path path;
            for (size_t i = 0; i < v.size() && i < snap.freqs.size(); ++i)
            {
                const float x = xOf (snap.freqs[i]), y = juce::jlimit (p.getY() - 20.0f, p.getBottom() + 20.0f, yf (v[i]));
                if (i == 0)
                    path.startNewSubPath (x, y);
                else
                    path.lineTo (x, y);
            }
            return path;
        };
        const auto pick = [&] (const analysis::TapView& t) -> const std::vector<float>&
        {
            return ctx.spectrumMode == 1 ? t.specAvg : (ctx.spectrumMode == 2 ? t.specPeak : t.specRt);
        };
        const float tiltNow = ctx.engine.tilt.load();
        const auto tiltTerm = [&] (double f) { return (float) ((tiltNow - 3.0103) * std::log2 (f / 1000.0)); };

        if (! deltaView)
        {
            // reference corridor and target, aligned to our level
            if (target.count > 0 && ! ourNorm.empty() && ! snap.out.specAvg.empty())
            {
                double off = 0.0;
                int n = 0;
                for (size_t i = 0; i < snap.freqs.size(); ++i)
                    if (snap.freqs[i] >= 100.0 && snap.freqs[i] <= 10000.0)
                    {
                        off += snap.out.specAvg[i] - (atGrid (ourNorm, snap.freqs[i]) + tiltTerm (snap.freqs[i]));
                        ++n;
                    }
                off /= std::max (1, n);
                juce::Path band, mid;
                std::vector<juce::Point<float>> lows;
                for (size_t i = 0; i < snap.freqs.size(); i += 2)
                {
                    const double f = snap.freqs[i];
                    const float x = xOf (f), t = tiltTerm (f) + (float) off;
                    const float hi = ySpec (atGrid (target.high, f) + t), lo = ySpec (atGrid (target.low, f) + t), m = ySpec (atGrid (target.spectrum, f) + t);
                    if (i == 0)
                    {
                        band.startNewSubPath (x, hi);
                        mid.startNewSubPath (x, m);
                    }
                    else
                    {
                        band.lineTo (x, hi);
                        mid.lineTo (x, m);
                    }
                    lows.push_back ({ x, lo });
                }
                for (auto it = lows.rbegin(); it != lows.rend(); ++it)
                    band.lineTo (*it);
                band.closeSubPath();
                g.setColour (col::blue.withAlpha (0.22f));
                g.fillPath (band);
                juce::Path dashed;
                const float dashes[] = { 5.0f, 4.0f };
                juce::PathStrokeType (1.2f).createDashedStroke (dashed, mid, dashes, 2);
                g.setColour (juce::Colours::white.withAlpha (0.55f));
                g.fillPath (dashed);
            }
            const auto specY = [&] (float v) { return ySpec (v); };
            if ((ctx.tap == 0 || ctx.tap == 2) && ! pick (snap.in).empty())
            {
                g.setColour (juce::Colour (0xff5f86b8).withAlpha (0.85f));
                g.strokePath (curve (pick (snap.in), specY), juce::PathStrokeType (1.4f));
            }
            if ((ctx.tap == 1 || ctx.tap == 2) && ! pick (snap.out).empty())
            {
                if (ctx.spectrumMode == 0 && ! snap.out.specPeak.empty())
                {
                    g.setColour (col::orange.withAlpha (0.35f));
                    g.strokePath (curve (snap.out.specPeak, specY), juce::PathStrokeType (1.0f));
                }
                auto path = curve (pick (snap.out), specY);
                auto fill = path;
                fill.lineTo (p.getRight(), p.getBottom());
                fill.lineTo (p.getX(), p.getBottom());
                fill.closeSubPath();
                g.setColour (col::orange.withAlpha (0.07f));
                g.fillPath (fill);
                g.setColour (col::orange);
                g.strokePath (path, juce::PathStrokeType (1.8f));
            }
        }
        else
        {
            // delta view: our average minus the target, corridor around zero (spec 7.2)
            juce::Path band, d;
            std::vector<juce::Point<float>> lows;
            for (size_t i = 0; i < reference::spectrumFreqs().size(); ++i)
            {
                const double f = reference::spectrumFreqs()[i];
                const float x = xOf (f);
                const float hi = yEq (target.high[i] - target.spectrum[i]), lo = yEq (target.low[i] - target.spectrum[i]);
                const float v = ourNorm.size() == target.spectrum.size() ? yEq (ourNorm[i] - target.spectrum[i]) : yEq (0);
                if (i == 0)
                {
                    band.startNewSubPath (x, hi);
                    d.startNewSubPath (x, v);
                }
                else
                {
                    band.lineTo (x, hi);
                    d.lineTo (x, v);
                }
                lows.push_back ({ x, lo });
            }
            for (auto it = lows.rbegin(); it != lows.rend(); ++it)
                band.lineTo (*it);
            band.closeSubPath();
            g.setColour (col::blue.withAlpha (0.22f));
            g.fillPath (band);
            g.setColour (col::text3);
            g.drawHorizontalLine ((int) yEq (0), p.getX(), p.getRight());
            g.setColour (col::orange);
            g.strokePath (d, juce::PathStrokeType (2.0f));
        }

        // cursor readout with the nearest note for 20-500 Hz (spec 5.1)
        if (cursor.has_value() && p.contains (*cursor))
        {
            const double f = fOf (cursor->x);
            g.setColour (col::text.withAlpha (0.45f));
            const float dashes[] = { 3.0f, 3.0f };
            g.drawDashedLine (juce::Line<float> (cursor->x, p.getY(), cursor->x, p.getBottom()), dashes, 2, 1.0f);
            float level = 0.0f;
            const auto& v = pick (snap.out);
            if (! v.empty())
            {
                const double pos = std::log (f / fMin) / std::log (fMax / fMin) * (double) (v.size() - 1);
                level = v[(size_t) juce::jlimit (0, (int) v.size() - 1, juce::roundToInt (pos))];
                g.setColour (juce::Colours::white);
                g.fillEllipse (cursor->x - 4, ySpec (level) - 4, 8, 8);
            }
            const auto t1 = hz (f) + (f <= 500.0 ? juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + noteName (f) : juce::String());
            const auto t2 = fmtMinus (level) + " dB (out)";
            juce::Rectangle<float> box (cursor->x + 10, std::max (p.getY() + 4, ySpec (level) - 46), 160, 38);
            if (box.getRight() > p.getRight())
                box.setX (cursor->x - 170);
            g.setColour (col::tipBg);
            g.fillRoundedRectangle (box, 6.0f);
            g.setColour (col::tipText);
            g.setFont (font (12.0f, true));
            g.drawText (t1, box.reduced (8, 4).removeFromTop (15), juce::Justification::left);
            g.setColour (juce::Colour (0xff3b414c));
            g.setFont (font (12.0f));
            g.drawText (t2, box.reduced (8, 4).withTrimmedTop (16), juce::Justification::left);
        }
        g.restoreState();

        // tonal band strip
        if (! compact)
        {
            const float y = p.getBottom() + 17;
            for (int b = 0; b < analysis::numTonalBands; ++b)
            {
                const float x0 = xOf (analysis::tonalEdges[b]) + 1, x1 = xOf (analysis::tonalEdges[b + 1]) - 1;
                g.setColour (col::panel2);
                g.fillRect (juce::Rectangle<float> (x0, y, x1 - x0, 15));
                g.setColour (col::text2);
                g.setFont (font (12.0f));
                g.drawText (analysis::tonalBandName (b), juce::Rectangle<float> (x0, y, x1 - x0, 15), juce::Justification::centred);
            }
        }
    }


    // ---- D-062 Pre-Clean view (mockup v28) ----------------------------------------------------------
    std::function<bool()> preView;
    bool inPreView() const { return preView && preView(); }
    float yPc (double db) const { auto p = plotArea(); return p.getY() + (float) ((3.0 - db) / 12.0) * p.getHeight(); }
    double dbOfYPc (float y) const { auto p = plotArea(); return 3.0 - (y - p.getY()) / p.getHeight() * 12.0; }
    const std::vector<float>& pickOf (const analysis::TapView& t) const { return ctx.spectrumMode == 1 ? t.specAvg : (ctx.spectrumMode == 2 ? t.specPeak : t.specRt); }

    std::array<juce::Point<float>, 3> handles {};
    std::array<juce::Rectangle<float>, 2> markerRects {};
    std::array<double, 2> markerFreq {};
    int dragBand = -1;

    static const char* freqId (int band) { return band == 0 ? "pc_sub_freq" : (band == 1 ? "pc_mud_freq" : "pc_fizz_freq"); }
    static const char* cutId (int band) { return band == 1 ? "pc_mud_cut" : "pc_fizz_cut"; }
    void gesture (const char* id, int stage, float value = 0.0f)
    {
        if (auto* prm = ctx.apvts.getParameter (id))
        {
            if (stage == 0)
                prm->beginChangeGesture();
            else if (stage == 1)
                prm->setValueNotifyingHost (prm->convertTo0to1 (value));
            else
                prm->endChangeGesture();
        }
    }
    int handleAt (juce::Point<float> pos) const
    {
        int best = -1;
        float d = 13.0f;
        for (int i = 0; i < 3; ++i)
            if (handles[(size_t) i].getDistanceFrom (pos) < d)
            {
                d = handles[(size_t) i].getDistanceFrom (pos);
                best = i;
            }
        return best;
    }

    void paintPreClean (juce::Graphics& g)
    {
        using namespace preclean;
        const auto p = plotArea();
        const bool on = ctx.param ("in_on") >= 0.5f;
        const auto s = settings (ctx);
        const double fs = sampleRate (ctx);
        const auto u8 = [] (const char* t) { return juce::String (juce::CharPointer_UTF8 (t)); };
        g.setColour (col::sunk);
        g.fillRect (p);

        g.setFont (font (12.0f));
        for (double f : { 20.0, 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0, 20000.0 })
        {
            const float x = xOf (f);
            g.setColour (juce::Colour (0xff1a1e25));
            g.drawVerticalLine ((int) x, p.getY(), p.getBottom());
            g.setColour (col::text2);
            const auto label = f >= 1000.0 ? juce::String ((int) (f / 1000.0)) + "k" : juce::String ((int) f);
            g.drawText (label, juce::Rectangle<float> (x - 20, p.getBottom() + 2, 40, 14), f == 20.0 ? juce::Justification::left : (f == 20000.0 ? juce::Justification::right : juce::Justification::centred));
        }
        const float dash[] = { 4.0f, 3.0f };
        for (int db : { 0, -3, -6, -9 })
        {
            const float y = yPc (db);
            g.setColour (db == 0 ? juce::Colour (0xff3a404c) : juce::Colour (0xff1b1f26));
            if (db == 0)
                g.drawDashedLine ({ p.getX(), y, p.getRight(), y }, dash, 2, 1.0f);
            else
                g.drawHorizontalLine ((int) y, p.getX(), p.getRight());
            g.setColour (col::text2);
            g.drawText (db == 0 ? juce::String ("0") : fmtMinus (db, 0), juce::Rectangle<float> (0, y - 7, 30, 14), juce::Justification::right);
        }
        for (int db : { -24, -48, -72 })
        {
            g.setColour (col::text3);
            g.drawText (fmtMinus (db, 0), juce::Rectangle<float> (p.getRight() + 3, ySpec ((float) db) - 7, 32, 14), juce::Justification::left);
        }

        g.saveState();
        g.reduceClipRegion (p.toNearestInt());
        // the zones: where each band may work, and the depth limits
        const auto zone = [&] (double lo, double hi, juce::Colour c, const char* name, double lim)
        {
            const float xa = std::max (p.getX(), xOf (lo)), xb = xOf (hi);
            g.setColour (c.withAlpha (on ? 0.085f : 0.04f));
            g.fillRect (juce::Rectangle<float> (xa, p.getY(), xb - xa, p.getHeight()));
            const float d2[] = { 2.0f, 3.0f };
            g.setColour (c.withAlpha (0.35f));
            g.drawDashedLine ({ xa, p.getY(), xa, p.getBottom() }, d2, 2, 1.0f);
            g.drawDashedLine ({ xb, p.getY(), xb, p.getBottom() }, d2, 2, 1.0f);
            g.setColour (c.withAlpha (0.9f));
            g.setFont (semibold (11.5f));
            g.drawText (name, juce::Rectangle<float> (xa, p.getBottom() - 17.0f, xb - xa, 14.0f), juce::Justification::centred, false);
            if (lim < 0.0)
            {
                g.setColour (c.withAlpha (0.8f));
                g.drawDashedLine ({ xa, yPc (lim), xb, yPc (lim) }, dash, 2, 1.2f);
                g.setFont (font (11.0f));
                g.drawText ("max " + fmtMinus (lim, 1) + " dB", juce::Rectangle<float> (xa, yPc (lim) + 1.0f, xb - xa - 3.0f, 13.0f), juce::Justification::right, false);
            }
        };
        zone (18.0, 35.0, subColour, "SUB", 0.0);
        zone (130.0, 450.0, mudColour, "MUD", -dsp::PreClean::mudCutMax);
        zone (2200.0, 6500.0, fizzColour, "FIZZ", -dsp::PreClean::fizzCutMax);

        // the spectrum at the input of the module and the output it makes (input + trim + filters)
        const auto& snap = ctx.snap;
        const auto& inSpec = pickOf (snap.in);
        const bool aut = ctx.param ("pc_trim_auto") >= 0.5f;
        const float trimDb = on ? (aut ? ctx.proc.getChain().getPreClean().autoTrimDb() : ctx.param ("in_trim")) : 0.0f;
        if (! inSpec.empty() && inSpec.size() == snap.freqs.size())
        {
            juce::Path inPath, outPath;
            for (size_t i = 0; i < inSpec.size(); ++i)
            {
                const double f = snap.freqs[i];
                const float x = xOf (f);
                const float yi = juce::jlimit (p.getY() - 20.0f, p.getBottom() + 20.0f, ySpec (inSpec[i]));
                const float yo = juce::jlimit (p.getY() - 20.0f, p.getBottom() + 20.0f, ySpec (inSpec[i] + trimDb + (on ? (float) response (ctx, f) : 0.0f)));
                if (i == 0)
                {
                    inPath.startNewSubPath (x, yi);
                    outPath.startNewSubPath (x, yo);
                }
                else
                {
                    inPath.lineTo (x, yi);
                    outPath.lineTo (x, yo);
                }
            }
            if (ctx.tap == 0 || ctx.tap == 2)
            {
                auto fill = inPath;
                fill.lineTo (p.getRight(), p.getBottom());
                fill.lineTo (p.getX(), p.getBottom());
                fill.closeSubPath();
                g.setGradientFill (juce::ColourGradient (col::text3.withAlpha (0.32f), 0.0f, p.getY(), col::text3.withAlpha (0.04f), 0.0f, p.getBottom(), false));
                g.fillPath (fill);
                g.setColour (col::text3.withAlpha (0.55f));
                g.strokePath (inPath, juce::PathStrokeType (1.0f));
            }
            if (ctx.tap == 1 || ctx.tap == 2)
            {
                g.setColour (col::orange.withAlpha (on ? 0.95f : 0.6f));
                g.strokePath (outPath, juce::PathStrokeType (1.6f));
            }
        }

        // the Side Low-Cut (sides only)
        if (s.sideLowCut)
        {
            juce::Path side;
            for (int i = 0; i <= 160; ++i)
            {
                const double f = fMin * std::pow (60.0, i / 160.0); // to 1.2 kHz
                const float x = xOf (f), y = juce::jmin (p.getBottom() + 4.0f, yPc (response (ctx, f, true)));
                if (i == 0)
                    side.startNewSubPath (x, y);
                else
                    side.lineTo (x, y);
            }
            juce::Path dashed;
            const float d3[] = { 5.0f, 3.0f };
            juce::PathStrokeType (1.6f).createDashedStroke (dashed, side, d3, 2);
            g.setColour (sideColour.withAlpha (on ? 0.95f : 0.45f));
            g.fillPath (dashed);
            g.setFont (font (11.5f));
            g.drawText ("Side 85 Hz", juce::Rectangle<float> (xOf (85.0) + 6.0f, yPc (-6.8) - 7.0f, 90.0f, 14.0f), juce::Justification::left);
        }

        // the curve of the module
        juce::Path curve, fill;
        fill.startNewSubPath (p.getX(), yPc (0.0));
        for (int i = 0; i <= 260; ++i)
        {
            const double f = fMin * std::pow (fMax / fMin, i / 260.0);
            const float x = xOf (f), y = juce::jmin (p.getBottom() + 4.0f, yPc (response (ctx, f)));
            if (i == 0)
                curve.startNewSubPath (x, y);
            else
                curve.lineTo (x, y);
            fill.lineTo (x, y);
        }
        fill.lineTo (p.getRight(), yPc (0.0));
        fill.closeSubPath();
        if (on)
        {
            g.setColour (col::text.withAlpha (0.07f));
            g.fillPath (fill);
            g.setColour (col::text);
            g.strokePath (curve, juce::PathStrokeType (2.2f));
        }
        else
        {
            juce::Path dashed;
            const float d4[] = { 5.0f, 4.0f };
            juce::PathStrokeType (1.6f).createDashedStroke (dashed, curve, d4, 2);
            g.setColour (juce::Colour (0xff8a93a2));
            g.fillPath (dashed);
        }

        // the loudest resonance in each zone: a click sets the frequency of the band
        const int listening = ctx.preCleanListening();
        markerRects = {};
        const auto& avg = snap.in.specAvg.empty() ? inSpec : snap.in.specAvg;
        for (int k = 0; k < 2; ++k)
        {
            markerFreq[(size_t) k] = on && listening == 0 ? resonance (avg, snap.freqs, k == 0 ? 130.0 : 2200.0, k == 0 ? 450.0 : 6500.0) : 0.0;
            const double f = markerFreq[(size_t) k];
            if (f <= 0.0)
                continue;
            size_t i = 0;
            while (i + 1 < snap.freqs.size() && snap.freqs[i] < f)
                ++i;
            const float x = xOf (f), y = juce::jlimit (p.getY() + 24.0f, p.getBottom(), ySpec (avg[i]) - 8.0f);
            juce::Path tri;
            tri.addTriangle (x - 5.0f, y - 7.0f, x + 5.0f, y - 7.0f, x, y);
            g.setColour (col::yellow);
            g.fillPath (tri);
            g.setFont (font (11.0f));
            const auto t = f >= 1000.0 ? juce::String (f / 1000.0, 1) + " kHz" : juce::String (juce::roundToInt (f)) + " Hz";
            g.drawText (t, juce::Rectangle<float> (x - 30.0f, y - 21.0f, 60.0f, 13.0f), juce::Justification::centred);
            markerRects[(size_t) k] = juce::Rectangle<float> (x - 30.0f, y - 22.0f, 60.0f, 24.0f);
        }

        // Auto-Listen: only the band around the held frequency plays
        if (listening != 0)
        {
            const double f = listening == 1 ? s.mudFreq : s.fizzFreq;
            const auto c = listening == 1 ? mudColour : fizzColour;
            const float xa = xOf (f / 1.33), xb = xOf (f * 1.33);
            g.setColour (juce::Colour (0xff0b0c0f).withAlpha (0.72f));
            g.fillRect (juce::Rectangle<float> (p.getX(), p.getY(), xa - p.getX(), p.getHeight()));
            g.fillRect (juce::Rectangle<float> (xb, p.getY(), p.getRight() - xb, p.getHeight()));
            g.setColour (c);
            g.drawRect (juce::Rectangle<float> (xa, p.getY(), xb - xa, p.getHeight()), 1.5f);
            const auto bp = dsp::Coeffs::bandpass (fs, f, 3.0);
            juce::Path bpPath;
            for (int i = 0; i <= 120; ++i)
            {
                const double ff = f / 4.0 * std::pow (16.0, i / 120.0);
                const float x = xOf (ff), y = juce::jmin (p.getBottom() + 4.0f, yPc (bp.magnitudeDb (fs, ff)));
                if (i == 0)
                    bpPath.startNewSubPath (x, y);
                else
                    bpPath.lineTo (x, y);
            }
            g.strokePath (bpPath, juce::PathStrokeType (2.0f));
            const auto t = tr ("Listening") + " " + (f >= 1000.0 ? juce::String (f / 1000.0, 1) + " kHz" : juce::String (juce::roundToInt (f)) + " Hz") + u8 (" \xc2\xb7 ") + tr ("release to cut");
            const float w = juce::GlyphArrangement::getStringWidth (font (12.0f, true), t) + 44.0f;
            juce::Rectangle<float> badge (juce::jlimit (p.getX() + 4.0f, p.getRight() - w - 4.0f, (xa + xb) * 0.5f - w * 0.5f), p.getY() + 18.0f, w, 24.0f);
            g.setColour (c);
            g.fillRoundedRectangle (badge, 12.0f);
            g.setColour (col::tipText);
            const float hx = badge.getX() + 12.0f, hy = badge.getY() + 4.0f;
            juce::Path arc;
            arc.addCentredArc (hx + 7.0f, hy + 7.5f, 6.0f, 6.0f, 0.0f, -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi, true);
            g.strokePath (arc, juce::PathStrokeType (1.7f));
            g.fillRoundedRectangle (hx, hy + 7.0f, 3.6f, 6.5f, 1.2f);
            g.fillRoundedRectangle (hx + 10.4f, hy + 7.0f, 3.6f, 6.5f, 1.2f);
            g.setFont (font (12.0f, true));
            g.drawText (t, badge.withTrimmedLeft (32.0f), juce::Justification::centredLeft);
        }

        // the handles
        handles[0] = { xOf (s.subFreq), yPc (-3.0) };
        handles[1] = { xOf (s.mudFreq), yPc (s.mudCut) };
        handles[2] = { xOf (s.fizzFreq), yPc (s.fizzCut) };
        const auto hz1 = [] (double f) { return f >= 1000.0 ? juce::String (f / 1000.0, 1) + " kHz" : juce::String (juce::roundToInt (f)) + " Hz"; };
        const juce::String labels[] = { "Sub " + hz1 (s.subFreq), "Mud " + hz1 (s.mudFreq) + " " + fmtMinus (s.mudCut, 1) + " dB",
                                        "Fizz " + hz1 (s.fizzFreq) + " " + fmtMinus (s.fizzCut, 1) + " dB" };
        const juce::Colour colours[] = { subColour, mudColour, fizzColour };
        for (int i = 0; i < 3; ++i)
        {
            const auto h = handles[(size_t) i];
            const bool big = (i == 1 && listening == 1) || (i == 2 && listening == 2) || dragBand == i;
            const auto c = on ? colours[i] : juce::Colour (0xff5b6270);
            const float r = big ? 8.0f : 6.5f;
            g.setColour (c);
            g.fillEllipse (h.x - r, h.y - r, 2 * r, 2 * r);
            g.setColour (col::sunk);
            g.drawEllipse (h.x - r, h.y - r, 2 * r, 2 * r, 2.0f);
            if (big)
            {
                g.setColour (colours[i].withAlpha (0.5f));
                g.drawEllipse (h.x - 13.0f, h.y - 13.0f, 26.0f, 26.0f, 2.0f);
            }
            g.setFont (font (11.5f, true));
            const float w = juce::GlyphArrangement::getStringWidth (font (11.5f, true), labels[i]) + 14.0f;
            juce::Rectangle<float> box (juce::jlimit (p.getX() + 2.0f, p.getRight() - w - 2.0f, h.x - w * 0.5f), h.y + 12.0f, w, 18.0f);
            if (box.getBottom() > p.getBottom() - 18.0f)
                box.setY (h.y - 32.0f);
            g.setColour (col::sunk);
            g.fillRoundedRectangle (box, 4.0f);
            g.setColour (on ? colours[i] : col::line2);
            g.drawRoundedRectangle (box, 4.0f, 1.0f);
            g.setColour (col::text);
            g.drawText (labels[i], box, juce::Justification::centred);
        }
        g.restoreState();

        // legend in place of the tonal band strip
        auto lg = juce::Rectangle<float> (p.getX(), p.getBottom() + 17.0f, p.getWidth(), 15.0f);
        g.setFont (font (12.0f));
        const auto item = [&] (int kind, juce::Colour c, const juce::String& t)
        {
            const float w = juce::GlyphArrangement::getStringWidth (font (12.0f), t) + 30.0f;
            auto cell = lg.removeFromLeft (w);
            if (kind == 0)
            {
                g.setColour (c.withAlpha (0.4f));
                g.fillRect (cell.getX(), cell.getCentreY() - 5.0f, 12.0f, 10.0f);
            }
            else if (kind == 3)
            {
                juce::Path tri;
                tri.addTriangle (cell.getX() + 1.0f, cell.getCentreY() - 4.0f, cell.getX() + 11.0f, cell.getCentreY() - 4.0f, cell.getX() + 6.0f, cell.getCentreY() + 3.0f);
                g.setColour (c);
                g.fillPath (tri);
            }
            else
            {
                g.setColour (c);
                if (kind == 2)
                {
                    const float d5[] = { 4.0f, 2.0f };
                    g.drawDashedLine ({ cell.getX(), cell.getCentreY(), cell.getX() + 14.0f, cell.getCentreY() }, d5, 2, 1.6f);
                }
                else
                    g.fillRect (cell.getX(), cell.getCentreY() - 1.0f, 14.0f, 2.0f);
            }
            g.setColour (col::text2);
            g.drawText (t, cell.withTrimmedLeft (19.0f), juce::Justification::centredLeft);
        };
        item (0, col::text3, tr ("input"));
        item (1, col::orange, tr ("output"));
        item (1, col::text, tr ("Pre-Clean curve"));
        item (2, sideColour, tr ("Side low-cut"));
        item (3, col::yellow, tr ("loudest resonance"));
        g.setColour (col::text3);
        g.drawText (tr ("drag a dot: each band stays in its zone and only cuts"), lg, juce::Justification::centredRight, true);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! inPreView() || e.mods.isPopupMenu())
            return;
        for (int k = 0; k < 2; ++k)
            if (markerFreq[(size_t) k] > 0.0 && markerRects[(size_t) k].contains (e.position))
            {
                ctx.setParam (freqId (k + 1), (float) markerFreq[(size_t) k]);
                return;
            }
        dragBand = handleAt (e.position);
        if (dragBand < 0)
            return;
        gesture (freqId (dragBand), 0);
        if (dragBand > 0)
        {
            gesture (cutId (dragBand), 0);
            ctx.preCleanHold (dragBand);
        }
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! inPreView() || dragBand < 0)
            return;
        static const double lo[] = { 18.0, 130.0, 2200.0 }, hi[] = { 35.0, 450.0, 6500.0 };
        gesture (freqId (dragBand), 1, (float) juce::jlimit (lo[dragBand], hi[dragBand], fOf (e.position.x)));
        if (dragBand > 0)
        {
            const double lim = dragBand == 1 ? dsp::PreClean::mudCutMax : dsp::PreClean::fizzCutMax;
            gesture (cutId (dragBand), 1, (float) (std::round (juce::jlimit (0.0, lim, -dbOfYPc (e.position.y)) * 10.0) / 10.0));
        }
        repaint();
    }
    void mouseUp (const juce::MouseEvent&) override
    {
        if (dragBand < 0)
            return;
        gesture (freqId (dragBand), 2);
        if (dragBand > 0)
        {
            gesture (cutId (dragBand), 2);
            ctx.preCleanHold (0);
        }
        dragBand = -1;
        repaint();
    }
    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (! inPreView())
            return;
        const int h = handleAt (e.position);
        if (h == 0)
            ctx.setParam ("pc_sub_freq", 24.0f);
        else if (h > 0)
            ctx.setParam (cutId (h), 0.0f);
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        if (inPreView())
        {
            const bool overMarker = (markerFreq[0] > 0.0 && markerRects[0].contains (e.position)) || (markerFreq[1] > 0.0 && markerRects[1].contains (e.position));
            setMouseCursor (handleAt (e.position) >= 0 || overMarker ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
            cursor.reset();
            return;
        }
        cursor = e.position;
        setMouseCursor (juce::MouseCursor::CrosshairCursor);
        repaint();
    }
    void mouseExit (const juce::MouseEvent&) override
    {
        cursor.reset();
        repaint();
    }

    Context& ctx;
    bool compact;
    std::vector<float> ourNorm;
    reference::ReferenceTarget target;
    std::optional<juce::Point<float>> cursor;
    int normCounter = 0;
};

// ==================================================================================================
SpectrumPanel::SpectrumPanel (Context& c, bool comp) : ctx (c), compact (comp)
{
    plot = std::make_unique<Plot> (ctx, compact);
    plot->preView = [this] { return preCleanView(); };
    addAndMakeVisible (*plot);
    if (! compact)
    {
        // D-062: the Pre-Clean view switch and its In / Out choice (the same as Analyse)
        addChildComponent (pcView);
        addChildComponent (pcTap);
        setTip (pcView, "c:sp.pcview");
        setTip (pcTap, "c:sp.pcinout");
        pcView.onChange = [this] (int i)
        {
            ctx.preCleanView = i == 0;
            resized();
            repaint();
        };
        pcTap.onChange = [this] (int i) { ctx.tap = i == 0 ? 2 : (i == 1 ? 0 : 1); };
    }
    // the floating band panel over the graph was removed (D-043): it covered the curve and moved with
    // a dynamic band, so its delete cross could not be clicked. The Dyn EQ editor and the right click
    // on a point edit the band.
    if (compact)
    {
        addAndMakeVisible (modeCompact);
        addAndMakeVisible (smoothing);
        setTip (modeCompact, "c:sp.mode");
        setTip (smoothing, "c:sp.smooth");
        modeCompact.onChange = [this] (int i) { ctx.spectrumMode = i; };
    }
    else
    {
        for (juce::Component* w : { (juce::Component*) &mode, (juce::Component*) &fft, (juce::Component*) &smoothing, (juce::Component*) &tilt,
                                    (juce::Component*) &channel, (juce::Component*) &view })
            addAndMakeVisible (*w);
        setTip (mode, "c:sp.mode");
        setTip (fft, "c:sp.fft");
        setTip (smoothing, "c:sp.smooth");
        setTip (tilt, "c:sp.tilt");
        setTip (channel, "c:sp.chan");
        setTip (view, "c:sp.view");
        mode.onChange = [this] (int i) { ctx.spectrumMode = i; };
        view.onChange = [this] (int i) { ctx.delta = i == 1; };
        fft.addItemList ({ "FFT 4096", "FFT 8192", "FFT 16384" }, 1);
        tilt.addItemList ({ "Tilt 0 dB/oct", "Tilt 3 dB/oct", "Tilt 4.5 dB/oct" }, 1);
        channel.addItemList ({ "Left", "Right", "Mid", "Side", "Stereo" }, 1);
        fft.setSelectedId (ctx.engine.fftOrder.load() - 11, juce::dontSendNotification);
        tilt.setSelectedId (ctx.engine.tilt.load() < 1.0f ? 1 : (ctx.engine.tilt.load() < 4.0f ? 2 : 3), juce::dontSendNotification);
        channel.setSelectedId (ctx.engine.channel.load() + 1, juce::dontSendNotification);
        fft.onChange = [this] { applySettings(); };
        tilt.onChange = [this] { applySettings(); };
        channel.onChange = [this] { applySettings(); };
        // the Match EQ button was removed (mockup v18): Auto match sets the EQ from the references
    }
    smoothing.addItemList ({ compact ? "None" : "No smoothing", "1/12 oct", "1/6 oct", "1/3 oct", "1 oct" }, 1);
    smoothing.setSelectedId (ctx.engine.smoothing.load() + 1, juce::dontSendNotification);
    smoothing.onChange = [this] { applySettings(); };
}

SpectrumPanel::~SpectrumPanel() = default;

bool SpectrumPanel::preCleanSelected() const { return ! compact && ctx.selectedModule == cardPreClean; }
bool SpectrumPanel::preCleanView() const { return preCleanSelected() && ctx.preCleanView; }

void SpectrumPanel::applySettings()
{
    if (! compact)
    {
        ctx.engine.fftOrder = fft.getSelectedId() + 11;
        static const float tilts[] = { 0.0f, 3.0f, 4.5f };
        ctx.engine.tilt = tilts[juce::jlimit (0, 2, tilt.getSelectedId() - 1)];
        ctx.engine.channel = channel.getSelectedId() - 1;
    }
    ctx.engine.smoothing = smoothing.getSelectedId() - 1;
    auto* o = new juce::DynamicObject();
    o->setProperty ("fftOrder", ctx.engine.fftOrder.load());
    o->setProperty ("smoothing", ctx.engine.smoothing.load());
    o->setProperty ("tilt", ctx.engine.tilt.load());
    o->setProperty ("channel", ctx.engine.channel.load());
    ctx.settings.set ("analysis", juce::var (o));
}

void SpectrumPanel::update()
{
    if (preCleanSelected() != shownSelected || preCleanView() != shownPre)
    {
        resized();
        repaint();
    }
    if (preCleanSelected())
    {
        pcView.setSelected (ctx.preCleanView ? 0 : 1, false);
        pcTap.setSelected (ctx.tap == 2 ? 0 : (ctx.tap == 0 ? 1 : 2), false);
    }
    plot->update();
    mode.setSelected (ctx.spectrumMode, false);
    view.setSelected (ctx.delta ? 1 : 0, false);
    view.setEnabled (ctx.refs.target().count > 0);
    if (ctx.refs.target().count == 0)
        ctx.delta = false;
}

void SpectrumPanel::paint (juce::Graphics& g)
{
    drawPanel (g, getLocalBounds().toFloat());
    paintPanelHeader (g, getLocalBounds(), tr ("Spectrum"));
    if (compact || preCleanView())
        return;
    // legend
    if (legendArea.isEmpty())
        return;
    auto r = legendArea;
    const auto item = [&] (juce::Colour c, const juce::String& t, bool band = false)
    {
        auto cell = r.removeFromLeft (juce::roundToInt (juce::GlyphArrangement::getStringWidth (font (12.5f), t)) + 26);
        g.setColour (c);
        if (band)
            g.fillRoundedRectangle (juce::Rectangle<float> ((float) cell.getX(), (float) cell.getCentreY() - 4, 14, 8), 2.0f);
        else
            g.fillRoundedRectangle (juce::Rectangle<float> ((float) cell.getX(), (float) cell.getCentreY() - 1.5f, 14, 3), 1.5f);
        g.setColour (col::text2);
        g.setFont (font (12.5f));
        g.drawText (t, cell.withTrimmedLeft (18), juce::Justification::centredLeft);
    };
    item (juce::Colour (0xff5f86b8), "In");
    item (col::orange, "Out");
    const auto t = ctx.refs.target();
    juce::String refs;
    for (int i = 0; i < reference::ReferenceLibrary::numSlots; ++i)
        if (ctx.refs.isInTarget (i))
            refs << (refs.isEmpty() ? "R" : ", R") << (i + 1);
    item (col::blue.withAlpha (0.45f), t.count > 0 ? "Ref corridor (" + refs + ")" : juce::String ("Ref corridor (no refs)"), true);
}

void SpectrumPanel::resized()
{
    auto r = getLocalBounds();
    auto head = r.removeFromTop (32).reduced (8, 3);
    const int bh = 24;
    const auto place = [&] (juce::Component& c, int w)
    {
        c.setBounds (head.removeFromRight (w).withSizeKeepingCentre (w, bh));
        head.removeFromRight (6);
    };
    shownSelected = preCleanSelected();
    shownPre = preCleanView();
    if (compact)
    {
        place (smoothing, 74);
        place (modeCompact, 76);
    }
    else if (shownPre)
    {
        // D-062 Pre-Clean view (mockup v28): the switch, the spectrum mode and In / Out after the title
        for (auto* c : { (juce::Component*) &fft, (juce::Component*) &smoothing, (juce::Component*) &tilt, (juce::Component*) &channel, (juce::Component*) &view })
            c->setVisible (false);
        auto left = head.withTrimmedLeft (juce::roundToInt (juce::GlyphArrangement::getStringWidth (semibold (14.0f), tr ("Spectrum"))) + 14);
        const auto put = [&] (juce::Component& c, int w)
        {
            if (w > left.getWidth())
            {
                c.setVisible (false);
                return;
            }
            c.setVisible (true);
            c.setBounds (left.removeFromLeft (w).withSizeKeepingCentre (w, bh));
            left.removeFromLeft (10);
        };
        put (pcView, pcView.preferredWidth (12.0f));
        put (mode, 226);
        put (pcTap, pcTap.preferredWidth (12.0f));
        legendArea = {};
    }
    else
    {
        if (shownSelected)
        {
            // the way back to the Pre-Clean view
            const int w = pcView.preferredWidth (12.0f);
            pcView.setVisible (true);
            pcView.setBounds (head.withTrimmedLeft (juce::roundToInt (juce::GlyphArrangement::getStringWidth (semibold (14.0f), tr ("Spectrum"))) + 14).removeFromLeft (w).withSizeKeepingCentre (w, bh));
            head.setLeft (pcView.getRight() + 10);
        }
        else
            pcView.setVisible (false);
        pcTap.setVisible (false);
        // priority order: the most used controls stay when the panel gets narrow
        struct Item
        {
            juce::Component* c;
            int w;
        };
        const Item items[] = { { &mode, 226 }, { &smoothing, 110 }, { &view, 104 }, { &tilt, 122 }, { &channel, 82 }, { &fft, 98 } };
        int avail = head.getWidth() - 70;
        std::vector<const Item*> shown;
        for (const auto& it : items)
            if (it.w + 6 <= avail)
            {
                shown.push_back (&it);
                avail -= it.w + 6;
                it.c->setVisible (true);
            }
            else
                it.c->setVisible (false);
        // keep the visual order of the mockup (right to left)
        for (auto* order : { (juce::Component*) &view, (juce::Component*) &channel, (juce::Component*) &tilt,
                             (juce::Component*) &smoothing, (juce::Component*) &fft, (juce::Component*) &mode })
            for (auto* it : shown)
                if (it->c == order)
                    place (*it->c, it->w);
        legendArea = avail > 300 ? head.withTrimmedLeft (84) : juce::Rectangle<int>();
    }
    plot->setBounds (r.reduced (4, 4));
}
} // namespace mm::ui
