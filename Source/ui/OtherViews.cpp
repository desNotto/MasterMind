#include "ui/OtherViews.h"
#include "ui/Locale.h"

#include "presets/PresetManager.h"

namespace mm::ui
{
namespace
{
juce::Colour heat (float t)
{
    // perceptually ordered dark-to-bright palette (magma-like)
    static const juce::Colour stops[] = { juce::Colour (0xff0d0f13), juce::Colour (0xff2b1b5c), juce::Colour (0xff7a2a7f), juce::Colour (0xffd34f62),
                                          juce::Colour (0xfffb9a55), juce::Colour (0xfffcf2b0) };
    t = juce::jlimit (0.0f, 1.0f, t) * 5.0f;
    const int i = juce::jlimit (0, 4, (int) t);
    return stops[i].interpolatedWith (stops[i + 1], t - (float) i);
}

void sectionTitle (juce::Graphics& g, juce::Rectangle<int> r, const juce::String& t, const juce::String& sub = {}, int reserve = 0)
{
    drawPanel (g, r.toFloat());
    paintPanelHeader (g, r, t, sub, reserve);
}
} // namespace

// ---- Low-End -------------------------------------------------------------------------------------------
LowEndView::LowEndView (Context& c) : ctx (c), panel (c, true)
{
    addAndMakeVisible (panel);
    for (int b = -1; b < 2; ++b)
    {
        auto btn = std::make_unique<Btn> (b < 0 ? juce::String ("Full band") : juce::String (analysis::tonalBandName (b)), true);
        btn->onClick = [this, b]
        {
            ctx.monitoring.bandSolo = b;
            for (size_t i = 0; i < listen.size(); ++i)
                listen[i]->setToggleState ((int) i - 1 == b, juce::dontSendNotification);
        };
        setTip (*btn, "c:lo.listen");
        addAndMakeVisible (*btn);
        listen.push_back (std::move (btn));
    }
}

void LowEndView::resized()
{
    auto r = getLocalBounds();
    side = r.removeFromRight (r.getWidth() * 28 / 100);
    panel.setBounds (r.withTrimmedRight (8));
    auto s = side.withTrimmedTop (40).reduced (12, 0);
    for (auto& b : listen)
    {
        b->setBounds (s.removeFromTop (28));
        s.removeFromTop (6);
    }
}

void LowEndView::paint (juce::Graphics& g)
{
    sectionTitle (g, side, tr ("Low-band listen"));
    auto r = side.withTrimmedTop (40 + 3 * 34 + 10).reduced (12, 0);
    const auto& t = viewTap (ctx);
    const auto target = ctx.refs.target();
    g.setColour (col::text2);
    g.setFont (semibold (13.0f));
    g.drawText (tr ("Crest per band (5.8)"), r.removeFromTop (20), juce::Justification::left);
    g.setFont (font (12.0f));
    for (int b = 0; b < analysis::numTonalBands; ++b)
    {
        auto row = r.removeFromTop (22);
        g.setColour (col::text);
        g.drawText (analysis::tonalBandName (b), row.removeFromLeft (70), juce::Justification::left);
        g.setColour (col::text);
        g.drawText (juce::String (t.crest6[(size_t) b], 1) + " dB", row.removeFromLeft (70), juce::Justification::right);
        if (target.count > 0)
        {
            const double d = t.crest6[(size_t) b] - target.crest[(size_t) b];
            g.setColour (d < -2.0 ? col::bad : (d < -1.0 ? col::warn : col::ok));
            g.drawText (fmtSigned (d) + " vs ref", row, juce::Justification::right);
        }
    }
    r.removeFromTop (8);
    g.setColour (col::text3);
    g.drawFittedText ("Lower crest than the reference means the band is more compressed (flatter drums or bass).", r.removeFromTop (40), juce::Justification::topLeft, 3);
}

void LowEndView::update() { repaint(); panel.repaint(); }

// ---- Stereo --------------------------------------------------------------------------------------------
StereoView::StereoView (Context& c) : ctx (c), panel (c, true) { addAndMakeVisible (panel); }

void StereoView::resized()
{
    auto r = getLocalBounds();
    bars = r.removeFromBottom (r.getHeight() * 36 / 100);
    panel.setBounds (r.withTrimmedBottom (8));
}

void StereoView::paint (juce::Graphics& g)
{
    sectionTitle (g, bars, tr ("Width and mono compatibility per band"));
    const auto& t = viewTap (ctx);
    auto r = bars.withTrimmedTop (40).reduced (16, 8);
    const float w = r.getWidth() / 4.0f;
    static const char* names[] = { "< 150 Hz", "150\xe2\x80\x93" "500 Hz", "0.5\xe2\x80\x93" "4 kHz", "> 4 kHz" };
    for (int b = 0; b < analysis::numStereoBands; ++b)
    {
        const auto& s = t.bandsIntegrated[(size_t) b];
        auto cell = juce::Rectangle<float> (r.getX() + b * w, (float) r.getY(), w - 16, (float) r.getHeight());
        g.setColour (col::text);
        g.setFont (semibold (13.0f));
        g.drawText (juce::String (juce::CharPointer_UTF8 (names[b])), cell.removeFromTop (18), juce::Justification::left);
        const auto bar = [&] (const juce::String& label, float frac, juce::Colour c, const juce::String& value)
        {
            auto row = cell.removeFromTop (34);
            g.setColour (col::text3);
            g.setFont (font (12.0f));
            g.drawText (label, row.removeFromTop (14), juce::Justification::left);
            auto track = row.reduced (0, 4);
            g.setColour (col::sunk);
            g.fillRoundedRectangle (track, 3.0f);
            g.setColour (c);
            g.fillRoundedRectangle (track.withWidth (track.getWidth() * juce::jlimit (0.0f, 1.0f, frac)), 3.0f);
            g.setColour (col::text);
            g.drawText (value, track.reduced (6, 0), juce::Justification::centredRight);
        };
        bar ("Width (side/mid)", (float) s.widthPercent / 100.0f, col::blue, juce::String (juce::roundToInt (s.widthPercent)) + "%");
        bar ("Mono loss", (float) -s.monoLossDb / 6.0f, s.monoLossDb >= -1 ? col::ok : (s.monoLossDb >= -3 ? col::warn : col::bad), fmtMinus (s.monoLossDb) + " dB");
        bar ("Correlation", (float) (s.correlation + 1.0) * 0.5f, s.correlation >= 0.5 ? col::ok : col::warn, fmtSigned (s.correlation, 2));
    }
}

void StereoView::update() { repaint(); panel.repaint(); }

// ---- Spectrogram -----------------------------------------------------------------------------------------
SpectrogramView::SpectrogramView (Context& c) : ctx (c)
{
    addAndMakeVisible (tapSel);
    addAndMakeVisible (seconds);
    addAndMakeVisible (freeze);
    tapSel.setSelected (1, false);
    tapSel.onChange = [this] (int i)
    {
        shownTap = i;
        lastIndex = 0;
        columns.clear();
    };
    seconds.addItemList ({ "Window 5 s", "Window 10 s", "Window 20 s", "Window 30 s", "Window 60 s" }, 1);
    seconds.setSelectedId (3, juce::dontSendNotification);
    setTip (seconds, "c:sg.window");
    setTip (freeze, "c:sg.freeze");
    setTip (tapSel, "c:an.seg");
}

void SpectrogramView::resized()
{
    auto r = getLocalBounds();
    auto bottom = r.removeFromBottom (r.getHeight() * 34 / 100);
    plot = r.withTrimmedBottom (8);
    auto head = plot.removeFromTop (32).reduced (8, 4);
    freeze.setBounds (head.removeFromRight (70));
    head.removeFromRight (6);
    seconds.setBounds (head.removeFromRight (120));
    head.removeFromRight (6);
    tapSel.setBounds (head.removeFromRight (90));
    plot = plot.reduced (8, 4).withTrimmedLeft (40).withTrimmedBottom (14);
    const int w = (bottom.getWidth() - 16) / 3;
    harsh = bottom.removeFromLeft (w);
    bottom.removeFromLeft (8);
    crest = bottom.removeFromLeft (w);
    bottom.removeFromLeft (8);
    damage = bottom;
}

void SpectrogramView::update()
{
    if (freeze.getToggleState())
        return;
    std::vector<std::array<float, analysis::TapAnalyzer::spectrogramBins>> fresh;
    lastIndex = ctx.engine.copySpectrogram (shownTap == 1, lastIndex, fresh);
    columns.insert (columns.end(), fresh.begin(), fresh.end());
    static const double secs[] = { 5, 10, 20, 30, 60 };
    const auto maxCols = (size_t) (secs[juce::jlimit (0, 4, seconds.getSelectedId() - 1)] * ctx.engine.spectrogramColumnRate());
    if (columns.size() > maxCols)
        columns.erase (columns.begin(), columns.begin() + (long) (columns.size() - maxCols));
    // D-061: nothing new, nothing to draw; new columns shift the image instead of a full rebuild
    if (fresh.empty() && image.isValid() && image.getWidth() == (int) std::max<size_t> (1, maxCols))
        return;
    rebuildImage ((int) fresh.size());
    repaint();
}

void SpectrogramView::rebuildImage (int added)
{
    static const double secs[] = { 5, 10, 20, 30, 60 };
    const int cols = std::max (1, (int) (secs[juce::jlimit (0, 4, seconds.getSelectedId() - 1)] * ctx.engine.spectrogramColumnRate()));
    constexpr int bins = analysis::TapAnalyzer::spectrogramBins;
    size_t first = 0;
    if (image.getWidth() != cols || added < 0 || added >= cols)
    {
        image = image.getWidth() == cols ? image : juce::Image (juce::Image::RGB, cols, bins, true);
        image.clear (image.getBounds(), col::sunk);
    }
    else
    {
        // the old columns move left by the new ones (the same pixels as a full rebuild)
        image.moveImageSection (0, 0, added, 0, cols - added, bins);
        image.clear ({ cols - added, 0, added, bins }, col::sunk);
        first = columns.size() - std::min (columns.size(), (size_t) added);
    }
    const int start = cols - (int) columns.size();
    juce::Image::BitmapData data (image, juce::Image::BitmapData::writeOnly);
    for (size_t x = first; x < columns.size(); ++x)
        for (int b = 0; b < bins; ++b)
        {
            const float db = columns[x][(size_t) b];
            data.setPixelColour (start + (int) x, bins - 1 - b, heat ((db + 100.0f) / 90.0f));
        }
}

void SpectrogramView::mouseDown (const juce::MouseEvent& e)
{
    if (! plot.contains (e.getPosition()))
        return;
    const double fx = (double) (plot.getBottom() - e.y) / plot.getHeight();
    const double f = 20.0 * std::pow (1000.0, fx);
    static const double secs[] = { 5, 10, 20, 30, 60 };
    const double window = secs[juce::jlimit (0, 4, seconds.getSelectedId() - 1)];
    const double t = (double) (e.x - plot.getRight()) / plot.getWidth() * window;
    const int col = (int) columns.size() - 1 + (int) std::round (t * ctx.engine.spectrogramColumnRate());
    float level = -100.0f;
    if (col >= 0 && col < (int) columns.size())
        level = columns[(size_t) col][(size_t) juce::jlimit (0, analysis::TapAnalyzer::spectrogramBins - 1, (int) (fx * analysis::TapAnalyzer::spectrogramBins))];
    readout = juce::String (f, f < 1000 ? 0 : 1) + " Hz, " + juce::String (t, 1) + " s, " + fmtMinus (level) + " dB";
    repaint();
}

void SpectrogramView::paint (juce::Graphics& g)
{
    auto top = getLocalBounds().withHeight (plot.getBottom() + 18);
    sectionTitle (g, top, tr ("Spectrogram"), tr ("mid signal, log frequency"), 320);
    if (image.isValid())
        g.drawImage (image, plot.toFloat(), juce::RectanglePlacement::stretchToFit);
    g.setColour (col::text2);
    g.setFont (font (12.0f));
    for (double f : { 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0 })
    {
        const float y = plot.getBottom() - (float) (std::log (f / 20.0) / std::log (1000.0)) * plot.getHeight();
        g.drawText (f >= 1000 ? juce::String ((int) (f / 1000)) + "k" : juce::String ((int) f), juce::Rectangle<float> ((float) plot.getX() - 38, y - 7, 34, 14), juce::Justification::right);
        g.setColour (juce::Colours::white.withAlpha (0.06f));
        g.drawHorizontalLine ((int) y, (float) plot.getX(), (float) plot.getRight());
        g.setColour (col::text2);
    }
    if (readout.isNotEmpty())
    {
        g.setColour (col::tipBg);
        g.fillRoundedRectangle (juce::Rectangle<float> ((float) plot.getX() + 8, (float) plot.getY() + 8, 230, 22), 5.0f);
        g.setColour (col::tipText);
        g.drawText (readout, juce::Rectangle<int> (plot.getX() + 14, plot.getY() + 8, 220, 22), juce::Justification::centredLeft);
    }

    const auto& t = viewTap (ctx);
    const auto target = ctx.refs.target();
    // Harshness (5.7)
    sectionTitle (g, harsh, tr ("Harshness"), juce::String (juce::CharPointer_UTF8 ("3\xe2\x80\x93" "8 kHz vs 0.5\xe2\x80\x93" "2 kHz")));
    {
        auto r = harsh.withTrimmedTop (36).reduced (10, 6);
        const double ref = target.count > 0 ? target.harshness : ctx.snap.targets.harshness;
        const double d = t.harshness - ref;
        g.setColour (d <= 1.5 ? col::ok : (d <= 3.0 ? col::warn : col::bad));
        g.setFont (font (22.0f, true));
        g.drawText (fmtSigned (d) + " dB", r.removeFromTop (28), juce::Justification::left);
        g.setColour (col::text3);
        g.setFont (font (12.0f));
        g.drawText (target.count > 0 ? tr ("vs reference set") : tr ("vs default target"), r.removeFromTop (16), juce::Justification::left);
        auto hr = r.toFloat().reduced (0, 4);
        g.setColour (col::sunk);
        g.fillRoundedRectangle (hr, 5.0f);
        if (t.harshHistory.size() > 1)
        {
            juce::Path p;
            for (size_t i = 0; i < t.harshHistory.size(); ++i)
            {
                const float x = hr.getRight() - (float) (t.harshHistory.size() - 1 - i) / 30.0f * hr.getWidth();
                const float y = hr.getCentreY() - (float) (t.harshHistory[i] - ref) / 12.0f * hr.getHeight();
                i == 0 ? p.startNewSubPath (x, juce::jlimit (hr.getY(), hr.getBottom(), y)) : p.lineTo (x, juce::jlimit (hr.getY(), hr.getBottom(), y));
            }
            g.setColour (col::orange);
            g.strokePath (p, juce::PathStrokeType (1.5f));
        }
        g.setColour (col::text3);
        g.drawHorizontalLine ((int) hr.getCentreY(), hr.getX(), hr.getRight());
        g.drawText ("30 s history", hr.reduced (6, 2), juce::Justification::bottomLeft);
    }
    // Dynamics per band (5.8)
    sectionTitle (g, crest, tr ("Dynamics per band"), tr ("crest factor, dB"));
    {
        auto r = crest.withTrimmedTop (36).reduced (10, 4);
        const float bw = r.getWidth() / 6.0f;
        float mx = 1.0f;
        for (auto v : t.crest6)
            mx = std::max (mx, (float) v);
        for (int b = 0; b < analysis::numTonalBands; ++b)
        {
            auto cell = juce::Rectangle<float> (r.getX() + b * bw + 4, (float) r.getY(), bw - 8, r.getHeight() - 30.0f);
            const float h = cell.getHeight() * juce::jlimit (0.0f, 1.0f, (float) t.crest6[(size_t) b] / std::max (20.0f, mx));
            g.setColour (col::blue.withAlpha (0.7f));
            g.fillRect (cell.withTop (cell.getBottom() - h));
            if (target.count > 0)
            {
                const float ry = cell.getBottom() - cell.getHeight() * juce::jlimit (0.0f, 1.0f, (float) target.crest[(size_t) b] / std::max (20.0f, mx));
                g.setColour (col::magenta);
                g.fillRect (cell.getX(), ry - 1, cell.getWidth(), 2.0f);
            }
            g.setColour (col::text);
            g.setFont (font (12.0f));
            g.drawText (juce::String (t.crest6[(size_t) b], 1), juce::Rectangle<float> (cell.getX() - 4, cell.getBottom() + 1, cell.getWidth() + 8, 14), juce::Justification::centred);
            g.setColour (col::text3);
            g.drawText (analysis::tonalBandName (b), juce::Rectangle<float> (cell.getX() - 6, cell.getBottom() + 14, cell.getWidth() + 12, 14), juce::Justification::centred);
        }
    }
    // Limiter damage (5.9)
    sectionTitle (g, damage, tr ("Overs and limiter damage"));
    {
        auto r = damage.withTrimmedTop (36).reduced (10, 4);
        g.setFont (font (12.0f));
        g.setColour (col::text2);
        g.drawText ("Before limiter: sample overs " + juce::String ((juce::int64) ctx.snap.preLimiterSampleOvers) + ", inter-sample overs " + juce::String ((juce::int64) ctx.snap.preLimiterTpOvers),
                    r.removeFromTop (16), juce::Justification::left);
        const auto stats = [] (const std::array<uint64_t, analysis::GrHistogram::bins>& h, double& above3, double& above6)
        {
            uint64_t total = 0, a3 = 0, a6 = 0;
            for (int b = 0; b < analysis::GrHistogram::bins; ++b)
            {
                total += h[(size_t) b];
                if (b * analysis::GrHistogram::binWidth >= 3.0)
                    a3 += h[(size_t) b];
                if (b * analysis::GrHistogram::binWidth >= 6.0)
                    a6 += h[(size_t) b];
            }
            above3 = total ? 100.0 * a3 / total : 0.0;
            above6 = total ? 100.0 * a6 / total : 0.0;
        };
        for (int which = 0; which < 2; ++which)
        {
            const auto& h = which == 0 ? ctx.snap.clipHist : ctx.snap.limHist;
            double a3, a6;
            stats (h, a3, a6);
            auto row = r.removeFromTop ((r.getHeight()) / (2 - which));
            g.setColour (col::text);
            g.setFont (semibold (12.5f));
            g.drawText ((which == 0 ? "Inflator clip" : "Limiter") + juce::String (":  > 3 dB ") + juce::String (a3, 1) + "%,  > 6 dB " + juce::String (a6, 1) + "%",
                        row.removeFromTop (16), juce::Justification::left);
            auto hr = row.toFloat().reduced (0, 3);
            uint64_t mx = 1;
            for (int b = 1; b < analysis::GrHistogram::bins; ++b)
                mx = std::max (mx, h[(size_t) b]);
            const float bw = hr.getWidth() / 48.0f;
            for (int b = 1; b < 48; ++b)
            {
                const float frac = (float) h[(size_t) b] / (float) mx;
                g.setColour (b * analysis::GrHistogram::binWidth >= 6.0 ? col::bad : (b * analysis::GrHistogram::binWidth >= 3.0 ? col::warn : col::orange));
                g.fillRect (hr.getX() + b * bw, hr.getBottom() - frac * hr.getHeight(), bw - 1, frac * hr.getHeight());
            }
        }
    }
}

} // namespace mm::ui
