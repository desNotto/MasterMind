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

juce::String u8 (const char* t) { return juce::String (juce::CharPointer_UTF8 (t)); }

juce::String noteName (double f)
{
    static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const double n = 12.0 * std::log2 (f / 440.0) + 69.0;
    const int r = juce::roundToInt (n);
    const int cents = juce::roundToInt ((n - r) * 100.0);
    return juce::String (names[((r % 12) + 12) % 12]) + juce::String (r / 12 - 1) + " " + fmtSigned (cents, 0) + " ct";
}

juce::String hz (double f) { return f >= 1000.0 ? juce::String (f / 1000.0, f >= 10000.0 ? 1 : 2) + " kHz" : juce::String (f, 1) + " Hz"; }
juce::String hzRound (double f) { return f >= 1000.0 ? juce::String (f / 1000.0, 1) + " kHz" : juce::String (juce::roundToInt (f)) + " Hz"; }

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

// D-063 overlay colours: the Multiband bands and the six Saturation bands (as in their editors)
const juce::Colour mbColours[4] = { mm::ui::bandColour (0), mm::ui::bandColour (1), mm::ui::bandColour (2), mm::ui::bandColour (3) }; // mockup v36
const juce::Colour satColours[6] = { juce::Colour (0xff4ea1ff), juce::Colour (0xff4fc6e0), juce::Colour (0xff3ecf8e),
                                     juce::Colour (0xffff9f43), juce::Colour (0xffe35bd8), juce::Colour (0xffb78cff) };
constexpr double satEdges[5] = { 60.0, 150.0, 500.0, 2000.0, 6000.0 }; // dsp::Saturation::edges
const juce::Colour inColour { 0xff6f93c4 }, leColour { 0xff4fd1e8 }, liftColour { 0xffffd84d };
} // namespace

// ==================================================================================================
class SpectrumPanel::Plot final : public juce::Component
{
public:
    explicit Plot (Context& c, bool comp) : ctx (c), compact (comp) { setRepaintsOnMouseActivity (false); }

    /** D-063: the module whose controls the spectrum shows (one view; the overlay follows the open editor). */
    enum Overlay
    {
        none,
        preClean,
        multiband,
        saturation,
        lowEnd
    };
    std::function<int()> selected;
    Overlay overlay() const
    {
        if (compact || ! selected)
            return none;
        switch (selected())
        {
            case cardPreClean: return preClean;
            case cardMultiband: return multiband;
            case cardSaturation: return saturation;
            case cardLowEnd: return lowEnd;
            default: return none;
        }
    }

    float xOf (double f) const { return (float) (std::log (f / fMin) / std::log (fMax / fMin)) * plotArea().getWidth() + plotArea().getX(); }
    double fOf (float x) const { return fMin * std::pow (fMax / fMin, (x - plotArea().getX()) / plotArea().getWidth()); }
    float ySpec (float db) const { auto p = plotArea(); return p.getY() + (specTop - db) / (specTop - specBottom) * p.getHeight(); }
    float yEq (double db) const { auto p = plotArea(); return p.getCentreY() - (float) db / eqRange * p.getHeight() * 0.5f; }

    // the dB scale of an overlay (left axis): top and bottom of the plot
    struct Scale
    {
        double top = 3.0, bottom = -9.0;
    };
    Scale scaleOf (Overlay o) const
    {
        switch (o)
        {
            case lowEnd: return { 9.0, -3.0 };
            case multiband: return { 0.0, -12.0 };   // gain reduction, from the top
            case saturation: return { 30.0, -4.0 };  // drive, from the bottom
            default: return { 3.0, -9.0 };
        }
    }
    float yOv (double db) const
    {
        const auto s = scaleOf (overlay());
        auto p = plotArea();
        return p.getY() + (float) ((s.top - db) / (s.top - s.bottom)) * p.getHeight();
    }
    double dbOfY (float y) const
    {
        const auto s = scaleOf (overlay());
        auto p = plotArea();
        return s.top - (y - p.getY()) / p.getHeight() * (s.top - s.bottom);
    }

    juce::Rectangle<float> plotArea() const
    {
        auto r = getLocalBounds().toFloat();
        r.removeFromLeft (compact ? 4.0f : 36.0f);
        r.removeFromRight (compact ? 30.0f : 36.0f);
        r.removeFromBottom (compact ? 16.0f : 38.0f);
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

    const std::vector<float>& pick (const analysis::TapView& t) const { return ctx.spectrumMode == 1 ? t.specAvg : (ctx.spectrumMode == 2 ? t.specPeak : t.specRt); }

    // ---- paint ---------------------------------------------------------------------------------------
    void paint (juce::Graphics& g) override
    {
        const auto p = plotArea();
        const auto ov = overlay();
        const bool deltaView = ctx.delta && target.count > 0;
        hits.clear();

        // background: the sunk screen of mockup v36 (radius 8)
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff12151a), 0.0f, p.getY(), juce::Colour (0xff0c0e12), 0.0f, p.getBottom(), false));
        g.fillRoundedRectangle (p, 8.0f);

        g.saveState();
        {
            juce::Path clip;
            clip.addRoundedRectangle (p, 8.0f);
            g.reduceClipRegion (clip);
        }
        paintGrid (g, p, deltaView);
        if (ov != none)
            paintOverlayBack (g, p, ov);
        paintSpectrum (g, p, deltaView, ov);
        if (ov != none)
            paintOverlayFront (g, p, ov);
        if (cursor.has_value() && p.contains (*cursor) && dragHit < 0 && hoverHit < 0)
            paintCursor (g, p);
        g.restoreState();

        g.setColour (juce::Colour (0xff20252d));
        g.drawRoundedRectangle (p.reduced (0.5f), 8.0f, 1.0f);
        paintAxes (g, p, deltaView, ov);
        if (! compact)
            paintBandStrip (g, p);
    }

    void paintGrid (juce::Graphics& g, juce::Rectangle<float> p, bool deltaView)
    {
        // the six tonal bands as very faint alternating stripes: where Sub, Bass ... Air lie
        if (! compact)
            for (int b = 0; b < analysis::numTonalBands; b += 2)
            {
                const float x0 = xOf (analysis::tonalEdges[b]), x1 = xOf (analysis::tonalEdges[b + 1]);
                g.setColour (juce::Colours::white.withAlpha (0.012f));
                g.fillRect (juce::Rectangle<float> (x0, p.getY(), x1 - x0, p.getHeight()));
            }
        for (double f : { 30.0, 40.0, 60.0, 70.0, 80.0, 90.0, 300.0, 400.0, 600.0, 700.0, 800.0, 900.0, 3000.0, 4000.0, 6000.0, 7000.0, 8000.0, 9000.0 })
        {
            g.setColour (juce::Colour (0xff161a21));
            g.drawVerticalLine ((int) xOf (f), p.getY(), p.getBottom());
        }
        for (double f : { 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0 })
        {
            g.setColour (f == 100.0 || f == 1000.0 || f == 10000.0 ? juce::Colour (0xff252b35) : juce::Colour (0xff1d222a));
            g.drawVerticalLine ((int) xOf (f), p.getY(), p.getBottom());
        }
        if (! deltaView)
            for (int db = -84; db <= -12; db += 12)
            {
                g.setColour (juce::Colour (0xff181d24));
                g.drawHorizontalLine ((int) ySpec ((float) db), p.getX(), p.getRight());
            }
    }

    void paintAxes (juce::Graphics& g, juce::Rectangle<float> p, bool deltaView, Overlay ov)
    {
        g.setFont (font (compact ? 11.0f : 11.5f));
        for (double f : { 20.0, 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0, 20000.0 })
        {
            if (compact && ! (f == 100.0 || f == 1000.0 || f == 10000.0))
                continue;
            const float x = xOf (f);
            g.setColour (f == 100.0 || f == 1000.0 || f == 10000.0 ? col::text2 : col::text3);
            const auto label = f >= 1000.0 ? juce::String ((int) (f / 1000.0)) + "k" : juce::String ((int) f);
            g.drawText (label, juce::Rectangle<float> (x - 20, p.getBottom() + 2, 40, 14),
                        f == 20.0 ? juce::Justification::left : (f == 20000.0 ? juce::Justification::right : juce::Justification::centred));
        }
        if (! deltaView)
            for (int db = -84; db <= -12; db += 12)
            {
                g.setColour (col::text3);
                g.drawText (fmtMinus (db, 0), juce::Rectangle<float> (p.getRight() + 4, ySpec ((float) db) - 7, 32, 14), juce::Justification::left);
            }
        if (compact)
            return;
        if (deltaView && ov == none)
        {
            for (int db = -12; db <= 12; db += 6)
            {
                g.setColour (col::text2.withAlpha (db == 0 ? 1.0f : 0.8f));
                const auto t = db == 0 ? juce::String ("0") : fmtSigned (db, 0);
                g.drawText (t, juce::Rectangle<float> (0, yEq (db) - 7, 32, 14), juce::Justification::right);
                g.drawText (t, juce::Rectangle<float> (p.getRight() + 4, yEq (db) - 7, 32, 14), juce::Justification::left);
            }
            return;
        }
        if (ov == none)
            return;
        // the overlay scale on the left, in the colour of the module
        const auto c = overlayColour (ov);
        std::vector<double> marks;
        if (ov == preClean)
            marks = { 0.0, -3.0, -6.0, -9.0 };
        else if (ov == lowEnd)
            marks = { 6.0, 3.0, 0.0 };
        else if (ov == multiband)
            marks = { 0.0, -3.0, -6.0, -9.0 };
        else
            marks = { 24.0, 12.0, 0.0 };
        for (double db : marks)
        {
            g.setColour (c.withAlpha (db == 0.0 ? 0.95f : 0.7f));
            const auto t = db == 0.0 ? juce::String ("0") : (db > 0.0 ? fmtSigned (db, 0) : fmtMinus (db, 0));
            g.drawText (t, juce::Rectangle<float> (0, yOv (db) - 7, 32, 14), juce::Justification::right);
        }
        g.setColour (c.withAlpha (0.6f));
        g.setFont (font (10.0f));
        g.drawText (ov == multiband ? "GR" : (ov == saturation ? "Drive" : "dB"), juce::Rectangle<float> (0, p.getY() - 2, 32, 12), juce::Justification::right);
    }

    void paintBandStrip (juce::Graphics& g, juce::Rectangle<float> p)
    {
        const float y = p.getBottom() + 19;
        const int hoverBand = cursor.has_value() && p.contains (*cursor) ? bandAt (fOf (cursor->x)) : -1;
        for (int b = 0; b < analysis::numTonalBands; ++b)
        {
            const float x0 = xOf (analysis::tonalEdges[b]) + 1, x1 = xOf (analysis::tonalEdges[b + 1]) - 1;
            const juce::Rectangle<float> chip (x0, y, x1 - x0, 16);
            g.setColour (b == hoverBand ? col::selBlue : col::panel2);
            g.fillRoundedRectangle (chip, 4.0f);
            g.setColour (b == hoverBand ? col::text : col::text2);
            g.setFont (font (11.5f));
            g.drawText (analysis::tonalBandName (b), chip, juce::Justification::centred, true);
        }
    }

    static int bandAt (double f)
    {
        for (int b = 0; b < analysis::numTonalBands; ++b)
            if (f >= analysis::tonalEdges[b] && f < analysis::tonalEdges[b + 1])
                return b;
        return -1;
    }

    juce::Path curveOf (const std::vector<float>& v, juce::Rectangle<float> p) const
    {
        const auto& snap = ctx.snap;
        juce::Path path;
        for (size_t i = 0; i < v.size() && i < snap.freqs.size(); ++i)
        {
            const float x = xOf (snap.freqs[i]), y = juce::jlimit (p.getY() - 20.0f, p.getBottom() + 20.0f, ySpec (v[i]));
            if (i == 0)
                path.startNewSubPath (x, y);
            else
                path.lineTo (x, y);
        }
        return path;
    }

    static juce::Path closed (juce::Path path, juce::Rectangle<float> p)
    {
        path.lineTo (p.getRight(), p.getBottom() + 2.0f);
        path.lineTo (p.getX(), p.getBottom() + 2.0f);
        path.closeSubPath();
        return path;
    }

    void paintSpectrum (juce::Graphics& g, juce::Rectangle<float> p, bool deltaView, Overlay ov)
    {
        const auto& snap = ctx.snap;
        const float tiltNow = ctx.engine.tilt.load();
        const auto tiltTerm = [&] (double f) { return (float) ((tiltNow - 3.0103) * std::log2 (f / 1000.0)); };
        const float dim = ov != none ? 0.75f : 1.0f; // the module controls stay in front

        if (deltaView && ov == none)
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
            g.setColour (col::blue.withAlpha (0.20f));
            g.fillPath (band);
            g.setColour (col::text3);
            g.drawHorizontalLine ((int) yEq (0), p.getX(), p.getRight());
            g.setColour (col::orange.withAlpha (0.18f));
            g.strokePath (d, juce::PathStrokeType (6.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setColour (col::orange);
            g.strokePath (d, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            return;
        }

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
            g.setColour (col::blue.withAlpha (0.16f * dim));
            g.fillPath (band);
            g.setColour (col::blue.withAlpha (0.35f * dim));
            g.strokePath (band, juce::PathStrokeType (0.8f));
            juce::Path dashed;
            const float dashes[] = { 5.0f, 4.0f };
            juce::PathStrokeType (1.2f).createDashedStroke (dashed, mid, dashes, 2);
            g.setColour (juce::Colours::white.withAlpha (0.5f * dim));
            g.fillPath (dashed);
        }

        // input: a quiet filled area
        if ((ctx.tap == 0 || ctx.tap == 2) && ! pick (snap.in).empty())
        {
            const auto path = curveOf (pick (snap.in), p);
            g.setGradientFill (juce::ColourGradient (inColour.withAlpha (0.22f * dim), 0.0f, p.getY() + p.getHeight() * 0.2f,
                                                     inColour.withAlpha (0.02f), 0.0f, p.getBottom(), false));
            g.fillPath (closed (path, p));
            g.setColour (inColour.withAlpha (0.75f * dim));
            g.strokePath (path, juce::PathStrokeType (1.2f, juce::PathStrokeType::curved));
        }
        // output: peak hold dots, a warm gradient and a glowing line
        if ((ctx.tap == 1 || ctx.tap == 2) && ! pick (snap.out).empty())
        {
            if (ctx.spectrumMode == 0 && ! snap.out.specPeak.empty())
            {
                juce::Path dotted;
                const float dots[] = { 1.5f, 3.0f };
                juce::PathStrokeType (1.2f).createDashedStroke (dotted, curveOf (snap.out.specPeak, p), dots, 2);
                g.setColour (col::orange.withAlpha (0.45f * dim));
                g.fillPath (dotted);
            }
            const auto path = curveOf (pick (snap.out), p);
            g.setGradientFill (juce::ColourGradient (col::orange.withAlpha (0.26f * dim), 0.0f, p.getY() + p.getHeight() * 0.15f,
                                                     col::orange.withAlpha (0.0f), 0.0f, p.getBottom(), false));
            g.fillPath (closed (path, p));
            g.setColour (col::orange.withAlpha (0.16f * dim));
            g.strokePath (path, juce::PathStrokeType (5.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setColour (col::orange.withAlpha (dim));
            g.strokePath (path, juce::PathStrokeType (1.7f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
    }

    void paintCursor (juce::Graphics& g, juce::Rectangle<float> p)
    {
        const double f = fOf (cursor->x);
        const auto& snap = ctx.snap;
        g.setColour (col::text.withAlpha (0.35f));
        const float dashes[] = { 3.0f, 3.0f };
        g.drawDashedLine (juce::Line<float> (cursor->x, p.getY(), cursor->x, p.getBottom()), dashes, 2, 1.0f);
        float level = 0.0f;
        const auto& v = pick (snap.out);
        if (! v.empty())
        {
            const double pos = std::log (f / fMin) / std::log (fMax / fMin) * (double) (v.size() - 1);
            level = v[(size_t) juce::jlimit (0, (int) v.size() - 1, juce::roundToInt (pos))];
            g.setColour (col::orange.withAlpha (0.35f));
            g.fillEllipse (cursor->x - 7, ySpec (level) - 7, 14, 14);
            g.setColour (juce::Colours::white);
            g.fillEllipse (cursor->x - 3.5f, ySpec (level) - 3.5f, 7, 7);
        }
        const auto t1 = hz (f) + (f <= 500.0 ? u8 (" \xc2\xb7 ") + noteName (f) : juce::String());
        const int b = bandAt (f);
        const auto t2 = fmtMinus (level) + " dB (out)" + (b >= 0 && ! compact ? u8 (" \xc2\xb7 ") + analysis::tonalBandName (b) : juce::String());
        const float w = std::max (juce::GlyphArrangement::getStringWidth (font (12.0f, true), t1), juce::GlyphArrangement::getStringWidth (font (12.0f), t2)) + 18.0f;
        juce::Rectangle<float> box (cursor->x + 12, std::max (p.getY() + 4, ySpec (level) - 48), w, 38);
        if (box.getRight() > p.getRight() - 2)
            box.setX (cursor->x - 12 - w);
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.fillRoundedRectangle (box.translated (0, 2), 7.0f);
        g.setColour (col::tipBg);
        g.fillRoundedRectangle (box, 7.0f);
        g.setColour (col::tipText);
        g.setFont (font (12.0f, true));
        g.drawText (t1, box.reduced (9, 4).removeFromTop (15), juce::Justification::left);
        g.setColour (juce::Colour (0xff3b414c));
        g.setFont (font (12.0f));
        g.drawText (t2, box.reduced (9, 4).withTrimmedTop (16), juce::Justification::left);
    }

    // ---- D-063 module overlays ------------------------------------------------------------------------
    juce::Colour overlayColour (Overlay o) const
    {
        switch (o)
        {
            case preClean: return juce::Colour (0xffe8eaee);
            case multiband: return col::ok;
            case saturation: return col::orange;
            case lowEnd: return leColour;
            default: return col::text;
        }
    }
    bool moduleOn (Overlay o) const
    {
        static const char* ids[] = { "", "in_on", "mb_on", "sat_on", "lem_on" };
        return ctx.param (ids[(int) o]) >= 0.5f;
    }

    /** A control drawn on the spectrum: a point (2D or 1D) or a vertical line. */
    struct Hit
    {
        juce::Point<float> pos;
        bool line = false;
        juce::String xId, yId;
        double xLo = 0.0, xHi = 0.0, yLo = 0.0, yHi = 0.0;
        bool yNegative = false; // the parameter stores the cut as a positive number
    };
    std::vector<Hit> hits;
    int dragHit = -1, hoverHit = -1;
    Hit dragging;
    std::array<juce::Rectangle<float>, 2> markerRects {};
    std::array<double, 2> markerFreq {};

    int hitAt (juce::Point<float> pos) const
    {
        int best = -1;
        float d = 14.0f;
        for (size_t i = 0; i < hits.size(); ++i)
        {
            const auto& h = hits[i];
            const float dist = h.line ? (std::abs (pos.x - h.pos.x) < 7.0f && std::abs (pos.y - h.pos.y) < 999.0f ? std::abs (pos.x - h.pos.x) + 6.0f : 1.0e9f)
                                      : h.pos.getDistanceFrom (pos);
            if (dist < d)
            {
                d = dist;
                best = (int) i;
            }
        }
        return best;
    }

    void handle (juce::Graphics& g, juce::Point<float> h, juce::Colour c, bool on, bool big, const juce::String& label, juce::Rectangle<float> p, int place = 0,
                 bool ring = false)
    {
        const auto cc = on ? c : juce::Colour (0xff5b6270);
        const float r = big ? 8.0f : 6.5f;
        g.setColour (cc.withAlpha (ring ? 0.18f : 0.25f));
        g.fillEllipse (h.x - r - 4.0f, h.y - r - 4.0f, 2 * r + 8.0f, 2 * r + 8.0f);
        if (ring)
        {
            // mockup v36: a dark ring in the band colour with a dot in the centre
            g.setColour (col::panel2);
            g.fillEllipse (h.x - r, h.y - r, 2 * r, 2 * r);
            g.setColour (cc);
            g.drawEllipse (h.x - r + 1.0f, h.y - r + 1.0f, 2 * r - 2.0f, 2 * r - 2.0f, 2.0f);
            g.fillEllipse (h.x - 2.2f, h.y - 2.2f, 4.4f, 4.4f);
        }
        else
        {
            g.setColour (cc);
            g.fillEllipse (h.x - r, h.y - r, 2 * r, 2 * r);
            g.setColour (juce::Colour (0xff0a0c10));
            g.drawEllipse (h.x - r, h.y - r, 2 * r, 2 * r, 2.0f);
        }
        if (label.isEmpty())
            return;
        g.setFont (font (11.5f, true));
        const float w = juce::GlyphArrangement::getStringWidth (font (11.5f, true), label) + 14.0f;
        juce::Rectangle<float> box (juce::jlimit (p.getX() + 2.0f, p.getRight() - w - 2.0f, h.x - w * 0.5f), place == 1 ? h.y - 33.0f : h.y + 13.0f, w, 19.0f);
        if (place == 2)
            box = juce::Rectangle<float> (h.x + r + 7.0f > p.getRight() - w - 2.0f ? h.x - r - 7.0f - w : h.x + r + 7.0f, h.y - 9.5f, w, 19.0f);
        else
        {
            if (box.getBottom() > p.getBottom() - 2.0f)
                box.setY (h.y - 33.0f);
            if (box.getY() < p.getY() + 2.0f)
                box.setY (h.y + 13.0f);
        }
        g.setColour (ring ? juce::Colour (0xf012151a) : juce::Colour (0xe60d0f13));
        g.fillRoundedRectangle (box, 5.0f);
        g.setColour (on && ! ring ? cc.withAlpha (0.9f) : col::line2);
        g.drawRoundedRectangle (box, 5.0f, 1.0f);
        g.setColour (col::text);
        g.drawText (label, box, juce::Justification::centred);
    }

    void zone (juce::Graphics& g, juce::Rectangle<float> p, double lo, double hi, juce::Colour c, float alpha, const juce::String& name, bool edges = true)
    {
        const float xa = std::max (p.getX(), xOf (lo)), xb = std::min (p.getRight(), xOf (hi));
        g.setGradientFill (juce::ColourGradient (c.withAlpha (alpha * 1.6f), 0.0f, p.getY(), c.withAlpha (alpha * 0.4f), 0.0f, p.getBottom(), false));
        g.fillRect (juce::Rectangle<float> (xa, p.getY(), xb - xa, p.getHeight()));
        if (edges)
        {
            const float d2[] = { 2.0f, 3.0f };
            g.setColour (c.withAlpha (0.35f));
            g.drawDashedLine ({ xa, p.getY(), xa, p.getBottom() }, d2, 2, 1.0f);
            g.drawDashedLine ({ xb, p.getY(), xb, p.getBottom() }, d2, 2, 1.0f);
        }
        if (name.isNotEmpty())
        {
            g.setColour (c.withAlpha (0.85f));
            g.setFont (semibold (11.5f));
            g.drawText (name, juce::Rectangle<float> (xa, p.getBottom() - 18.0f, xb - xa, 14.0f), juce::Justification::centred, false);
        }
    }

    /** Darkens the plot outside [lo, hi] (a soloed band) and marks the band. */
    void soloMask (juce::Graphics& g, juce::Rectangle<float> p, double lo, double hi, juce::Colour c, const juce::String& text)
    {
        const float xa = std::max (p.getX(), xOf (lo)), xb = std::min (p.getRight(), xOf (hi));
        g.setColour (juce::Colour (0xff07080b).withAlpha (0.66f));
        g.fillRect (juce::Rectangle<float> (p.getX(), p.getY(), xa - p.getX(), p.getHeight()));
        g.fillRect (juce::Rectangle<float> (xb, p.getY(), p.getRight() - xb, p.getHeight()));
        g.setColour (c);
        g.drawRect (juce::Rectangle<float> (xa, p.getY(), xb - xa, p.getHeight()), 1.5f);
        const float w = juce::GlyphArrangement::getStringWidth (font (12.0f, true), text) + 22.0f;
        juce::Rectangle<float> badge (juce::jlimit (p.getX() + 4.0f, p.getRight() - w - 4.0f, (xa + xb) * 0.5f - w * 0.5f), p.getY() + 30.0f, w, 22.0f);
        g.setColour (c);
        g.fillRoundedRectangle (badge, 11.0f);
        g.setColour (col::tipText);
        g.setFont (font (12.0f, true));
        g.drawText (text, badge, juce::Justification::centred);
    }

    /** The name of the open module and how to use its controls, top left. */
    void overlayTag (juce::Graphics& g, juce::Rectangle<float> p, Overlay ov, const juce::String& hint)
    {
        static const char* names[] = { "", "Pre-Clean EQ", "Multiband", "Saturation", "Low-End" };
        const auto c = overlayColour (ov);
        const bool on = moduleOn (ov);
        const auto name = juce::String (names[(int) ov]) + (on ? juce::String() : "  " + tr ("off"));
        const float w1 = juce::GlyphArrangement::getStringWidth (semibold (12.0f), name) + 26.0f;
        const float w2 = juce::GlyphArrangement::getStringWidth (font (11.5f), hint) + 12.0f;
        juce::Rectangle<float> tag (p.getX() + 8.0f, p.getY() + 6.0f, w1 + w2, 20.0f);
        g.setColour (juce::Colour (0xd90d0f13));
        g.fillRoundedRectangle (tag, 10.0f);
        g.setColour (c.withAlpha (on ? 0.7f : 0.3f));
        g.drawRoundedRectangle (tag, 10.0f, 1.0f);
        g.setColour (on ? c : col::text3);
        g.fillEllipse (tag.getX() + 9.0f, tag.getCentreY() - 3.5f, 7.0f, 7.0f);
        g.setColour (on ? col::text : col::text3);
        g.setFont (semibold (12.0f));
        g.drawText (name, tag.withTrimmedLeft (21.0f).withWidth (w1 - 21.0f), juce::Justification::centredLeft);
        g.setColour (col::text3);
        g.setFont (font (11.5f));
        g.drawText (hint, tag.withTrimmedLeft (w1).withTrimmedRight (6.0f), juce::Justification::centredLeft, true);
    }

    void paintOverlayBack (juce::Graphics& g, juce::Rectangle<float> p, Overlay ov)
    {
        const bool on = moduleOn (ov);
        const float a = on ? 0.06f : 0.03f;
        if (ov == preClean)
        {
            using namespace preclean;
            zone (g, p, 18.0, 35.0, subColour, a, "SUB");
            zone (g, p, 130.0, 450.0, mudColour, a, "MUD");
            zone (g, p, 2200.0, 6500.0, fizzColour, a, "FIZZ");
            const float dash[] = { 4.0f, 3.0f };
            g.setColour (col::text.withAlpha (0.25f));
            g.drawDashedLine ({ p.getX(), yOv (0.0), p.getRight(), yOv (0.0) }, dash, 2, 1.0f);
        }
        else if (ov == multiband)
        {
            const double xo[3] = { ctx.param (params::mbXo (1)), ctx.param (params::mbXo (2)), ctx.param (params::mbXo (3)) };
            for (int b = 0; b < params::mbBands; ++b)
                zone (g, p, b == 0 ? fMin : xo[b - 1], b == params::mbBands - 1 ? fMax : xo[b], mbColours[b], a, "", false);
        }
        else if (ov == saturation)
        {
            for (int b = 0; b < params::satBands; ++b)
                zone (g, p, b == 0 ? fMin : satEdges[b - 1], b == params::satBands - 1 ? fMax : satEdges[b], satColours[b], a * 0.8f, "", false);
        }
        else if (ov == lowEnd)
        {
            const float dash[] = { 4.0f, 3.0f };
            g.setColour (col::text.withAlpha (0.22f));
            g.drawDashedLine ({ p.getX(), yOv (0.0), p.getRight(), yOv (0.0) }, dash, 2, 1.0f);
            if (ctx.param ("lem_mono_on") >= 0.5f)
            {
                // the mono zone: below the Mono frequency the side goes to the centre
                const float xm = xOf (ctx.param ("lem_mono_freq"));
                const juce::Rectangle<float> z (p.getX(), p.getY(), xm - p.getX(), p.getHeight());
                g.setColour (leColour.withAlpha (on ? 0.07f : 0.03f));
                g.fillRect (z);
                g.saveState();
                g.reduceClipRegion (z.toNearestInt());
                g.setColour (leColour.withAlpha (on ? 0.10f : 0.05f));
                for (float x = z.getX() - z.getHeight(); x < z.getRight(); x += 9.0f)
                    g.drawLine (x, z.getBottom(), x + z.getHeight(), z.getY(), 1.0f);
                g.restoreState();
                g.setColour (leColour.withAlpha (0.85f));
                g.setFont (semibold (11.5f));
                g.drawText ("MONO", z.withTrimmedBottom (3.0f).removeFromBottom (14.0f).withTrimmedRight (4.0f), juce::Justification::centredRight, false);
            }
        }
    }

    void paintOverlayFront (juce::Graphics& g, juce::Rectangle<float> p, Overlay ov)
    {
        const bool on = moduleOn (ov);
        markerRects = {};
        markerFreq = {};
        if (ov == preClean)
            paintPreClean (g, p, on);
        else if (ov == multiband)
            paintMultiband (g, p, on);
        else if (ov == saturation)
            paintSaturation (g, p, on);
        else if (ov == lowEnd)
            paintLowEnd (g, p, on);
    }

    void strokeCurve (juce::Graphics& g, juce::Rectangle<float> p, const std::function<double (double)>& db, juce::Colour c, bool on, bool fill)
    {
        juce::Path curve, area;
        area.startNewSubPath (p.getX(), yOv (0.0));
        for (int i = 0; i <= 260; ++i)
        {
            const double f = fMin * std::pow (fMax / fMin, i / 260.0);
            const float x = xOf (f), y = juce::jlimit (p.getY() - 4.0f, p.getBottom() + 4.0f, yOv (db (f)));
            if (i == 0)
                curve.startNewSubPath (x, y);
            else
                curve.lineTo (x, y);
            area.lineTo (x, y);
        }
        area.lineTo (p.getRight(), yOv (0.0));
        area.closeSubPath();
        if (on)
        {
            if (fill)
            {
                g.setColour (c.withAlpha (0.10f));
                g.fillPath (area);
            }
            g.setColour (c.withAlpha (0.22f));
            g.strokePath (curve, juce::PathStrokeType (6.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setColour (c);
            g.strokePath (curve, juce::PathStrokeType (2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        else
        {
            juce::Path dashed;
            const float d4[] = { 5.0f, 4.0f };
            juce::PathStrokeType (1.6f).createDashedStroke (dashed, curve, d4, 2);
            g.setColour (juce::Colour (0xff8a93a2));
            g.fillPath (dashed);
        }
    }

    void paintPreClean (juce::Graphics& g, juce::Rectangle<float> p, bool on)
    {
        using namespace preclean;
        const auto s = settings (ctx);
        const auto& snap = ctx.snap;
        // limits of the bells
        const float dash[] = { 4.0f, 3.0f };
        for (int k = 0; k < 2; ++k)
        {
            const double lo = k == 0 ? 130.0 : 2200.0, hi = k == 0 ? 450.0 : 6500.0, lim = k == 0 ? -dsp::PreClean::mudCutMax : -dsp::PreClean::fizzCutMax;
            const auto c = k == 0 ? mudColour : fizzColour;
            g.setColour (c.withAlpha (0.55f));
            g.drawDashedLine ({ xOf (lo), yOv (lim), xOf (hi), yOv (lim) }, dash, 2, 1.0f);
            g.setFont (font (10.5f));
            g.drawText ("max " + fmtMinus (lim, 1), juce::Rectangle<float> (xOf (lo), yOv (lim) + 1.0f, xOf (hi) - xOf (lo) - 4.0f, 12.0f), juce::Justification::right, false);
        }
        // the Side Low-Cut (sides only)
        if (s.sideLowCut)
        {
            juce::Path side;
            for (int i = 0; i <= 160; ++i)
            {
                const double f = fMin * std::pow (60.0, i / 160.0);
                const float x = xOf (f), y = juce::jmin (p.getBottom() + 4.0f, yOv (response (ctx, f, true)));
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
            g.setFont (font (11.0f));
            g.drawText ("Side 85 Hz", juce::Rectangle<float> (xOf (85.0) + 6.0f, yOv (-6.8) - 7.0f, 90.0f, 14.0f), juce::Justification::left);
        }
        strokeCurve (g, p, [this] (double f) { return response (ctx, f); }, col::text, on, true);

        // the loudest resonance in each bell zone: a click sets the frequency of the band
        const int solo = ctx.preCleanListening();
        const auto& avg = snap.in.specAvg.empty() ? pick (snap.in) : snap.in.specAvg;
        for (int k = 0; k < 2; ++k)
        {
            markerFreq[(size_t) k] = on && solo == 0 ? resonance (avg, snap.freqs, k == 0 ? 130.0 : 2200.0, k == 0 ? 450.0 : 6500.0) : 0.0;
            const double f = markerFreq[(size_t) k];
            if (f <= 0.0)
                continue;
            size_t i = 0;
            while (i + 1 < snap.freqs.size() && snap.freqs[i] < f)
                ++i;
            const float x = xOf (f), y = juce::jlimit (p.getY() + 34.0f, p.getBottom(), ySpec (avg[i]) - 8.0f);
            juce::Path tri;
            tri.addTriangle (x - 5.0f, y - 7.0f, x + 5.0f, y - 7.0f, x, y);
            g.setColour (col::yellow);
            g.fillPath (tri);
            g.setFont (font (11.0f));
            g.drawText (hzRound (f), juce::Rectangle<float> (x - 30.0f, y - 21.0f, 60.0f, 13.0f), juce::Justification::centred);
            markerRects[(size_t) k] = juce::Rectangle<float> (x - 30.0f, y - 22.0f, 60.0f, 24.0f);
        }
        if (solo != 0)
        {
            const double f = solo == 1 ? s.mudFreq : s.fizzFreq;
            soloMask (g, p, f / 1.33, f * 1.33, solo == 1 ? mudColour : fizzColour, "Solo " + hzRound (f));
        }

        // the handles
        Hit sub { { xOf (s.subFreq), yOv (-3.0) }, false, "pc_sub_freq", {}, 18.0, 35.0 };
        Hit mud { { xOf (s.mudFreq), yOv (s.mudCut) }, false, "pc_mud_freq", "pc_mud_cut", 130.0, 450.0, 0.0, dsp::PreClean::mudCutMax, true };
        Hit fizz { { xOf (s.fizzFreq), yOv (s.fizzCut) }, false, "pc_fizz_freq", "pc_fizz_cut", 2200.0, 6500.0, 0.0, dsp::PreClean::fizzCutMax, true };
        hits = { sub, mud, fizz };
        handle (g, sub.pos, subColour, on, dragHit == 0, "Sub " + hzRound (s.subFreq), p);
        handle (g, mud.pos, mudColour, on, dragHit == 1 || solo == 1, "Mud " + hzRound (s.mudFreq) + " " + fmtMinus (s.mudCut, 1) + " dB", p);
        handle (g, fizz.pos, fizzColour, on, dragHit == 2 || solo == 2, "Fizz " + hzRound (s.fizzFreq) + " " + fmtMinus (s.fizzCut, 1) + " dB", p);
        overlayTag (g, p, preClean, tr ("drag a dot: each band stays in its zone and only cuts"));
    }

    void paintMultiband (juce::Graphics& g, juce::Rectangle<float> p, bool on)
    {
        const auto& mb = ctx.proc.getChain().getMultiband();
        const double xo[3] = { ctx.param (params::mbXo (1)), ctx.param (params::mbXo (2)), ctx.param (params::mbXo (3)) };
        int soloBand = -1;
        for (int b = 0; b < params::mbBands; ++b)
        {
            const double lo = b == 0 ? fMin : xo[b - 1], hi = b == params::mbBands - 1 ? fMax : xo[b];
            const float xa = std::max (p.getX(), xOf (lo)), xb = std::min (p.getRight(), xOf (hi));
            const auto c = mbColours[b];
            const bool byp = ctx.param (params::mb (b + 1, "bypass")) >= 0.5f;
            if (ctx.param (params::mb (b + 1, "solo")) >= 0.5f && soloBand < 0)
                soloBand = b;
            // the gain reduction of the band now: a bar that hangs from the top
            const float gr = on && ! byp ? std::max (0.0f, -mb.gainReductionDb (b)) : 0.0f;
            const float yb = yOv (-std::min (12.0f, gr));
            auto bar = juce::Rectangle<float> (xa + 3.0f, p.getY(), xb - xa - 6.0f, yb - p.getY());
            g.setGradientFill (juce::ColourGradient (c.withAlpha (0.45f), 0.0f, p.getY(), c.withAlpha (0.15f), 0.0f, yb, false));
            g.fillRect (bar);
            g.setColour (c);
            g.fillRect (bar.removeFromBottom (2.0f));
            // name and reduction
            g.setColour (byp ? col::text3 : c);
            g.setFont (semibold (11.5f));
            const auto name = juce::String (params::mbBandNames[b]) + (byp ? "  M" : juce::String());
            g.drawText (name, juce::Rectangle<float> (xa, p.getBottom() - 34.0f, xb - xa, 14.0f), juce::Justification::centred, false);
            g.setColour (col::text2);
            g.setFont (font (11.5f));
            g.drawText (gr > 0.05f ? "GR " + fmtMinus (-gr, 1) + " dB" : juce::String ("GR 0.0 dB"), juce::Rectangle<float> (xa, p.getBottom() - 19.0f, xb - xa, 14.0f),
                        juce::Justification::centred, false);
        }
        // D-064: the default crossovers (120 Hz, 650 Hz, 5.5 kHz) as grey guides
        for (int i = 0; i < 3; ++i)
        {
            auto* prm = ctx.apvts.getParameter (params::mbXo (i + 1));
            const float x = xOf (prm->convertFrom0to1 (prm->getDefaultValue()));
            const float d[] = { 2.0f, 4.0f };
            g.setColour (col::text2.withAlpha (0.35f));
            g.drawDashedLine ({ x, p.getY(), x, p.getBottom() }, d, 2, 1.0f);
        }
        // the crossovers (mockup v36): dashed lines in the colour of the band above, with a ring handle near the top
        hits.clear();
        for (int i = 0; i < 3; ++i)
        {
            const float x = xOf (xo[i]);
            const auto c = mbColours[i + 1];
            const float d3[] = { 3.0f, 3.0f };
            g.setColour (c.withAlpha (on ? (dragHit == i ? 0.9f : 0.55f) : 0.3f));
            g.drawDashedLine ({ x, p.getY(), x, p.getBottom() }, d3, 2, dragHit == i ? 2.0f : 1.2f);
            Hit h { { x, p.getY() + 46.0f }, true, params::mbXo (i + 1), {}, 30.0, 16000.0 };
            hits.push_back (h);
            handle (g, h.pos, c, on, dragHit == i, hzRound (xo[i]), p, 0, true);
        }
        if (soloBand >= 0)
            soloMask (g, p, soloBand == 0 ? fMin : xo[soloBand - 1], soloBand == params::mbBands - 1 ? fMax : xo[soloBand], mbColours[soloBand],
                      "Solo " + juce::String (params::mbBandNames[soloBand]));
        overlayTag (g, p, multiband, tr ("drag a handle to move a crossover"));
    }

    void paintSaturation (juce::Graphics& g, juce::Rectangle<float> p, bool on)
    {
        int soloBand = -1;
        hits.clear();
        for (int b = 0; b < params::satBands; ++b)
        {
            const double lo = b == 0 ? fMin : satEdges[b - 1], hi = b == params::satBands - 1 ? fMax : satEdges[b];
            const float xa = std::max (p.getX(), xOf (lo)), xb = std::min (p.getRight(), xOf (hi));
            const auto c = satColours[b];
            const bool mute = ctx.param (params::sat (b + 1, "mute")) >= 0.5f;
            if (ctx.param (params::sat (b + 1, "solo")) >= 0.5f && soloBand < 0)
                soloBand = b;
            const float drive = ctx.param (params::sat (b + 1, "drive"));
            const int type = juce::jlimit (0, params::choice::satType.size() - 1, juce::roundToInt (ctx.param (params::sat (b + 1, "type"))));
            // the drive of the band: a column that rises from the bottom
            const float yd = yOv (drive);
            const auto cc = mute || ! on ? col::text3 : c;
            auto colm = juce::Rectangle<float> (xa + 3.0f, yd, xb - xa - 6.0f, p.getBottom() - yd);
            g.setGradientFill (juce::ColourGradient (cc.withAlpha (0.34f), 0.0f, yd, cc.withAlpha (0.04f), 0.0f, p.getBottom(), false));
            g.fillRect (colm);
            g.setColour (cc.withAlpha (0.9f));
            g.fillRect (colm.removeFromTop (2.0f));
            g.setColour (mute ? col::text3 : c);
            g.setFont (semibold (11.5f));
            g.drawText (juce::String (params::satBandNames[b]) + (mute ? "  M" : ""), juce::Rectangle<float> (xa, p.getY() + 32.0f, xb - xa, 14.0f),
                        juce::Justification::centred, false);
            g.setColour (col::text2);
            g.setFont (font (11.0f));
            if (xb - xa > 46.0f)
                g.drawText (params::choice::satType[type] + " " + juce::String (drive, 1) + " dB", juce::Rectangle<float> (xa, p.getY() + 46.0f, xb - xa, 14.0f),
                            juce::Justification::centred, false);
            Hit h { { (xa + xb) * 0.5f, yd }, false, {}, params::sat (b + 1, "drive"), 0.0, 0.0, 0.0, 24.0 };
            hits.push_back (h);
            handle (g, h.pos, c, on && ! mute, dragHit == b, dragHit == b ? juce::String (drive, 1) + " dB" : juce::String(), p, 1);
        }
        if (soloBand >= 0)
            soloMask (g, p, soloBand == 0 ? fMin : satEdges[soloBand - 1], soloBand == params::satBands - 1 ? fMax : satEdges[soloBand], satColours[soloBand],
                      "Solo " + juce::String (params::satBandNames[soloBand]));
        overlayTag (g, p, saturation, tr ("drag a dot up or down to set the drive of the band"));
    }

    void paintLowEnd (juce::Graphics& g, juce::Rectangle<float> p, bool on)
    {
        const double fs = preclean::sampleRate (ctx);
        const bool liftOn = ctx.param ("lem_lift_on") >= 0.5f, monoOn = ctx.param ("lem_mono_on") >= 0.5f;
        const bool rotOn = ctx.param ("lem_rot_on") >= 0.5f, subOn = ctx.param ("lem_sub_on") >= 0.5f;
        const double liftF = ctx.param ("lem_lift_freq"), liftDb = liftOn ? ctx.param ("lem_lift_db") : 0.0;
        const auto shelf = dsp::Coeffs::lowShelf (fs, liftF, 0.71, liftDb);
        strokeCurve (g, p, [&] (double f) { return shelf.magnitudeDb (fs, f); }, liftColour, on && liftOn, true);
        hits.clear();
        const auto vline = [&] (double f, juce::Colour c, bool active, const juce::String& id, double lo, double hi, const juce::String& label, float y, int index)
        {
            const float x = xOf (f);
            const float d[] = { 4.0f, 3.0f };
            g.setColour (c.withAlpha (active ? 0.8f : 0.25f));
            g.drawDashedLine ({ x, p.getY(), x, p.getBottom() }, d, 2, dragHit == index ? 2.0f : 1.3f);
            Hit h { { x, y }, true, id, {}, lo, hi };
            hits.push_back (h);
            // an inactive part keeps a quiet handle without a label
            handle (g, h.pos, c, active, dragHit == index, active || dragHit == index ? label : juce::String(), p, 2);
        };
        const float row = p.getHeight() / 4.6f;
        vline (ctx.param ("lem_mono_freq"), leColour, on && monoOn, "lem_mono_freq", 40.0, 300.0, "Mono " + hzRound (ctx.param ("lem_mono_freq")), p.getY() + 1.4f * row, 0);
        Hit lift { { xOf (liftF), yOv (liftDb) }, false, "lem_lift_freq", "lem_lift_db", 60.0, 200.0, 0.0, 6.0 };
        hits.push_back (lift);
        handle (g, lift.pos, liftColour, on && liftOn, dragHit == 1, "Lift " + hzRound (liftF) + " " + fmtSigned (liftDb, 1) + " dB", p, 2);
        vline (ctx.param ("lem_rot_freq"), juce::Colour (0xffb78cff), on && rotOn, "lem_rot_freq", 30.0, 200.0, "Phase " + hzRound (ctx.param ("lem_rot_freq")),
               p.getY() + 3.0f * row, 2);
        vline (ctx.param ("lem_sub_tune"), col::magenta, on && subOn, "lem_sub_tune", 30.0, 90.0, "Sub " + hzRound (ctx.param ("lem_sub_tune")), p.getY() + 2.2f * row, 3);
        if (ctx.param ("lem_mono_solo") >= 0.5f && monoOn)
            soloMask (g, p, fMin, ctx.param ("lem_mono_freq"), leColour, "Solo Mono");
        overlayTag (g, p, lowEnd, tr ("drag a line or the Lift dot"));
    }

    // ---- mouse ---------------------------------------------------------------------------------------
    void setValue (const juce::String& id, double v)
    {
        if (auto* prm = ctx.apvts.getParameter (id))
            prm->setValueNotifyingHost (prm->convertTo0to1 ((float) v));
    }
    void gesture (const juce::String& id, bool begin)
    {
        if (id.isEmpty())
            return;
        if (auto* prm = ctx.apvts.getParameter (id))
        {
            if (begin)
                prm->beginChangeGesture();
            else
                prm->endChangeGesture();
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const auto ov = overlay();
        if (ov == none || e.mods.isPopupMenu())
            return;
        if (ov == preClean)
            for (int k = 0; k < 2; ++k)
                if (markerFreq[(size_t) k] > 0.0 && markerRects[(size_t) k].contains (e.position))
                {
                    ctx.setParam (k == 0 ? "pc_mud_freq" : "pc_fizz_freq", (float) markerFreq[(size_t) k]);
                    return;
                }
        dragHit = hitAt (e.position);
        if (dragHit < 0)
            return;
        dragging = hits[(size_t) dragHit];
        if (ov == multiband && dragging.line)
        {
            // a crossover stays between its neighbours (a quarter octave apart)
            const double lo = dragHit > 0 ? ctx.param (params::mbXo (dragHit)) * 1.19 : 30.0;
            const double hi = dragHit < 2 ? ctx.param (params::mbXo (dragHit + 2)) / 1.19 : 16000.0;
            dragging.xLo = lo;
            dragging.xHi = hi;
        }
        gesture (dragging.xId, true);
        gesture (dragging.yId, true);
        cursor.reset();
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragHit < 0)
            return;
        if (dragging.xId.isNotEmpty())
            setValue (dragging.xId, juce::jlimit (dragging.xLo, dragging.xHi, fOf (e.position.x)));
        if (dragging.yId.isNotEmpty())
        {
            const double db = dbOfY (e.position.y);
            const double v = dragging.yNegative ? -db : db;
            setValue (dragging.yId, std::round (juce::jlimit (dragging.yLo, dragging.yHi, v) * 10.0) / 10.0);
        }
        repaint();
    }
    void mouseUp (const juce::MouseEvent&) override
    {
        if (dragHit < 0)
            return;
        gesture (dragging.xId, false);
        gesture (dragging.yId, false);
        dragHit = -1;
        repaint();
    }
    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (overlay() == none)
            return;
        const int h = hitAt (e.position);
        if (h < 0)
            return;
        // the depth (or the frequency of a line) goes back to its default
        const auto& hit = hits[(size_t) h];
        const auto id = hit.yId.isNotEmpty() ? hit.yId : hit.xId;
        if (auto* prm = ctx.apvts.getParameter (id))
        {
            prm->beginChangeGesture();
            prm->setValueNotifyingHost (prm->getDefaultValue());
            prm->endChangeGesture();
        }
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        cursor = e.position;
        int over = overlay() != none ? hitAt (e.position) : -1;
        bool overMarker = false;
        if (overlay() == preClean)
            overMarker = (markerFreq[0] > 0.0 && markerRects[0].contains (e.position)) || (markerFreq[1] > 0.0 && markerRects[1].contains (e.position));
        hoverHit = over >= 0 || overMarker ? std::max (over, 0) : -1;
        const bool lineHit = over >= 0 && hits[(size_t) over].line;
        setMouseCursor (lineHit ? juce::MouseCursor::LeftRightResizeCursor
                                : (hoverHit >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::CrosshairCursor));
        repaint();
    }
    void mouseExit (const juce::MouseEvent&) override
    {
        cursor.reset();
        hoverHit = -1;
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
    plot->selected = [this] { return ctx.selectedModule; };
    addAndMakeVisible (*plot);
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
    }
    smoothing.addItemList ({ compact ? "None" : "No smoothing", "1/12 oct", "1/6 oct", "1/3 oct", "1 oct" }, 1);
    smoothing.setSelectedId (ctx.engine.smoothing.load() + 1, juce::dontSendNotification);
    smoothing.onChange = [this] { applySettings(); };
}

SpectrumPanel::~SpectrumPanel() = default;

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
    if (ctx.selectedModule != shownModule)
    {
        shownModule = ctx.selectedModule;
        repaint(); // the legend follows the overlay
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
    markPanel (*this);
    drawPanel (g, getLocalBounds().toFloat());
    paintPanelHeader (g, getLocalBounds(), tr ("Spectrum"), {}, 0, Icon::spectrum);
    if (compact || legendArea.isEmpty())
        return;
    auto r = legendArea;
    const auto item = [&] (juce::Colour c, const juce::String& t, int kind = 0)
    {
        const int w = juce::roundToInt (juce::GlyphArrangement::getStringWidth (font (12.5f), t)) + 26;
        if (w > r.getWidth())
            return;
        auto cell = r.removeFromLeft (w);
        g.setColour (c);
        if (kind == 1)
            g.fillRoundedRectangle (juce::Rectangle<float> ((float) cell.getX(), (float) cell.getCentreY() - 4, 14, 8), 2.0f);
        else if (kind == 2)
        {
            juce::Path tri;
            tri.addTriangle ((float) cell.getX() + 1.0f, (float) cell.getCentreY() - 4.0f, (float) cell.getX() + 11.0f, (float) cell.getCentreY() - 4.0f,
                             (float) cell.getX() + 6.0f, (float) cell.getCentreY() + 3.0f);
            g.fillPath (tri);
        }
        else
            g.fillRoundedRectangle (juce::Rectangle<float> ((float) cell.getX(), (float) cell.getCentreY() - 1.5f, 14, 3), 1.5f);
        g.setColour (col::text2);
        g.setFont (font (12.5f));
        g.drawText (t, cell.withTrimmedLeft (18), juce::Justification::centredLeft);
    };
    item (inColour, "In");
    item (col::orange, "Out");
    if (ctx.selectedModule == cardPreClean)
    {
        item (col::text, tr ("Pre-Clean curve"));
        item (col::yellow, tr ("loudest resonance"), 2);
        return;
    }
    if (ctx.selectedModule == cardLowEnd)
    {
        item (liftColour, "Bass Lift");
        return;
    }
    const auto t = ctx.refs.target();
    juce::String refs;
    for (int i = 0; i < reference::ReferenceLibrary::numSlots; ++i)
        if (ctx.refs.isInTarget (i))
            refs << (refs.isEmpty() ? "R" : ", R") << (i + 1);
    item (col::blue.withAlpha (0.45f), t.count > 0 ? "Ref corridor (" + refs + ")" : juce::String ("Ref corridor (no refs)"), 1);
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
    if (compact)
    {
        place (smoothing, 74);
        place (modeCompact, 76);
    }
    else
    {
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
        legendArea = avail > 160 ? head.withTrimmedLeft (84) : juce::Rectangle<int>();
    }
    plot->setBounds (r.reduced (4, 4));
}
} // namespace mm::ui
