#include "ui/ModuleEditors.h"
#include "ui/Locale.h"

#include "automatch/MatchEngine.h"
#include "dsp/BusComp.h"
#include "dsp/FastFFT.h"
#include "dsp/LowEnd.h"
#include "dsp/ClipLimit.h"
#include "dsp/Dynamics.h"
#include "dsp/PhaseAuto.h"
#include "dsp/PultecEq.h"
#include "dsp/SatStereo.h"
#include "ui/EyesView.h"
#include "state/Parameters.h"

#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <limits>
#include <thread>

namespace mm::ui
{
namespace
{
constexpr int headH = 32;
constexpr int knobH = 64;
// six Saturation bands (mockup v21, D-047)
const juce::Colour satColours[6] = { juce::Colour (0xff4ea1ff), juce::Colour (0xff4fc6e0), juce::Colour (0xff3ecf8e),
                                     juce::Colour (0xffff9f43), juce::Colour (0xffe35bd8), juce::Colour (0xffb78cff) };

float noSignal() { return std::numeric_limits<float>::quiet_NaN(); }

juce::String hzShort (float f) { return f >= 1000.0f ? juce::String (f / 1000.0f, f >= 10000.0f ? 0 : 1) + "k" : juce::String (juce::roundToInt (f)); }
juce::String hzText (float f) { return f >= 1000.0f ? juce::String (f / 1000.0f, f >= 10000.0f ? 1 : 2) + " kHz" : juce::String (juce::roundToInt (f)) + " Hz"; }

/** Small painted element (readouts, section boxes). */
class Painter final : public juce::Component
{
public:
    std::function<void (juce::Graphics&, juce::Rectangle<int>)> draw;
    void paint (juce::Graphics& g) override
    {
        if (draw)
            draw (g, getLocalBounds());
    }
};

void drawSectionBox (juce::Graphics& g, juce::Rectangle<int> r)
{
    drawCard (g, r.toFloat()); // mockup v38: the same card everywhere
}

/** Gain reduction of the last 10 seconds (mockup v6, Bus Comp, Clipper, Limiter). */
class GrHistory final : public juce::Component
{
public:
    GrHistory (std::function<float()> src, float rangeDb, juce::String n) : source (std::move (src)), range (rangeDb), note (std::move (n)) { buf.fill (0.0f); }
    void push()
    {
        buf[(size_t) pos] = std::min (0.0f, source());
        pos = (pos + 1) % (int) buf.size();
        repaint();
    }
    void paint (juce::Graphics& g) override
    {
        drawSectionBox (g, getLocalBounds());
        auto r = getLocalBounds().reduced (10, 6);
        auto head = r.removeFromTop (18);
        g.setColour (col::text);
        g.setFont (semibold (13.0f));
        g.drawText (tr ("Gain reduction, last 10 s"), head, juce::Justification::centredLeft);
        g.setColour (col::text3);
        g.setFont (font (12.0f));
        g.drawText (note, head, juce::Justification::centredRight);
        r.removeFromTop (4);
        auto plot = r.withTrimmedRight (34).toFloat();
        if (plot.getHeight() < 16)
            return;
        g.setColour (col::sunk);
        g.fillRect (plot);
        for (int i = 0; i <= 2; ++i)
        {
            const float y = plot.getY() + plot.getHeight() * i / 2.0f;
            g.setColour (col::line);
            g.drawHorizontalLine ((int) y, plot.getX(), plot.getRight());
            g.setColour (col::text3);
            g.drawText (i == 0 ? juce::String ("0 dB") : fmtMinus (-range * i / 2.0f, 0) + " dB", juce::Rectangle<float> (plot.getRight() + 3, y - 7, 34, 14), juce::Justification::left);
        }
        juce::Path p;
        const int n = (int) buf.size();
        p.startNewSubPath (plot.getX(), plot.getY());
        for (int i = 0; i < n; ++i)
        {
            const float v = buf[(size_t) ((pos + i) % n)];
            p.lineTo (plot.getX() + plot.getWidth() * i / (n - 1.0f), plot.getY() + juce::jlimit (0.0f, 1.0f, -v / range) * plot.getHeight());
        }
        p.lineTo (plot.getRight(), plot.getY());
        p.closeSubPath();
        g.setColour (col::orange.withAlpha (0.35f));
        g.fillPath (p);
        g.setColour (col::orange);
        g.strokePath (p, juce::PathStrokeType (1.4f));
    }
    std::function<float()> source;
    float range;
    juce::String note;
    std::array<float, 300> buf {};
    int pos = 0;
};

} // namespace

// ==================================================================================================
const std::array<ModuleInfo, numModuleCards>& moduleList()
{
    // D-050: no Output card (its gain is the Last Stand of the Limiter, the dither is in the options)
    // D-062: the signal order of the chain, the Pre-Clean EQ first
    static const std::array<ModuleInfo, numModuleCards> list { { { "in", "Pre-Clean EQ", "in_on" }, { "bc", "Bus Comp", "bus_on" }, { "eq", "Pultec EQ", "eq_on" },
                                                                 { "mb", "Multiband", "mb_on" }, { "sat", "Saturation", "sat_on" }, { "le", "Low-End", "lem_on" },
                                                                 { "st", "Stereo", "st_on" }, { "cl", "Inflator", "clip_on" }, { "li", "Limiter", "lim_on" } } };
    return list;
}

int knobWidthFor (const juce::String& label) { return std::max (52, juce::roundToInt (juce::GlyphArrangement::getStringWidth (font (12.0f), label)) + 10); }

int layoutKnobRow (juce::Rectangle<int> row, const std::vector<Knob*>& ks, int gap)
{
    int x = row.getX();
    for (auto* k : ks)
    {
        const int w = (int) k->getProperties().getWithDefault ("w", 56);
        k->setBounds (x, row.getY(), w, (int) k->preferredHeight());
        x += w + gap;
    }
    return x - row.getX();
}

// ==================================================================================================
class ModuleBar::Tile final : public juce::Component
{
public:
    Tile (Context& c, int i) : ctx (c), idx (i), led (c.apvts, moduleList()[(size_t) i].onParam)
    {
        addAndMakeVisible (led);
        const juce::String key = moduleList()[(size_t) i].key;
        setTip (*this, "m:" + key);
        setTip (led, "m:" + key);
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    void resized() override { led.setBounds (getWidth() - 20, 4, 16, 16); }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (e.mouseWasClicked())
            ctx.selectedModule = idx;
    }

    void paint (juce::Graphics& g) override
    {
        const bool sel = ctx.selectedModule == idx, on = led.isOn();
        // mockup v36: a card; the selected tile is blue with a crisp edge
        const auto r = getLocalBounds().toFloat().reduced (0.5f);
        if (sel)
        {
            g.setGradientFill (juce::ColourGradient (juce::Colour (0xff1f2a3a), 0.0f, r.getY(), juce::Colour (0xff1a222f), 0.0f, r.getBottom(), false));
            g.fillRoundedRectangle (r, 8.0f);
            g.setColour (juce::Colour (0xff3b6bab));
            g.drawRoundedRectangle (r, 8.0f, 1.0f);
            g.setColour (juce::Colours::white.withAlpha (0.06f));
            g.drawHorizontalLine (juce::roundToInt (r.getY() + 1.0f), r.getX() + 8.0f, r.getRight() - 8.0f);
        }
        else
            drawCard (g, r);
        const float a = on ? 1.0f : 0.55f;
        static const char* shortNames[] = { "Pre-Clean", "Bus Comp", "Pultec", "Multiband", "Saturation", "Low-End", "Stereo", "Inflator", "Limiter" };
        auto in = getLocalBounds().reduced (8, 5);
        g.setColour (col::text.withAlpha (a));
        g.setFont (semibold (13.0f));
        g.drawText (shortNames[idx], in.removeFromTop (17).withTrimmedRight (14), juce::Justification::centredLeft, true);
        auto line = in.removeFromTop (17);
        g.setFont (font (12.5f));
        if (! on)
        {
            g.setColour (col::text3.withAlpha (a));
            g.drawText ("Off", line, juce::Justification::centredLeft);
        }
        else
        {
            const int pw = prefix.isEmpty() ? 0 : juce::roundToInt (juce::GlyphArrangement::getStringWidth (font (12.5f), prefix + " "));
            g.setColour (col::text3);
            g.drawText (prefix, line.removeFromLeft (pw), juce::Justification::centredLeft);
            g.setColour (valueAccent ? col::orange : col::text3);
            g.setFont (font (12.5f, valueAccent));
            g.drawText (value, line, juce::Justification::centredLeft, true);
        }
        if (! compact)
        {
            // mockup v38 (D-066): a faint line picture of the module in the corner and a glowing GR bar
            if (getHeight() >= 50)
                paintTileIcon (g, juce::Rectangle<float> (24.0f, 24.0f).withPosition ((float) getWidth() - 29.0f, (float) getHeight() - 36.0f), sel);
            auto bar = getLocalBounds().reduced (9, 0).removeFromBottom (9).removeFromTop (3).toFloat();
            drawMiniBar (g, bar, on ? gr : 0.0f, BarStyle::orange);
        }
    }

    void paintTileIcon (juce::Graphics& g, juce::Rectangle<float> box, bool sel) const
    {
        // the paths of the mockup tiles (viewBox 26 x 26)
        juce::Path p;
        const auto line = [&p] (float x0, float y0, float x1, float y1) { p.startNewSubPath (x0, y0); p.lineTo (x1, y1); };
        switch (idx)
        {
            case 0: p.startNewSubPath (2, 18); p.cubicTo (6, 18, 7, 10, 10, 10); p.cubicTo (13, 10, 14, 16, 17, 15); p.cubicTo (20, 14, 21, 8, 24, 8); line (2, 21, 24, 21); break;
            case 1: p.addRoundedRectangle (3.0f, 6.0f, 20.0f, 14.0f, 3.0f); p.startNewSubPath (7, 16); p.lineTo (11, 11); p.lineTo (14, 14); p.lineTo (19, 9); break;
            case 2: p.startNewSubPath (2, 16); p.cubicTo (6, 16, 7, 7, 10, 7); p.cubicTo (13, 7, 13, 16, 16, 16); p.cubicTo (19, 16, 20, 11, 24, 11); break;
            case 3: line (3, 20, 3, 12); line (8, 20, 8, 7); line (13, 20, 13, 10); line (18, 20, 18, 5); line (23, 20, 23, 13); break;
            case 4: p.startNewSubPath (2, 13); p.cubicTo (5, 13, 6, 5, 9, 5); p.cubicTo (12, 5, 11, 13, 13, 13); p.cubicTo (15, 13, 16, 21, 18, 21); p.cubicTo (21, 21, 21, 13, 24, 13); break;
            case 5: p.startNewSubPath (3, 13); p.cubicTo (5, 4, 8, 4, 10, 13); p.cubicTo (12, 22, 15, 22, 17, 13); p.cubicTo (18.5f, 7, 21, 8, 23, 13); line (2, 23, 24, 23); break;
            case 6: p.addEllipse (3.0f, 6.5f, 13.0f, 13.0f); p.addEllipse (10.0f, 6.5f, 13.0f, 13.0f); break;
            case 7: p.startNewSubPath (3, 20); p.cubicTo (8, 20, 9, 6, 13, 6); p.cubicTo (17, 6, 18, 20, 23, 20); line (13, 3, 13, 6); break;
            default: p.startNewSubPath (2, 17); p.lineTo (8, 9); p.lineTo (12, 13); p.lineTo (16, 6); p.lineTo (24, 6); break;
        }
        p.applyTransform (juce::AffineTransform::scale (box.getWidth() / 26.0f).translated (box.getX(), box.getY()));
        g.setColour ((sel ? juce::Colour (0xff8fc2ff) : col::text).withAlpha (sel ? 0.24f : 0.1f));
        g.strokePath (p, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    void refresh()
    {
        const auto& chain = ctx.proc.getChain();
        const auto oldPrefix = prefix, oldValue = value;
        const bool oldAccent = valueAccent;
        const float oldGr = gr;
        prefix.clear();
        value.clear();
        valueAccent = false;
        gr = 0.0f;
        const auto grText = [&] (float db, float range)
        {
            prefix = "GR";
            value = fmtMinus (db) + " dB";
            valueAccent = db < -0.05f;
            gr = -db / range;
        };
        switch (idx)
        {
            case cardPreClean:
            {
                // D-062: the cuts, "Clean" with both at 0 (mockup v28)
                const float mc = ctx.param ("pc_mud_cut"), fc = ctx.param ("pc_fizz_cut");
                if (mc < 0.05f && fc < 0.05f)
                    value = "Clean";
                else
                {
                    prefix = "Cut";
                    value = fmtMinus (-mc) + " / " + fmtMinus (-fc) + " dB";
                    valueAccent = true;
                }
                break;
            }
            case cardPultec:
            {
                // D-051: the Pultec knobs in short form, "Flat" with every knob at 0
                const float lb = ctx.param ("pq_lo_boost"), la = ctx.param ("pq_lo_atten"), hb = ctx.param ("pq_hi_boost"), ha = ctx.param ("pq_hi_atten");
                if (lb < 0.5f && la < 0.5f && hb < 0.5f && ha < 0.5f)
                    value = "Flat";
                else
                {
                    prefix = "L";
                    value = juce::String (juce::roundToInt (lb)) + "/" + juce::String (juce::roundToInt (la)) + "  H " + juce::String (juce::roundToInt (hb)) + "/"
                            + juce::String (juce::roundToInt (ha));
                    valueAccent = true;
                }
                break;
            }
            case cardMultiband:
            {
                float m = 0.0f;
                for (int b = 0; b < params::mbBands; ++b)
                    m = std::min (m, chain.getMultiband().gainReductionDb (b));
                grText (m, 6.0f);
                break;
            }
            case cardLowEnd: prefix = "Mono", value = juce::String (juce::roundToInt (ctx.param ("lem_mono_freq"))) + " Hz"; break;
            case cardBusComp: grText (chain.getBusComp().gainReductionDb(), 6.0f); break;
            case cardSaturation:
            {
                float m = 0.0f;
                for (int b = 1; b <= params::satBands; ++b)
                    m = std::max (m, ctx.param (params::sat (b, "drive")));
                prefix = "Max";
                value = juce::String (m, 1) + " dB";
                valueAccent = m > 0.05f;
                break;
            }
            case cardStereo:
                prefix = "Width";
                value = juce::String (juce::roundToInt (ctx.param ("st_mid_width"))) + " / " + juce::String (juce::roundToInt (ctx.param ("st_high_width"))) + "%";
                break;
            case cardInflator:
            {
                const float e = ctx.param ("infl_effect");
                prefix = "Effect";
                value = juce::String (juce::roundToInt (e)) + "%";
                valueAccent = e > 0.5f;
                gr = juce::jlimit (0.0f, 1.0f, chain.getInflator().inflateDb() / 6.0f);
                break;
            }
            default: grText (chain.getLimiter().gainReductionDb(), 6.0f); break;
        }
        // D-061: repaint only when the tile shows something new
        if (prefix != oldPrefix || value != oldValue || valueAccent != oldAccent || gr != oldGr)
            repaint();
    }

    Context& ctx;
    int idx;
    Led led;
    juce::String prefix, value;
    bool valueAccent = false, compact = false;
    float gr = 0.0f;
};

ModuleBar::ModuleBar (Context& c) : ctx (c)
{
    for (int i = 0; i < numModuleCards; ++i)
    {
        tiles.push_back (std::make_unique<Tile> (ctx, i));
        addAndMakeVisible (*tiles.back());
    }
}

ModuleBar::~ModuleBar() = default;

void ModuleBar::setCompact (bool c)
{
    compact = c;
    for (auto& t : tiles)
        t->compact = c;
    resized();
}

void ModuleBar::update()
{
    for (auto& t : tiles)
        t->refresh();
    if (shownSelection != ctx.selectedModule)
    {
        shownSelection = ctx.selectedModule;
        resized();
    }
}

void ModuleBar::resized()
{
    const int gap = 6;
    if (! compact)
    {
        constexpr int n = numModuleCards;
        const float w = (getWidth() - gap * (n - 1.0f)) / (float) n;
        for (int i = 0; i < n; ++i)
        {
            tiles[(size_t) i]->setBounds (juce::roundToInt (i * (w + gap)), 0, juce::roundToInt (w), getHeight());
            tiles[(size_t) i]->setVisible (true);
        }
        return;
    }
    // compact: fixed-width tiles, the selected one stays in view
    const int w = 96, visible = std::max (1, (getWidth() + gap) / (w + gap));
    const int first = juce::jlimit (0, std::max (0, numModuleCards - visible), ctx.selectedModule - visible / 2);
    for (int i = 0; i < numModuleCards; ++i)
    {
        const int x = (i - first) * (w + gap);
        tiles[(size_t) i]->setBounds (x, 0, w, getHeight());
        tiles[(size_t) i]->setVisible (x >= 0 && x + w <= getWidth());
    }
}

// ==================================================================================================
ModuleEditor::ModuleEditor (Context& c, int moduleIndex, juce::String sub) : ctx (c), index (moduleIndex), subtitle (std::move (sub))
{
    led = std::make_unique<Led> (ctx.apvts, moduleList()[(size_t) index].onParam);
    addAndMakeVisible (*led);
    setTip (*led, "m:" + juce::String (moduleList()[(size_t) index].key));
}

ModuleEditor::~ModuleEditor() = default;

bool ModuleEditor::moduleOn() const { return ctx.param (moduleList()[(size_t) index].onParam) >= 0.5f; }

void ModuleEditor::setCompact (bool c)
{
    if (c == compact)
        return;
    compact = c;
    compactChanged();
    resized();
}

void ModuleEditor::addRight (juce::Component& c, int width)
{
    if (c.getParentComponent() != this)
        addAndMakeVisible (c);
    right.push_back ({ &c, width });
}

Knob& ModuleEditor::makeKnob (juce::Component& parent, const juce::String& id, const juce::String& label, const juce::String& tipId, juce::Colour colour, bool bipolar)
{
    auto k = std::make_unique<Knob> (ctx.apvts, id, label, colour, bipolar);
    setTip (*k, "k:" + (tipId.isNotEmpty() ? tipId : id));
    k->getProperties().set ("w", knobWidthFor (label));
    auto& ref = *k;
    parent.addAndMakeVisible (ref);
    knobs.push_back (&ref);
    owned.push_back (std::move (k));
    return ref;
}

void ModuleEditor::update()
{
    for (auto* k : knobs)
        k->updateMeter();
    const bool on = moduleOn();
    if (on != lastOn)
    {
        lastOn = on;
        for (auto* child : getChildren())
        {
            const bool isRight = std::any_of (right.begin(), right.end(), [child] (const auto& p) { return p.first == child; });
            if (child != led.get() && ! isRight)
                child->setAlpha (on ? 1.0f : 0.55f);
        }
    }
}

void ModuleEditor::paint (juce::Graphics& g)
{
    markPanel (*this);
    drawPanel (g, getLocalBounds().toFloat());
    auto head = getLocalBounds().removeFromTop (headH);
    g.setColour (col::line);
    g.drawHorizontalLine (head.getBottom() - 1, 1.0f, (float) getWidth() - 1.0f);
    auto t = head.withTrimmedLeft (30);
    int rightEdge = getWidth() - 10;
    for (const auto& [c, w] : right)
        rightEdge = std::min (rightEdge, c->getX() - 8);
    t.setRight (rightEdge);
    const juce::String title = moduleList()[(size_t) index].name;
    g.setColour (col::text);
    g.setFont (semibold (14.0f));
    const int tw = juce::roundToInt (juce::GlyphArrangement::getStringWidth (semibold (14.0f), title)) + 10;
    g.drawText (title, t.removeFromLeft (tw), juce::Justification::centredLeft, false);
    if (subtitle.isNotEmpty() && ! compact)
    {
        g.setColour (col::text3);
        g.setFont (font (12.5f));
        g.drawText (tr (subtitle), t, juce::Justification::centredLeft, true);
    }
}

void ModuleEditor::resized()
{
    led->setBounds (10, 9, 14, 14);
    auto head = getLocalBounds().removeFromTop (headH).reduced (10, 4);
    for (const auto& [c, w] : right)
    {
        if (! c->isVisible())
            continue;
        c->setBounds (head.removeFromRight (w).withSizeKeepingCentre (w, 24));
        head.removeFromRight (6);
    }
    layoutBody (getLocalBounds().withTrimmedTop (headH).reduced (10, 8));
}

// ==================================================================================================
namespace
{
// ---- Pultec EQ (D-051, mockup v24) ---------------------------------------------------------------------
/** The response of the Pultec model to a flat signal: the whole curve and its four parts (dashed),
    measured from the model when a control changes (at most every 100 ms while it moves). */
class PqResponse final : public juce::Component
{
public:
    explicit PqResponse (Context& c) : ctx (c)
    {
        for (int i = 0; i <= 160; ++i)
            freqs.push_back (20.0 * std::pow (1000.0, i / 160.0));
        setTip (*this, "c:pq.response");
    }

    /** Re-measures when the settings changed; returns true when the curves are new. */
    bool refresh (const dsp::PultecEq::Settings& s)
    {
        const auto k = key (s);
        const double now = juce::Time::getMillisecondCounterHiRes();
        if (k == shownKey || now - lastMeasure < 100.0)
            return false;
        shownKey = k;
        lastMeasure = now;
        using P = dsp::PultecEq::Part;
        total = dsp::PultecEq::responseDb (s, freqs, P::all);
        const P ps[4] = { P::lowBoost, P::lowAtten, P::highBoost, P::highAtten };
        for (int i = 0; i < 4; ++i)
            parts[(size_t) i] = dsp::PultecEq::responseDb (s, freqs, ps[i]);
        // the peaks the knobs give and the low-end readout
        partPeak[0] = *std::max_element (parts[0].begin(), parts[0].end());
        partPeak[1] = *std::min_element (parts[1].begin(), parts[1].end());
        partPeak[2] = *std::max_element (parts[2].begin(), parts[2].end());
        partPeak[3] = *std::min_element (parts[3].begin(), parts[3].end());
        lowPeak = { 0.0f, 0.0 };
        lowDip = { 0.0f, 0.0 };
        for (size_t i = 0; i < freqs.size(); ++i)
            if (freqs[i] >= 20.0 && freqs[i] <= 700.0)
            {
                const float d = total[i] - s.outputDb;
                if (d > lowPeak.first)
                    lowPeak = { d, freqs[i] };
            }
        for (size_t i = 0; i < freqs.size(); ++i)
            if (freqs[i] > lowPeak.second && freqs[i] <= 1500.0 && total[i] - s.outputDb < lowDip.first)
                lowDip = { total[i] - s.outputDb, freqs[i] };
        repaint();
        return true;
    }

    void paint (juce::Graphics& g) override
    {
        drawSectionBox (g, getLocalBounds());
        auto r = getLocalBounds().reduced (10, 6);
        auto head = r.removeFromTop (18);
        g.setColour (col::text);
        g.setFont (semibold (13.0f));
        g.drawText (tr ("Response"), head.removeFromLeft (76), juce::Justification::centredLeft);
        static const juce::Colour pc[4] = { col::orange, col::blue, col::yellow, col::magenta };
        static const char* pn[4] = { "Lo boost", "Lo atten", "Hi boost", "Hi atten" };
        g.setFont (font (11.5f));
        for (int i = 0; i < 4 && head.getWidth() > 40; ++i)
        {
            const int w = juce::roundToInt (juce::GlyphArrangement::getStringWidth (font (11.5f), pn[i])) + 22;
            auto cell = head.removeFromLeft (w);
            g.setColour (pc[i]);
            const float y = (float) cell.getCentreY();
            const float dashes[] = { 3.0f, 2.0f };
            g.drawDashedLine (juce::Line<float> ((float) cell.getX(), y, (float) cell.getX() + 12.0f, y), dashes, 2, 2.0f);
            g.setColour (col::text3);
            g.drawText (pn[i], cell.withTrimmedLeft (16), juce::Justification::centredLeft);
        }
        r.removeFromTop (6);
        auto plot = r.withTrimmedLeft (26).withTrimmedBottom (14).toFloat();
        if (plot.getHeight() < 30.0f || total.empty())
            return;
        constexpr float range = 18.0f;
        const auto xOf = [&] (double f) { return plot.getX() + (float) (std::log (f / 20.0) / std::log (1000.0)) * plot.getWidth(); };
        const auto yOf = [&] (float db) { return plot.getCentreY() - juce::jlimit (-range - 1.0f, range + 1.0f, db) / range * plot.getHeight() * 0.5f; };
        g.setColour (col::sunk);
        g.fillRect (plot);
        g.setFont (font (11.5f));
        for (double f : { 20.0, 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0, 20000.0 })
        {
            g.setColour (col::line);
            g.drawVerticalLine ((int) xOf (f), plot.getY(), plot.getBottom());
            g.setColour (col::text3);
            g.drawText (f >= 1000.0 ? juce::String ((int) (f / 1000.0)) + "k" : juce::String ((int) f), juce::Rectangle<float> (xOf (f) - 16.0f, plot.getBottom() + 1.0f, 32.0f, 13.0f),
                        juce::Justification::centred);
        }
        for (float db = -range; db <= range; db += 6.0f)
        {
            g.setColour (db == 0.0f ? col::line2 : col::line);
            g.drawHorizontalLine ((int) yOf (db), plot.getX(), plot.getRight());
            g.setColour (col::text3);
            g.drawText (db == 0.0f ? juce::String ("0") : fmtSigned (db, 0), juce::Rectangle<float> (plot.getX() - 28.0f, yOf (db) - 7.0f, 24.0f, 14.0f), juce::Justification::centredRight);
        }
        g.saveState();
        g.reduceClipRegion (plot.toNearestInt());
        const auto pathOf = [&] (const std::vector<float>& v)
        {
            juce::Path pth;
            for (size_t i = 0; i < v.size(); ++i)
                i == 0 ? pth.startNewSubPath (xOf (freqs[i]), yOf (v[i])) : pth.lineTo (xOf (freqs[i]), yOf (v[i]));
            return pth;
        };
        for (int i = 0; i < 4; ++i)
        {
            juce::Path dashed;
            const float dashes[] = { 4.0f, 3.0f };
            juce::PathStrokeType (1.2f).createDashedStroke (dashed, pathOf (parts[(size_t) i]), dashes, 2);
            g.setColour (pc[i].withAlpha (0.9f));
            g.fillPath (dashed);
        }
        auto t = pathOf (total);
        auto fill = t;
        fill.lineTo (plot.getRight(), yOf (0.0f));
        fill.lineTo (plot.getX(), yOf (0.0f));
        fill.closeSubPath();
        g.setColour (col::yellow.withAlpha (0.08f));
        g.fillPath (fill);
        g.setColour (col::yellow);
        g.strokePath (t, juce::PathStrokeType (2.2f));
        g.restoreState();
    }

    static juce::String key (const dsp::PultecEq::Settings& s)
    {
        return juce::String (s.loFreq) + "," + juce::String (s.loBoost) + "," + juce::String (s.loAtten) + "," + juce::String (s.hiFreq) + "," + juce::String (s.hiBoost) + ","
               + juce::String (s.bandwidth) + "," + juce::String (s.hiAttenFreq) + "," + juce::String (s.hiAtten) + "," + juce::String (s.outputDb) + ","
               + juce::String (s.lowCutHz) + "," + juce::String (s.highCutHz); // D-056: the cuts redraw the curve too
    }

    Context& ctx;
    std::vector<double> freqs;
    std::vector<float> total;
    std::array<std::vector<float>, 4> parts;
    std::array<float, 4> partPeak {};
    std::pair<float, double> lowPeak { 0.0f, 0.0 }, lowDip { 0.0f, 0.0 };
    juce::String shownKey;
    double lastMeasure = 0.0;
};

class PultecEditor final : public ModuleEditor
{
public:
    explicit PultecEditor (Context& c) : ModuleEditor (c, cardPultec, "passive program EQ, a model of the EQP-1A circuit (wave digital filters)"), response (c)
    {
        addAndMakeVisible (response);
        readout = &own (std::make_unique<Painter>());
        readout->setInterceptsMouseClicks (false, false);
        readout->draw = [this] (juce::Graphics& g, juce::Rectangle<int> r)
        {
            if (response.total.empty())
                return;
            const auto dot = juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 "));
            const auto hzText = [] (double f) { return juce::String (juce::roundToInt (f)) + " Hz"; };
            juce::String t = "Low: ";
            t << (response.lowPeak.first > 0.05f ? fmtSigned (response.lowPeak.first, 1) + " dB @ " + hzText (response.lowPeak.second) : juce::String ("flat"));
            if (response.lowDip.first < -0.05f)
                t << dot << fmtSigned (response.lowDip.first, 1) << " dB @ " << hzText (response.lowDip.second);
            g.setColour (col::text2);
            g.setFont (font (12.5f));
            g.drawText (t, r, juce::Justification::centredRight, true);
        };
        addRight (*readout, 300);

        for (auto [seg, id, tip] : { std::tuple { &loFreq, "pq_lo_freq", "c:pq.lofreq" }, { &hiFreq, "pq_hi_freq", "c:pq.hifreq" }, { &attenFreq, "pq_hi_atten_freq", "c:pq.attfreq" } })
        {
            seg->attach (ctx.apvts, id);
            setTip (*seg, tip);
            addAndMakeVisible (*seg);
        }
        const auto whole = [] (Knob& k)
        {
            k.valueStep = 1.0f; // whole steps like the marks of the hardware
            k.formatter = [] (float v) { return juce::String (juce::roundToInt (v)); };
        };
        loBoost = &makeKnob (*this, "pq_lo_boost", "Boost", "pq.loboost", col::orange);
        loAtten = &makeKnob (*this, "pq_lo_atten", "Atten", "pq.loatten", col::blue);
        hiBoost = &makeKnob (*this, "pq_hi_boost", "Boost", "pq.hiboost", col::yellow);
        bandwidth = &makeKnob (*this, "pq_hi_bw", "Bandwidth", "pq.bw", col::text2);
        hiAtten = &makeKnob (*this, "pq_hi_atten", "Atten", "pq.hiatten", col::magenta);
        output = &makeKnob (*this, "pq_out", "Output", "pq.out", col::orange, true);
        // D-054: low cut and high cut after the EQ
        lowCut = &makeKnob (*this, "pq_lowcut", "Low cut", "pq.lowcut", col::text2);
        highCut = &makeKnob (*this, "pq_highcut", "High cut", "pq.highcut", col::text2);
        for (auto* k : { loBoost, loAtten, hiBoost, bandwidth, hiAtten })
            whole (*k);
    }

    int naturalHeight (int) const override { return compact ? headH + 8 + 2 * 112 + 16 : headH + 8 + 278 + 26; }

    void update() override
    {
        ModuleEditor::update();
        if (response.refresh (ctx.proc.getChain().pultecSnapshot()))
        {
            readout->repaint();
            repaint();
        }
    }

    void compactChanged() override { response.setVisible (! compact); }

    void layoutBody (juce::Rectangle<int> body) override
    {
        sections.clear();
        hintArea = {};
        const int gap = 10;
        if (! compact)
        {
            hintArea = body.removeFromBottom (18);
            body.removeFromBottom (6);
            response.setBounds (body.removeFromLeft (juce::jlimit (260, 420, body.getWidth() * 38 / 100)));
            body.removeFromLeft (gap);
        }
        const int cw = (body.getWidth() - gap) / 2, rowH = compact ? 112 : std::max (120, (body.getHeight() - gap) * 55 / 100);
        const auto box = [&] (int col, int row, int h)
        {
            return juce::Rectangle<int> (body.getX() + col * (cw + gap), body.getY() + (row == 0 ? 0 : rowH + gap), cw, h);
        };
        const auto lowBox = box (0, 0, rowH), highBox = box (1, 0, rowH);
        const int h2 = compact ? 112 : body.getHeight() - rowH - gap;
        const auto attBox = box (0, 1, h2), outBox = box (1, 1, h2);
        sections = { { lowBox, "LOW FREQUENCY", "cps" }, { highBox, "HIGH FREQUENCY", "kcs" }, { attBox, "HIGH ATTEN", "kcs" }, { outBox, "OUTPUT", "dB, cuts after the EQ" } };
        const int kw = 64, kh = (int) loBoost->preferredHeight();
        if (! compact)
        {
            // chips on top, two knobs under them with the dB they give
            loFreq.setBounds (lowBox.reduced (10, 0).withTrimmedTop (30).withHeight (24));
            hiFreq.setBounds (highBox.reduced (10, 0).withTrimmedTop (30).withHeight (24));
            const auto two = [&] (juce::Rectangle<int> b, Knob* k1, Knob* k2)
            {
                const int y = b.getY() + 62;
                k1->setBounds (b.getX() + b.getWidth() * 28 / 100 - kw / 2, y, kw, kh);
                k2->setBounds (b.getX() + b.getWidth() * 72 / 100 - kw / 2, y, kw, kh);
            };
            two (lowBox, loBoost, loAtten);
            two (highBox, hiBoost, bandwidth);
            attenFreq.setBounds (attBox.getX() + 10, attBox.getY() + 30, attBox.getWidth() / 2, 24);
            hiAtten->setBounds (attBox.getX() + attBox.getWidth() * 3 / 4 - kw / 2, attBox.getY() + 28, kw, kh);
            for (auto [k, pct] : { std::pair { output, 20 }, std::pair { lowCut, 50 }, std::pair { highCut, 80 } })
                k->setBounds (outBox.getX() + outBox.getWidth() * pct / 100 - kw / 2, outBox.getY() + 28, kw, kh);
        }
        else
        {
            loFreq.setBounds (lowBox.getX() + 10, lowBox.getY() + 28, lowBox.getWidth() / 2 - 10, 22);
            hiFreq.setBounds (highBox.getX() + 10, highBox.getY() + 28, highBox.getWidth() * 55 / 100 - 10, 22);
            attenFreq.setBounds (attBox.getX() + 10, attBox.getY() + 28, attBox.getWidth() * 4 / 10, 22);
            const auto at = [&] (Knob* k, juce::Rectangle<int> b, int pct) { k->setBounds (b.getX() + b.getWidth() * pct / 100 - kw / 2, b.getY() + 24, kw, kh); };
            at (loBoost, lowBox, 66);
            at (loAtten, lowBox, 88);
            at (hiBoost, highBox, 70);
            at (bandwidth, highBox, 90);
            at (hiAtten, attBox, 75);
            at (output, outBox, 20);
            at (lowCut, outBox, 50);
            at (highCut, outBox, 80);
        }
    }

    void paint (juce::Graphics& g) override
    {
        ModuleEditor::paint (g);
        for (const auto& sct : sections)
        {
            drawSectionBox (g, sct.r);
            auto t = sct.r.reduced (10, 0).withHeight (26);
            g.setColour (col::text);
            g.setFont (semibold (13.0f));
            g.drawText (sct.title, t, juce::Justification::centredLeft);
            if (! compact)
            {
                g.setColour (col::text3);
                g.setFont (font (12.0f));
                g.drawText (sct.unit, t, juce::Justification::centredRight);
            }
        }
        if (compact || response.total.empty())
            return;
        // the dB each knob gives at its frequency (measured from the model)
        g.setFont (font (11.5f));
        g.setColour (col::ok);
        const auto under = [&] (Knob* k, const juce::String& text)
        {
            g.drawText (text, juce::Rectangle<int> (k->getX() - 20, k->getBottom() - 2, k->getWidth() + 40, 14), juce::Justification::centred);
        };
        const auto approx = juce::String (juce::CharPointer_UTF8 ("\xe2\x89\x88 "));
        under (loBoost, approx + fmtSigned (response.partPeak[0], 1) + " dB");
        under (loAtten, approx + fmtSigned (response.partPeak[1], 1) + " dB");
        under (hiBoost, approx + fmtSigned (response.partPeak[2], 1) + " dB");
        under (hiAtten, approx + fmtSigned (response.partPeak[3], 1) + " dB");
        under (bandwidth, juce::String (juce::CharPointer_UTF8 ("sharp \xe2\x86\x94 broad")));
        // advice next to the knobs
        g.setColour (col::text3);
        if (sections.size() == 4)
        {
            const auto& a = sections[2].r;
            g.drawFittedText (tr ("Shelf cut above the chosen frequency: tames cymbals and hiss."), juce::Rectangle<int> (a.getX() + 10, a.getY() + 60, a.getWidth() / 2 - 10, 40),
                              juce::Justification::topLeft, 3);
        }
        g.setFont (font (12.0f));
        g.drawText (tr ("All parameters of the module are here. Hover any control for advice."), hintArea, juce::Justification::centredLeft, true);
    }

    struct Section
    {
        juce::Rectangle<int> r;
        juce::String title, unit;
    };
    PqResponse response;
    Painter* readout = nullptr;
    Segmented loFreq { params::choice::pqLoFreq }, hiFreq { params::choice::pqHiFreq }, attenFreq { params::choice::pqHiAttenFreq };
    Knob *loBoost = nullptr, *loAtten = nullptr, *hiBoost = nullptr, *bandwidth = nullptr, *hiAtten = nullptr, *output = nullptr, *lowCut = nullptr, *highCut = nullptr;
    std::vector<Section> sections;
    juce::Rectangle<int> hintArea;
};

// ---- Multiband -------------------------------------------------------------------------------------------
class XoBar final : public juce::Component
{
public:
    explicit XoBar (Context& c) : ctx (c) { setTip (*this, "c:mb.xo"); }
    float xOf (float f) const { return (float) (std::log (f / 20.0) / std::log (1000.0)) * getWidth(); }
    float fOf (float x) const { return (float) (20.0 * std::pow (1000.0, juce::jlimit (0.0, 1.0, (double) x / getWidth()))); }

    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        drawScreen (g, r); // mockup v36
        const auto* names = params::mbBandNames;
        float edges[params::mbBands + 1] {};
        edges[0] = 20.0f;
        edges[params::mbBands] = 20000.0f;
        for (int i = 1; i < params::mbBands; ++i)
            edges[i] = ctx.param (params::mbXo (i));
        for (int b = 0; b < params::mbBands; ++b)
        {
            const float x0 = xOf (edges[b]), x1 = xOf (edges[b + 1]);
            const float gr = std::max (0.0f, -ctx.proc.getChain().getMultiband().gainReductionDb (b));
            // mockup v36: the gain reduction fill in the band colour, fading to the right
            const auto bc = bandColour (b);
            g.setGradientFill (juce::ColourGradient (bc.withAlpha (0.24f), x0, 0.0f, bc.withAlpha (0.06f), x1, 0.0f, false));
            g.fillRect (juce::Rectangle<float> (x0, 0.0f, x1 - x0, r.getHeight() * juce::jlimit (0.0f, 1.0f, gr / 7.0f)).reduced (b == 0 ? 1.0f : 0.0f, 1.0f).withTrimmedRight (b == params::mbBands - 1 ? 1.0f : 0.0f));
            auto t = juce::Rectangle<float> (x0 + (b == 0 ? 8.0f : 50.0f), 0.0f, x1 - x0 - (b == 0 ? 10.0f : 52.0f), r.getHeight());
            g.setColour (col::text);
            g.setFont (semibold (12.5f));
            const int nw = juce::roundToInt (juce::GlyphArrangement::getStringWidth (semibold (12.5f), names[b])) + 5;
            g.drawText (names[b], t.removeFromLeft ((float) nw), juce::Justification::centredLeft, true);
            g.setColour (col::text3);
            g.setFont (font (12.0f));
            g.drawText ((gr > 0.05f ? minusSign() : juce::String()) + juce::String (gr, 1) + " dB", t, juce::Justification::centredLeft, true);
        }
        // D-064: the default crossovers as grey guides
        for (int i = 1; i < params::mbBands; ++i)
        {
            const float x = xOf (ctx.apvts.getParameter (params::mbXo (i))->convertFrom0to1 (ctx.apvts.getParameter (params::mbXo (i))->getDefaultValue()));
            g.setColour (col::text3.withAlpha (0.35f));
            g.fillRect (x - 0.5f, 0.0f, 1.0f, r.getHeight());
        }
        // mockup v36: each crossover is a line in the colour of the band above it, with a dark chip
        for (int i = 1; i < params::mbBands; ++i)
        {
            const float x = xOf (edges[i]);
            const auto bc = bandColour (i);
            g.setColour (bc);
            g.fillRect (x - 1.0f, 1.0f, 2.0f, r.getHeight() - 2.0f);
            const auto label = hzShort (edges[i]);
            const float w = juce::GlyphArrangement::getStringWidth (font (12.0f, true), label) + 12.0f;
            const juce::Rectangle<float> pill (x + 5.0f, (r.getHeight() - 18.0f) * 0.5f, w, 18.0f);
            g.setColour (juce::Colour (0xff12151a));
            g.fillRoundedRectangle (pill, 5.0f);
            g.setColour (juce::Colour (0xff2a2f39));
            g.drawRoundedRectangle (pill.reduced (0.5f), 5.0f, 1.0f);
            g.setColour (bc);
            g.setFont (font (12.0f, true));
            g.drawText (label, pill, juce::Justification::centred);
        }
    }

    int handleAt (float x) const
    {
        for (int i = 1; i < params::mbBands; ++i)
        {
            const float hx = xOf (ctx.param (params::mbXo (i)));
            if (x >= hx - 6.0f && x <= hx + 46.0f)
                return i;
        }
        return 0;
    }
    void mouseMove (const juce::MouseEvent& e) override { setMouseCursor (handleAt (e.position.x) > 0 ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        drag = handleAt (e.position.x);
        if (drag > 0)
        {
            ctx.apvts.getParameter (params::mbXo (drag))->beginChangeGesture();
            grab = e.position.x - xOf (ctx.param (params::mbXo (drag)));
        }
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (drag <= 0)
            return;
        const float lo = drag > 1 ? ctx.param (params::mbXo (drag - 1)) * 1.25f : 30.0f;
        const float hi = drag < params::mbBands - 1 ? ctx.param (params::mbXo (drag + 1)) / 1.25f : 16000.0f;
        const float f = juce::jlimit (lo, hi, fOf (e.position.x - grab));
        auto* p = ctx.apvts.getParameter (params::mbXo (drag));
        p->setValueNotifyingHost (p->convertTo0to1 (f));
        repaint();
    }
    void mouseUp (const juce::MouseEvent&) override
    {
        if (drag > 0)
            ctx.apvts.getParameter (params::mbXo (drag))->endChangeGesture();
        drag = 0;
    }
    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        // D-064: a double-click puts the crossover back to its default (120 Hz, 650 Hz, 5.5 kHz)
        if (const int i = handleAt (e.position.x); i > 0)
        {
            auto* p = ctx.apvts.getParameter (params::mbXo (i));
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->getDefaultValue());
            p->endChangeGesture();
            repaint();
        }
    }
    Context& ctx;
    int drag = 0;
    float grab = 0.0f;
};

class BandColumn final : public juce::Component
{
public:
    BandColumn (Context& c, int bandIndex, std::function<Knob& (juce::Component&, const juce::String&, const juce::String&, const juce::String&, juce::Colour, bool)> mk)
        : ctx (c), band (bandIndex)
    {
        for (auto [b, field, tip] : { std::tuple { &solo, "solo", "c:mb.solo" },
                                      { &bypass, "bypass", "c:mb.bypass" },
                                      { &relAuto, "rel_auto", "c:mb.relauto" },
                                      { &autoGain, "auto_gain", "c:mb.autogain" } })
        {
            b->attach (ctx.apvts, params::mb (band, field));
            setTip (*b, tip);
            b->getProperties().set ("band", band - 1); // D-055: the tooltip names the band and its range
            addAndMakeVisible (*b);
        }
        // D-064: Solo green, Mute (the former B, no compression in the band) red, Auto gain orange
        solo.onColour = col::ok;
        bypass.onColour = col::bad;
        autoGain.onColour = col::orange;
        static const std::tuple<const char*, const char*, bool> fields[] = { { "thr", "Thresh", false }, { "ratio", "Ratio", false }, { "makeup", "Makeup", true },
                                                                              { "att", "Attack", false }, { "rel", "Release", false }, { "knee", "Knee", false },
                                                                              { "mix", "Mix", false }, { "trim", "Trim", true } }; // D-056: no Link
        for (const auto& [field, label, bi] : fields)
            ks.push_back (&mk (*this, params::mb (band, field), label, "mb." + juce::String (label).toLowerCase(), bandColour (band - 1), bi));
        // whole-number steps (mockup v12); Ratio moves in 0.1 steps inside the band range (D-048)
        static const float stepOf[] = { 1.0f, 0.1f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f };
        for (int i = 0; i < numKnobs; ++i)
        {
            auto* k = ks[(size_t) i];
            k->getProperties().set ("band", band - 1);
            k->valueStep = stepOf[i];
        }
        const auto whole = [] (const char* unit) { return [unit] (float v) { return fmtMinus (v, 0) + unit; }; };
        const auto signedWhole = [] (float v) { return (std::abs (v) < 0.5f ? juce::String ("0") : fmtSigned (v, 0)) + " dB"; };
        ks[0]->formatter = whole (" dB");
        ks[1]->formatter = [] (float v) { return juce::String (std::round (v * 10.0f) / 10.0f, 1) + ":1"; };
        ks[2]->formatter = signedWhole;
        ks[3]->formatter = whole (" ms");
        ks[5]->formatter = whole (" dB");
        ks[6]->formatter = whole ("%");
        ks[7]->formatter = signedWhole;
        ks[0]->meterLevel = [this]
        {
            if (ctx.param ("mb_on") < 0.5f || ctx.param (params::mb (band, "bypass")) >= 0.5f)
                return noSignal();
            const float v = ctx.proc.getChain().getMultiband().bandLevelDb (band - 1);
            return v <= -99.0f ? noSignal() : v;
        };
        auto* rel = ks[4];
        rel->textOverride = [this] { return ctx.param (params::mb (band, "rel_auto")) >= 0.5f ? juce::String ("Auto") : fmtMinus (ctx.param (params::mb (band, "rel")), 0) + " ms"; };
        rel->onUserChange = [this] { ctx.setParam (params::mb (band, "rel_auto"), 0.0f); };
        rel->menuItems.push_back ({ "Auto release", [this] { return ctx.param (params::mb (band, "rel_auto")) >= 0.5f; },
                                    [this] { ctx.setParam (params::mb (band, "rel_auto"), ctx.param (params::mb (band, "rel_auto")) >= 0.5f ? 0.0f : 1.0f); } });
    }

    void paint (juce::Graphics& g) override
    {
        const bool isSolo = ctx.param (params::mb (band, "solo")) >= 0.5f;
        const auto r = getLocalBounds().toFloat().reduced (0.5f);
        if (! oneRow)
        {
            // mockup v36: a card with a short top line in the band colour; a soloed band keeps the yellow frame
            drawAccentCard (g, r, bandColour (band - 1)); // mockup v38
            if (isSolo)
            {
                g.setColour (col::yellow);
                g.drawRoundedRectangle (r, 8.0f, 1.0f);
            }
            const auto* names = params::mbBandNames;
            auto t = headArea;
            g.setColour (col::text);
            g.setFont (semibold (13.0f));
            const int nw = juce::roundToInt (juce::GlyphArrangement::getStringWidth (semibold (13.0f), names[band - 1])) + 5;
            g.drawText (names[band - 1], t.removeFromLeft (nw), juce::Justification::centredLeft);
            // mockup v38: no range after the name, the crossover bar above the cards shows the edges
        }
        // gain reduction bar
        const float gr = std::max (0.0f, -ctx.proc.getChain().getMultiband().gainReductionDb (band - 1));
        auto row = grArea;
        g.setColour (col::text3);
        g.setFont (font (12.0f));
        g.drawText ("GR", row.removeFromLeft (22), juce::Justification::centredLeft);
        if (ctx.param (params::mb (band, "auto_gain")) >= 0.5f)
        {
            const float ag = ctx.proc.getChain().getMultiband().autoGainDb (band - 1);
            const auto agText = "+" + juce::String (ag, 1);
            g.setColour (col::ok);
            g.setFont (font (12.0f, true));
            g.drawText (agText, row.removeFromRight (34), juce::Justification::centredRight);
        }
        // mockup v36: the GR bar and its value in the band colour (the value is grey while nothing is reduced)
        const auto bc = bandColour (band - 1);
        auto val = row.removeFromRight (50);
        g.setColour (gr > 0.05f ? bc : col::text2);
        g.setFont (font (12.0f, true));
        g.drawText ((gr > 0.05f ? minusSign() : juce::String()) + juce::String (gr, 1) + " dB", val, juce::Justification::centredRight);
        auto track = row.withSizeKeepingCentre (row.getWidth() - 6, 4).toFloat();
        g.setColour (col::sunk);
        g.fillRoundedRectangle (track, 2.0f);
        g.setColour (bc);
        const float w = track.getWidth() * juce::jlimit (0.0f, 1.0f, gr / 10.0f);
        g.fillRoundedRectangle (track.withX (track.getRight() - w).withWidth (w), 2.0f);
    }

    void resized() override
    {
        if (oneRow)
        {
            auto r = getLocalBounds();
            auto top = r.removeFromTop (20);
            relAuto.setBounds (top.removeFromRight (52));
            top.removeFromRight (4);
            autoGain.setBounds (top.removeFromRight (22));
            top.removeFromRight (4);
            bypass.setBounds (top.removeFromRight (22));
            top.removeFromRight (4);
            solo.setBounds (top.removeFromRight (22));
            top.removeFromRight (10);
            grArea = top;
            r.removeFromTop (8);
            const int w = std::min (64, r.getWidth() / numKnobs);
            for (int i = 0; i < numKnobs; ++i)
                ks[(size_t) i]->setBounds (r.getX() + i * w, r.getY(), w, knobH);
            return;
        }
        auto r = getLocalBounds().reduced (6, 4);
        auto top = r.removeFromTop (20);
        relAuto.setBounds (top.removeFromRight (52));
        top.removeFromRight (3);
        autoGain.setBounds (top.removeFromRight (20));
        top.removeFromRight (3);
        bypass.setBounds (top.removeFromRight (20));
        top.removeFromRight (3);
        solo.setBounds (top.removeFromRight (20));
        headArea = top;
        r.removeFromTop (3);
        grArea = r.removeFromTop (12);
        r.removeFromTop (3);
        const int cw = r.getWidth() / 3;
        // D-064: a taller column spreads the three knob rows evenly
        const int rowH = juce::jlimit (knobH, knobH + 18, r.getHeight() / 3);
        r.removeFromTop ((rowH - knobH) / 2);
        for (int i = 0; i < numKnobs; ++i)
            ks[(size_t) i]->setBounds (r.getX() + (i % 3) * cw, r.getY() + (i / 3) * rowH, cw, knobH);
    }

    void refresh()
    {
        setAlpha (ctx.param (params::mb (band, "bypass")) >= 0.5f ? 0.6f : 1.0f);
        // D-061: the frame and head repaint when their parameters change, the GR row when its values change
        const auto& mb = ctx.proc.getChain().getMultiband();
        const bool isSolo = ctx.param (params::mb (band, "solo")) >= 0.5f;
        const float lo = band > 1 ? ctx.param (params::mbXo (band - 1)) : 0.0f, hi = band < params::mbBands ? ctx.param (params::mbXo (band)) : 0.0f;
        const bool agOn = ctx.param (params::mb (band, "auto_gain")) >= 0.5f;
        const float grNow = mb.gainReductionDb (band - 1), agNow = agOn ? mb.autoGainDb (band - 1) : 0.0f;
        if (isSolo != shownSolo || lo != shownLo || hi != shownHi)
        {
            shownSolo = isSolo;
            shownLo = lo;
            shownHi = hi;
            repaint();
        }
        else if (grNow != shownGr || agOn != shownAgOn || agNow != shownAg)
            repaint (grArea);
        shownGr = grNow;
        shownAgOn = agOn;
        shownAg = agNow;
    }
    bool shownSolo = false, shownAgOn = false;
    float shownLo = -1.0f, shownHi = -1.0f, shownGr = 1.0f, shownAg = -1.0f;

    Context& ctx;
    int band;
    bool oneRow = false;
    static constexpr int numKnobs = 8;
    Btn solo { "S", true }, bypass { "M", true }, relAuto { "Auto R", true }, autoGain { "A", true };
    std::vector<Knob*> ks;
    juce::Rectangle<int> headArea, grArea;
};

class MultibandEditor final : public ModuleEditor
{
public:
    explicit MultibandEditor (Context& c) : ModuleEditor (c, cardMultiband, "4-band dynamics, drag a handle to move a crossover"), xo (c)
    {
        soloOff.onClick = [this]
        {
            for (int b = 1; b <= params::mbBands; ++b)
                ctx.setParam (params::mb (b, "solo"), 0.0f);
        };
        setTip (soloOff, "c:mb.solooff");
        addRight (soloOff, 72);
        xoType.attach (ctx.apvts, "mb_xover_type");
        setTip (xoType, "c:mb.xotype");
        addRight (xoType, 132);
        addChildComponent (bandSel);
        bandSel.onChange = [this] (int i)
        {
            compactBand = i;
            compactChanged();
            resized();
        };
        setTip (bandSel, "c:mb.bandsel");
        addAndMakeVisible (xo);
        const auto mk = [this] (juce::Component& parent, const juce::String& id, const juce::String& label, const juce::String& tip, juce::Colour colour, bool bi) -> Knob&
        { return makeKnob (parent, id, label, tip, colour, bi); };
        for (int b = 1; b <= params::mbBands; ++b)
        {
            cols.push_back (std::make_unique<BandColumn> (ctx, b, mk));
            addAndMakeVisible (*cols.back());
        }
    }

    void compactChanged() override
    {
        soloOff.setVisible (! compact);
        xoType.setVisible (! compact);
        bandSel.setVisible (compact);
        xo.setVisible (! compact);
        for (int b = 0; b < params::mbBands; ++b)
        {
            cols[(size_t) b]->oneRow = compact;
            cols[(size_t) b]->setVisible (! compact || b == compactBand);
        }
        right.clear();
        if (compact)
            addRight (bandSel, 300);
        else
        {
            addRight (soloOff, 72);
            addRight (xoType, 132);
        }
    }

    int naturalHeight (int) const override { return compact ? headH + 8 + 20 + 8 + knobH + 8 : headH + 8 + 28 + 6 + 234 + 8; }

    void update() override
    {
        ModuleEditor::update();
        xo.repaint();
        for (auto& c : cols)
            c->refresh();
    }

    void layoutBody (juce::Rectangle<int> r) override
    {
        if (compact)
        {
            cols[(size_t) compactBand]->setBounds (r.removeFromTop (20 + 8 + knobH));
            return;
        }
        xo.setBounds (r.removeFromTop (28));
        r.removeFromTop (6);
        const int gap = 8;
        constexpr int n = params::mbBands;
        const int w = (r.getWidth() - (n - 1) * gap) / n;
        for (int b = 0; b < n; ++b)
            cols[(size_t) b]->setBounds (r.getX() + b * (w + gap), r.getY(), b == n - 1 ? r.getRight() - (r.getX() + (n - 1) * (w + gap)) : w, juce::jlimit (std::min (r.getHeight(), 234), 234 + 54, r.getHeight()));
    }

    XoBar xo;
    Btn soloOff { "Solo off" };
    Dropdown xoType;
    Segmented bandSel { { params::mbBandNames[0], params::mbBandNames[1], params::mbBandNames[2], params::mbBandNames[3] } };
    std::vector<std::unique_ptr<BandColumn>> cols;
    int compactBand = 0;
};

// ---- Saturation ------------------------------------------------------------------------------------------
class TransferCurve final : public juce::Component
{
public:
    TransferCurve (Context& c, int b) : ctx (c), band (b) { setTip (*this, "c:sat.curve"); }
    void paint (juce::Graphics& g) override
    {
        // mockup v38 (D-066): a wide sunk screen with faint grid lines, the full curve dim and the part the
        // signal reaches bright with a soft glow
        const auto r = getLocalBounds().toFloat().reduced (0.5f);
        const auto colour = satColours[band - 1];
        drawScreen (g, r, 6.0f);
        const float hx = r.getWidth() / 2 - 4.0f, hy = r.getHeight() / 2 - 5.0f;
        const auto c = r.getCentre();
        const int type = juce::roundToInt (ctx.param (params::sat (band, "type")));
        const double drive = std::pow (10.0, ctx.param (params::sat (band, "drive")) / 20.0) * 1.2;
        const double bias = ctx.param (params::sat (band, "bias")) / 100.0 * 0.5;
        const double mix = ctx.param (params::sat (band, "mix")) / 100.0;
        const auto raw = [&] (double x) { return dsp::Saturation::shape (type, x * drive, bias) - dsp::Saturation::shape (type, 0.0, bias); };
        const double norm = std::max (1.0e-6, std::max (std::abs (raw (1.0)), std::abs (raw (-1.0))));
        const auto fn = [&] (double x) { return mix * raw (x) / norm + (1.0 - mix) * x; };
        const float lv = level;
        g.setColour (colour.withAlpha (0.07f));
        g.fillRect (juce::Rectangle<float> (c.x - lv * hx, r.getY() + 1, 2 * lv * hx, r.getHeight() - 2));
        g.setColour (juce::Colours::white.withAlpha (0.04f));
        for (float k : { 0.25f, 0.5f, 0.75f })
            g.drawVerticalLine (juce::roundToInt (r.getX() + r.getWidth() * k), r.getY() + 2, r.getBottom() - 2);
        g.drawHorizontalLine ((int) c.y, r.getX() + 2, r.getRight() - 2);
        const auto curve = [&] (double lim)
        {
            juce::Path p;
            bool started = false;
            for (int k = 0; k <= 80; ++k)
            {
                const double x = -1.0 + 2.0 * k / 80.0;
                if (std::abs (x) > lim + 1.0e-9)
                    continue;
                const float px = c.x + (float) x * hx, py = c.y - (float) juce::jlimit (-1.1, 1.1, fn (x)) * hy;
                started ? p.lineTo (px, py) : p.startNewSubPath (px, py);
                started = true;
            }
            return p;
        };
        const auto full = curve (1.0);
        g.setColour (colour.withAlpha (0.18f));
        g.strokePath (full, juce::PathStrokeType (5.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (colour.withAlpha (lv > 0.02f ? 0.55f : 1.0f));
        g.strokePath (full, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        if (lv > 0.02f)
        {
            g.setColour (colour);
            g.strokePath (curve (lv), juce::PathStrokeType (2.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
    }
    void refresh()
    {
        const bool on = ctx.param ("sat_on") >= 0.5f;
        const float target = on ? juce::jlimit (0.0f, 1.0f, ctx.proc.getChain().getSaturation().bandPeak (band - 1)) : 0.0f;
        const float next = target > level ? target : std::max (target, level - 0.02f);
        // D-061: repaint when the level or a parameter of the curve changes
        const std::array<float, 4> ps { ctx.param (params::sat (band, "type")), ctx.param (params::sat (band, "drive")), ctx.param (params::sat (band, "bias")),
                                        ctx.param (params::sat (band, "mix")) };
        if (next != level || ps != shownParams || ! painted)
            repaint();
        level = next;
        shownParams = ps;
        painted = true;
    }
    bool painted = false;
    std::array<float, 4> shownParams {};
    Context& ctx;
    int band;
    float level = 0.0f;
};

/** One Saturation band (D-064): name, range and model with S and M; the transfer curve beside a 2 x 2
    block of knobs (Drive, Out over Asym, Mix); the four models as icons under them. In the compact
    window the selected band is one horizontal row. */
class SatCard final : public juce::Component
{
public:
    SatCard (Context& c, int b, std::function<Knob& (juce::Component&, const juce::String&, const juce::String&, const juce::String&, juce::Colour, bool)> mk)
        : ctx (c), band (b), curve (c, b), type (c.apvts, params::sat (b, "type"), satColours[b - 1])
    {
        addAndMakeVisible (curve);
        setTip (type, "c:sat.type");
        addAndMakeVisible (type);
        const auto colour = satColours[b - 1];
        drive = &mk (*this, params::sat (b, "drive"), "Drive", "sat.drive", colour, false);
        out = &mk (*this, params::sat (b, "out"), "Out", "sat.out", colour, true);
        asym = &mk (*this, params::sat (b, "bias"), "Asym", "sat.asym", colour, false);
        mix = &mk (*this, params::sat (b, "mix"), "Mix", "sat.mix", colour, false);
        for (auto* k : { drive, out, asym, mix })
            k->setDialSize (28.0f);
        for (auto* comp : { (juce::Component*) drive, (juce::Component*) asym, (juce::Component*) mix, (juce::Component*) out, (juce::Component*) &type,
                            (juce::Component*) &solo, (juce::Component*) &mute })
            comp->getProperties().set ("satBand", b - 1); // D-055
        for (auto [btn, field, tip] : { std::tuple { &solo, "solo", "c:sat.solo" }, { &mute, "mute", "c:sat.mute" } })
        {
            btn->attach (ctx.apvts, params::sat (b, field));
            setTip (*btn, tip);
            addAndMakeVisible (*btn);
        }
        solo.onColour = col::ok;
        mute.onColour = col::bad;
    }
    void paint (juce::Graphics& g) override
    {
        const auto colour = satColours[band - 1];
        drawAccentCard (g, getLocalBounds().toFloat(), colour); // mockup v38
        if (horizontal)
            return;
        static const char* ranges[] = { "20\xe2\x80\x93" "60 Hz", "60\xe2\x80\x93" "150 Hz", "150\xe2\x80\x93" "500 Hz", "0.5\xe2\x80\x93" "2 kHz", "2\xe2\x80\x93" "6 kHz", "6\xe2\x80\x93" "16 kHz" };
        auto h = headArea;
        g.setColour (col::text);
        g.setFont (semibold (13.0f));
        g.drawText (params::satBandNames[band - 1], h.removeFromTop (17), juce::Justification::centredLeft, true);
        g.setColour (col::text3);
        g.setFont (font (11.0f));
        g.drawText (juce::String (juce::CharPointer_UTF8 (ranges[band - 1])), h, juce::Justification::centredLeft, true);
        // mockup v38: the model in use stands above the icons, in the band colour
        g.setColour (colour);
        g.setFont (semibold (12.0f));
        g.drawText (params::choice::satType[type.getSelected()], modelArea, juce::Justification::centred, true);
    }
    /** The band is silent: muted, or another band is soloed (D-032). */
    bool silent() const
    {
        bool anySolo = false;
        for (int i = 1; i <= params::satBands; ++i)
            anySolo = anySolo || ctx.param (params::sat (i, "solo")) >= 0.5f;
        return ctx.param (params::sat (band, "mute")) >= 0.5f || (anySolo && ctx.param (params::sat (band, "solo")) < 0.5f);
    }
    static constexpr int knobH = 60, pickerH = 30, curveH = 56;
    static int naturalHeight() { return 5 + 34 + 4 + curveH + 4 + 2 * knobH + 2 + 16 + pickerH + 6; }
    void resized() override
    {
        auto r = getLocalBounds().reduced (8, 0).withTrimmedTop (5).withTrimmedBottom (6);
        modelArea = {};
        if (horizontal)
        {
            auto sm = r.removeFromRight (24);
            solo.setBounds (sm.withHeight (20).withY (r.getCentreY() - 22));
            mute.setBounds (sm.withHeight (20).withY (r.getCentreY() + 2));
            r.removeFromRight (6);
            r = r.withSizeKeepingCentre (r.getWidth(), std::min (r.getHeight(), 80));
            curve.setBounds (r.removeFromLeft (96).withSizeKeepingCentre (96, 56));
            r.removeFromLeft (8);
            type.setBounds (r.removeFromLeft (132).withSizeKeepingCentre (132, 30));
            r.removeFromLeft (8);
            for (auto* k : { drive, out, asym, mix })
                k->getProperties().set ("w", 56);
            layoutKnobRow (r.withSizeKeepingCentre (r.getWidth(), 76), { drive, out, asym, mix }, 4);
            return;
        }
        // mockup v38 (D-066): name and range with S and M, a wide curve, the 2 x 2 knob block, then the model
        // name above the four model icons
        headArea = r.removeFromTop (34);
        {
            auto hb = headArea.withHeight (24);
            mute.setBounds (hb.removeFromRight (22).withSizeKeepingCentre (22, 20));
            hb.removeFromRight (3);
            solo.setBounds (hb.removeFromRight (22).withSizeKeepingCentre (22, 20));
            headArea.removeFromRight (50);
        }
        const int extra = std::max (0, getHeight() - naturalHeight());
        const int ch = curveH + std::min (24, extra / 3);
        const int rowH = knobH + std::min (6, extra / 8);
        const int gap = std::max (0, std::min (8, (extra - (ch - curveH) - 2 * (rowH - knobH)) / 4));
        r.removeFromTop (4 + gap);
        curve.setBounds (r.removeFromTop (ch));
        r.removeFromTop (4 + gap);
        auto body = r.removeFromTop (2 * rowH);
        const int kw = body.getWidth() / 2;
        Knob* order[] = { drive, out, asym, mix };
        for (int i = 0; i < 4; ++i)
            order[i]->setBounds (body.getX() + (i % 2) * kw, body.getY() + (i / 2) * rowH + (rowH - knobH) / 2, i % 2 == 0 ? kw : body.getWidth() - kw, knobH);
        r.removeFromTop (2 + gap);
        modelArea = r.removeFromTop (16);
        type.setBounds (r.removeFromTop (pickerH));
    }
    Context& ctx;
    int band;
    bool horizontal = false;
    TransferCurve curve;
    ModelPicker type;
    Btn solo { "S", true }, mute { "M", true };
    Knob *drive = nullptr, *asym = nullptr, *mix = nullptr, *out = nullptr;
    juce::Rectangle<int> headArea, modelArea;
    int shownType = -1;
};

class SaturationEditor final : public ModuleEditor
{
public:
    explicit SaturationEditor (Context& c) : ModuleEditor (c, cardSaturation, "six bands like the tonal balance, oversampled, drag a dot on the spectrum to set the drive")
    {
        note.setInterceptsMouseClicks (false, false);
        note.draw = [] (juce::Graphics& g, juce::Rectangle<int> r)
        {
            g.setColour (col::text3);
            g.setFont (font (12.5f));
            g.drawText (tr ("Oversampling follows Quality"), r, juce::Justification::centredRight, true);
        };
        addRight (note, 200);
        addChildComponent (bandSel);
        bandSel.onChange = [this] (int i)
        {
            compactBand = i;
            compactChanged();
            resized();
        };
        const auto mk = [this] (juce::Component& parent, const juce::String& id, const juce::String& label, const juce::String& tip, juce::Colour colour, bool bi) -> Knob&
        { return makeKnob (parent, id, label, tip, colour, bi); };
        for (int b = 1; b <= params::satBands; ++b)
        {
            cards.push_back (std::make_unique<SatCard> (ctx, b, mk));
            addAndMakeVisible (*cards.back());
        }
    }

    void compactChanged() override
    {
        right.clear();
        note.setVisible (! compact);
        bandSel.setVisible (compact);
        addRight (compact ? (juce::Component&) bandSel : (juce::Component&) note, compact ? 190 : 200);
        for (int b = 0; b < params::satBands; ++b)
        {
            cards[(size_t) b]->horizontal = compact;
            cards[(size_t) b]->setVisible (! compact || b == compactBand);
        }
    }

    int naturalHeight (int) const override { return compact ? headH + 8 + 90 + 8 : headH + 8 + SatCard::naturalHeight() + 8; }

    void update() override
    {
        ModuleEditor::update();
        for (auto& c : cards)
        {
            c->curve.refresh();
            if (c->type.getSelected() != c->shownType)
            {
                c->shownType = c->type.getSelected();
                c->repaint();
            }
            c->setAlpha (c->silent() ? 0.55f : 1.0f); // D-061: the card itself shows nothing live
        }
    }

    void layoutBody (juce::Rectangle<int> r) override
    {
        if (compact)
        {
            cards[(size_t) compactBand]->setBounds (r.removeFromTop (std::min (r.getHeight(), 90)));
            return;
        }
        const int n = params::satBands, gap = 6, w = (r.getWidth() - (n - 1) * gap) / n;
        for (int b = 0; b < n; ++b)
            cards[(size_t) b]->setBounds (r.getX() + b * (w + gap), r.getY(), b == n - 1 ? r.getRight() - (r.getX() + (n - 1) * (w + gap)) : w,
                                          juce::jlimit (SatCard::naturalHeight(), SatCard::naturalHeight() + 90, r.getHeight()));
    }

    Painter note;
    Segmented bandSel { { "Sub", "Bass", "L-mid", "Mid", "Pres", "Air" } };
    std::vector<std::unique_ptr<SatCard>> cards;
    int compactBand = 0;
};

// ---- Low-End (D-053) --------------------------------------------------------------------------------------
const juce::Colour leBlue { 0xff4ea1ff }, leViolet { 0xffb78cff }, leCyan { 0xff7fd0ff }, leGreen { 0xff3ccf91 }, leSub { 0xfff4f1e8 };

juce::String noteName (double hz)
{
    if (hz <= 0.0)
        return {};
    static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const int midi = juce::roundToInt (12.0 * std::log2 (hz / 440.0) + 69.0);
    return juce::String (names[((midi % 12) + 12) % 12]) + juce::String (midi / 12 - 1);
}

/** The low band (mid) of the module input and output, from LowEnd::readSpectrumInput: FFT 2048 at about
    2 kHz (1 s), 1/6-octave bands at 160 points from 20 to 300 Hz, smoothed in time. */
class LeSpectrum
{
public:
    static constexpr int order = 11, size = 1 << order, points = 160;
    LeSpectrum()
    {
        ringIn.fill (0.0f);
        ringOut.fill (0.0f);
        inDb.fill (-120.0f);
        outDb.fill (-120.0f);
    }
    static double freqAt (int p) { return 20.0 * std::pow (15.0, p / (points - 1.0)); }

    /** Reads what the audio thread wrote; returns true when the curves changed. */
    bool refresh (const mm::dsp::LowEnd& le)
    {
        float a[1024], b[1024];
        int got = 0;
        for (int guard = 0; guard < 16; ++guard)
        {
            const int n = le.readSpectrumInput (a, b, 1024);
            for (int i = 0; i < n; ++i)
            {
                ringIn[(size_t) pos] = a[i];
                ringOut[(size_t) pos] = b[i];
                pos = (pos + 1) % size;
            }
            got += n;
            if (n < 1024)
                break;
        }
        rate = le.spectrumRate();
        if (got == 0)
            return false;
        bands (ringIn, inDb);
        bands (ringOut, outDb);
        // energy of the band 20-300 Hz in and out
        double pin = 0.0, pout = 0.0;
        for (int p = 0; p < points; ++p)
        {
            pin += std::pow (10.0, inDb[(size_t) p] / 10.0);
            pout += std::pow (10.0, outDb[(size_t) p] / 10.0);
        }
        hasSignal = pin > 1.0e-7;
        const float d = hasSignal ? (float) (10.0 * std::log10 ((pout + 1.0e-12) / pin)) : 0.0f;
        deltaDb = 0.8f * deltaDb + 0.2f * d;
        return true;
    }

    std::array<float, points> inDb, outDb;
    float deltaDb = 0.0f;
    bool hasSignal = false;
    double rate = 2000.0;

private:
    void bands (const std::array<float, size>& ring, std::array<float, points>& out)
    {
        if (window[1] == 0.0f)
            for (int i = 0; i < size; ++i)
                window[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * i / (size - 1));
        for (int i = 0; i < size; ++i)
            fft[(size_t) i] = ring[(size_t) ((pos + i) & (size - 1))] * window[(size_t) i];
        // D-061: FastFFT, magnitudes in place (as performFrequencyOnlyForwardTransform)
        engine.forwardReal (fft.data());
        for (int k = 0; k < size / 2; ++k)
            fft[(size_t) k] = std::hypot (fft[(size_t) (2 * k)], fft[(size_t) (2 * k + 1)]);
        const double binHz = rate / size, norm = (size / 4.0) * (size / 4.0) * 1.5; // Hann: amplitude, ENBW
        for (int p = 0; p < points; ++p)
        {
            const double f = freqAt (p);
            const int lo = std::max (1, (int) std::floor (f * 0.944 / binHz)), hi = std::max (lo, (int) std::ceil (f * 1.059 / binHz));
            double pw = 0.0;
            for (int k = lo; k <= hi && k < size / 2; ++k)
                pw += (double) fft[(size_t) k] * fft[(size_t) k];
            const float db = (float) (10.0 * std::log10 (pw / norm + 1.0e-14));
            out[(size_t) p] = out[(size_t) p] < -110.0f ? db : 0.6f * out[(size_t) p] + 0.4f * db;
        }
    }
    dsp::FastFFT engine { order };
    std::array<float, size * 2> fft {};
    std::array<float, size> window {};
    std::array<float, size> ringIn, ringOut;
    int pos = 0;
};

/** The graph of the module (D-053): the low end in (grey) and out (orange) of the module, green where the
    module adds, red where it takes away; the mono zone, the Bass Lift shelf, the Sub Synth note with a
    pulse on each kick, the harmonics it adds and the rotator. The handles are dragged with the mouse. */
class LeView final : public juce::Component
{
public:
    explicit LeView (Context& c) : ctx (c)
    {
        setTip (*this, "c:le.graph");
        // D-054: Solo next to the blue Mono line
        soloBtn.attach (ctx.apvts, "lem_mono_solo");
        soloBtn.onColour = col::ok;
        setTip (soloBtn, "c:le.solo");
        addAndMakeVisible (soloBtn);
    }
    static constexpr float soloW = 40.0f;
    juce::Rectangle<float> monoPill() const
    {
        const auto t = monoPillText();
        const float w = juce::GlyphArrangement::getStringWidth (font (11.0f, true), t) + 12.0f;
        const float x = xOf (ctx.param ("lem_mono_freq"));
        return { juce::jlimit (plotL() + 1.0f, plotR() - w - soloW - 4.0f, x - w / 2), plotB() - 20.0f, w, 16.0f };
    }
    juce::String monoPillText() const { return "Mono " + juce::String (juce::roundToInt (ctx.param ("lem_mono_freq"))) + " Hz"; }
    void placeSolo()
    {
        const auto r = monoPill();
        soloBtn.setBounds (juce::Rectangle<float> (r.getRight() + 3.0f, r.getY(), soloW, r.getHeight()).toNearestInt());
    }
    void resized() override { placeSolo(); }

    float plotL() const { return 34.0f; }
    float plotR() const { return getWidth() - 8.0f; }
    float plotT() const { return 6.0f; }
    float plotB() const { return getHeight() - 16.0f; }
    float xOf (double f) const { return plotL() + (float) (std::log (f / 20.0) / std::log (15.0)) * (plotR() - plotL()); }
    double fOf (float x) const { return 20.0 * std::pow (15.0, juce::jlimit (0.0, 1.0, (double) (x - plotL()) / (plotR() - plotL()))); }
    float yOf (double db) const { return plotT() + (float) ((topDb - db) / rangeDb) * (plotB() - plotT()); }

    void tick (const mm::dsp::LowEnd::Readout& r, bool spectrumChanged)
    {
        ro = r;
        pulse = r.kickFired ? 1.0f : pulse * 0.82f;
        placeSolo();
        if (spectrumChanged)
        {
            float peak = -200.0f;
            for (int p = 0; p < LeSpectrum::points; ++p)
                peak = std::max ({ peak, spec.inDb[(size_t) p], spec.outDb[(size_t) p] });
            if (peak > -100.0f)
            {
                const double want = std::ceil ((peak + 4.0) / 6.0) * 6.0;
                topDb = want > topDb ? want : topDb - 0.25 * std::min (6.0, topDb - want);
            }
        }
        repaint();
    }

    /** The Sub Synth frequency shown on the graph (0 = none). */
    double subHz() const
    {
        if (ctx.param ("lem_sub_on") < 0.5f || ctx.param ("lem_sub_amount") <= 0.0f)
            return 0.0;
        if (ctx.param ("lem_sub_mode") < 0.5f)
            return ctx.param ("lem_sub_tune");
        double f = ro.followHz * (ctx.param ("lem_sub_octave") >= 0.5f ? 0.5 : 1.0);
        while (f > 100.0)
            f *= 0.5;
        return f >= 20.0 ? f : 0.0;
    }

    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        g.setColour (col::sunk);
        g.fillRoundedRectangle (r, 6.0f);
        const float L = plotL(), R = plotR(), T = plotT(), B = plotB();
        // grid
        g.setFont (font (11.0f));
        for (double f : { 20.0, 30.0, 40.0, 50.0, 60.0, 80.0, 100.0, 150.0, 200.0, 300.0 })
        {
            const float x = xOf (f);
            g.setColour (juce::Colour (0xff1b1f26));
            g.drawVerticalLine ((int) x, T, B);
            g.setColour (col::text3);
            g.drawText (juce::String ((int) f), juce::Rectangle<float> (x - 15.0f, B + 1.0f, 30.0f, 14.0f), juce::Justification::centred);
        }
        for (double db = std::floor (topDb / 12.0) * 12.0; db > topDb - rangeDb; db -= 12.0)
        {
            const float y = yOf (db);
            if (y < T + 4.0f)
                continue;
            g.setColour (juce::Colour (0xff1b1f26));
            g.drawHorizontalLine ((int) y, L, R);
            g.setColour (col::text3);
            g.drawText (fmtMinus (db, 0), juce::Rectangle<float> (2.0f, y - 7.0f, L - 6.0f, 14.0f), juce::Justification::centredRight);
        }
        g.saveState();
        g.reduceClipRegion (juce::Rectangle<float> (L, T, R - L, B - T).toNearestInt());

        // mono zone
        const bool leOn = ctx.param ("lem_on") >= 0.5f;
        const bool monoOn = ctx.param ("lem_mono_on") >= 0.5f;
        const float monoF = ctx.param ("lem_mono_freq");
        if (monoOn)
        {
            g.setColour (leBlue.withAlpha (0.09f));
            g.fillRect (juce::Rectangle<float> (L, T, xOf (monoF) - L, B - T));
        }

        // in and out of the module, the difference filled
        const bool show = spec.hasSignal;
        if (show)
        {
            const int n = LeSpectrum::points;
            for (int p = 0; p + 1 < n; ++p)
            {
                const float x0 = xOf (LeSpectrum::freqAt (p)), x1 = xOf (LeSpectrum::freqAt (p + 1));
                const float i0 = spec.inDb[(size_t) p], i1 = spec.inDb[(size_t) p + 1], o0 = spec.outDb[(size_t) p], o1 = spec.outDb[(size_t) p + 1];
                const float d = 0.5f * ((o0 - i0) + (o1 - i1));
                if (std::abs (d) < 0.3f)
                    continue;
                juce::Path q;
                q.startNewSubPath (x0, yOf (i0));
                q.lineTo (x1, yOf (i1));
                q.lineTo (x1, yOf (o1));
                q.lineTo (x0, yOf (o0));
                q.closeSubPath();
                g.setColour ((d > 0.0f ? leGreen : col::bad).withAlpha (juce::jlimit (0.15f, 0.45f, std::abs (d) / 10.0f)));
                g.fillPath (q);
            }
            const auto curve = [&] (const std::array<float, LeSpectrum::points>& v)
            {
                juce::Path p;
                for (int i = 0; i < n; ++i)
                {
                    const float x = xOf (LeSpectrum::freqAt (i)), y = juce::jlimit (T - 2.0f, B + 2.0f, yOf (v[(size_t) i]));
                    i == 0 ? p.startNewSubPath (x, y) : p.lineTo (x, y);
                }
                return p;
            };
            g.setColour (col::text3.brighter (0.2f));
            g.strokePath (curve (spec.inDb), juce::PathStrokeType (1.3f));
            g.setColour (col::orange);
            g.strokePath (curve (spec.outDb), juce::PathStrokeType (1.9f));
        }

        // Bass Lift: the shelf it applies now, drawn from the bottom (4 px per dB)
        const float liftSet = ctx.param ("lem_lift_on") >= 0.5f ? ctx.param ("lem_lift_db") : 0.0f, liftF = ctx.param ("lem_lift_freq");
        if (liftSet > 0.0f)
        {
            const double fs = ctx.snap.sampleRate > 0.0 ? ctx.snap.sampleRate : 48000.0;
            const float now = leOn ? ro.liftNowDb : 0.0f;
            const auto shelfNow = mm::dsp::Coeffs::lowShelf (fs, liftF, 0.71, now), shelfSet = mm::dsp::Coeffs::lowShelf (fs, liftF, 0.71, liftSet);
            juce::Path fillNow, lineSet;
            fillNow.startNewSubPath (L, B);
            for (int i = 0; i <= 80; ++i)
            {
                const double f = 20.0 * std::pow (15.0, i / 80.0);
                const float x = xOf (f);
                fillNow.lineTo (x, B - 4.0f * (float) shelfNow.magnitudeDb (fs, f));
                const float ys = B - 4.0f * (float) shelfSet.magnitudeDb (fs, f);
                i == 0 ? lineSet.startNewSubPath (x, ys) : lineSet.lineTo (x, ys);
            }
            fillNow.lineTo (R, B);
            fillNow.closeSubPath();
            g.setColour (leGreen.withAlpha (0.22f));
            g.fillPath (fillNow);
            const float dash[] = { 3.0f, 3.0f };
            juce::Path dashed;
            juce::PathStrokeType (1.2f).createDashedStroke (dashed, lineSet, dash, 2);
            g.setColour (leGreen);
            g.fillPath (dashed);
        }

        // harmonics: where the added harmonics of the strongest note 30-90 Hz land
        const bool harmOn = ctx.param ("lem_tr_on") >= 0.5f && ctx.param ("lem_tr_amount") > 0.0f;
        if (harmOn && show)
        {
            double f0 = 0.0;
            float best = -200.0f;
            for (int p = 0; p < LeSpectrum::points; ++p)
            {
                const double f = LeSpectrum::freqAt (p);
                if (f >= 30.0 && f <= 90.0 && spec.inDb[(size_t) p] > best)
                {
                    best = spec.inDb[(size_t) p];
                    f0 = f;
                }
            }
            static const std::vector<int> sets[] = { { 2, 3 }, { 2, 3, 4 }, { 2, 3, 5, 7 }, { 2, 3, 5 } };
            const int ch = juce::jlimit (0, 3, juce::roundToInt (ctx.param ("lem_harm_char")));
            g.setFont (font (11.0f, true));
            for (int k : sets[ch])
            {
                const double f = k * f0;
                if (f0 <= 0.0 || f > 300.0)
                    continue;
                const int p = juce::jlimit (0, LeSpectrum::points - 1, juce::roundToInt (std::log (f / 20.0) / std::log (15.0) * (LeSpectrum::points - 1)));
                const float x = xOf (f), y = juce::jlimit (T + 18.0f, B - 4.0f, yOf (spec.outDb[(size_t) p]) - 6.0f);
                juce::Path tri;
                tri.addTriangle (x - 4.0f, y - 7.0f, x + 4.0f, y - 7.0f, x, y);
                g.setColour (leCyan);
                g.fillPath (tri);
                g.drawText (juce::String (juce::CharPointer_UTF8 ("\xc3\x97")) + juce::String (k), juce::Rectangle<float> (x - 14.0f, y - 21.0f, 28.0f, 13.0f), juce::Justification::centred);
            }
        }

        // rotator
        if (ctx.param ("lem_rot_on") >= 0.5f)
        {
            const float xr = xOf (ctx.param ("lem_rot_freq"));
            const float dash[] = { 5.0f, 3.0f };
            g.setColour (leViolet);
            g.drawDashedLine (juce::Line<float> (xr, T, xr, B), dash, 2, 1.4f);
        }
        // mono handle
        const float xm = xOf (monoF);
        g.setColour (monoOn ? leBlue : col::text3);
        g.fillRect (xm - 1.0f, T, 2.0f, B - T);
        // lift handle
        if (liftSet > 0.0f)
        {
            const float xl = xOf (liftF);
            g.setColour (leGreen);
            g.fillRect (xl - 1.0f, B - 34.0f, 2.0f, 34.0f);
            g.fillEllipse (xl - 4.0f, B - 38.0f, 8.0f, 8.0f);
        }
        // sub marker with the pulse of the kicks
        const double sh = subHz();
        if (sh > 0.0)
        {
            const float xs = xOf (sh);
            g.setColour (leSub.withAlpha (0.85f));
            g.fillRect (xs - 1.0f, T + 20.0f, 2.0f, B - T - 20.0f);
            if (pulse > 0.05f)
            {
                const float rad = 5.0f + 10.0f * (1.0f - pulse);
                g.setColour (leSub.withAlpha (0.8f * pulse));
                g.drawEllipse (xs - rad, T + 30.0f - rad, 2.0f * rad, 2.0f * rad, 2.0f);
            }
            g.fillEllipse (xs - 4.0f, T + 26.0f, 8.0f, 8.0f);
        }
        g.restoreState();

        // labels (pills) above the clip
        const auto pill = [&] (float x, float y, const juce::String& t, juce::Colour c, bool dark)
        {
            const float w = juce::GlyphArrangement::getStringWidth (font (11.0f, true), t) + 12.0f;
            const juce::Rectangle<float> rr (juce::jlimit (L + 1.0f, R - w - 1.0f, x - w / 2), y, w, 16.0f);
            g.setColour (c);
            g.fillRoundedRectangle (rr, 4.0f);
            g.setColour (dark ? juce::Colour (0xff06121f) : juce::Colours::white);
            g.setFont (font (11.0f, true));
            g.drawText (t, rr, juce::Justification::centred);
        };
        const auto dot = juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 "));
        if (sh > 0.0)
            pill (xOf (sh), T + 2.0f, "Sub " + juce::String (juce::roundToInt (sh)) + " Hz" + dot + noteName (sh), leSub, true);
        {
            const auto mp = monoPill();
            g.setColour (monoOn ? leBlue : col::text3);
            g.fillRoundedRectangle (mp, 4.0f);
            g.setColour (juce::Colour (0xff06121f));
            g.setFont (font (11.0f, true));
            g.drawText (monoPillText(), mp, juce::Justification::centred);
        }
        if (liftSet > 0.0f)
            pill (xOf (liftF), B - 58.0f, "Lift " + fmtSigned (leOn ? ro.liftNowDb : 0.0f, 1) + " dB", leGreen, true);
        if (ctx.param ("lem_rot_on") >= 0.5f)
            pill (xOf (ctx.param ("lem_rot_freq")), T + 22.0f, "Rot " + juce::String (juce::roundToInt (ctx.param ("lem_rot_freq"))) + " Hz", leViolet, false);

        // legend
        auto lg = juce::Rectangle<float> (R - 214.0f, T + 2.0f, 210.0f, 18.0f);
        g.setColour (col::sunk.withAlpha (0.85f));
        g.fillRoundedRectangle (lg, 4.0f);
        g.setFont (font (11.0f));
        const auto item = [&] (float x, juce::Colour c, const juce::String& t, bool box)
        {
            g.setColour (c);
            if (box)
                g.fillRect (juce::Rectangle<float> (lg.getX() + x, lg.getCentreY() - 4.0f, 10.0f, 8.0f));
            else
                g.fillRect (juce::Rectangle<float> (lg.getX() + x, lg.getCentreY() - 1.0f, 12.0f, 2.5f));
            g.setColour (col::text2);
            g.drawText (t, juce::Rectangle<float> (lg.getX() + x + 15.0f, lg.getY(), 50.0f, lg.getHeight()), juce::Justification::centredLeft);
        };
        item (6.0f, col::text3.brighter (0.2f), "In", false);
        item (40.0f, col::orange, "Out", false);
        item (82.0f, leGreen.withAlpha (0.6f), "Added", true);
        item (140.0f, col::bad.withAlpha (0.6f), "Removed", true);

        if (! show)
        {
            g.setColour (col::text3);
            g.setFont (font (12.5f));
            g.drawText (tr ("Play the song: the graph shows the low end before and after the module."), juce::Rectangle<float> (L, T, R - L, B - T), juce::Justification::centred);
        }
        g.setColour (col::line);
        g.drawRoundedRectangle (r.reduced (0.5f), 6.0f, 1.0f);
    }

    juce::String handleAt (juce::Point<float> p) const
    {
        const auto near = [&] (double f) { return std::abs (p.x - xOf (f)) < 7.0f; };
        const double sh = subHz();
        if (sh > 0.0 && ctx.param ("lem_sub_mode") < 0.5f && near (sh) && p.y < plotT() + 44.0f)
            return "lem_sub_tune";
        if (ctx.param ("lem_lift_on") >= 0.5f && ctx.param ("lem_lift_db") > 0.0f && near (ctx.param ("lem_lift_freq")) && p.y > plotB() - 64.0f)
            return "lem_lift_freq";
        if (near (ctx.param ("lem_mono_freq")))
            return "lem_mono_freq";
        if (ctx.param ("lem_rot_on") >= 0.5f && near (ctx.param ("lem_rot_freq")))
            return "lem_rot_freq";
        return {};
    }
    void mouseMove (const juce::MouseEvent& e) override { setMouseCursor (handleAt (e.position).isNotEmpty() ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        drag = handleAt (e.position);
        if (drag.isNotEmpty())
            ctx.apvts.getParameter (drag)->beginChangeGesture();
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (drag.isEmpty())
            return;
        auto* p = ctx.apvts.getParameter (drag);
        const auto range = p->getNormalisableRange();
        p->setValueNotifyingHost (p->convertTo0to1 (juce::jlimit (range.start, range.end, (float) std::round (fOf (e.position.x)))));
        repaint();
    }
    void mouseUp (const juce::MouseEvent&) override
    {
        if (drag.isNotEmpty())
            ctx.apvts.getParameter (drag)->endChangeGesture();
        drag.clear();
    }

    Context& ctx;
    LeSpectrum spec;
    mm::dsp::LowEnd::Readout ro;
    float pulse = 0.0f;
    double topDb = -12.0, rangeDb = 48.0;
    juce::String drag;
    Btn soloBtn { "Solo", true };
};

/** The low-band waveform before and after the phase rotator, with Auto (mockup v18): two 2-second looks
    at the input low band, then the angle with the most symmetric peaks. A second click restores the
    previous rotator settings. */
/** D-064: the Auto of the phase rotator, a round icon button (a wand) beside the Rotate knob with its
    state under it, the same footprint as a knob. */
class AutoIconButton final : public juce::Component
{
public:
    AutoIconButton() { setMouseCursor (juce::MouseCursor::PointingHandCursor); }
    std::function<void()> onClick;
    enum State { idle, listening, applied } state = idle;
    juce::Colour colour { 0xffb78cff };
    float dial = 32.0f;
    void paint (juce::Graphics& g) override
    {
        const auto b = getLocalBounds().toFloat();
        if (isMouseOverOrDragging())
        {
            g.setColour (juce::Colour (0xff262b34));
            g.fillRoundedRectangle (b.reduced (1.0f), 6.0f);
        }
        const auto c = juce::Rectangle<float> (dial - 4.0f, dial - 4.0f).withCentre ({ b.getCentreX(), 2.0f + dial / 2.0f });
        if (state == applied)
        {
            g.setColour (colour);
            g.fillEllipse (c);
        }
        else
        {
            g.setColour (juce::Colour (0xff2a2f39));
            g.fillEllipse (c);
            g.setColour (state == listening ? colour : colour.withAlpha (0.6f));
            g.drawEllipse (c.reduced (1.0f), state == listening ? 2.0f : 1.4f);
        }
        // the wand: a stick and a four-point star at its tip
        const auto ic = c.reduced (c.getWidth() * 0.24f);
        const auto ink = state == applied ? juce::Colour (0xff15121c) : colour;
        g.setColour (ink);
        g.drawLine (ic.getX() + ic.getWidth() * 0.08f, ic.getBottom() - ic.getHeight() * 0.08f, ic.getX() + ic.getWidth() * 0.6f, ic.getY() + ic.getHeight() * 0.4f, 2.0f);
        juce::Path star;
        const float sx = ic.getX() + ic.getWidth() * 0.74f, sy = ic.getY() + ic.getHeight() * 0.26f, sr = ic.getWidth() * 0.28f;
        for (int k = 0; k < 8; ++k)
        {
            const float a = (float) k * juce::MathConstants<float>::pi / 4.0f;
            const float rr = k % 2 == 0 ? sr : sr * 0.32f;
            const float px = sx + rr * std::sin (a), py = sy - rr * std::cos (a);
            k == 0 ? star.startNewSubPath (px, py) : star.lineTo (px, py);
        }
        star.closeSubPath();
        g.fillPath (star);
        g.setFont (semibold (12.5f));
        g.setColour (state == idle ? col::text : colour);
        const auto text = state == applied ? juce::String (juce::CharPointer_UTF8 ("\xe2\x9c\x93 Auto")) : (state == listening ? juce::String (juce::CharPointer_UTF8 ("\xe2\x80\xa6")) : juce::String ("Auto"));
        g.drawText (text, juce::Rectangle<float> (0.0f, dial + 3.0f, b.getWidth(), 15.0f), juce::Justification::centred, false);
        g.setFont (font (12.0f));
        g.setColour (col::text3);
        g.drawText (tr ("angle"), juce::Rectangle<float> (0.0f, dial + 17.0f, b.getWidth(), 14.0f), juce::Justification::centred, false);
    }
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (e.mouseWasClicked() && onClick)
            onClick();
    }
};

class LePhase final : public juce::Component
{
public:
    explicit LePhase (Context& c) : ctx (c)
    {
        setTip (*this, "c:le.phase");
        addAndMakeVisible (autoBtn);
        setTip (autoBtn, "c:le.auto");
        autoBtn.onClick = [this] { autoClicked(); };
    }
    // D-054: Auto sits in the Phase header (the editor places it)

    void autoClicked()
    {
        if (state == AutoState::applied)
        {
            ctx.setParam ("lem_rot_angle", prevAngle);
            ctx.setParam ("lem_rot_on", prevOn ? 1.0f : 0.0f);
            state = AutoState::idle;
            refreshButton();
            return;
        }
        if (state == AutoState::listening)
            return;
        segments.clear();
        if (! grab())
        {
            if (ctx.notify)
                ctx.notify (tr ("Play the loudest part of the song, then press Auto."));
            return;
        }
        state = AutoState::listening;
        listenSince = juce::Time::getMillisecondCounterHiRes();
        refreshButton();
    }
    bool grab()
    {
        const auto& w = ctx.snap.in.lowWave;
        float peak = 0.0f;
        for (auto v : w)
            peak = std::max (peak, std::abs (v));
        if (w.size() < 256 || peak < 1.0e-4f)
            return false;
        segments.push_back (w);
        return true;
    }
    void tick()
    {
        if (state == AutoState::listening && juce::Time::getMillisecondCounterHiRes() - listenSince >= 2000.0)
        {
            grab();
            const double fs = ctx.snap.sampleRate > 0.0 ? ctx.snap.sampleRate : 48000.0;
            const double lowRate = fs / std::max (16, (int) std::lround (fs / 1500.0)); // as the analysis
            const auto res = mm::dsp::phaseauto::search (segments, lowRate, ctx.param ("lem_rot_freq"), (int) (0.3 * lowRate));
            if (! res.valid)
            {
                state = AutoState::idle;
                if (ctx.notify)
                    ctx.notify (tr ("Play the loudest part of the song, then press Auto."));
            }
            else
            {
                prevAngle = ctx.param ("lem_rot_angle");
                prevOn = ctx.param ("lem_rot_on") >= 0.5f;
                ctx.setParam ("lem_on", 1.0f);
                ctx.setParam ("lem_rot_on", 1.0f);
                ctx.setParam ("lem_rot_angle", res.angle);
                appliedAngle = res.angle;
                state = AutoState::applied;
            }
            refreshButton();
        }
        // a manual change of the angle ends the Auto state
        if (state == AutoState::applied && std::abs (ctx.param ("lem_rot_angle") - appliedAngle) > 0.5f)
        {
            state = AutoState::idle;
            refreshButton();
        }
    }
    void refreshButton()
    {
        autoBtn.state = state == AutoState::applied ? AutoIconButton::applied : (state == AutoState::listening ? AutoIconButton::listening : AutoIconButton::idle);
        autoBtn.repaint();
        repaint();
    }
    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        g.setColour (col::sunk);
        g.fillRoundedRectangle (r, 6.0f);
        const float half = r.getHeight() / 2.0f, amp = std::max (4.0f, half / 2.0f - 7.0f);
        const auto wave = [&] (const std::vector<float>& w, float y, juce::Colour col2)
        {
            if (w.size() < 2)
                return;
            float peak = 1.0e-6f;
            for (auto v : w)
                peak = std::max (peak, std::abs (v));
            juce::Path p;
            const size_t n = std::min<size_t> (w.size(), 600);
            const size_t start = w.size() - n;
            for (size_t i = 0; i < n; ++i)
            {
                const float x = 6.0f + (float) i / (float) (n - 1) * (getWidth() - 12.0f);
                const float yy = y - w[start + i] / peak * amp;
                i == 0 ? p.startNewSubPath (x, yy) : p.lineTo (x, yy);
            }
            g.setColour (col2);
            g.strokePath (p, juce::PathStrokeType (1.2f));
        };
        const auto dot = juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 "));
        g.setFont (font (11.0f));
        g.setColour (col::text3);
        g.drawText ("in" + dot + fmtSigned (ctx.snap.in.asymmetry, 0) + "%", juce::Rectangle<float> (6.0f, 2.0f, r.getWidth() - 12.0f, 13.0f), juce::Justification::centredLeft);
        wave (ctx.snap.in.lowWave, 14.0f + amp, col::text3);
        g.setColour (leViolet);
        g.drawText ("out" + dot + fmtSigned (ctx.snap.out.asymmetry, 0) + "%", juce::Rectangle<float> (6.0f, half + 1.0f, r.getWidth() - 12.0f, 13.0f), juce::Justification::centredLeft);
        wave (ctx.snap.out.lowWave, half + 13.0f + amp, leViolet);
        g.setColour (col::line);
        g.drawRoundedRectangle (r.reduced (0.5f), 6.0f, 1.0f);
    }
    Context& ctx;
    AutoIconButton autoBtn;
    enum class AutoState { idle, listening, applied } state = AutoState::idle;
    std::vector<std::vector<float>> segments;
    double listenSince = 0.0;
    float prevAngle = 0.0f, appliedAngle = 0.0f;
    bool prevOn = false;
};

/** D-054: the title of a Low-End section with its coloured dot; a click switches the section on and off. */
class LeSecHead final : public juce::Component
{
public:
    LeSecHead (juce::AudioProcessorValueTreeState& state, const juce::String& paramId, juce::String t, juce::Colour c) : title (std::move (t)), colour (c)
    {
        attachment = std::make_unique<juce::ParameterAttachment> (*state.getParameter (paramId), [this] (float v) { on = v >= 0.5f; repaint(); });
        attachment->sendInitialUpdate();
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }
    int preferredWidth() const { return 22 + juce::roundToInt (juce::GlyphArrangement::getStringWidth (semibold (12.5f), title)); }
    void paint (juce::Graphics& g) override
    {
        const auto b = getLocalBounds().toFloat();
        const juce::Rectangle<float> d (1.0f, b.getCentreY() - 5.0f, 10.0f, 10.0f);
        if (on)
        {
            g.setColour (colour.withAlpha (0.3f));
            g.fillEllipse (d.expanded (3.0f));
            g.setColour (colour);
            g.fillEllipse (d);
        }
        else
        {
            g.setColour (col::text3);
            g.drawEllipse (d.reduced (0.75f), 1.5f);
        }
        g.setColour (on ? col::text : col::text3);
        g.setFont (semibold (12.5f));
        g.drawText (title, b.withTrimmedLeft (18.0f), juce::Justification::centredLeft);
    }
    void mouseDown (const juce::MouseEvent&) override { attachment->setValueAsCompleteGesture (on ? 0.0f : 1.0f); }
    bool isOn() const { return on; }

private:
    juce::String title;
    juce::Colour colour;
    bool on = false;
    std::unique_ptr<juce::ParameterAttachment> attachment;
};

/** D-053/D-054: six sections of one form (Sub Synth, Bass Lift, Harmonics, Mono, Tighten, Phase) under
    the graph: the dot and title (click: on/off) and one control on the right of the header, the knobs
    on the left of the body and a live display on the right, the same width in every section. */
class LowEndEditor final : public ModuleEditor
{
public:
    enum Sec { sub, lift, harm, mono, tight, phase, numSecs };

    explicit LowEndEditor (Context& c) : ModuleEditor (c, cardLowEnd, "sub, bass and harmonics; drag the handles on the graph"), view (c), phaseView (c)
    {
        // header: what the module does now, Match low end, Delta
        auto& readout = own (std::make_unique<Painter>());
        setTip (readout, "c:le.readout");
        readout.draw = [this] (juce::Graphics& g, juce::Rectangle<int> r)
        {
            const bool live = view.spec.hasSignal && moduleOn();
            const float low = live ? view.spec.deltaDb : 0.0f, pk = live ? peakShown : 0.0f;
            const auto part = [&] (const juce::String& name, const juce::String& v, juce::Colour c)
            {
                const int vw = juce::roundToInt (juce::GlyphArrangement::getStringWidth (font (12.5f, true), v)) + 2;
                g.setColour (c);
                g.setFont (font (12.5f, true));
                g.drawText (v, r.removeFromRight (vw), juce::Justification::centredRight);
                g.setColour (col::text3);
                g.setFont (font (12.5f));
                const int nw = juce::roundToInt (juce::GlyphArrangement::getStringWidth (font (12.5f), name)) + 4;
                g.drawText (name, r.removeFromRight (nw), juce::Justification::centredRight);
            };
            part ("Peaks ", fmtSigned (pk, 1) + " dB", pk > 2.0f ? col::warn : col::text2);
            r.removeFromRight (10);
            part ("Low ", fmtSigned (low, 1) + " dB", low > 0.3f ? leGreen : (low < -0.3f ? col::bad : col::text2));
        };
        readoutPtr = &readout;
        addRight (readout, 190);
        matchBtn.onClick = [this] { matchLowEnd(); };
        setTip (matchBtn, "c:le.match");
        addRight (matchBtn, 112);
        deltaBtn.attach (ctx.apvts, "lem_delta");
        setTip (deltaBtn, "c:le.delta");
        addRight (deltaBtn, 58);

        addAndMakeVisible (view);
        addAndMakeVisible (phaseView);

        // the dot and title of every section switch it on and off
        static const char* titles[] = { "SUB SYNTH", "BASS LIFT", "HARMONICS", "MONO", "TIGHTEN", "PHASE" };
        static const char* ids[] = { "lem_sub_on", "lem_lift_on", "lem_tr_on", "lem_mono_on", "lem_tight_on", "lem_rot_on" };
        static const char* tips[] = { "c:le.subon", "c:le.lifton", "c:le.harmon", "c:le.monoon", "c:le.tighton", "c:le.roton" };
        const juce::Colour colours[] = { leSub, leGreen, leCyan, leBlue, col::orange, leViolet };
        for (int s = 0; s < numSecs; ++s)
        {
            heads[(size_t) s] = &own (std::make_unique<LeSecHead> (ctx.apvts, ids[s], titles[s], colours[s]));
            setTip (*heads[(size_t) s], tips[s]);
        }

        // header controls on the right
        subMode.attach (ctx.apvts, "lem_sub_mode");
        setTip (subMode, "c:le.submode");
        addAndMakeVisible (subMode);
        harmChar.showNames = false;
        setTip (harmChar, "c:le.harmchar");
        addAndMakeVisible (harmChar);
        addAndMakeVisible (phaseView.autoBtn); // D-064: Auto of the rotator, beside the Rotate knob
        // D-064: the Solo of each section, green, one at a time
        static const char* soloIds[] = { "lem_sub_solo", "lem_lift_solo", "lem_harm_solo", "lem_mono_solo", "lem_tight_solo", "lem_rot_solo" };
        static const char* soloTips[] = { "c:le.solosub", "c:le.sololift", "c:le.soloharm", "c:le.solo", "c:le.solotight", "c:le.solorot" };
        for (int s = 0; s < numSecs; ++s)
        {
            auto& b = own (std::make_unique<Btn> ("S", true));
            b.attach (ctx.apvts, soloIds[s]);
            b.onColour = col::ok;
            setTip (b, soloTips[s]);
            b.onClick = [this, s, &b]
            {
                if (b.getToggleState())
                    for (int o = 0; o < numSecs; ++o)
                        if (o != s)
                            ctx.setParam (soloIds[o], 0.0f);
            };
            solos[(size_t) s] = &b;
        }

        // Sub Synth display: the note, Auto tune (Kick) or Octave (Follow), the decay in note values
        subOct.attach (ctx.apvts, "lem_sub_octave");
        setTip (subOct, "c:le.suboct");
        addAndMakeVisible (subOct);
        subAuto.onClick = [this]
        {
            if (lastRo.kickHz < 30.0f)
            {
                if (ctx.notify)
                    ctx.notify (tr ("Play the song with the kick for a few seconds, then press Auto."));
                return;
            }
            ctx.setParam ("lem_sub_tune", (float) juce::jlimit (30, 90, juce::roundToInt (lastRo.kickHz)));
        };
        setTip (subAuto, "c:le.subauto");
        addAndMakeVisible (subAuto);
        decaySync.attach (ctx.apvts, "lem_sub_decay_sync");
        setTip (decaySync, "c:le.decaysync");
        addAndMakeVisible (decaySync);

        const auto display = [this] (const juce::String& tip, std::function<void (juce::Graphics&, juce::Rectangle<int>)> f)
        {
            auto* p = &own (std::make_unique<Painter>());
            setTip (*p, tip);
            p->draw = std::move (f);
            return p;
        };
        subInfo = display ("c:le.subinfo", [this] (juce::Graphics& g, juce::Rectangle<int> r)
        {
            const bool kick = ctx.param ("lem_sub_mode") < 0.5f;
            const bool on = ctx.param ("lem_sub_on") >= 0.5f && moduleOn();
            g.setFont (font (12.0f, true));
            const auto dash = juce::String (juce::CharPointer_UTF8 ("\xe2\x80\x93"));
            if (kick)
            {
                const float hz = lastRo.kickHz;
                const float a = on ? view.pulse : 0.0f;
                g.setColour (col::line2.interpolatedWith (leSub, a));
                g.fillEllipse (juce::Rectangle<float> ((float) r.getX(), r.getCentreY() - 4.0f, 8.0f, 8.0f));
                g.setColour (col::text);
                g.drawText ("Kick " + (hz >= 30.0f ? juce::String (juce::roundToInt (hz)) + " Hz" : dash), r.withTrimmedLeft (12), juce::Justification::centredLeft);
            }
            else
            {
                const float hz = lastRo.followHz;
                g.setColour (hz > 0.0f ? col::text : col::text3);
                g.drawText ("Bass " + (hz > 0.0f ? noteName (hz) + " " + juce::String (juce::roundToInt (hz)) : dash), r, juce::Justification::centredLeft);
            }
        });
        meterOf[lift] = display ("c:le.liftmeter", [this] (juce::Graphics& g, juce::Rectangle<int> r)
        {
            const bool on = moduleOn() && ctx.param ("lem_lift_on") >= 0.5f && ctx.param ("lem_lift_db") > 0.0f;
            const float v = on ? lastRo.liftNowDb : 0.0f;
            drawStat (g, r, fmtSigned (v, 1) + " dB", "lift now", v / 6.0f, leGreen);
        });
        meterOf[harm] = display ("c:le.harmmeter", [this] (juce::Graphics& g, juce::Rectangle<int> r)
        {
            const float tl = moduleOn() ? ctx.proc.getChain().getLowEnd().translatorLevelDb() : -100.0f;
            const auto ch = params::choice::harmChar[juce::jlimit (0, 3, juce::roundToInt (ctx.param ("lem_harm_char")))];
            drawStat (g, r, tl > -90.0f ? fmtMinus (tl, 0) + " dB" : juce::String (juce::CharPointer_UTF8 ("\xe2\x80\x93")), ch, tl > -90.0f ? (tl + 40.0f) / 40.0f : 0.0f, leCyan);
        });
        meterOf[mono] = display ("c:le.monometer", [this] (juce::Graphics& g, juce::Rectangle<int> r)
        {
            const bool has = ctx.snap.out.hasSignal;
            const float corr = has ? (float) ctx.snap.out.lowMono.correlation : 1.0f;
            drawStat (g, r, has ? juce::String (corr, 2) : juce::String (juce::CharPointer_UTF8 ("\xe2\x80\x93")), "low corr.", has ? (corr + 1.0f) / 2.0f : 0.0f,
                      corr >= 0.7f ? leBlue : (corr >= 0.3f ? col::warn : col::bad));
        });
        meterOf[tight] = display ("c:le.tightmeter", [this] (juce::Graphics& g, juce::Rectangle<int> r)
        {
            const float v = moduleOn() ? tightShown : 0.0f;
            drawStat (g, r, fmtMinus (v, 1) + " dB", "reduction", -v / 12.0f, col::orange);
        });

        // knobs
        knobsOf[sub] = { &makeKnob (*this, "lem_sub_amount", "Amount", "le.sub.amount", leSub), &makeKnob (*this, "lem_sub_tune", "Tune", "le.sub.tune", leSub),
                         &makeKnob (*this, "lem_sub_decay", "Decay", "le.sub.decay", leSub) };
        knobsOf[lift] = { &makeKnob (*this, "lem_lift_db", "Lift", "le.lift", leGreen), &makeKnob (*this, "lem_lift_freq", "Freq", "le.liftfreq", leGreen) };
        knobsOf[harm] = { &makeKnob (*this, "lem_tr_amount", "Amount", "le.trans", leCyan), &makeKnob (*this, "lem_harm_tone", "Tone", "le.harmtone", leCyan, true),
                          &makeKnob (*this, "lem_tr_mix", "2nd/3rd", "le.trmix", leCyan) };
        knobsOf[mono] = { &makeKnob (*this, "lem_mono_freq", "Freq", "le.mono", leBlue), &makeKnob (*this, "lem_mono_slope", "Slope", "le.slope", leBlue),
                          &makeKnob (*this, "lem_mono_amount", "Amount", "le.amount", leBlue) };
        knobsOf[tight] = { &makeKnob (*this, "lem_tight_amount", "Amount", "le.tight", col::orange), &makeKnob (*this, "lem_tight_speed", "Speed", "le.tightspeed", col::orange) };
        knobsOf[phase] = { &makeKnob (*this, "lem_rot_freq", "Freq", "le.rotfreq", leViolet), &makeKnob (*this, "lem_rot_angle", "Rotate", "le.rotate", leViolet) };
        // turning an amount above zero switches that part on (D-022)
        knobsOf[sub][0]->onUserChange = [this] { if (ctx.param ("lem_sub_amount") > 0.5f) ctx.setParam ("lem_sub_on", 1.0f); };
        knobsOf[harm][0]->onUserChange = [this] { if (ctx.param ("lem_tr_amount") > 0.5f) ctx.setParam ("lem_tr_on", 1.0f); };
        knobsOf[phase][1]->onUserChange = [this] { if (ctx.param ("lem_rot_angle") > 0.5f) ctx.setParam ("lem_rot_on", 1.0f); };
        knobsOf[lift][0]->onUserChange = [this] { if (ctx.param ("lem_lift_db") > 0.05f) ctx.setParam ("lem_lift_on", 1.0f); };
        knobsOf[tight][0]->onUserChange = [this] { if (ctx.param ("lem_tight_amount") > 0.5f) ctx.setParam ("lem_tight_on", 1.0f); };
        // the Decay knob shows the note value and its time when it follows the tempo
        knobsOf[sub][2]->formatter = [this] (float v)
        {
            const int sync = juce::roundToInt (ctx.param ("lem_sub_decay_sync"));
            if (sync <= 0)
                return juce::String (juce::roundToInt (v)) + " ms";
            return params::choice::decaySync[sync];
        };
    }

    /** One display form for every section: the value, a caption and a bar. */
    static void drawStat (juce::Graphics& g, juce::Rectangle<int> r, const juce::String& value, const juce::String& caption, float frac, juce::Colour c)
    {
        auto top = r.removeFromTop (20);
        g.setFont (font (13.0f, true));
        g.setColour (frac > 0.01f ? c : col::text3);
        g.drawText (value, top, juce::Justification::centredLeft);
        g.setFont (font (11.0f));
        g.setColour (col::text3);
        g.drawText (caption, r.removeFromTop (16), juce::Justification::centredLeft);
        auto bar = r.removeFromTop (8).toFloat().withTrimmedTop (1.0f);
        g.setColour (col::sunk);
        g.fillRoundedRectangle (bar, 3.0f);
        g.setColour (c);
        g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * juce::jlimit (0.0f, 1.0f, frac)), 3.0f);
        g.setColour (col::line);
        g.drawRoundedRectangle (bar, 3.0f, 1.0f);
    }

    // ---- layout: equal sections, knobs left, the display right ----
    static constexpr int secH = 96, knobCellW = 54, minDisplayW = 82;
    static int columns (int width) { return width >= 3 * (20 + 3 * knobCellW + 10 + minDisplayW) + 16 ? 3 : 2; }
    static std::vector<std::vector<int>> rowsFor (int width)
    {
        if (columns (width) == 3)
            return { { sub, lift, harm }, { mono, tight, phase } };
        return { { sub, lift }, { harm, tight }, { mono, phase } };
    }
    int graphH() const { return compact ? 110 : 88; } // D-064: lower, the spectrum above is taller
    int naturalHeight (int width) const override
    {
        const int rows = (int) rowsFor (width - 20).size();
        return headH + 16 + graphH() + 8 + rows * secH + (rows - 1) * 8;
    }

    void layoutBody (juce::Rectangle<int> r) override
    {
        view.setBounds (r.removeFromTop (graphH()));
        r.removeFromTop (8);
        for (auto& b : secBox)
            b = {};
        const auto rows = rowsFor (r.getWidth());
        const int cols = (int) rows.front().size();
        const int w = (r.getWidth() - 8 * (cols - 1)) / cols;
        for (const auto& row : rows)
        {
            auto rr = r.removeFromTop (secH);
            r.removeFromTop (8);
            for (size_t i = 0; i < row.size(); ++i)
            {
                placeSection (row[i], i + 1 == row.size() ? rr : rr.removeFromLeft (w));
                rr.removeFromLeft (8);
            }
        }
    }
    void placeSection (int s, juce::Rectangle<int> b)
    {
        secBox[(size_t) s] = b;
        auto head = b.withHeight (28).reduced (10, 4);
        heads[(size_t) s]->setBounds (head.removeFromLeft (heads[(size_t) s]->preferredWidth()));
        solos[(size_t) s]->setBounds (head.removeFromRight (22));
        head.removeFromRight (6);
        switch (s)
        {
            case sub: subMode.setBounds (head.removeFromRight (subMode.preferredWidth (12.0f))); break;
            case harm: harmChar.setBounds (head.removeFromRight (std::min (head.getWidth() - 4, 112))); break;
            default: break;
        }
        auto body = b.withTrimmedTop (30).reduced (10, 0).withTrimmedBottom (2);
        // the same split in every section: three knob cells on the left, the display on the right
        auto display = body.removeFromRight (std::max (minDisplayW, body.getWidth() - 3 * knobCellW - 10));
        body.removeFromRight (10);
        const auto& ks = knobsOf[(size_t) s];
        const int cell = body.getWidth() / 3;
        for (size_t i = 0; i < ks.size(); ++i)
        {
            const int kw = (int) ks[i]->getProperties().getWithDefault ("w", 56);
            ks[i]->setBounds (body.getX() + (int) i * cell + (cell - kw) / 2, body.getY(), kw, (int) ks[i]->preferredHeight());
        }
        if (s == phase)
        {
            // D-064: Auto beside Rotate, in the third knob cell
            const int kw = 56;
            phaseView.autoBtn.dial = ks[0]->preferredHeight() - 32.0f;
            phaseView.autoBtn.setBounds (body.getX() + 2 * cell + (cell - kw) / 2, body.getY(), kw, (int) ks[0]->preferredHeight());
        }
        else if (ks.size() < 3)
        {
            // two knobs: centred in the knob area
            const int used = 2 * cell, shift = (body.getWidth() - used) / 2;
            for (auto* k : ks)
                k->setTopLeftPosition (k->getX() + shift, k->getY());
        }
        switch (s)
        {
            case sub:
            {
                subInfo->setBounds (display.removeFromTop (18));
                display.removeFromTop (3);
                const auto btn = display.removeFromTop (20);
                subAuto.setBounds (btn);
                subOct.setBounds (btn);
                display.removeFromTop (3);
                decaySync.setBounds (display.removeFromTop (20));
                break;
            }
            case phase: phaseView.setBounds (display.withTrimmedBottom (2)); break;
            default:
                if (meterOf[(size_t) s] != nullptr)
                    meterOf[(size_t) s]->setBounds (display.withHeight (48).translated (0, 6));
                break;
        }
    }

    void paint (juce::Graphics& g) override
    {
        ModuleEditor::paint (g);
        for (int s = 0; s < numSecs; ++s)
            if (! secBox[(size_t) s].isEmpty())
            {
                // mockup v38: a section that is on gets the glowing top bar in its colour
                const juce::Colour colours[] = { leSub, leGreen, leCyan, leBlue, col::orange, leViolet };
                if (heads[(size_t) s]->isOn())
                    drawAccentCard (g, secBox[(size_t) s].toFloat(), colours[s]);
                else
                    drawSectionBox (g, secBox[(size_t) s]);
            }
    }

    void update() override
    {
        ModuleEditor::update();
        const auto& le = ctx.proc.getChain().getLowEnd();
        lastRo = le.readout();
        const bool changed = view.spec.refresh (le);
        peakShown = std::max (lastRo.peakGrowthDb, peakShown - 0.05f);
        tightShown = std::min (lastRo.tightGrDb, tightShown * 0.9f);
        view.tick (lastRo, changed);
        phaseView.tick();
        phaseView.repaint();
        const bool kick = ctx.param ("lem_sub_mode") < 0.5f;
        const bool synced = ctx.param ("lem_sub_decay_sync") >= 0.5f;
        subAuto.setVisible (kick);
        subOct.setVisible (! kick);
        // a section that is off and the knobs that do nothing now are dimmed
        const float base = moduleOn() ? 1.0f : 0.55f;
        static const char* ids[] = { "lem_sub_on", "lem_lift_on", "lem_tr_on", "lem_mono_on", "lem_tight_on", "lem_rot_on" };
        for (int s = 0; s < numSecs; ++s)
        {
            const float a = base * (ctx.param (ids[s]) >= 0.5f ? 1.0f : 0.5f);
            for (auto* k : knobsOf[(size_t) s])
                k->setAlpha (a);
        }
        if (ctx.param ("lem_harm_char") >= 0.5f)
            knobsOf[harm][2]->setAlpha (knobsOf[harm][2]->getAlpha() * 0.5f); // 2nd/3rd: Clean only
        if (! kick)
            knobsOf[sub][1]->setAlpha (knobsOf[sub][1]->getAlpha() * 0.5f); // Tune: Kick only
        if (! kick || synced)
            knobsOf[sub][2]->setAlpha (knobsOf[sub][2]->getAlpha() * 0.5f); // Decay: Kick, Free
        knobsOf[sub][2]->repaint();
        if (matchApplied && changedSinceMatch())
        {
            matchApplied = false;
            refreshMatch();
        }
        for (auto* p : { readoutPtr, subInfo })
            p->repaint();
        for (auto* p : meterOf)
            if (p != nullptr)
                p->repaint();
    }

    // ---- Match low end (D-053): Sub Synth, Bass Lift and Harmonics from the tonal gaps ----
    static constexpr const char* matchIds[] = { "lem_on", "lem_sub_on", "lem_sub_amount", "lem_sub_tune", "lem_lift_on", "lem_lift_db", "lem_lift_freq", "lem_tr_on", "lem_tr_amount" };
    void matchLowEnd()
    {
        if (matchApplied)
        {
            for (size_t i = 0; i < std::size (matchIds); ++i)
                ctx.setParam (matchIds[i], before[i]);
            matchApplied = false;
            refreshMatch();
            return;
        }
        const auto& t = ctx.snap.out;
        if (! t.hasSignal || t.shortTerm < -45.0)
        {
            if (ctx.notify)
                ctx.notify (tr ("Play the loudest part of the song for 10 seconds, then press Match low end."));
            return;
        }
        const auto& tg = ctx.snap.targets;
        const double gapSub = tg.tonal[0] - t.tonalRecent[0], gapBass = tg.tonal[1] - t.tonalRecent[1];
        for (size_t i = 0; i < std::size (matchIds); ++i)
            before[i] = ctx.param (matchIds[i]);
        // the sub: about 8 % of Amount per missing dB (the module output is already in the measurement)
        double subAmt = ctx.param ("lem_sub_on") >= 0.5f ? ctx.param ("lem_sub_amount") : 0.0;
        if (std::abs (gapSub) > 0.5)
            subAmt += 8.0 * gapSub;
        subAmt = juce::jlimit (0.0, 70.0, std::round (subAmt));
        // the bass: the shelf at 100 Hz gives about 0.7 dB in the Bass band per dB of Lift
        double lift = ctx.param ("lem_lift_on") >= 0.5f ? ctx.param ("lem_lift_db") : 0.0;
        if (std::abs (gapBass) > 0.5)
            lift += gapBass / 0.7;
        lift = juce::jlimit (0.0, 6.0, std::round (lift * 2.0) / 2.0);
        // harmonics: a missing low end also means it does not reach small speakers
        const double missing = std::max (0.0, gapSub) + 0.5 * std::max (0.0, gapBass);
        const double harmNow = ctx.param ("lem_tr_on") >= 0.5f ? ctx.param ("lem_tr_amount") : 0.0;
        const double harmAmt = juce::jlimit (0.0, 40.0, std::max (harmNow, std::round (missing * 6.0)));
        ctx.setParam ("lem_on", 1.0f);
        ctx.setParam ("lem_sub_on", subAmt > 0.0 ? 1.0f : 0.0f);
        ctx.setParam ("lem_sub_amount", (float) subAmt);
        if (lastRo.kickHz >= 30.0f && ctx.param ("lem_sub_mode") < 0.5f)
            ctx.setParam ("lem_sub_tune", (float) juce::jlimit (30, 90, juce::roundToInt (lastRo.kickHz)));
        ctx.setParam ("lem_lift_on", lift > 0.0 ? 1.0f : before[4]);
        ctx.setParam ("lem_lift_db", (float) lift);
        if (lift > 0.0 && before[5] <= 0.0f)
            ctx.setParam ("lem_lift_freq", 100.0f);
        ctx.setParam ("lem_tr_on", harmAmt > 0.0 ? 1.0f : 0.0f);
        ctx.setParam ("lem_tr_amount", (float) harmAmt);
        for (size_t i = 0; i < std::size (matchIds); ++i)
            applied[i] = ctx.param (matchIds[i]);
        matchApplied = true;
        refreshMatch();
        if (ctx.notify)
            ctx.notify (tr ("Low end against the target: sub") + " " + fmtSigned (-gapSub, 1) + " dB, " + tr ("bass") + " " + fmtSigned (-gapBass, 1) + " dB. "
                        + tr ("Set: Sub") + " " + juce::String (juce::roundToInt (subAmt)) + "%, Lift " + fmtSigned (lift, 1) + " dB, Harmonics "
                        + juce::String (juce::roundToInt (harmAmt)) + "%.");
    }
    bool changedSinceMatch() const
    {
        for (size_t i = 0; i < std::size (matchIds); ++i)
            if (std::abs (ctx.param (matchIds[i]) - applied[i]) > 0.01f)
                return true;
        return false;
    }
    void refreshMatch()
    {
        matchBtn.setButtonText (matchApplied ? juce::String (juce::CharPointer_UTF8 ("\xe2\x9c\x93 Match low end")) : juce::String ("Match low end"));
        matchBtn.setToggleState (matchApplied, juce::dontSendNotification);
    }

    LeView view;
    LePhase phaseView;
    Btn subOct { juce::CharPointer_UTF8 ("Octave \xe2\x88\x92" "1"), true };
    Btn subAuto { "Auto tune" }, matchBtn { "Match low end" }, deltaBtn { "Delta", true };
    Segmented subMode { params::choice::subMode };
    ModelPicker harmChar { ctx.apvts, "lem_harm_char", leCyan };
    Dropdown decaySync;
    std::array<LeSecHead*, numSecs> heads {};
    std::array<Btn*, numSecs> solos {};
    Painter *readoutPtr = nullptr, *subInfo = nullptr;
    std::array<Painter*, numSecs> meterOf {};
    std::array<std::vector<Knob*>, numSecs> knobsOf;
    std::array<juce::Rectangle<int>, numSecs> secBox;
    mm::dsp::LowEnd::Readout lastRo;
    float peakShown = 0.0f, tightShown = 0.0f;
    bool matchApplied = false;
    std::array<float, std::size (matchIds)> before {}, applied {};
};

// ---- Clipper (mockup v15) --------------------------------------------------------------------------------
const juce::Colour clMag { 0xffe35bd8 }, clRed { 0xffff5468 };

void drawBox (juce::Graphics& g, juce::Rectangle<float> r)
{
    drawScreen (g, r, 6.0f); // mockup v38
}

/** Title row of a card (mockup v38, D-066): a semibold title and an optional grey subtitle, 30 px high. */
void drawCardTitle (juce::Graphics& g, juce::Rectangle<float> card, const juce::String& title, const juce::String& sub = {})
{
    auto t = card.withHeight (30.0f).reduced (11.0f, 0.0f);
    g.setColour (col::text);
    g.setFont (semibold (13.0f));
    const float tw = juce::GlyphArrangement::getStringWidth (semibold (13.0f), title) + 7.0f;
    g.drawText (title, t.removeFromLeft (tw), juce::Justification::centredLeft, false);
    if (sub.isNotEmpty())
    {
        g.setColour (col::text3);
        g.setFont (font (12.0f));
        g.drawText (sub, t, juce::Justification::centredLeft, true);
    }
}

/** Inflator wave (mockup v38, D-066): the envelope of the last 4 s before (grey, after Input) and after
    the curve and Effect (magenta), with the 0 dBFS lines. Each column holds the peak of 1/60 s. */
class IfWave final : public juce::Component
{
public:
    explicit IfWave (Context& c) : ctx (c)
    {
        setTip (*this, "c:if.wave");
        tmpIn.assign (16384, 0.0f);
        tmpOut.assign (16384, 0.0f);
        envIn.fill (0.0f);
        envOut.fill (0.0f);
    }
    void pull()
    {
        auto& infl = const_cast<dsp::Inflator&> (ctx.proc.getChain().getInflator());
        const int n = infl.readCapture (tmpIn.data(), tmpOut.data(), (int) tmpIn.size());
        const double fs = ctx.proc.getSampleRate() > 0 ? ctx.proc.getSampleRate() : 48000.0;
        const int perColumn = std::max (1, (int) (fs * seconds / numColumns));
        bool moved = false;
        for (int i = 0; i < n; ++i)
        {
            curIn = std::max (curIn, std::abs (tmpIn[(size_t) i]));
            curOut = std::max (curOut, std::abs (tmpOut[(size_t) i]));
            if (++count >= perColumn)
            {
                envIn[(size_t) head] = curIn;
                envOut[(size_t) head] = curOut;
                head = (head + 1) % numColumns;
                curIn = curOut = 0.0f;
                count = 0;
                moved = true;
            }
        }
        if (moved || ! painted)
            repaint();
    }
    void paint (juce::Graphics& g) override
    {
        painted = true;
        const auto card = getLocalBounds().toFloat();
        drawCard (g, card);
        drawCardTitle (g, card, "Wave", "last 4 s");
        // legend chips on the right of the title
        {
            auto t = card.withHeight (30.0f).reduced (10.0f, 6.0f);
            const auto chip = [&] (const juce::String& text, juce::Colour c, juce::Colour edge)
            {
                const float w = juce::GlyphArrangement::getStringWidth (font (12.0f, true), text) + 26.0f;
                auto r = t.removeFromRight (w);
                t.removeFromRight (6.0f);
                g.setColour (juce::Colour (0xff12151a));
                g.fillRoundedRectangle (r, 5.0f);
                g.setColour (edge);
                g.drawRoundedRectangle (r.reduced (0.5f), 5.0f, 1.0f);
                g.setColour (c);
                g.fillRoundedRectangle (juce::Rectangle<float> (r.getX() + 7.0f, r.getCentreY() - 4.0f, 8.0f, 8.0f), 2.0f);
                g.setFont (font (12.0f, true));
                g.drawText (text, r.withTrimmedLeft (19.0f), juce::Justification::centredLeft, false);
            };
            chip ("after Inflator", clMag, clMag.withAlpha (0.45f));
            chip ("before", juce::Colour (0xffc9ced6), juce::Colour (0xff2a2f39));
        }
        const auto scr = card.reduced (10.0f).withTrimmedTop (20.0f);
        drawScreen (g, scr, 6.0f);
        if (ctx.param ("clip_on") < 0.5f)
        {
            g.setColour (col::text3);
            g.setFont (font (12.5f));
            g.drawText ("Inflator is off", scr, juce::Justification::centred);
            return;
        }
        const float mid = scr.getCentreY(), a = scr.getHeight() / 2.0f - 7.0f;
        const float dash[] = { 4.0f, 3.0f };
        g.setColour (juce::Colours::white.withAlpha (0.08f));
        g.drawHorizontalLine (juce::roundToInt (mid), scr.getX() + 2.0f, scr.getRight() - 2.0f);
        g.setColour (col::orange.withAlpha (0.6f));
        g.drawDashedLine (juce::Line<float> (scr.getX() + 2.0f, mid - a, scr.getRight() - 2.0f, mid - a), dash, 2, 1.0f);
        g.drawDashedLine (juce::Line<float> (scr.getX() + 2.0f, mid + a, scr.getRight() - 2.0f, mid + a), dash, 2, 1.0f);
        g.setFont (font (11.0f));
        g.drawText ("0 dBFS", juce::Rectangle<float> (scr.getRight() - 66.0f, mid - a + 1.0f, 60.0f, 13.0f), juce::Justification::centredRight);
        const auto envelope = [&] (const std::array<float, numColumns>& env)
        {
            juce::Path p;
            const float w = scr.getWidth() - 4.0f, x0 = scr.getX() + 2.0f;
            for (int i = 0; i < numColumns; ++i)
            {
                const float v = std::min (1.12f, env[(size_t) ((head + i) % numColumns)]);
                const float x = x0 + w * (float) i / (float) (numColumns - 1), y = mid - v * a;
                i == 0 ? p.startNewSubPath (x, y) : p.lineTo (x, y);
            }
            for (int i = numColumns - 1; i >= 0; --i)
            {
                const float v = std::min (1.12f, env[(size_t) ((head + i) % numColumns)]);
                p.lineTo (x0 + w * (float) i / (float) (numColumns - 1), mid + v * a);
            }
            p.closeSubPath();
            return p;
        };
        const auto after = envelope (envOut), before = envelope (envIn);
        g.setColour (clMag.withAlpha (0.22f));
        g.fillPath (after);
        g.setColour (clMag.withAlpha (0.9f));
        g.strokePath (after, juce::PathStrokeType (1.0f));
        g.setColour (juce::Colour (0xffa4acb9).withAlpha (0.28f));
        g.fillPath (before);
        g.setColour (juce::Colour (0xffc9ced6).withAlpha (0.6f));
        g.strokePath (before, juce::PathStrokeType (0.8f));
    }
    Context& ctx;
    static constexpr int numColumns = 240;
    static constexpr double seconds = 4.0;
    std::vector<float> tmpIn, tmpOut;
    std::array<float, numColumns> envIn {}, envOut {};
    float curIn = 0.0f, curOut = 0.0f;
    int head = 0, count = 0;
    bool painted = false;
};

/** Inflator transfer curve (mockup v38): the curve with the current Effect over the dashed diagonal,
    the ring at the current input peak. */
class IfCurve final : public juce::Component
{
public:
    explicit IfCurve (Context& c) : ctx (c) { setTip (*this, "c:if.graph"); }
    void paint (juce::Graphics& g) override
    {
        const auto card = getLocalBounds().toFloat();
        drawCard (g, card);
        drawCardTitle (g, card, "Curve", juce::String ("in ") + juce::String (juce::CharPointer_UTF8 ("\xe2\x86\x92")) + " out");
        const auto scr = card.reduced (10.0f).withTrimmedTop (20.0f);
        drawScreen (g, scr, 6.0f);
        const auto r = scr.reduced (4.0f);
        const auto P = [&] (double x, double y) { return juce::Point<float> (r.getX() + (float) x * r.getWidth(), r.getBottom() - (float) std::min (1.02, y) * r.getHeight()); };
        g.setColour (juce::Colours::white.withAlpha (0.05f));
        for (double v : { 0.25, 0.5, 0.75 })
        {
            g.drawLine (juce::Line<float> (P (v, 0.0), P (v, 1.0)));
            g.drawLine (juce::Line<float> (P (0.0, v), P (1.0, v)));
        }
        const float dash[] = { 3.0f, 3.0f };
        g.setColour (juce::Colours::white.withAlpha (0.15f));
        g.drawDashedLine (juce::Line<float> (P (0.0, 0.0), P (1.0, 1.0)), dash, 2, 1.0f);
        const double cv = ctx.param ("infl_curve"), e = ctx.param ("infl_effect") / 100.0;
        const bool clipOn = ctx.param ("infl_clip") > 0.5f;
        juce::Path p;
        for (int k = 0; k <= 80; ++k)
        {
            const double x = k / 80.0;
            k == 0 ? p.startNewSubPath (P (x, dsp::Inflator::transfer (x, cv, e, clipOn))) : p.lineTo (P (x, dsp::Inflator::transfer (x, cv, e, clipOn)));
        }
        g.setColour (clMag.withAlpha (0.3f));
        g.strokePath (p, juce::PathStrokeType (5.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (clMag);
        g.strokePath (p, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        const float pk = ctx.proc.getChain().getInflator().inputPeakDb();
        if (ctx.param ("clip_on") > 0.5f && pk > -60.0f)
        {
            const double lv = std::min (1.0, std::pow (10.0, pk / 20.0));
            const auto d = P (lv, dsp::Inflator::transfer (lv, cv, e, clipOn));
            g.setColour (juce::Colour (0xff1d2129));
            g.fillEllipse (d.x - 5.0f, d.y - 5.0f, 10.0f, 10.0f);
            g.setColour (clMag);
            g.drawEllipse (d.x - 5.0f, d.y - 5.0f, 10.0f, 10.0f, 2.0f);
        }
    }
    Context& ctx;
};

/** Inflator result (mockup v38): what the module does against bypass, in four small screens. */
class IfResult final : public juce::Component
{
public:
    explicit IfResult (Context& c) : ctx (c) { setTip (*this, "c:if.harm"); }
    void paint (juce::Graphics& g) override
    {
        const auto card = getLocalBounds().toFloat();
        drawCard (g, card);
        drawCardTitle (g, card, "Result", "vs bypass");
        const bool on = ctx.param ("clip_on") > 0.5f;
        const double cv = ctx.param ("infl_curve"), e = ctx.param ("infl_effect") / 100.0;
        const bool clipOn = ctx.param ("infl_clip") > 0.5f;
        const auto gainAt = [&] (double a) { return 20.0 * std::log10 (std::abs (dsp::Inflator::transfer (a, cv, e, clipOn)) / a); };
        const float inf = on ? ctx.proc.getChain().getInflator().inflateDb() : 0.0f;
        double clipped = 0.0;
        {
            const auto& h = ctx.snap.clipHist;
            uint64_t total = 0, above = 0;
            for (size_t b = 0; b < h.size(); ++b)
            {
                total += h[b];
                if (b >= 1)
                    above += h[b];
            }
            clipped = total > 0 ? 100.0 * (double) above / (double) total : 0.0;
        }
        const double quiet = on ? gainAt (0.25) : 0.0, peaks = on ? gainAt (0.95) : 0.0;
        struct Cell
        {
            juce::String label, value, unit;
            juce::Colour colour;
            float frac;
            BarStyle style;
        };
        const Cell cells[] = { { "Inflate", fmtSigned (inf), "dB", col::ok, inf / 3.0f, BarStyle::ok },
                               { "Quiet parts", fmtSigned (quiet), "dB", col::text, (float) (quiet / 3.0), BarStyle::blue },
                               { "Peaks", fmtSigned (peaks), "dB", col::text, (float) (peaks / 3.0), BarStyle::blue },
                               { "Clipped", juce::String (clipped, 1), "%", clipped > 0.05 ? col::warn : col::ok, (float) (clipped / 10.0), BarStyle::ok } };
        const auto area = card.reduced (10.0f).withTrimmedTop (20.0f);
        const float cw = (area.getWidth() - 6.0f) / 2.0f, ch = (area.getHeight() - 6.0f) / 2.0f;
        for (int i = 0; i < 4; ++i)
        {
            const auto c = juce::Rectangle<float> (area.getX() + (float) (i % 2) * (cw + 6.0f), area.getY() + (float) (i / 2) * (ch + 6.0f), cw, ch);
            drawScreen (g, c, 7.0f);
            auto in = c.reduced (9.0f, 5.0f);
            g.setColour (col::text3);
            g.setFont (font (12.0f));
            g.drawText (cells[i].label, in.removeFromTop (15.0f), juce::Justification::centredLeft, true);
            g.setColour (cells[i].colour);
            g.setFont (font (15.0f, true));
            const float vw = juce::GlyphArrangement::getStringWidth (font (15.0f, true), cells[i].value) + 4.0f;
            auto vr = in.removeFromTop (19.0f);
            g.drawText (cells[i].value, vr.removeFromLeft (vw), juce::Justification::centredLeft, false);
            g.setColour (col::text3);
            g.setFont (font (11.5f));
            g.drawText (cells[i].unit, vr, juce::Justification::centredLeft, false);
            drawMiniBar (g, juce::Rectangle<float> (c.getX() + 9.0f, c.getBottom() - 8.0f, c.getWidth() - 18.0f, 2.0f), on ? cells[i].frac : 0.0f, cells[i].style);
        }
    }
    Context& ctx;
};

/** Odd harmonics the Inflator adds to a sine at the current input peak (mockup v38: four glowing bars). */
class IfHarm final : public juce::Component
{
public:
    explicit IfHarm (Context& c) : ctx (c) { setTip (*this, "c:if.harm"); }
    void refresh()
    {
        const double cv = ctx.param ("infl_curve"), e = ctx.param ("infl_effect") / 100.0;
        const bool clipOn = ctx.param ("infl_clip") > 0.5f;
        const float pk = ctx.proc.getChain().getInflator().inputPeakDb();
        const double a = pk > -60.0f ? std::min (1.0, std::pow (10.0, pk / 20.0)) : 0.8;
        constexpr int N = 512;
        const auto amp = [&] (int h)
        {
            double re = 0.0, im = 0.0;
            for (int n = 0; n < N; ++n)
            {
                const double ph = juce::MathConstants<double>::twoPi * n / N;
                const double y = dsp::Inflator::transfer (a * std::sin (ph), cv, e, clipOn);
                re += y * std::cos (h * ph);
                im += y * std::sin (h * ph);
            }
            return 2.0 * std::hypot (re, im) / N;
        };
        const double f1 = std::max (1.0e-9, amp (1));
        for (int k = 0; k < 4; ++k)
            harmDb[(size_t) k] = (float) (20.0 * std::log10 (std::max (1.0e-9, amp (3 + 2 * k)) / f1));
        repaint();
    }
    void paint (juce::Graphics& g) override
    {
        const auto card = getLocalBounds().toFloat();
        drawCard (g, card);
        drawCardTitle (g, card, "Harmonics", "dB");
        static const char* names[] = { "3rd", "5th", "7th", "9th" };
        const auto area = card.reduced (12.0f, 0.0f).withTrimmedTop (30.0f).withTrimmedBottom (40.0f);
        const float bw = juce::jlimit (16.0f, 26.0f, area.getWidth() / 6.0f), gap = (area.getWidth() - 4.0f * bw) / 3.0f;
        for (int k = 0; k < 4; ++k)
        {
            const auto bar = juce::Rectangle<float> (area.getX() + (float) k * (bw + gap), area.getY(), bw, area.getHeight());
            g.setColour (juce::Colour (0xff0b0d10));
            g.fillRoundedRectangle (bar, 5.0f);
            g.setColour (juce::Colour (0xff232831));
            g.drawRoundedRectangle (bar.reduced (0.5f), 5.0f, 1.0f);
            const float db = harmDb[(size_t) k];
            const float frac = juce::jlimit (0.03f, 1.0f, (db + 80.0f) / 70.0f);
            const auto fill = bar.reduced (3.0f).withTop (bar.getBottom() - 3.0f - std::max (3.0f, (bar.getHeight() - 6.0f) * frac));
            g.setColour (clMag.withAlpha (0.25f));
            g.fillRoundedRectangle (fill.expanded (2.0f), 4.0f);
            g.setGradientFill (juce::ColourGradient (clMag, 0.0f, fill.getY(), clMag.interpolatedWith (juce::Colour (0xff0b0d10), 0.6f), 0.0f, fill.getBottom(), false));
            g.fillRoundedRectangle (fill, 3.0f);
            g.setColour (col::text);
            g.setFont (font (12.0f, true));
            g.drawText (juce::String (juce::roundToInt (db)).replace ("-", minusSign()), juce::Rectangle<float> (bar.getCentreX() - 24.0f, bar.getBottom() + 5.0f, 48.0f, 14.0f), juce::Justification::centred);
            g.setColour (col::text3);
            g.setFont (font (11.0f));
            g.drawText (names[k], juce::Rectangle<float> (bar.getCentreX() - 24.0f, bar.getBottom() + 20.0f, 48.0f, 13.0f), juce::Justification::centred);
        }
    }
    Context& ctx;
    std::array<float, 4> harmDb { -100.0f, -100.0f, -100.0f, -100.0f };
};

/** Modes with pictures (clip_type or lim_mode): click selects. */
class ModeList final : public juce::Component
{
public:
    ModeList (Context& c, juce::String paramId, juce::StringArray n, juce::StringArray d, juce::String tip, std::function<void (juce::Graphics&, juce::Rectangle<float>, int)> thumb)
        : ctx (c), id (std::move (paramId)), names (std::move (n)), descs (std::move (d)), drawThumb (std::move (thumb))
    {
        setTip (*this, tip);
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }
    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        drawBox (g, r);
        const int sel = juce::roundToInt (ctx.param (id));
        const float rowH = (r.getHeight() - 12.0f - (footer.isNotEmpty() ? 16.0f : 0.0f)) / names.size();
        for (int i = 0; i < names.size(); ++i)
        {
            auto row = juce::Rectangle<float> (6.0f, 6.0f + i * rowH, r.getWidth() - 12.0f, rowH - 2.0f);
            if (i == sel)
            {
                g.setColour (clMag.withAlpha (0.10f));
                g.fillRoundedRectangle (row, 5.0f);
                g.setColour (juce::Colour (0xff7a3374));
                g.drawRoundedRectangle (row, 5.0f, 1.0f);
            }
            auto thumb = row.removeFromLeft (row.getHeight()).reduced (3.0f);
            g.setColour (col::sunk);
            g.fillRoundedRectangle (thumb, 3.0f);
            g.setColour (col::line);
            g.drawRoundedRectangle (thumb, 3.0f, 1.0f);
            drawThumb (g, thumb, i);
            row.removeFromLeft (8.0f);
            g.setColour (i == sel ? juce::Colours::white : col::text2);
            g.setFont (semibold (12.5f));
            if (row.getHeight() < 30.0f)
            {
                // D-064: a low row shows the name only
                g.drawText (names[i], row, juce::Justification::centredLeft, true);
                continue;
            }
            g.drawText (names[i], row.removeFromTop (row.getHeight() / 2.0f), juce::Justification::bottomLeft, true);
            g.setColour (col::text3);
            g.setFont (font (11.0f));
            g.drawText (descs[i], row, juce::Justification::topLeft, true);
        }
        if (footer.isNotEmpty())
        {
            g.setColour (col::text3);
            g.setFont (font (11.0f));
            g.drawText (footer, r.withTop (r.getBottom() - 18.0f).reduced (8.0f, 0.0f), juce::Justification::centredLeft, true);
        }
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        const float rowH = (getHeight() - 12.0f - (footer.isNotEmpty() ? 16.0f : 0.0f)) / names.size();
        const int i = (int) ((e.position.y - 6.0f) / rowH);
        if (i >= 0 && i < names.size())
            ctx.setParam (id, (float) i);
        repaint();
    }
    Context& ctx;
    juce::String id, footer;
    juce::StringArray names, descs;
    std::function<void (juce::Graphics&, juce::Rectangle<float>, int)> drawThumb;
};

/** D-064: a vertical fader attached to a parameter (the Inflator controls): the value on top, the
    track with the handle, an optional level meter beside the track, the name under it. Drag moves it
    (Shift: fine), double-click resets, the wheel steps. */
class Fader final : public juce::Component
{
public:
    Fader (juce::AudioProcessorValueTreeState& state, const juce::String& paramId, juce::String l, juce::Colour c, bool bi)
        : label (std::move (l)), colour (c), bipolar (bi)
    {
        param = state.getParameter (paramId);
        attachment = std::make_unique<juce::ParameterAttachment> (*param, [this] (float) { repaint(); });
        attachment->sendInitialUpdate();
        setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
    }
    std::function<juce::String (float)> formatter;
    std::function<float()> meterDb; // live level in dBFS, or NaN
    float step = 0.0f;
    bool hot = false; // the value in the colour (Effect)

    juce::Rectangle<float> capsule() const
    {
        const auto b = getLocalBounds().toFloat();
        return { b.getCentreX() - 11.0f, 30.0f, 22.0f, std::max (40.0f, b.getHeight() - 30.0f - 24.0f) };
    }
    /** The travel of the handle centre inside the capsule. */
    juce::Rectangle<float> track() const { return capsule().reduced (0.0f, 11.0f); }
    void paint (juce::Graphics& g) override
    {
        // mockup v38 variant B (D-066): the value on top, a dark capsule filled with glowing colour up to a
        // round handle, dots of the scale on the left, a thin meter on the right, the name under it
        const auto b = getLocalBounds().toFloat();
        if (isMouseOverOrDragging())
        {
            g.setColour (juce::Colour (0xff262b34).withAlpha (0.6f));
            g.fillRoundedRectangle (b.reduced (1.0f), 8.0f);
        }
        const float plain = param->convertFrom0to1 (param->getValue());
        const auto valueText = formatter ? formatter (plain) : juce::String (plain, 1);
        const auto vr = juce::Rectangle<float> (0.0f, 2.0f, b.getWidth(), 22.0f);
        if (hot)
        {
            g.setColour (colour.withAlpha (0.25f));
            g.setFont (font (16.5f, true));
            g.drawText (valueText, vr.translated (0.0f, 0.5f), juce::Justification::centred, false);
        }
        g.setColour (hot ? colour : col::text);
        g.setFont (font (16.0f, true));
        g.drawText (valueText, vr, juce::Justification::centred, false);

        const auto cap = capsule(), t = track();
        for (int k = 0; k <= 10; ++k)
        {
            const float y = t.getBottom() - t.getHeight() * (float) k / 10.0f;
            g.setColour (k % 5 == 0 ? juce::Colour (0xff555c69) : juce::Colour (0xff30353f));
            g.fillRoundedRectangle (cap.getX() - 11.0f, y - 1.0f, k % 5 == 0 ? 4.0f : 2.0f, 2.0f, 1.0f);
        }
        {
            juce::ColourGradient body (juce::Colour (0xff090b0e), cap.getX(), 0.0f, juce::Colour (0xff090b0e), cap.getRight(), 0.0f, false);
            body.addColour (0.5, juce::Colour (0xff111419));
            g.setGradientFill (body);
        }
        g.fillRoundedRectangle (cap, cap.getWidth() / 2.0f);
        g.setColour (juce::Colour (0xff242932));
        g.drawRoundedRectangle (cap.reduced (0.5f), cap.getWidth() / 2.0f, 1.0f);

        const float v = param->getValue();
        const float yv = t.getBottom() - t.getHeight() * v;
        const float y0 = bipolar ? t.getCentreY() : cap.getBottom() - 3.0f;
        const float fa = std::min (yv, y0), fb = std::max (yv, y0);
        if (fb - fa > 1.0f)
        {
            const auto fill = juce::Rectangle<float> (cap.getX() + 3.0f, fa, cap.getWidth() - 6.0f, fb - fa);
            const float alpha = bipolar ? 0.5f : 0.85f;
            g.setColour (colour.withAlpha (0.18f * alpha));
            g.fillRoundedRectangle (fill.expanded (3.0f), 10.0f);
            g.setGradientFill (juce::ColourGradient (colour.withAlpha (alpha), 0.0f, fill.getY(), colour.interpolatedWith (juce::Colour (0xff0b0d10), 0.7f).withAlpha (alpha), 0.0f,
                                                     cap.getBottom(), false));
            g.fillRoundedRectangle (fill, 8.0f);
        }
        if (bipolar)
        {
            g.setColour (col::text3);
            g.fillRect (cap.getX() - 4.0f, t.getCentreY() - 0.5f, cap.getWidth() + 8.0f, 1.0f);
        }
        // thin meter on the right of the capsule
        if (meterDb)
        {
            const auto m = juce::Rectangle<float> (cap.getRight() + 5.0f, cap.getY() + 4.0f, 3.0f, cap.getHeight() - 8.0f);
            g.setColour (juce::Colour (0xff0b0d10));
            g.fillRoundedRectangle (m, 1.5f);
            const float db = meterDb();
            if (! std::isnan (db) && db > -60.0f)
            {
                const float frac = juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 66.0f);
                const auto lvl = m.withTop (m.getBottom() - m.getHeight() * frac);
                juce::ColourGradient grad (juce::Colour (0xff2f8f6a), 0.0f, m.getBottom(), col::bad, 0.0f, m.getY(), false);
                grad.addColour (0.6, col::ok);
                grad.addColour (0.85, col::warn);
                g.setGradientFill (grad);
                g.fillRoundedRectangle (lvl, 1.5f);
            }
            g.setColour (col::text3);
            g.fillRect (m.getX() - 1.0f, m.getBottom() - m.getHeight() * 60.0f / 66.0f, m.getWidth() + 2.0f, 1.0f);
        }
        // the round handle with a ring in the colour
        const auto h = juce::Rectangle<float> (20.0f, 20.0f).withCentre ({ cap.getCentreX(), yv });
        g.setColour (colour.withAlpha (0.18f));
        g.fillEllipse (h.expanded (4.0f));
        g.setColour (juce::Colours::black.withAlpha (0.5f));
        g.fillEllipse (h.translated (0.0f, 2.0f));
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff3a404b), h.getCentreX(), h.getY(), juce::Colour (0xff1a1d23), h.getCentreX(), h.getBottom(), false));
        g.fillEllipse (h);
        g.setColour (colour);
        g.drawEllipse (h.reduced (1.0f), 2.0f);
        g.fillEllipse (h.withSizeKeepingCentre (6.0f, 6.0f));
        g.setColour (col::text2);
        g.setFont (semibold (12.0f));
        g.drawText (label.toUpperCase(), juce::Rectangle<float> (0.0f, b.getBottom() - 18.0f, b.getWidth(), 16.0f), juce::Justification::centred, false);
    }
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        lastY = e.position.y;
        norm = param->getValue();
        attachment->beginGesture();
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        const float dy = lastY - e.position.y;
        lastY = e.position.y;
        norm = juce::jlimit (0.0f, 1.0f, norm + dy / track().getHeight() * (e.mods.isShiftDown() ? 0.15f : 1.0f));
        attachment->setValueAsPartOfGesture (snap (param->convertFrom0to1 (norm)));
    }
    void mouseUp (const juce::MouseEvent&) override { attachment->endGesture(); }
    void mouseDoubleClick (const juce::MouseEvent&) override { attachment->setValueAsCompleteGesture (param->convertFrom0to1 (param->getDefaultValue())); }
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        const float range = param->getNormalisableRange().end - param->getNormalisableRange().start;
        const float st = step > 0.0f ? step : range / 100.0f;
        const float now = param->convertFrom0to1 (param->getValue());
        const float d = (w.deltaY > 0 ? 1.0f : -1.0f) * (w.isReversed ? -1.0f : 1.0f) * (e.mods.isShiftDown() ? st * 0.2f : st);
        attachment->setValueAsCompleteGesture (snap (juce::jlimit (param->getNormalisableRange().start, param->getNormalisableRange().end, now + d)));
    }

private:
    float snap (float plain) const { return step > 0.0f ? std::round (plain / step) * step : plain; }
    juce::RangedAudioParameter* param = nullptr;
    std::unique_ptr<juce::ParameterAttachment> attachment;
    juce::String label;
    juce::Colour colour;
    bool bipolar;
    float lastY = 0.0f, norm = 0.0f;
};

/** A switch with a title and a grey line under it (mockup v38: Clip 0 dB, Band split), attached to a
    bool parameter. */
class IfSwitch final : public juce::Button
{
public:
    IfSwitch (juce::AudioProcessorValueTreeState& state, const juce::String& paramId, juce::String t, juce::String s)
        : juce::Button (t), title (std::move (t)), sub (std::move (s))
    {
        setClickingTogglesState (true);
        attachment = std::make_unique<juce::ButtonParameterAttachment> (*state.getParameter (paramId), *this);
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }
    void paintButton (juce::Graphics& g, bool over, bool) override
    {
        const bool on = getToggleState();
        const auto b = getLocalBounds().toFloat();
        const auto sw = juce::Rectangle<float> (b.getX() + 2.0f, b.getCentreY() - 9.0f, 34.0f, 18.0f);
        if (on)
        {
            g.setColour (clMag.withAlpha (0.2f));
            g.fillRoundedRectangle (sw.expanded (2.0f), 11.0f);
            g.setColour (clMag.interpolatedWith (juce::Colour (0xff15181e), 0.55f));
            g.fillRoundedRectangle (sw, 9.0f);
        }
        else
        {
            g.setColour (juce::Colour (0xff15181e));
            g.fillRoundedRectangle (sw, 9.0f);
            g.setColour (juce::Colour (0xff2c313b));
            g.drawRoundedRectangle (sw.reduced (0.5f), 9.0f, 1.0f);
        }
        const auto knob = juce::Rectangle<float> (14.0f, 14.0f).withCentre ({ on ? sw.getRight() - 9.0f : sw.getX() + 9.0f, sw.getCentreY() });
        g.setColour (on ? juce::Colour (0xffe8eaee) : (over ? col::text2 : col::text3));
        g.fillEllipse (knob);
        auto t = b.withTrimmedLeft (44.0f);
        g.setColour (on ? col::text : col::text2);
        g.setFont (semibold (13.0f));
        g.drawText (title, t.removeFromTop (b.getHeight() / 2.0f + 1.0f), juce::Justification::bottomLeft, true);
        g.setColour (col::text3);
        g.setFont (font (11.5f));
        g.drawText (sub, t, juce::Justification::topLeft, true);
    }

private:
    juce::String title, sub;
    std::unique_ptr<juce::ButtonParameterAttachment> attachment;
};

/** D-066 Inflator editor (mockup v38, faders variant B): a card with four capsule faders (Input,
    Effect, Curve, Output; meters beside Input and Output) and the Clip 0 dB and Band split switches;
    on the right the wave of the last 4 s, the curve, the result against bypass and the harmonics. */
class InflatorEditor final : public ModuleEditor
{
public:
    explicit InflatorEditor (Context& c)
        : ModuleEditor (c, cardInflator, "raises the quiet parts of the wave more than the peaks, denser and louder before the limiter"), wave (c), curve (c), result (c), harm (c)
    {
        auto& meter = own (std::make_unique<Painter>());
        meter.setInterceptsMouseClicks (false, false);
        meter.draw = [this] (juce::Graphics& g, juce::Rectangle<int> r)
        {
            const float inf = ctx.param ("clip_on") > 0.5f ? ctx.proc.getChain().getInflator().inflateDb() : 0.0f;
            const auto v = fmtSigned (inf) + " dB";
            const int vw = juce::roundToInt (juce::GlyphArrangement::getStringWidth (font (12.5f, true), v)) + 4;
            g.setColour (col::ok);
            g.setFont (font (12.5f, true));
            g.drawText (v, r.removeFromRight (vw), juce::Justification::centredRight);
            g.setColour (col::text3);
            g.setFont (font (12.5f));
            g.drawText ("Inflate", r, juce::Justification::centredRight);
        };
        readout = &meter;
        addRight (meter, 110);
        setTip (split, "c:if.split");
        setTip (clip, "c:if.clip");
        for (auto* comp : { (juce::Component*) &wave, (juce::Component*) &curve, (juce::Component*) &result, (juce::Component*) &harm, (juce::Component*) &clip,
                            (juce::Component*) &split })
            addAndMakeVisible (*comp);
        const auto dbText = [] (float v) { return fmtSigned (v, 1) + " dB"; };
        const auto make = [this] (const char* id, const char* label, const char* tip, bool bi) -> Fader&
        {
            auto& f = own (std::make_unique<Fader> (ctx.apvts, id, label, clMag, bi));
            setTip (f, juce::String ("k:") + tip);
            faders.push_back (&f);
            return f;
        };
        auto& in = make ("infl_input", "Input", "if.input", false);
        in.formatter = dbText;
        in.step = 0.1f;
        in.meterDb = [this] { return ctx.param ("clip_on") > 0.5f ? ctx.proc.getChain().getInflator().inputPeakDb() : std::numeric_limits<float>::quiet_NaN(); };
        auto& eff = make ("infl_effect", "Effect", "if.effect", false);
        eff.formatter = [] (float v) { return juce::String (juce::roundToInt (v)) + "%"; };
        eff.step = 1.0f;
        eff.hot = true;
        auto& cv = make ("infl_curve", "Curve", "if.curve", true);
        cv.formatter = [] (float v) { const int c = juce::roundToInt (v); return (c > 0 ? "+" : "") + juce::String (c); };
        cv.step = 1.0f;
        auto& out = make ("infl_output", "Output", "if.output", false);
        out.formatter = dbText;
        out.step = 0.1f;
        out.meterDb = [this]
        {
            // the output peak from the input peak through the curve, plus Output (display only)
            if (ctx.param ("clip_on") < 0.5f)
                return std::numeric_limits<float>::quiet_NaN();
            const float pk = ctx.proc.getChain().getInflator().inputPeakDb();
            if (pk <= -60.0f)
                return -100.0f;
            const double lv = std::min (1.5, std::pow (10.0, pk / 20.0));
            const double y = std::abs (dsp::Inflator::transfer (lv, ctx.param ("infl_curve"), ctx.param ("infl_effect") / 100.0, ctx.param ("infl_clip") > 0.5f));
            return (float) (20.0 * std::log10 (std::max (1.0e-6, y))) + ctx.param ("infl_output");
        };
    }
    int naturalHeight (int) const override { return compact ? headH + 8 + 240 + 8 : headH + 8 + 290 + 8; }
    void update() override
    {
        ModuleEditor::update();
        wave.pull();
        curve.repaint();
        if (++frames % 6 == 0)
        {
            harm.refresh();
            result.repaint();
        }
        readout->repaint();
        faders.front()->repaint();
        faders.back()->repaint();
    }
    void layoutBody (juce::Rectangle<int> r) override
    {
        curve.setVisible (! compact);
        result.setVisible (! compact);
        harm.setVisible (! compact);
        // the fader card: the title row, four faders, a divider and the two switches
        faderCard = r.removeFromLeft (compact ? 300 : juce::jlimit (290, 340, r.getWidth() * 39 / 100));
        r.removeFromLeft (8);
        auto fb = faderCard.reduced (10, 0).withTrimmedTop (32).withTrimmedBottom (8);
        auto sw = fb.removeFromBottom (32);
        fb.removeFromBottom (12);
        const int fw = fb.getWidth() / 4;
        for (size_t i = 0; i < faders.size(); ++i)
            faders[i]->setBounds (fb.removeFromLeft (i + 1 < faders.size() ? fw : fb.getWidth()));
        dividerY = sw.getY() - 7;
        clip.setBounds (sw.removeFromLeft (sw.getWidth() / 2).withTrimmedLeft (4));
        split.setBounds (sw.withTrimmedLeft (4));
        if (compact)
        {
            wave.setBounds (r);
            return;
        }
        const int wh = juce::jlimit (110, 160, r.getHeight() * 44 / 100);
        wave.setBounds (r.removeFromTop (wh));
        r.removeFromTop (8);
        const int c1 = juce::jlimit (130, 190, r.getWidth() * 30 / 100), c2 = juce::jlimit (160, 220, r.getWidth() * 36 / 100);
        curve.setBounds (r.removeFromLeft (c1));
        r.removeFromLeft (8);
        result.setBounds (r.removeFromLeft (c2));
        r.removeFromLeft (8);
        harm.setBounds (r);
    }
    void paint (juce::Graphics& g) override
    {
        ModuleEditor::paint (g);
        if (faderCard.isEmpty())
            return;
        const auto card = faderCard.toFloat();
        drawAccentCard (g, card, clMag);
        drawCardTitle (g, card, "Faders");
        g.setColour (col::text3);
        g.setFont (font (11.5f));
        g.drawText ("drag, double-click resets", card.withHeight (30.0f).reduced (11.0f, 0.0f), juce::Justification::centredRight, true);
        g.setColour (col::line);
        g.fillRect (card.getX() + 12.0f, (float) dividerY, card.getWidth() - 24.0f, 1.0f);
    }
    IfWave wave;
    IfCurve curve;
    IfResult result;
    IfHarm harm;
    IfSwitch clip { ctx.apvts, "infl_clip", "Clip 0 dB", "hard limit at 0 dBFS" }, split { ctx.apvts, "infl_split", "Band split", "three bands" };
    Painter* readout = nullptr;
    std::vector<Fader*> faders;
    juce::Rectangle<int> faderCard;
    int dividerY = 0, frames = 0;
};

// ---- Limiter (mockup v15) --------------------------------------------------------------------------------
/** Level over the last 6 s: input after Drive, output, the ceiling and the gain reduction strip on top. */
class LiTime final : public juce::Component
{
public:
    explicit LiTime (Context& c) : ctx (c)
    {
        setTip (*this, "c:li.time");
        in.fill (-100.0f);
        out.fill (-100.0f);
        gr.fill (0.0f);
    }
    void push()
    {
        const auto& lim = ctx.proc.getChain().getLimiter();
        const bool on = ctx.param ("lim_on") >= 0.5f;
        in[(size_t) pos] = on ? lim.inputPeakDb() : -100.0f;
        out[(size_t) pos] = on ? lim.outputPeakDb() : -100.0f;
        gr[(size_t) pos] = on ? -lim.gainReductionDb() : 0.0f;
        pos = (pos + 1) % n;
        repaint();
    }
    float maxGr() const { return *std::max_element (gr.begin(), gr.end()); }
    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        drawBox (g, r);
        // D-064: the strip and the level area scale with the height (the graph row is lower now)
        const float x0 = 30.0f, x1 = r.getWidth() - 40.0f, grTop = 8.0f, grH = std::round (juce::jlimit (22.0f, 40.0f, r.getHeight() * 0.3f)), top = grTop + grH + 8.0f,
                    bottom = r.getHeight() - 16.0f;
        const auto Y = [&] (float db) { return top + (1.0f - juce::jlimit (-15.0f, 1.0f, db)) / 16.0f * (bottom - top); };
        const auto X = [&] (int i) { return x0 + (float) i / (n - 1) * (x1 - x0); };
        g.setColour (juce::Colour (0xff11141a));
        g.fillRect (juce::Rectangle<float> (x0, grTop, x1 - x0, grH));
        g.setFont (font (10.0f));
        float lastLabel = -100.0f;
        for (int d : { 0, -3, -6, -9, -12, -15 })
        {
            g.setColour (juce::Colour (0xff1b1f26));
            g.drawHorizontalLine ((int) Y ((float) d), x0, x1);
            if (Y ((float) d) - lastLabel < 12.0f || Y ((float) d) - (grTop + grH) < 8.0f)
                continue; // no crowded labels
            lastLabel = Y ((float) d);
            g.setColour (col::text3);
            g.drawText (d == 0 ? juce::String ("0") : minusSign() + juce::String (-d), juce::Rectangle<float> (x1 + 4.0f, Y ((float) d) - 7.0f, 30.0f, 14.0f), juce::Justification::centredLeft);
        }
        g.drawText ("0", juce::Rectangle<float> (x1 + 4.0f, grTop - 2.0f, 30.0f, 12.0f), juce::Justification::centredLeft);
        g.drawText (minusSign() + "9", juce::Rectangle<float> (x1 + 4.0f, grTop + grH - 10.0f, 30.0f, 12.0f), juce::Justification::centredLeft);
        juce::Path grFill, grLine, pIn, pOut;
        grFill.startNewSubPath (x0, grTop);
        for (int i = 0; i < n; ++i)
        {
            const int k = (pos + i) % n;
            const float yg = grTop + juce::jlimit (0.0f, 1.0f, gr[(size_t) k] / 9.0f) * grH;
            grFill.lineTo (X (i), yg);
            i == 0 ? grLine.startNewSubPath (X (i), yg) : grLine.lineTo (X (i), yg);
            // no line where there is no signal yet (history not filled, limiter off)
            if (in[(size_t) k] > -90.0f)
            {
                const bool fresh = i == 0 || in[(size_t) ((k + n - 1) % n)] <= -90.0f;
                fresh ? pIn.startNewSubPath (X (i), Y (in[(size_t) k])) : pIn.lineTo (X (i), Y (in[(size_t) k]));
                fresh ? pOut.startNewSubPath (X (i), Y (out[(size_t) k])) : pOut.lineTo (X (i), Y (out[(size_t) k]));
            }
        }
        grFill.lineTo (x1, grTop);
        grFill.closeSubPath();
        g.setColour (col::orange.withAlpha (0.35f));
        g.fillPath (grFill);
        g.setColour (col::orange);
        g.strokePath (grLine, juce::PathStrokeType (1.4f));
        g.setColour (juce::Colour (0xffffb877));
        g.drawText ("gain reduction, dB", juce::Rectangle<float> (x0 + 4.0f, grTop + grH - 14.0f, 140.0f, 12.0f), juce::Justification::centredLeft);
        g.setColour (juce::Colour (0xff8b93a1).withAlpha (0.85f));
        g.strokePath (pIn, juce::PathStrokeType (1.1f));
        g.setColour (clMag);
        g.strokePath (pOut, juce::PathStrokeType (1.8f));
        const float ceil = ctx.param ("lim_ceiling");
        const float dash[] = { 5.0f, 4.0f };
        g.setColour (clRed);
        g.drawDashedLine (juce::Line<float> (x0, Y (ceil), x1, Y (ceil)), dash, 2, 1.0f);
        g.setColour (juce::Colour (0xffff8a95));
        g.setFont (font (10.5f));
        g.drawText ("Ceiling " + fmtMinus (ceil) + " dBTP", juce::Rectangle<float> (x1 - 140.0f, Y (ceil) - 15.0f, 136.0f, 13.0f), juce::Justification::centredRight);
        g.setColour (col::text3);
        g.drawText (minusSign() + "6 s", juce::Rectangle<float> (x0, r.getBottom() - 15.0f, 40.0f, 13.0f), juce::Justification::centredLeft);
        g.drawText ("now", juce::Rectangle<float> (x1 - 40.0f, r.getBottom() - 15.0f, 40.0f, 13.0f), juce::Justification::centredRight);
        if (ctx.param ("lim_on") < 0.5f)
        {
            g.setColour (col::text3);
            g.setFont (font (12.5f));
            g.drawText ("Limiter is off", r, juce::Justification::centred);
        }
    }
    Context& ctx;
    static constexpr int n = 180; // 6 s at 30 Hz
    std::array<float, n> in {}, out {}, gr {};
    int pos = 0;
};

/** Band panel (mockup v16): reduction per band hangs down from 0 dB, attack emphasis rises above it.
    Values are smoothed for reading. Classic: one bar for the whole range. */
class LiBands final : public juce::Component
{
public:
    explicit LiBands (Context& c) : ctx (c) { setTip (*this, "c:li.bview"); }
    void refresh()
    {
        const auto* bank = ctx.proc.getChain().getLimiter().spectralBank();
        const bool on = ctx.param ("lim_on") >= 0.5f;
        bands = bank != nullptr ? bank->meterBands.load (std::memory_order_relaxed) : 0;
        for (int b = 0; b < dsp::SpectralBank::maxBands; ++b)
        {
            const float gr = bank != nullptr && on && b < bands ? -bank->bandGrDb[(size_t) b].get() : 0.0f;
            const float em = bank != nullptr && on && b < bands ? bank->bandEmphDb[(size_t) b].get() : 0.0f;
            shownGr[(size_t) b] = gr > shownGr[(size_t) b] ? gr : shownGr[(size_t) b] + 0.25f * (gr - shownGr[(size_t) b]);
            shownEm[(size_t) b] = em > shownEm[(size_t) b] ? em : shownEm[(size_t) b] + 0.25f * (em - shownEm[(size_t) b]);
        }
        const float wide = on ? -ctx.proc.getChain().getLimiter().gainReductionDb() : 0.0f;
        shownWide = wide > shownWide ? wide : shownWide + 0.25f * (wide - shownWide);
        repaint();
    }
    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        drawBox (g, r);
        const float x0 = 26.0f, x1 = r.getWidth() - 30.0f, zero = std::round (r.getHeight() * 0.38f), grBot = r.getHeight() - 30.0f, teTop = 10.0f;
        const float grMax = 9.0f, teMax = 6.0f;
        g.setFont (font (10.0f));
        for (int d : { 0, -3, -6, -9 })
        {
            const float y = zero + (-d / grMax) * (grBot - zero);
            g.setColour (d == 0 ? juce::Colour (0xff3a414d) : juce::Colour (0xff1b1f26));
            g.drawHorizontalLine (juce::roundToInt (y), x0, x1);
            if ((grBot - zero) / 3.0f < 11.0f && d != 0 && d != -9)
                continue; // D-064: only 0 and -9 when the graph is low
            g.setColour (col::text3);
            g.drawText (d == 0 ? juce::String ("0") : minusSign() + juce::String (-d), juce::Rectangle<float> (x1 + 4.0f, y - 6.0f, 24.0f, 12.0f), juce::Justification::centredLeft);
        }
        g.drawText ("+6", juce::Rectangle<float> (x1 + 4.0f, teTop, 24.0f, 12.0f), juce::Justification::centredLeft);
        const auto Ygr = [&] (float v) { return zero + std::min (v, grMax) / grMax * (grBot - zero); };
        if (bands == 0)
        {
            g.setColour (col::orange.withAlpha (0.55f));
            g.fillRect (juce::Rectangle<float> (x0 + 2.0f, zero, x1 - x0 - 4.0f, Ygr (shownWide) - zero));
            g.setColour (col::text2);
            g.setFont (font (11.0f));
            g.drawText ("Classic: one band for the whole range", juce::Rectangle<float> (x0, grBot - 30.0f, x1 - x0, 14.0f), juce::Justification::centred);
            g.setColour (col::text3);
            g.setFont (font (10.5f));
            g.drawText ("choose 8, 16 or 26 bands for band limiting", juce::Rectangle<float> (x0, grBot - 16.0f, x1 - x0, 14.0f), juce::Justification::centred);
        }
        else
        {
            const auto fc = dsp::SpectralBank::centres (bands == 8 ? 0 : (bands == 16 ? 1 : 2));
            const float bw = (x1 - x0) / (float) bands;
            for (int b = 0; b < bands; ++b)
            {
                const float x = x0 + b * bw + 1.0f, w = std::max (2.0f, bw - 2.0f);
                const float gr = shownGr[(size_t) b] + shownWide, te = std::min (teMax, shownEm[(size_t) b]);
                g.setColour (col::orange.withAlpha (fc[(size_t) b] < 120.0 ? 0.85f : 0.6f));
                g.fillRect (juce::Rectangle<float> (x, zero, w, Ygr (gr) - zero));
                const float yt = zero - te / teMax * (zero - teTop);
                g.setColour (col::ok.withAlpha (0.7f));
                g.fillRect (juce::Rectangle<float> (x, yt, w, zero - yt));
            }
            g.setColour (col::text3);
            g.setFont (font (10.0f));
            for (auto [label, f] : { std::pair { "50", 50.0 }, { "200", 200.0 }, { "1k", 1050.0 }, { "5k", 5000.0 }, { "15k", 15000.0 } })
            {
                int best = 0;
                for (int b = 0; b < bands; ++b)
                    if (std::abs (std::log (fc[(size_t) b] / f)) < std::abs (std::log (fc[(size_t) best] / f)))
                        best = b;
                const float x = x0 + (best + 0.5f) * bw;
                g.drawText (label, juce::Rectangle<float> (x - 16.0f, grBot + 4.0f, 32.0f, 12.0f), juce::Justification::centred);
            }
        }
        // legend
        const float ly = r.getHeight() - 12.0f;
        g.setColour (col::orange.withAlpha (0.7f));
        g.fillRect (juce::Rectangle<float> (x0, ly, 10.0f, 7.0f));
        g.setColour (col::text2);
        g.setFont (font (10.0f));
        g.drawText ("GR per band", juce::Rectangle<float> (x0 + 14.0f, ly - 3.0f, 80.0f, 13.0f), juce::Justification::centredLeft);
        g.setColour (col::ok.withAlpha (0.7f));
        g.fillRect (juce::Rectangle<float> (x0 + 96.0f, ly, 10.0f, 7.0f));
        g.setColour (col::text2);
        g.drawText ("attack emphasis", juce::Rectangle<float> (x0 + 110.0f, ly - 3.0f, 100.0f, 13.0f), juce::Justification::centredLeft);
    }
    Context& ctx;
    int bands = 0;
    std::array<float, dsp::SpectralBank::maxBands> shownGr {}, shownEm {};
    float shownWide = 0.0f;
};

class LimiterEditor final : public ModuleEditor
{
public:
    explicit LimiterEditor (Context& c)
        : ModuleEditor (c, cardLimiter, "spectral limiter, bands like the ear hears, each band is limited on its own"), time (c), bandView (c),
          modes (c, "lim_mode", { "Transparent", "Balanced", "Aggressive" }, { "slow, clean, quieter", "for most mixes", "fast, loud, dense" }, "c:li.mode",
                 [] (juce::Graphics& g, juce::Rectangle<float> r, int i)
                 {
                     const float att = std::array<float, 3> { 0.5f, 0.35f, 0.2f }[(size_t) i], rel = std::array<float, 3> { 0.35f, 0.2f, 0.08f }[(size_t) i];
                     juce::Path p;
                     for (int k = 0; k <= 40; ++k)
                     {
                         const float t = k / 40.0f;
                         float v = 0.0f;
                         if (t > 0.2f && t < 0.2f + att * 0.3f)
                             v = (t - 0.2f) / (att * 0.3f);
                         else if (t >= 0.2f + att * 0.3f)
                             v = std::exp (-(t - 0.2f - att * 0.3f) / rel);
                         const juce::Point<float> pt (r.getX() + 2.0f + t * (r.getWidth() - 4.0f), r.getY() + 3.0f + v * (r.getHeight() - 8.0f));
                         k == 0 ? p.startNewSubPath (pt) : p.lineTo (pt);
                     }
                     g.setColour (col::orange);
                     g.strokePath (p, juce::PathStrokeType (1.6f));
                 })
    {
        modes.footer = " ";
        auto& gr = own (std::make_unique<Painter>());
        gr.setInterceptsMouseClicks (false, false);
        gr.draw = [this] (juce::Graphics& g, juce::Rectangle<int> r)
        {
            if (ctx.proc.getChain().isLimiterIdle() && moduleOn())
            {
                g.setColour (col::text3);
                g.setFont (font (12.5f));
                g.drawText (tr ("idle: raise Drive"), r, juce::Justification::centredRight);
                return;
            }
            const auto v = fmtMinus (ctx.proc.getChain().getLimiter().gainReductionDb()) + " dB";
            const int vw = juce::roundToInt (juce::GlyphArrangement::getStringWidth (font (12.5f, true), v)) + 4;
            g.setColour (col::orange);
            g.setFont (font (12.5f, true));
            g.drawText (v, r.removeFromRight (vw), juce::Justification::centredRight);
            g.setColour (col::text3);
            g.setFont (font (12.5f));
            g.drawText ("GR", r, juce::Justification::centredRight);
        };
        readout = &gr;
        addRight (gr, 130);
        relAuto.attach (ctx.apvts, "lim_rel_auto");
        setTip (relAuto, "c:li.relauto");
        addAndMakeVisible (relAuto);
        bandsBox.attach (ctx.apvts, "lim_bands");
        setTip (bandsBox, "c:li.bands");
        addAndMakeVisible (bandsBox);
        for (auto* comp : { (juce::Component*) &time, (juce::Component*) &bandView, (juce::Component*) &modes })
            addAndMakeVisible (*comp);
        // D-056: the controls in the order of work, six numbered steps
        auto& rel = makeKnob (*this, "lim_rel", "Release", "li.rel", clMag);
        rel.textOverride = [this, &rel] { return ctx.param ("lim_rel_auto") >= 0.5f ? juce::String ("Auto") : rel.valueText(); };
        rel.onUserChange = [this] { ctx.setParam ("lim_rel_auto", 0.0f); };
        steps[0].knobs = { &makeKnob (*this, "lim_ceiling", "Ceiling", "li.ceil", clMag), &makeKnob (*this, "lim_lookahead", "Lookahead", "li.la", clMag) };
        steps[1].knobs = { &makeKnob (*this, "lim_drive", "Drive", "li.drive", clMag) };
        steps[2].knobs = { &rel, &makeKnob (*this, "lim_link", "Link", "li.link", clMag) };
        for (auto [id, label, tip] : { std::tuple { "lim_adapt_gain", "Adaptive Gain", "li.again" }, { "lim_adapt_speed", "Adaptive Speed", "li.aspeed" },
                                       { "lim_adapt_trans", "Adaptive Trans", "li.atrans" }, { "lim_soften", "Soften", "li.soft" }, { "lim_transient", "Transients", "li.trans" } })
        {
            auto& k = makeKnob (*this, id, label, tip, clMag);
            if (juce::String (id) != "lim_transient")
                k.textOverride = [this, &k] { return ctx.param ("lim_bands") < 0.5f ? juce::String ("off") : k.valueText(); };
            if (juce::String (id) == "lim_adapt_speed" || juce::String (id) == "lim_adapt_trans" || juce::String (id) == "lim_soften")
                k.valueStep = 1.0f;
            steps[3].knobs.push_back (&k);
        }
        for (auto [id, label, tip] : { std::tuple { "lim_clip", "Clip", "li.clip" }, { "lim_leveler", "Leveler", "li.lev" }, { "lim_density", "Density", "li.dens" },
                                       { "lim_out_clip", "Out Clip", "li.oclip" } })
        {
            auto& k = makeKnob (*this, id, label, tip, clMag);
            if (juce::String (id) == "lim_leveler" || juce::String (id) == "lim_density")
                k.valueStep = 1.0f;
            if (juce::String (id) == "lim_out_clip")
                k.textOverride = [this, &k] { return ctx.param ("lim_bands") < 0.5f ? juce::String ("off") : k.valueText(); };
            steps[4].knobs.push_back (&k);
        }
        steps[5].knobs = { &makeKnob (*this, "out_gain", "Last Stand", "li.last", clMag, true) };
        static const char* titles[] = { "CEILING", "DRIVE", "RELEASE", "BANDS", "LOUDNESS STAGES", "LAST STAND" };
        static const char* hints[] = { "the peak limit", "how loud", "how it recovers", "each band on its own", "optional, more density", "the final level" };
        for (int i = 0; i < numSteps; ++i)
        {
            steps[(size_t) i].title = titles[i];
            steps[(size_t) i].hint = hints[i];
        }
    }

    static constexpr int numSteps = 6, cardH = 96, graphH = 88; // D-064: 88 (was 120)
    struct Step
    {
        std::vector<Knob*> knobs;
        const char* title = "";
        const char* hint = "";
        juce::Rectangle<int> box;
    };
    std::array<Step, numSteps> steps;

    /** The step the user should do next: 1 (Ceiling at 0 dBTP), else 2 while the limiter is idle; -1 = none. */
    int nextStep() const
    {
        if (ctx.param ("lim_ceiling") > -0.05f)
            return 0;
        if (ctx.proc.getChain().isLimiterIdle())
            return 1;
        return -1;
    }

    int naturalHeight (int) const override { return compact ? headH + 16 + 3 * cardH + 2 * 8 : headH + 16 + graphH + 8 + 2 * cardH + 8; }
    void update() override
    {
        ModuleEditor::update();
        time.push();
        bandView.refresh();
        const bool classic = ctx.param ("lim_bands") < 0.5f;
        for (size_t i = 0; i < steps[3].knobs.size(); ++i)
            if (i != 4)
                steps[3].knobs[i]->setAlpha (classic ? 0.45f : 1.0f); // the band knobs (not Transients) need the bands
        steps[4].knobs[3]->setAlpha (classic ? 0.45f : 1.0f);          // Out Clip works with the bands only
        const auto& o = ctx.out();
        modes.footer = "max " + fmtMinus (-time.maxGr()) + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + "TP " + fmtLufs (o.truePeak)
                     + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + "overs " + juce::String ((juce::int64) o.truePeakOvers);
        modes.repaint();
        readout->repaint();
        if (const int n = nextStep(); n != shownNext)
        {
            shownNext = n;
            repaint();
        }
    }
    void layoutBody (juce::Rectangle<int> r) override
    {
        bandView.setVisible (! compact);
        modes.setVisible (! compact);
        time.setVisible (! compact);
        if (! compact)
        {
            auto top = r.removeFromTop (graphH);
            modes.setBounds (top.removeFromRight (206));
            top.removeFromRight (10);
            bandView.setBounds (top.removeFromRight (300));
            top.removeFromRight (10);
            time.setBounds (top);
            r.removeFromTop (8);
        }
        // rows of cards in the order of work: 1-3, then 4-6 (three rows of two when compact)
        const std::vector<std::vector<int>> rows = compact ? std::vector<std::vector<int>> { { 0, 1 }, { 2, 5 }, { 3, 4 } }
                                                           : std::vector<std::vector<int>> { { 0, 1, 2 }, { 3, 4, 5 } };
        for (const auto& row : rows)
        {
            auto rr = r.removeFromTop (cardH);
            r.removeFromTop (8);
            int need = 0;
            for (int s : row)
                need += cardWidth (s);
            const int spare = std::max (0, rr.getWidth() - need - 8 * ((int) row.size() - 1));
            for (size_t i = 0; i < row.size(); ++i)
            {
                const int s = row[i];
                const int w = i + 1 == row.size() ? rr.getWidth() : cardWidth (s) + spare * cardWidth (s) / std::max (1, need);
                placeStep (s, rr.removeFromLeft (w));
                rr.removeFromLeft (8);
            }
        }
    }
    int cardWidth (int s) const
    {
        int w = 20;
        for (auto* k : steps[(size_t) s].knobs)
            w += (int) k->getProperties().getWithDefault ("w", 56) + 6;
        if (s == 1)
            w += 96; // the gain reduction readout
        if (s == 2)
            w += 104; // Auto release
        if (s == 3)
            w += 0;
        return std::max (w, 150);
    }
    void placeStep (int s, juce::Rectangle<int> b)
    {
        auto& st = steps[(size_t) s];
        st.box = b;
        auto body = b.withTrimmedTop (30).reduced (10, 0);
        if (s == 3)
        {
            bandsBox.setBounds (b.withHeight (26).reduced (8, 3).removeFromRight (92));
        }
        if (s == 2)
            relAuto.setBounds (b.withHeight (26).reduced (8, 3).removeFromRight (98));
        const int used = layoutKnobRow (body, st.knobs, 6);
        if (s == 1)
            grBox = body.withTrimmedLeft (used + 14).withWidth (90).withHeight (60);
    }
    void paint (juce::Graphics& g) override
    {
        ModuleEditor::paint (g);
        const int next = nextStep();
        const bool idle = ctx.proc.getChain().isLimiterIdle();
        for (int s = 0; s < numSteps; ++s)
        {
            const auto& st = steps[(size_t) s];
            if (st.box.isEmpty())
                continue;
            drawSectionBox (g, st.box);
            const bool isNext = s == next;
            if (isNext)
            {
                g.setColour (clMag);
                g.drawRoundedRectangle (st.box.toFloat().reduced (0.5f), 7.0f, 2.0f);
            }
            auto head = st.box.withHeight (28).reduced (10, 0);
            const auto badge = head.removeFromLeft (20).withSizeKeepingCentre (20, 20).toFloat();
            g.setColour (isNext ? clMag : col::line2);
            g.fillEllipse (badge);
            g.setColour (isNext ? juce::Colours::white : col::text);
            g.setFont (font (12.0f, true));
            g.drawText (juce::String (s + 1), badge, juce::Justification::centred);
            head.removeFromLeft (8);
            g.setColour (col::text);
            g.setFont (semibold (12.5f));
            const int tw = juce::roundToInt (juce::GlyphArrangement::getStringWidth (semibold (12.5f), st.title)) + 8;
            g.drawText (st.title, head.removeFromLeft (tw), juce::Justification::centredLeft);
            g.setColour (isNext ? clMag : col::text3);
            g.setFont (font (11.5f));
            g.drawText (isNext ? tr ("next: ") + tr (st.hint) : tr (st.hint), head, juce::Justification::centredLeft, true);
        }
        // step 2: the gain reduction now, or the idle state
        if (! grBox.isEmpty())
        {
            const float gr = ctx.proc.getChain().getLimiter().gainReductionDb();
            g.setColour (idle ? col::text3 : col::orange);
            g.setFont (font (idle ? 12.0f : 20.0f, true));
            g.drawText (idle ? tr ("idle") : fmtMinus (gr) + " dB", grBox.removeFromTop (28), juce::Justification::centredLeft);
            g.setColour (col::text3);
            g.setFont (font (11.0f));
            g.drawFittedText (idle ? tr ("no change to the sound until Drive moves") : tr ("GR now; aim at 2-4 dB on hits"), grBox, juce::Justification::topLeft, 2);
        }
    }
    int shownNext = -2;
    juce::Rectangle<int> grBox;
    LiTime time;
    LiBands bandView;
    ModeList modes;
    Dropdown bandsBox;
    Btn relAuto { "Auto release", true };
    Painter* readout = nullptr;
};

// ---- Bus Comp (D-050): transfer curve, gain reduction meter with the target zone, level and GR history ----
namespace bc
{
inline dsp::BusComp::Settings settingsOf (Context& ctx)
{
    dsp::BusComp::Settings s;
    s.model = juce::roundToInt (ctx.param ("bus_model"));
    s.thresholdDb = ctx.param ("bus_thr");
    s.ratio = ctx.param ("bus_ratio_v");
    s.mediumKnee = ctx.param ("bus_knee") >= 0.5f;
    s.autoMakeup = ctx.param ("bus_makeup_auto") >= 0.5f;
    s.makeupDb = ctx.param ("bus_makeup");
    return s;
}
/** Output level of the static curve as the compressor applies it (Punch: ratio x 1.2). */
inline double curveOut (const dsp::BusComp::Settings& s, double inDb)
{
    const double ratio = s.model == 1 ? s.ratio * 1.2 : s.ratio;
    return inDb + dsp::compressorGainDb (inDb, s.thresholdDb, ratio, dsp::BusComp::kneeDb (s)) + dsp::BusComp::makeupDb (s);
}
constexpr float lo = -48.0f; // bottom of the level scales
} // namespace bc

/** Transfer curve: input level across, output level up; the dot is the level the compressor hears now. */
class BcCurve final : public juce::Component
{
public:
    explicit BcCurve (Context& c) : ctx (c) { setTip (*this, "c:bc.curve"); }
    void push (float levelDb)
    {
        trail[(size_t) pos] = levelDb;
        pos = (pos + 1) % (int) trail.size();
    }
    void paint (juce::Graphics& g) override
    {
        drawSectionBox (g, getLocalBounds());
        auto r = getLocalBounds().reduced (10, 6);
        auto head = r.removeFromTop (18);
        g.setColour (col::text);
        g.setFont (semibold (13.0f));
        g.drawText (tr ("Transfer curve"), head, juce::Justification::centredLeft);
        const auto s = bc::settingsOf (ctx);
        g.setColour (col::text3);
        g.setFont (font (12.0f));
        const auto dot = juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 "));
        g.drawText (juce::String (s.model == 1 ? s.ratio * 1.2f : s.ratio, 1) + ":1" + dot + (s.mediumKnee ? "medium knee" : "soft knee"), head, juce::Justification::centredRight);
        r.removeFromTop (4);
        auto plot = r.withTrimmedLeft (26).withTrimmedBottom (14).toFloat();
        const float side = std::min (plot.getWidth(), plot.getHeight());
        plot = plot.withSizeKeepingCentre (side, side).withX (plot.getX());
        if (side < 30.0f)
            return;
        const auto xOf = [&] (double db) { return plot.getX() + (float) ((db - bc::lo) / -bc::lo) * plot.getWidth(); };
        const auto yOf = [&] (double db) { return plot.getBottom() - (float) juce::jlimit (0.0, 1.0, (db - bc::lo) / -bc::lo) * plot.getHeight(); };
        g.setColour (col::sunk);
        g.fillRect (plot);
        g.setFont (font (11.5f));
        for (float db = bc::lo; db <= 0.0f; db += 12.0f)
        {
            g.setColour (col::line);
            g.drawVerticalLine ((int) xOf (db), plot.getY(), plot.getBottom());
            g.drawHorizontalLine ((int) yOf (db), plot.getX(), plot.getRight());
            g.setColour (col::text3);
            g.drawText (db == 0.0f ? juce::String ("0") : fmtMinus (db, 0), juce::Rectangle<float> (plot.getX() - 28.0f, yOf (db) - 7.0f, 24.0f, 14.0f), juce::Justification::centredRight);
            g.drawText (db == 0.0f ? juce::String ("0") : fmtMinus (db, 0), juce::Rectangle<float> (xOf (db) - 14.0f, plot.getBottom() + 1.0f, 28.0f, 13.0f), juce::Justification::centred);
        }
        // knee zone and threshold
        const double knee = dsp::BusComp::kneeDb (s);
        g.setColour (col::yellow.withAlpha (0.08f));
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (xOf (s.thresholdDb - knee * 0.5), plot.getY(), xOf (s.thresholdDb + knee * 0.5), plot.getBottom()));
        {
            juce::Path t, dashed;
            t.startNewSubPath (xOf (s.thresholdDb), plot.getY());
            t.lineTo (xOf (s.thresholdDb), plot.getBottom());
            const float dashes[] = { 4.0f, 3.0f };
            juce::PathStrokeType (1.2f).createDashedStroke (dashed, t, dashes, 2);
            g.setColour (col::yellow);
            g.fillPath (dashed);
        }
        // no change
        {
            juce::Path d, dashed;
            d.startNewSubPath (plot.getX(), plot.getBottom());
            d.lineTo (plot.getRight(), plot.getY());
            const float dashes[] = { 3.0f, 3.0f };
            juce::PathStrokeType (1.0f).createDashedStroke (dashed, d, dashes, 2);
            g.setColour (col::text3);
            g.fillPath (dashed);
        }
        // the curve; the area between it and the no-change line is the compression
        juce::Path c, area;
        for (int i = 0; i <= 96; ++i)
        {
            const double in = bc::lo + (-bc::lo) * i / 96.0;
            const juce::Point<float> pt (xOf (in), yOf (bc::curveOut (s, in)));
            i == 0 ? c.startNewSubPath (pt) : c.lineTo (pt);
        }
        area = c;
        for (int i = 96; i >= 0; --i)
        {
            const double in = bc::lo + (-bc::lo) * i / 96.0;
            area.lineTo (xOf (in), yOf (in + dsp::BusComp::makeupDb (s)));
        }
        area.closeSubPath();
        g.setColour (col::orange.withAlpha (0.16f));
        g.fillPath (area);
        g.setColour (col::orange);
        g.strokePath (c, juce::PathStrokeType (2.0f));
        // trail and live dot
        const bool on = ctx.param ("bus_on") >= 0.5f;
        if (on)
        {
            const int n = (int) trail.size();
            for (int i = 0; i < n; ++i)
            {
                const float v = trail[(size_t) ((pos + i) % n)];
                if (v <= bc::lo)
                    continue;
                const float a = 0.08f + 0.35f * i / (float) n;
                g.setColour (col::text.withAlpha (a));
                g.fillEllipse (juce::Rectangle<float> (4.0f, 4.0f).withCentre ({ xOf (v), yOf (bc::curveOut (s, v)) }));
            }
            const float now = trail[(size_t) ((pos + n - 1) % n)];
            if (now > bc::lo)
            {
                const juce::Point<float> pt (xOf (now), yOf (bc::curveOut (s, now)));
                g.setColour (col::text);
                g.fillEllipse (juce::Rectangle<float> (9.0f, 9.0f).withCentre (pt));
                g.setColour (col::orange);
                g.drawEllipse (juce::Rectangle<float> (9.0f, 9.0f).withCentre (pt), 1.5f);
            }
        }
        g.setColour (col::text3);
        g.setFont (font (11.5f));
        g.drawText ("in", juce::Rectangle<float> (plot.getRight() - 20.0f, plot.getBottom() - 16.0f, 18.0f, 14.0f), juce::Justification::centredRight);
        g.drawText ("out", juce::Rectangle<float> (plot.getX() + 3.0f, plot.getY() + 2.0f, 24.0f, 14.0f), juce::Justification::centredLeft);
        g.setColour (col::yellow);
        g.drawText ("Thr " + fmtMinus (s.thresholdDb, 0), juce::Rectangle<float> (xOf (s.thresholdDb) + 3.0f, plot.getY() + 2.0f, 60.0f, 14.0f), juce::Justification::centredLeft);
    }
    Context& ctx;
    std::array<float, 30> trail = [] { std::array<float, 30> t {}; t.fill (bc::lo); return t; }();
    int pos = 0;
};

/** Gain reduction meter with the zones of the mastering table: 0.5-4 dB useful, 1-2.5 dB typical. */
class BcMeter final : public juce::Component
{
public:
    explicit BcMeter (Context& c) : ctx (c) { setTip (*this, "c:bc.meter"); }
    void push (float grDb)
    {
        gr = std::max (0.0f, -grDb);
        const double now = juce::Time::getMillisecondCounterHiRes();
        if (gr >= hold || now - holdAt > 3000.0)
        {
            hold = gr;
            holdAt = now;
        }
    }
    void paint (juce::Graphics& g) override
    {
        drawSectionBox (g, getLocalBounds());
        auto r = getLocalBounds().reduced (8, 6);
        auto head = r.removeFromTop (18);
        g.setColour (col::text);
        g.setFont (semibold (13.0f));
        g.drawText ("GR", head, juce::Justification::centred);
        auto num = r.removeFromBottom (22);
        r.removeFromBottom (4);
        constexpr float range = 6.0f;
        auto bar = r.withSizeKeepingCentre (16, r.getHeight()).toFloat();
        const auto yOf = [&] (float db) { return bar.getY() + juce::jlimit (0.0f, 1.0f, db / range) * bar.getHeight(); };
        g.setColour (col::sunk);
        g.fillRoundedRectangle (bar, 3.0f);
        g.setColour (col::ok.withAlpha (0.18f));
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (bar.getX(), yOf (0.5f), bar.getRight(), yOf (4.0f)));
        g.setColour (col::ok.withAlpha (0.35f));
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (bar.getX(), yOf (1.0f), bar.getRight(), yOf (2.5f)));
        g.setColour (col::bad.withAlpha (0.18f));
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (bar.getX(), yOf (4.0f), bar.getRight(), bar.getBottom()));
        const bool on = ctx.param ("bus_on") >= 0.5f;
        const juce::Colour c = ! on ? col::text3 : (gr > 4.0f ? col::bad : (gr >= 0.5f ? col::ok : col::orange));
        if (on && gr > 0.02f)
        {
            g.setColour (c);
            g.fillRoundedRectangle (bar.withBottom (yOf (gr)).reduced (3.0f, 0.0f), 2.0f);
            g.setColour (col::text);
            g.fillRect (bar.getX() - 3.0f, yOf (hold) - 1.0f, bar.getWidth() + 6.0f, 2.0f);
        }
        g.setFont (font (11.5f));
        g.setColour (col::text3);
        for (float db : { 0.0f, 2.0f, 4.0f, 6.0f })
            g.drawText (db == 0.0f ? juce::String ("0") : fmtMinus (-db, 0), juce::Rectangle<float> (bar.getRight() + 3.0f, yOf (db) - 7.0f, 22.0f, 14.0f), juce::Justification::centredLeft);
        g.setColour (c);
        g.setFont (font (14.0f, true));
        g.drawText (on ? fmtMinus (-gr, 1) : juce::String ("off"), num, juce::Justification::centred);
    }
    Context& ctx;
    float gr = 0.0f, hold = 0.0f;
    double holdAt = 0.0;
};

/** The last 10 s: the level the compressor hears against the threshold, and the gain reduction. */
class BcHistory final : public juce::Component
{
public:
    explicit BcHistory (Context& c) : ctx (c)
    {
        level.fill (bc::lo);
        setTip (*this, "c:bc.history");
    }
    void push (float levelDb, float grDb)
    {
        level[(size_t) pos] = std::max (bc::lo, levelDb);
        gr[(size_t) pos] = std::max (0.0f, -grDb);
        pos = (pos + 1) % (int) level.size();
    }
    void paint (juce::Graphics& g) override
    {
        drawSectionBox (g, getLocalBounds());
        auto r = getLocalBounds().reduced (10, 6);
        auto head = r.removeFromTop (18);
        g.setColour (col::text);
        g.setFont (semibold (13.0f));
        g.drawText (tr ("Level and gain reduction, last 10 s"), head, juce::Justification::centredLeft);
        g.setFont (font (12.0f));
        const auto legend = [&] (juce::Colour c, const juce::String& t, int w)
        {
            auto a = head.removeFromRight (w);
            g.setColour (c);
            g.fillRect (a.removeFromLeft (10).withSizeKeepingCentre (10, 3));
            g.setColour (col::text3);
            g.drawText (t, a.withTrimmedLeft (4), juce::Justification::centredLeft);
        };
        legend (col::orange, "GR", 40);
        legend (col::yellow, "Threshold", 82);
        legend (col::blue, "Level", 56);
        r.removeFromTop (4);
        auto plot = r.withTrimmedRight (30).withTrimmedLeft (26).toFloat();
        if (plot.getHeight() < 24.0f)
            return;
        g.setColour (col::sunk);
        g.fillRect (plot);
        const auto yLevel = [&] (float db) { return plot.getBottom() - juce::jlimit (0.0f, 1.0f, (db - bc::lo) / -bc::lo) * plot.getHeight(); };
        constexpr float grRange = 6.0f;
        const float grH = plot.getHeight() * 0.5f;
        const auto yGr = [&] (float db) { return plot.getY() + juce::jlimit (0.0f, 1.0f, db / grRange) * grH; };
        // typical zone of the gain reduction
        g.setColour (col::ok.withAlpha (0.12f));
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (plot.getX(), yGr (1.0f), plot.getRight(), yGr (2.5f)));
        g.setFont (font (11.5f));
        for (float db = bc::lo; db <= 0.0f; db += 12.0f)
        {
            g.setColour (col::line);
            g.drawHorizontalLine ((int) yLevel (db), plot.getX(), plot.getRight());
            g.setColour (col::text3);
            g.drawText (db == 0.0f ? juce::String ("0") : fmtMinus (db, 0), juce::Rectangle<float> (plot.getX() - 28.0f, yLevel (db) - 7.0f, 24.0f, 14.0f), juce::Justification::centredRight);
        }
        for (float db : { 0.0f, 2.0f, 4.0f, 6.0f })
        {
            g.setColour (col::orange.withAlpha (0.8f));
            g.drawText (db == 0.0f ? juce::String ("0") : fmtMinus (-db, 0), juce::Rectangle<float> (plot.getRight() + 3.0f, yGr (db) - 7.0f, 26.0f, 14.0f), juce::Justification::centredLeft);
        }
        const int n = (int) level.size();
        const auto xOf = [&] (int i) { return plot.getX() + plot.getWidth() * i / (n - 1.0f); };
        // threshold
        const float thr = ctx.param ("bus_thr");
        {
            juce::Path t, dashed;
            t.startNewSubPath (plot.getX(), yLevel (thr));
            t.lineTo (plot.getRight(), yLevel (thr));
            const float dashes[] = { 5.0f, 4.0f };
            juce::PathStrokeType (1.2f).createDashedStroke (dashed, t, dashes, 2);
            g.setColour (col::yellow);
            g.fillPath (dashed);
        }
        // level
        juce::Path lv;
        for (int i = 0; i < n; ++i)
        {
            const juce::Point<float> pt (xOf (i), yLevel (level[(size_t) ((pos + i) % n)]));
            i == 0 ? lv.startNewSubPath (pt) : lv.lineTo (pt);
        }
        g.setColour (col::blue);
        g.strokePath (lv, juce::PathStrokeType (1.4f));
        // gain reduction from the top
        juce::Path a, edge;
        a.startNewSubPath (plot.getX(), plot.getY());
        for (int i = 0; i < n; ++i)
        {
            const juce::Point<float> pt (xOf (i), yGr (gr[(size_t) ((pos + i) % n)]));
            a.lineTo (pt);
            i == 0 ? edge.startNewSubPath (pt) : edge.lineTo (pt);
        }
        a.lineTo (plot.getRight(), plot.getY());
        a.closeSubPath();
        g.setColour (col::orange.withAlpha (0.35f));
        g.fillPath (a);
        g.setColour (col::orange);
        g.strokePath (edge, juce::PathStrokeType (1.3f));
        g.setColour (col::ok.withAlpha (0.8f));
        g.setFont (font (11.5f));
        g.drawText (tr ("typical GR 1-2.5 dB"), juce::Rectangle<float> (plot.getX() + 4.0f, yGr (1.0f), 140.0f, yGr (2.5f) - yGr (1.0f)), juce::Justification::centredLeft);
    }
    Context& ctx;
    std::array<float, 300> level {}, gr {};
    int pos = 0;
};

class BusCompEditor final : public ModuleEditor
{
public:
    explicit BusCompEditor (Context& c) : ModuleEditor (c, cardBusComp, "glue compressor for the whole mix"), curve (c), meter (c), hist (c)
    {
        for (auto [id, label, tip] : { std::tuple { "bus_thr", "Thresh", "bc.thr" }, { "bus_ratio_v", "Ratio", "bc.ratio" }, { "bus_att", "Attack", "bc.attack" },
                                       { "bus_rel", "Release", "bc.release" }, { "bus_makeup", "Makeup", "bc.makeup" }, { "bus_sc_hpf", "SC HPF", "bc.schpf" },
                                       { "bus_mix", "Mix", "bc.mix" }, { "bus_detect", "Peak/RMS", "bc.detect" }, { "bus_link", "Link", "bc.link" } })
            row.push_back (&makeKnob (*this, id, label, tip, col::orange));
        auto& chain = ctx.proc.getChain();
        row[0]->meterLevel = [this, &chain]
        {
            if (ctx.param ("bus_on") < 0.5f)
                return noSignal();
            const float v = chain.getBusComp().detectorLevelDb();
            return v <= -99.0f ? noSignal() : v;
        };
        auto* rel = row[3];
        rel->textOverride = [this, rel] { return ctx.param ("bus_rel_auto") >= 0.5f ? juce::String ("Auto") : rel->valueText(); };
        rel->onUserChange = [this] { ctx.setParam ("bus_rel_auto", 0.0f); };
        auto* mk = row[4];
        mk->textOverride = [this, mk]
        {
            if (ctx.param ("bus_makeup_auto") < 0.5f)
                return mk->valueText();
            return "Auto " + fmtSigned (dsp::BusComp::makeupDb (bc::settingsOf (ctx)), 1);
        };
        mk->onUserChange = [this] { ctx.setParam ("bus_makeup_auto", 0.0f); };
        for (auto [b, id, text, tip, w] : { std::tuple { &makeupAuto, "bus_makeup_auto", "Auto makeup", "c:bc.makeupauto", 98 },
                                            { &relAuto, "bus_rel_auto", "Auto release", "c:bc.relauto", 98 } })
        {
            juce::ignoreUnused (text);
            b->attach (ctx.apvts, id);
            setTip (*b, tip);
            addRight (*b, w);
        }
        knee.setClickingTogglesState (false);
        knee.onClick = [this] { ctx.setParam ("bus_knee", ctx.param ("bus_knee") >= 0.5f ? 0.0f : 1.0f); };
        setTip (knee, "c:bc.knee");
        addRight (knee, 84);
        model.attach (ctx.apvts, "bus_model");
        setTip (model, "c:bc.model");
        addRight (model, 110);
        for (auto* comp : { (juce::Component*) &curve, (juce::Component*) &meter, (juce::Component*) &hist })
            addAndMakeVisible (*comp);
    }

    int naturalHeight (int) const override { return compact ? headH + 16 + knobH + 8 + 110 + 8 : headH + 16 + knobH + 8 + 190 + 8; }

    void update() override
    {
        ModuleEditor::update();
        knee.setButtonText (ctx.param ("bus_knee") >= 0.5f ? "Medium knee" : "Soft knee");
        knee.setToggleState (ctx.param ("bus_knee") < 0.5f, juce::dontSendNotification);
        const auto& bus = ctx.proc.getChain().getBusComp();
        const bool on = ctx.param ("bus_on") >= 0.5f;
        const float lv = on ? bus.detectorLevelDb() : bc::lo;
        const float gr = on ? bus.gainReductionDb() : 0.0f;
        curve.push (lv);
        meter.push (gr);
        hist.push (lv, gr);
        curve.repaint();
        meter.repaint();
        hist.repaint();
    }

    void layoutBody (juce::Rectangle<int> body) override
    {
        layoutKnobRow (body.removeFromTop (knobH), row);
        body.removeFromTop (8);
        auto g = body.removeFromTop (compact ? 110 : 190);
        curve.setVisible (! compact);
        if (! compact)
        {
            curve.setBounds (g.removeFromLeft (std::min (260, g.getWidth() / 3)));
            g.removeFromLeft (8);
        }
        meter.setBounds (g.removeFromLeft (70));
        g.removeFromLeft (8);
        hist.setBounds (g);
    }

    std::vector<Knob*> row;
    Btn makeupAuto { "Auto makeup", true }, relAuto { "Auto release", true }, knee { "Soft knee", true };
    Segmented model { juce::StringArray { "VCA", "Punch" } };
    BcCurve curve;
    BcMeter meter;
    BcHistory hist;
};

// ---- Stereo (mockup v12) ---------------------------------------------------------------------------------
/** Width per band: the module's setting (left axis, 0-200 %) against the measured width of your mix and
    of the reference (right axis, analysis width 0-100 %, D-033). Drag a band for its width, the yellow
    handle for the split frequency. */
// ---- Stereo (mockup v27, D-060) ----------------------------------------------------------------------
const juce::Colour stMidColour { 0xff4fd1e8 }, stHighColour { 0xffa98bff };

juce::String utf8 (const char* s) { return juce::String (juce::CharPointer_UTF8 (s)); }

/** Diagonal hatching inside a rectangle. */
void hatch (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c, float step, float thickness, bool rising)
{
    if (r.isEmpty())
        return;
    juce::Graphics::ScopedSaveState s (g);
    g.reduceClipRegion (r.toNearestInt());
    g.setColour (c);
    const float h = r.getHeight();
    for (float x = r.getX() - h; x < r.getRight() + h; x += step)
        g.drawLine (x, rising ? r.getBottom() : r.getY(), x + h, rising ? r.getY() : r.getBottom(), thickness);
}

/** State of the guard for the header pill and the status text. */
struct StGuardState
{
    bool on = false, acting = false;
    float set[3] {}, eff[3] {};
};

StGuardState stGuardState (const Context& ctx)
{
    StGuardState s;
    s.on = ctx.param ("st_guard_on") >= 0.5f;
    const bool running = s.on && ctx.param ("st_on") >= 0.5f;
    const auto& st = ctx.proc.getChain().getStereo();
    for (int b = 1; b < 3; ++b)
    {
        s.set[b] = ctx.param (b == 1 ? "st_mid_width" : "st_high_width");
        const float f = running ? juce::jlimit (0.0f, 1.0f, st.guardFactor (b)) : 1.0f;
        s.eff[b] = (float) juce::roundToInt (s.set[b] * f);
        s.acting = s.acting || s.eff[b] < s.set[b] - 0.5f;
    }
    return s;
}

/** Width per band: the locked low band, the mid and high bands with the guard action, the split,
    the correlation of each band under it and the Side solo buttons. */
class StGraph final : public juce::Component
{
public:
    explicit StGraph (Context& c) : ctx (c)
    {
        setTip (*this, "c:st.graph");
        soloMid.attach (ctx.apvts, "st_solo_mid");
        soloHigh.attach (ctx.apvts, "st_solo_high");
        soloMid.onColour = soloHigh.onColour = col::ok; // D-064: every Solo is green
        for (auto* b : { &soloMid, &soloHigh })
        {
            b->accent = true;
            setTip (*b, "c:st.solo");
            addAndMakeVisible (*b);
        }
    }

    float x0() const { return 34.0f; }
    float x1() const { return (float) getWidth() - 8.0f; }
    float top() const { return getHeight() < 200 ? 34.0f : 44.0f; }
    float base() const { return (float) getHeight() - 56.0f; }
    float xOf (double f) const { return x0() + (float) (std::log (f / 20.0) / std::log (1000.0)) * (x1() - x0()); }
    double fOf (float x) const { return 20.0 * std::pow (1000.0, juce::jlimit (0.0, 1.0, (double) (x - x0()) / (x1() - x0()))); }
    float yOf (float w) const { return base() - (base() - top()) * juce::jlimit (0.0f, 200.0f, w) / 200.0f; }
    float yMeasured (double w) const { return base() - (base() - top()) * (float) juce::jlimit (0.0, 100.0, w) / 100.0f; }
    float lowSplit() const { return ctx.param ("lem_on") >= 0.5f && ctx.param ("lem_mono_on") >= 0.5f ? ctx.param ("lem_mono_freq") : 120.0f; }
    float split() const { return ctx.param ("st_split_freq"); }

    void update()
    {
        layoutButtons();
        repaint();
    }
    void resized() override { layoutButtons(); }

    void layoutButtons()
    {
        const float xl = xOf (lowSplit()), xs = xOf (split()), xe = x1();
        const auto place = [this] (Btn& b, float a, float c)
        {
            const bool fits = ! compact && c - a > 84.0f; // mockup v27: no Solo Side in the compact window
            b.setVisible (fits);
            if (fits)
                b.setBounds (juce::Rectangle<int> (juce::roundToInt ((a + c) / 2.0f) - 38, juce::roundToInt (base()) - 26, 76, 20));
        };
        place (soloMid, xl, xs);
        place (soloHigh, xs, xe);
    }

    void paint (juce::Graphics& g) override
    {
        const float t = top(), b = base(), xa = x0(), xe = x1();
        const auto plot = juce::Rectangle<float> (xa, t, xe - xa, b - t);
        g.setColour (col::sunk);
        g.fillRoundedRectangle (plot, 4.0f);

        // grid
        g.setFont (font (11.0f));
        for (float p : { 0.0f, 50.0f, 100.0f, 150.0f, 200.0f })
        {
            const float y = yOf (p);
            if (p == 100.0f)
            {
                const float dash[] = { 4.0f, 3.0f };
                g.setColour (juce::Colour (0xff3a404c));
                g.drawDashedLine (juce::Line<float> (xa, y, xe, y), dash, 2, 1.0f);
            }
            else
            {
                g.setColour (juce::Colour (0xff1e222a));
                g.drawHorizontalLine (juce::roundToInt (y), xa, xe);
            }
            g.setColour (col::text3);
            g.drawText (juce::String (juce::roundToInt (p)), juce::Rectangle<float> (0.0f, y - 7.0f, xa - 5.0f, 14.0f), juce::Justification::centredRight);
        }
        for (double f : { 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0 })
        {
            const float x = xOf (f);
            g.setColour (juce::Colour (0xff1a1e25));
            g.drawVerticalLine (juce::roundToInt (x), t, b);
            g.setColour (col::text3);
            g.drawText (f >= 1000.0 ? juce::String ((int) (f / 1000.0)) + "k" : juce::String ((int) f), juce::Rectangle<float> (x - 20.0f, b + 2.0f, 40.0f, 14.0f), juce::Justification::centred);
        }
        g.setColour (col::text3);
        g.drawText (tr ("width, %"), juce::Rectangle<float> (xa, 4.0f, 120.0f, 14.0f), juce::Justification::centredLeft);

        // low band: locked
        const float xl = xOf (lowSplit()), xs = xOf (split());
        const auto lowR = juce::Rectangle<float> (xa, t, xl - xa, b - t);
        hatch (g, lowR, juce::Colour (0xff252a33), 7.0f, 2.5f, true);
        g.setColour (juce::Colour (0xff6f7786).withAlpha (0.18f));
        g.fillRect (lowR.withTop (yOf (100.0f)));
        if (lowR.getWidth() > 50.0f)
        {
            const float cx = lowR.getCentreX(), ly = t + 10.0f;
            g.setColour (col::text3);
            g.fillRoundedRectangle (cx - 5.0f, ly + 6.0f, 10.0f, 8.0f, 1.5f);
            juce::Path arc;
            arc.startNewSubPath (cx - 3.0f, ly + 6.0f);
            arc.lineTo (cx - 3.0f, ly + 4.0f);
            arc.addCentredArc (cx, ly + 4.0f, 3.0f, 3.0f, 0.0f, -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi);
            arc.lineTo (cx + 3.0f, ly + 6.0f);
            g.strokePath (arc, juce::PathStrokeType (1.6f));
            g.setColour (col::text2);
            g.setFont (font (11.5f));
            g.drawText ("Low", juce::Rectangle<float> (lowR.getX(), ly + 18.0f, lowR.getWidth(), 14.0f), juce::Justification::centred);
            g.setColour (col::text3);
            g.setFont (font (11.0f));
            g.drawText (tr ("untouched"), juce::Rectangle<float> (lowR.getX(), ly + 32.0f, lowR.getWidth(), 14.0f), juce::Justification::centred, true);
        }

        // mid and high bands
        const auto gs = stGuardState (ctx);
        const bool sig = ctx.snap.out.hasSignal;
        const auto& bands = ctx.snap.out.bandsShort;
        const std::pair<double, double> mix { 0.5 * (bands[1].widthPercent + bands[2].widthPercent), bands[3].widthPercent };
        const std::pair<double, double> corr { 0.5 * (bands[1].correlation + bands[2].correlation), bands[3].correlation };
        const auto target = ctx.refs.target();
        const std::pair<double, double> ref { 0.5 * (target.width[1] + target.width[2]), target.width[3] };
        const float thr = ctx.param ("st_guard_thr");
        static const char* names[] = { "Mid", "High" };
        for (int z = 0; z < 2; ++z)
        {
            const float a = z == 0 ? xl : xs, c = z == 0 ? xs : xe;
            const auto colour = z == 0 ? stMidColour : stHighColour;
            const float set = gs.set[z + 1], eff = gs.eff[z + 1];
            const float ys = yOf (set), ye = yOf (eff);
            g.setColour (colour.withAlpha (0.16f));
            g.fillRect (juce::Rectangle<float> (a + 1.0f, ye, c - a - 2.0f, b - ye));
            if (set > eff + 0.5f)
            {
                const auto gr = juce::Rectangle<float> (a + 1.0f, ys, c - a - 2.0f, ye - ys);
                g.setColour (col::orange.withAlpha (0.10f));
                g.fillRect (gr);
                hatch (g, gr, col::orange.withAlpha (0.75f), 6.0f, 1.6f, true);
                const float dash[] = { 5.0f, 3.0f };
                g.setColour (colour);
                g.drawDashedLine (juce::Line<float> (a + 1.0f, ys, c - 1.0f, ys), dash, 2, 1.5f);
            }
            g.setColour (colour);
            g.drawLine (a + 1.0f, ye, c - 1.0f, ye, 2.5f);
            if (sig)
            {
                g.setColour (col::text.withAlpha (0.75f));
                g.drawLine (a + 6.0f, yMeasured (z == 0 ? mix.first : mix.second), c - 6.0f, yMeasured (z == 0 ? mix.first : mix.second), 1.4f);
            }
            if (target.count > 0)
            {
                const float dash[] = { 3.0f, 3.0f };
                const float yr = yMeasured (z == 0 ? ref.first : ref.second);
                g.setColour (col::text.withAlpha (0.6f));
                g.drawDashedLine (juce::Line<float> (a + 6.0f, yr, c - 6.0f, yr), dash, 2, 1.2f);
            }
            // handle and tag
            const float cx = (a + c) / 2.0f;
            g.setColour (colour);
            g.fillEllipse (cx - 6.5f, ys - 6.5f, 13.0f, 13.0f);
            g.setColour (col::sunk);
            g.drawEllipse (cx - 6.5f, ys - 6.5f, 13.0f, 13.0f, 2.0f);
            const auto label = juce::String (names[z]) + " " + juce::String (juce::roundToInt (set)) + " %";
            const float lw = juce::GlyphArrangement::getStringWidth (font (11.5f, true), label) + 16.0f;
            float ty = ys - 30.0f;
            if (ty < 20.0f)
                ty = ys + 10.0f;
            const float tx = juce::jlimit (a + 2.0f, std::max (a + 2.0f, c - lw - 2.0f), cx - lw / 2.0f);
            const juce::Rectangle<float> tag (tx, ty, lw, 19.0f);
            g.setColour (col::sunk);
            g.fillRoundedRectangle (tag, 4.0f);
            g.setColour (colour);
            g.drawRoundedRectangle (tag, 4.0f, 1.0f);
            g.setColour (col::text);
            g.setFont (font (11.5f, true));
            g.drawText (label, tag, juce::Justification::centred, true);
            if (set > eff + 0.5f && ye - ys > 14.0f)
            {
                const auto gl = juce::String ("Guard ") + utf8 ("\xe2\x86\x92 ") + juce::String (juce::roundToInt (eff)) + " %";
                const float gw = std::min (c - a - 6.0f, juce::GlyphArrangement::getStringWidth (font (11.0f, true), gl) + 18.0f);
                const juce::Rectangle<float> pill (cx - gw / 2.0f, (ys + ye) / 2.0f - 9.0f, gw, 18.0f);
                g.setColour (col::orange);
                g.fillRoundedRectangle (pill, 9.0f);
                g.setColour (juce::Colour (0xff15171b));
                g.setFont (font (11.0f, true));
                g.drawText (gl, pill, juce::Justification::centred, true);
            }

            // correlation of the band
            const auto bar = juce::Rectangle<float> (a + 8.0f, b + 22.0f, c - a - 16.0f, 12.0f);
            if (bar.getWidth() > 20.0f)
            {
                const double cv = z == 0 ? corr.first : corr.second;
                const auto xc = [&bar] (double v) { return bar.getX() + bar.getWidth() * (float) (juce::jlimit (-1.0, 1.0, v) + 1.0) / 2.0f; };
                g.setColour (col::sunk);
                g.fillRoundedRectangle (bar, 3.0f);
                g.setColour (col::bad.withAlpha (0.18f));
                g.fillRoundedRectangle (bar.withWidth (bar.getWidth() / 2.0f), 3.0f);
                g.setColour (col::line);
                g.drawRoundedRectangle (bar, 3.0f, 1.0f);
                const bool guardEdge = gs.on && eff < set - 0.5f;
                const auto cc = ! sig ? col::text3 : (guardEdge ? col::orange : (cv < 0.0 ? col::bad : col::ok));
                if (sig)
                {
                    g.setColour (cc);
                    const float p0 = xc (0.0), p1 = xc (cv);
                    g.fillRoundedRectangle (juce::Rectangle<float> (std::min (p0, p1), bar.getY() + 2.0f, std::abs (p1 - p0), bar.getHeight() - 4.0f), 2.0f);
                }
                g.setColour (juce::Colour (0xff3a404c));
                g.drawVerticalLine (juce::roundToInt (xc (0.0)), bar.getY(), bar.getBottom());
                if (gs.on)
                {
                    g.setColour (juce::Colours::white);
                    g.fillRect (xc (thr) - 1.0f, bar.getY() - 3.0f, 2.0f, bar.getHeight() + 6.0f);
                }
                g.setFont (font (11.0f));
                g.setColour (col::text3);
                g.drawText (tr ("corr.") + " " + names[z], juce::Rectangle<float> (bar.getX(), bar.getBottom() + 2.0f, bar.getWidth(), 14.0f), juce::Justification::centredLeft, true);
                g.setColour (cc);
                g.setFont (font (11.5f, true));
                g.drawText (sig ? fmtSigned (cv, 2) : utf8 ("\xe2\x80\x93"), juce::Rectangle<float> (bar.getX(), bar.getBottom() + 2.0f, bar.getWidth(), 14.0f), juce::Justification::centredRight);
                corrAreas[(size_t) z] = bar.withBottom (bar.getBottom() + 16.0f);
            }
        }

        // split handle and the low split
        {
            const float dash[] = { 3.0f, 3.0f };
            g.setColour (col::text3);
            g.drawDashedLine (juce::Line<float> (xl, t, xl, b), dash, 2, 1.2f);
        }
        g.setColour (col::yellow);
        g.fillRect (xs - 1.0f, t, 2.0f, b - t);
        const auto st = hzText (split());
        const float sw = juce::GlyphArrangement::getStringWidth (font (11.0f, true), st) + 14.0f;
        const juce::Rectangle<float> sp (xs - sw / 2.0f, b - 20.0f, sw, 17.0f);
        g.fillRoundedRectangle (sp, 4.0f);
        g.setColour (juce::Colour (0xff15171b));
        g.setFont (font (11.0f, true));
        g.drawText (st, sp, juce::Justification::centred);

        // legend
        const float lgW = 262.0f;
        const auto lg = juce::Rectangle<float> (xe - lgW, 2.0f, lgW, 16.0f);
        g.setColour (col::sunk);
        g.fillRoundedRectangle (lg, 3.0f);
        g.setFont (font (11.0f));
        float lx = lg.getX() + 8.0f;
        const auto item = [&] (int kind, const juce::String& text)
        {
            const float cy = lg.getCentreY();
            if (kind == 0)
            {
                g.setColour (stMidColour);
                g.drawLine (lx, cy, lx + 14.0f, cy, 2.5f);
            }
            else if (kind == 1)
            {
                g.setColour (col::text);
                g.drawLine (lx, cy, lx + 14.0f, cy, 1.4f);
            }
            else if (kind == 2)
            {
                const float dash[] = { 3.0f, 3.0f };
                g.setColour (col::text);
                g.drawDashedLine (juce::Line<float> (lx, cy, lx + 14.0f, cy), dash, 2, 1.2f);
            }
            else
                hatch (g, juce::Rectangle<float> (lx + 2.0f, cy - 5.0f, 10.0f, 10.0f), col::orange.withAlpha (0.8f), 4.0f, 1.4f, true);
            g.setColour (col::text2);
            const float w = juce::GlyphArrangement::getStringWidth (font (11.0f), text);
            g.drawText (text, juce::Rectangle<float> (lx + 18.0f, lg.getY(), w + 2.0f, lg.getHeight()), juce::Justification::centredLeft);
            lx += 18.0f + w + 10.0f;
        };
        item (0, tr ("module"));
        item (1, tr ("your mix"));
        item (2, tr ("reference"));
        item (3, "Guard");
    }

    int hit (juce::Point<float> p, bool& isSplit) const
    {
        isSplit = std::abs (p.x - xOf (split())) < 6.0f && p.y < base();
        if (isSplit)
            return 1;
        if (p.y > base() || p.x < x0())
            return 0;
        if (p.x > xOf (lowSplit()) && p.x < xOf (split()))
            return 1;
        if (p.x > xOf (split()))
            return 2;
        return 0;
    }
    juce::String idFor (int z, bool isSplit) const { return isSplit ? juce::String ("st_split_freq") : juce::String (z == 1 ? "st_mid_width" : "st_high_width"); }
    void mouseMove (const juce::MouseEvent& e) override
    {
        bool isSplit = false;
        const int z = hit (e.position, isSplit);
        setMouseCursor (z == 0 ? juce::MouseCursor::NormalCursor : (isSplit ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::UpDownResizeCursor));
        const bool onCorr = corrAreas[0].contains (e.position) || corrAreas[1].contains (e.position);
        setTip (*this, onCorr ? "c:st.corrband" : "c:st.graph");
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        zone = hit (e.position, splitDrag);
        if (zone > 0)
        {
            ctx.apvts.getParameter (idFor (zone, splitDrag))->beginChangeGesture();
            mouseDrag (e);
        }
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (zone <= 0)
            return;
        auto* p = ctx.apvts.getParameter (idFor (zone, splitDrag));
        const float v = splitDrag ? (float) juce::jlimit (1000.0, 10000.0, fOf (e.position.x))
                                  : juce::jlimit (0.0f, 200.0f, std::round ((base() - e.position.y) / (base() - top()) * 200.0f));
        p->setValueNotifyingHost (p->convertTo0to1 (v));
        update();
    }
    void mouseUp (const juce::MouseEvent&) override
    {
        if (zone > 0)
            ctx.apvts.getParameter (idFor (zone, splitDrag))->endChangeGesture();
        zone = 0;
    }
    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        bool isSplit = false;
        const int z = hit (e.position, isSplit);
        if (z > 0 && ! isSplit)
            ctx.setParam (idFor (z, false), 100.0f); // double-click: back to 100 % (no change)
    }

    Context& ctx;
    Btn soloMid { "Solo Side", true }, soloHigh { "Solo Side", true };
    std::array<juce::Rectangle<float>, 2> corrAreas;
    bool compact = false;
    int zone = 0;
    bool splitDrag = false;
};

/** Vectorscope, correlation of the whole band with the guard threshold, measured L/R balance. */
class StSide final : public juce::Component
{
public:
    explicit StSide (Context& c) : ctx (c) {}
    void paint (juce::Graphics& g) override
    {
        const float w = (float) getWidth();
        const float sz = std::min (128.0f, w);
        scope = juce::Rectangle<float> (0.0f, 0.0f, sz, sz);
        g.setColour (col::sunk);
        g.fillRoundedRectangle (scope, 6.0f);
        drawVectorscope (g, scope.reduced (4.0f), ctx.snap.out.scope);
        g.setColour (col::line);
        g.drawRoundedRectangle (scope.reduced (0.5f), 6.0f, 1.0f);

        // correlation of the whole band
        float y = sz + 10.0f;
        corr = juce::Rectangle<float> (0.0f, y, w, 46.0f);
        const double now = ctx.snap.out.broadShort.correlation;
        const bool sig = ctx.snap.out.hasSignal;
        g.setFont (font (11.5f));
        g.setColour (col::text3);
        g.drawText (tr ("Correlation, whole band"), juce::Rectangle<float> (0.0f, y, w, 14.0f), juce::Justification::centredLeft, true);
        g.setColour (col::text);
        g.setFont (font (12.5f, true));
        g.drawText (sig ? fmtSigned (now, 2) : utf8 ("\xe2\x80\x93"), juce::Rectangle<float> (0.0f, y, w, 14.0f), juce::Justification::centredRight);
        const auto bar = juce::Rectangle<float> (0.0f, y + 17.0f, w, 12.0f);
        drawCorrelation (g, bar, sig ? now : 1.0);
        const bool guardOn = ctx.param ("st_guard_on") >= 0.5f;
        const float thr = ctx.param ("st_guard_thr");
        g.setFont (font (11.0f));
        g.setColour (col::text3);
        g.drawText (minusSign() + "1", juce::Rectangle<float> (0.0f, y + 31.0f, 30.0f, 14.0f), juce::Justification::centredLeft);
        g.drawText ("+1", juce::Rectangle<float> (w - 30.0f, y + 31.0f, 30.0f, 14.0f), juce::Justification::centredRight);
        if (guardOn)
        {
            const float gx = bar.getX() + (thr + 1.0f) / 2.0f * bar.getWidth();
            juce::Path tri;
            tri.addTriangle (gx - 4.0f, bar.getBottom() + 9.0f, gx + 4.0f, bar.getBottom() + 9.0f, gx, bar.getBottom() + 3.0f);
            g.setColour (col::orange);
            g.fillPath (tri);
            g.drawText (utf8 ("\xe2\x96\xb2 ") + tr ("Guard threshold") + " " + fmtSigned (thr, 2), juce::Rectangle<float> (24.0f, y + 31.0f, w - 48.0f, 14.0f), juce::Justification::centred, true);
        }

        // measured L/R balance of the output (positive = right louder)
        y += 54.0f;
        lr = juce::Rectangle<float> (0.0f, y, w, 30.0f);
        const double bal = ctx.snap.out.balanceDb;
        juce::String txt = utf8 ("\xe2\x80\x93");
        if (sig)
            txt = std::abs (bal) < 0.05 ? tr ("center") : (bal < 0.0 ? "L " : "R ") + juce::String (std::abs (bal), 1) + " dB";
        g.setColour (col::text3);
        g.setFont (font (11.5f));
        g.drawText (tr ("L/R balance"), juce::Rectangle<float> (0.0f, y, w, 14.0f), juce::Justification::centredLeft);
        g.setColour (col::text);
        g.setFont (font (12.0f, true));
        g.drawText (txt, juce::Rectangle<float> (0.0f, y, w, 14.0f), juce::Justification::centredRight);
        const auto track = juce::Rectangle<float> (0.0f, y + 18.0f, w, 8.0f);
        g.setColour (col::sunk);
        g.fillRoundedRectangle (track, 3.0f);
        g.setColour (col::line);
        g.drawRoundedRectangle (track, 3.0f, 1.0f);
        g.setColour (juce::Colour (0xff3a404c));
        g.drawVerticalLine (juce::roundToInt (track.getCentreX()), track.getY() - 2.0f, track.getBottom() + 2.0f);
        if (sig)
        {
            const float px = track.getCentreX() + (float) juce::jlimit (-3.0, 3.0, bal) / 3.0f * (track.getWidth() / 2.0f - 5.0f);
            g.setColour (col::blue);
            g.fillEllipse (px - 4.5f, track.getCentreY() - 4.5f, 9.0f, 9.0f);
        }
    }
    void mouseMove (const juce::MouseEvent& e) override
    {
        setTip (*this, scope.contains (e.position) ? "c:st.scope" : (corr.contains (e.position) ? "c:st.corr" : (lr.contains (e.position) ? "c:st.lrmeter" : juce::String())));
    }
    Context& ctx;
    juce::Rectangle<float> scope, corr, lr;
};

/** The Guard switch in the header: a lamp (grey off, green waiting, orange acting) and its state. */
class StGuardPill final : public juce::Component
{
public:
    explicit StGuardPill (Context& c) : ctx (c) { setMouseCursor (juce::MouseCursor::PointingHandCursor); }
    void paint (juce::Graphics& g) override
    {
        const auto s = stGuardState (ctx);
        const auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (s.on ? col::selBlue : col::panel2);
        g.fillRoundedRectangle (r, 6.0f);
        g.setColour (s.on ? juce::Colour (0xff3c6aa3) : col::line2);
        g.drawRoundedRectangle (r, 6.0f, 1.0f);
        const auto lamp = juce::Rectangle<float> (10.0f, r.getCentreY() - 4.0f, 8.0f, 8.0f);
        const auto lampColour = ! s.on ? col::text3 : (s.acting ? col::orange : col::ok);
        if (s.on && s.acting)
        {
            g.setColour (col::orange.withAlpha (0.35f));
            g.fillEllipse (lamp.expanded (3.0f));
        }
        g.setColour (lampColour);
        g.fillEllipse (lamp);
        g.setColour (s.on ? col::text : col::text2);
        g.setFont (font (12.0f));
        const auto state = ! s.on ? tr ("off##pill") : (s.acting ? tr ("active##pill") : tr ("waiting##pill"));
        g.drawText ("Guard" + utf8 (" \xc2\xb7 ") + state, r.withTrimmedLeft (24.0f).withTrimmedRight (6.0f), juce::Justification::centredLeft, true);
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (! e.mouseWasClicked())
            return;
        auto* p = ctx.apvts.getParameter ("st_guard_on");
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->getValue() >= 0.5f ? 0.0f : 1.0f);
        p->endChangeGesture();
        repaint();
    }
    Context& ctx;
};

class StereoEditor final : public ModuleEditor
{
public:
    explicit StereoEditor (Context& c)
        : ModuleEditor (c, cardStereo, "width per band, Low untouched, Guard keeps the mono compatibility"), graph (c), side (c), pill (c)
    {
        setTip (pill, "c:st.guardon");
        addRight (pill, 168);
        addAndMakeVisible (graph);
        addAndMakeVisible (side);
        widthRow.push_back (&makeKnob (*this, "st_mid_width", "Mid width", "st.mid", stMidColour));
        widthRow.push_back (&makeKnob (*this, "st_high_width", "High width", "st.high", stHighColour));
        widthRow.push_back (&makeKnob (*this, "st_split_freq", "Split", "st.split", col::yellow));
        balRow.push_back (&makeKnob (*this, "st_ms_balance", "M/S", "st.bal", col::orange, true));
        lrKnob = &makeKnob (*this, "st_lr_balance", "L/R", "st.lr", col::blue, true);
        balRow[0]->valueStep = 0.1f; // mockup v27: tenths of a dB for both balances
        lrKnob->valueStep = 0.1f;
        balRow.push_back (lrKnob);
        auto& g = makeKnob (*this, "st_guard_thr", "Threshold", "st.guard", col::orange, true);
        g.meterInverse = true;
        g.meterLevel = [this]
        {
            if (ctx.param ("st_on") < 0.5f || ctx.param ("st_guard_on") < 0.5f)
                return noSignal();
            const float v = ctx.proc.getChain().getStereo().guardCorrelation();
            return v > 1.5f ? noSignal() : v;
        };
        guardRow.push_back (&g);
        status.draw = [this] (juce::Graphics& gr, juce::Rectangle<int> r)
        {
            const auto s = stGuardState (ctx);
            juce::String head, line;
            juce::Colour hc = col::text3;
            if (! s.on)
                head = tr ("off##status"), line = tr ("turn it on to keep the width mono-safe");
            else if (s.acting)
            {
                head = tr ("active##status"), hc = col::orange;
                const auto arrow = utf8 (" \xe2\x86\x92 ");
                for (int b = 1; b < 3; ++b)
                    if (s.eff[b] < s.set[b] - 0.5f)
                        line << (line.isEmpty() ? "" : ", ") << (b == 1 ? "Mid: " : "High: ") << juce::roundToInt (s.set[b]) << arrow << juce::roundToInt (s.eff[b]) << " %";
            }
            else
                head = tr ("waiting##status"), hc = col::ok, line = tr ("correlation above the threshold");
            auto rr = r.toFloat();
            gr.setColour (hc);
            gr.setFont (font (12.0f, true));
            gr.drawText (head, rr.removeFromTop (rr.getHeight() / 2.0f), juce::Justification::bottomLeft, true);
            gr.setColour (col::text2);
            gr.setFont (font (12.0f));
            gr.drawText (line, rr, juce::Justification::topLeft, true);
        };
        setTip (status, "c:st.guardon");
        addAndMakeVisible (status);
    }

    int naturalHeight (int) const override { return headH + 8 + (compact ? 190 : 196) + 8 + groupH + 8; }

    void update() override
    {
        ModuleEditor::update();
        graph.update();
        side.repaint();
        pill.repaint();
        status.repaint();
        const bool idle = ctx.param ("st_on") >= 0.5f && ctx.proc.getChain().getStereo().idle();
        if (idle != lastIdle)
        {
            lastIdle = idle;
            repaint (0, 0, getWidth(), headH);
        }
    }

    void paint (juce::Graphics& g) override
    {
        ModuleEditor::paint (g);
        // the group boxes of the knobs
        const auto box = [&g] (juce::Rectangle<int> r, const juce::String& title, const juce::String& note)
        {
            if (r.isEmpty())
                return;
            drawSectionBox (g, r);
            g.setFont (font (11.5f));
            g.setColour (col::text3);
            const auto tr0 = r.reduced (9, 5).removeFromTop (15);
            const int tw = juce::roundToInt (juce::GlyphArrangement::getStringWidth (font (11.5f), title)) + 8;
            g.drawText (title, tr0.withWidth (tw), juce::Justification::centredLeft);
            if (note.isNotEmpty())
            {
                g.setColour (col::text2);
                g.drawText (note, tr0.withTrimmedLeft (tw), juce::Justification::centredLeft, true);
            }
        };
        box (widthBox, tr ("Width"), {});
        box (balBox, tr ("Balance"), {});
        box (guardBox, "Guard", compact ? juce::String() : tr ("correlation threshold"));
        // "transparent" after the subtitle while the module is on and does nothing
        if (lastIdle && ! compact)
        {
            const juce::String title = "Stereo";
            const float x = 30.0f + juce::GlyphArrangement::getStringWidth (semibold (14.0f), title) + 10.0f
                            + juce::GlyphArrangement::getStringWidth (font (12.5f), tr (subtitle)) + 10.0f;
            const auto text = tr ("transparent");
            const float w = juce::GlyphArrangement::getStringWidth (font (11.0f), text) + 12.0f;
            if (x + w < (float) pill.getX() - 8.0f)
            {
                const juce::Rectangle<float> r (x, headH / 2.0f - 8.5f, w, 17.0f);
                g.setColour (juce::Colour (0xff2a5a45));
                g.drawRoundedRectangle (r, 4.0f, 1.0f);
                g.setColour (col::ok);
                g.setFont (font (11.0f));
                g.drawText (text, r, juce::Justification::centred);
            }
        }
    }

    void layoutBody (juce::Rectangle<int> r) override
    {
        auto top = r.removeFromTop (compact ? 190 : 196);
        if (! compact)
        {
            side.setBounds (top.removeFromRight (250).withTrimmedTop (4));
            top.removeFromRight (12);
            side.setVisible (true);
        }
        else
            side.setVisible (false);
        graph.compact = compact;
        graph.setBounds (top);
        graph.layoutButtons();
        r.removeFromTop (8);
        auto groups = r.removeFromTop (groupH);
        const auto rowW = [] (const std::vector<Knob*>& ks)
        {
            int w = 0;
            for (auto* k : ks)
                w += (int) k->getProperties().getWithDefault ("w", 56) + 4;
            return w - 4;
        };
        lrKnob->setVisible (! compact);
        std::vector<Knob*> bal { balRow[0] };
        if (! compact)
            bal.push_back (lrKnob);
        widthBox = groups.removeFromLeft (rowW (widthRow) + 20);
        groups.removeFromLeft (10);
        balBox = groups.removeFromLeft (std::max (compact ? 90 : 160, rowW (bal) + 20));
        groups.removeFromLeft (10);
        guardBox = groups;
        const auto knobArea = [] (juce::Rectangle<int> box) { return box.reduced (10, 6).withTrimmedTop (16); };
        layoutKnobRow (knobArea (widthBox), widthRow);
        layoutKnobRow (knobArea (balBox), bal);
        const int used = layoutKnobRow (knobArea (guardBox), guardRow);
        auto st = knobArea (guardBox).withTrimmedLeft (used + 12);
        status.setVisible (! compact && st.getWidth() > 60);
        status.setBounds (st.withSizeKeepingCentre (st.getWidth(), 36).translated (0, -4));
    }

    static constexpr int groupH = 92;
    StGraph graph;
    StSide side;
    StGuardPill pill;
    Painter status;
    std::vector<Knob*> widthRow, balRow, guardRow;
    Knob* lrKnob = nullptr;
    juce::Rectangle<int> widthBox, balBox, guardBox;
    bool lastIdle = false;
};
} // namespace

// ==================================================================================================
std::unique_ptr<ModuleEditor> createModuleEditor (Context& ctx, int index)
{
    switch (index)
    {
        case cardPreClean: return createPreCleanEditor (ctx);
        case cardBusComp: return std::make_unique<BusCompEditor> (ctx);
        case cardPultec: return std::make_unique<PultecEditor> (ctx);
        case cardMultiband: return std::make_unique<MultibandEditor> (ctx);
        case cardSaturation: return std::make_unique<SaturationEditor> (ctx);
        case cardLowEnd: return std::make_unique<LowEndEditor> (ctx);
        case cardStereo: return std::make_unique<StereoEditor> (ctx);
        case cardInflator: return std::make_unique<InflatorEditor> (ctx);
        default: return std::make_unique<LimiterEditor> (ctx);
    }
}
} // namespace mm::ui
