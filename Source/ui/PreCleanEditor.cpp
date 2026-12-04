// D-062 Pre-Clean EQ editor (mockup v28): four cards in signal order (Sub Clean, Mud Control,
// Fizz Tamer, Options), the Trim with Auto and the polarity in the header, the signal path below.
#include "ui/Locale.h"
#include "ui/ModuleEditors.h"
#include "ui/PreCleanUi.h"

#include "dsp/Filters.h"

namespace mm::ui
{
namespace
{
using namespace preclean;
using dsp::PreClean;

constexpr int headH = 32; // as the other module editors
constexpr float pi = juce::MathConstants<float>::pi;

juce::String u8 (const char* s) { return juce::String (juce::CharPointer_UTF8 (s)); }
juce::String hzText (double f)
{
    if (f >= 1000.0)
        return juce::String (f / 1000.0, 1) + " kHz";
    return juce::String (juce::roundToInt (f)) + " Hz";
}

void drawPhones (juce::Graphics& g, float x, float y, juce::Colour c)
{
    juce::Path arc;
    arc.addCentredArc (x + 7.0f, y + 7.5f, 6.0f, 6.0f, 0.0f, -pi * 0.5f, pi * 0.5f, true);
    g.setColour (c);
    g.strokePath (arc, juce::PathStrokeType (1.7f));
    g.fillRoundedRectangle (x, y + 7.0f, 3.6f, 6.5f, 1.2f);
    g.fillRoundedRectangle (x + 10.4f, y + 7.0f, 3.6f, 6.5f, 1.2f);
}

void drawLock (juce::Graphics& g, float x, float y, juce::Colour c)
{
    g.setColour (c);
    g.fillRoundedRectangle (x, y + 5.0f, 9.0f, 7.0f, 1.5f);
    juce::Path arc;
    arc.addCentredArc (x + 4.5f, y + 5.0f, 2.6f, 3.2f, 0.0f, -pi * 0.5f, pi * 0.5f, true);
    g.strokePath (arc, juce::PathStrokeType (1.4f));
}

// ---- header: Trim dial with its value, Auto pill ----------------------------------------------------
class TrimDial final : public juce::Component
{
public:
    explicit TrimDial (Context& c) : ctx (c)
    {
        param = ctx.apvts.getParameter ("in_trim");
        attachment = std::make_unique<juce::ParameterAttachment> (*param, [this] (float) { repaint(); });
        setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
        setTip (*this, "k:pc.trim");
    }
    bool isAuto() const { return ctx.param ("pc_trim_auto") >= 0.5f; }
    float shownDb() const { return isAuto() ? ctx.proc.getChain().getPreClean().autoTrimDb() : ctx.param ("in_trim"); }

    void paint (juce::Graphics& g) override
    {
        const bool aut = isAuto();
        auto r = getLocalBounds().toFloat();
        g.setFont (font (12.0f));
        g.setColour (col::text3);
        const auto label = tr ("Trim");
        const float lw = juce::GlyphArrangement::getStringWidth (font (12.0f), label) + 6.0f;
        g.drawText (label, r.removeFromLeft (lw), juce::Justification::centredLeft);
        auto dial = r.removeFromLeft (26.0f).withSizeKeepingCentre (24.0f, 24.0f);
        const float t = (shownDb() + 24.0f) / 48.0f, a0 = -0.75f * pi, a1 = 0.75f * pi, a = a0 + (a1 - a0) * juce::jlimit (0.0f, 1.0f, t);
        juce::Path track, val;
        track.addCentredArc (dial.getCentreX(), dial.getCentreY(), 9.5f, 9.5f, 0.0f, a0, a1, true);
        g.setColour (col::line2);
        g.strokePath (track, juce::PathStrokeType (2.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        if (std::abs (a) > 0.01f)
        {
            val.addCentredArc (dial.getCentreX(), dial.getCentreY(), 9.5f, 9.5f, 0.0f, std::min (0.0f, a), std::max (0.0f, a), true);
            g.setColour (aut ? col::text3 : col::text);
            g.strokePath (val, juce::PathStrokeType (2.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        g.setColour (juce::Colour (0xff262a33));
        g.fillEllipse (dial.reduced (5.0f));
        g.setColour (aut ? col::text3 : col::text);
        const juce::Point<float> c = dial.getCentre();
        g.drawLine (c.x, c.y, c.x + 4.5f * std::sin (a), c.y - 4.5f * std::cos (a), 1.6f);
        r.removeFromLeft (6.0f);
        g.setColour (aut ? col::text2 : col::text);
        g.setFont (semibold (13.0f));
        g.drawText (fmtSigned (shownDb(), 1) + " dB", r, juce::Justification::centredLeft);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (isAuto() || e.mods.isPopupMenu())
            return;
        dragging = true;
        lastY = e.position.y;
        value = ctx.param ("in_trim");
        attachment->beginGesture();
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! dragging)
            return;
        const float sens = e.mods.isShiftDown() ? 0.02f : 0.12f; // dB per pixel
        value = juce::jlimit (-24.0f, 24.0f, value + (lastY - e.position.y) * sens);
        lastY = e.position.y;
        attachment->setValueAsPartOfGesture (std::round (value * 10.0f) / 10.0f);
    }
    void mouseUp (const juce::MouseEvent&) override
    {
        if (dragging)
            attachment->endGesture();
        dragging = false;
    }
    void mouseDoubleClick (const juce::MouseEvent&) override
    {
        if (! isAuto())
            attachment->setValueAsCompleteGesture (0.0f);
    }
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        if (isAuto())
            return;
        const float step = e.mods.isShiftDown() ? 0.1f : 0.5f;
        attachment->setValueAsCompleteGesture (juce::jlimit (-24.0f, 24.0f, ctx.param ("in_trim") + (w.deltaY > 0 ? step : -step) * (w.isReversed ? -1.0f : 1.0f)));
    }

private:
    Context& ctx;
    juce::RangedAudioParameter* param = nullptr;
    std::unique_ptr<juce::ParameterAttachment> attachment;
    bool dragging = false;
    float lastY = 0.0f, value = 0.0f;
};

class AutoPill final : public juce::Component
{
public:
    explicit AutoPill (Context& c) : ctx (c)
    {
        attachment = std::make_unique<juce::ParameterAttachment> (*ctx.apvts.getParameter ("pc_trim_auto"), [this] (float) { repaint(); });
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
        setTip (*this, "c:pc.auto");
    }
    void paint (juce::Graphics& g) override
    {
        const bool on = ctx.param ("pc_trim_auto") >= 0.5f;
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (on ? col::selBlue : col::panel2);
        g.fillRoundedRectangle (r, 6.0f);
        g.setColour (on ? juce::Colour (0xff3c6aa3) : col::line2);
        g.drawRoundedRectangle (r, 6.0f, 1.0f);
        float x = r.getX() + 9.0f;
        if (on)
        {
            drawLock (g, x, r.getCentreY() - 7.0f, col::text2);
            x += 14.0f;
        }
        g.setColour (on ? col::ok : col::text3);
        g.fillEllipse (x, r.getCentreY() - 4.0f, 8.0f, 8.0f);
        g.setColour (on ? col::text : col::text2);
        g.setFont (font (12.5f));
        g.drawText ("Auto", juce::Rectangle<float> (x + 13.0f, r.getY(), r.getRight() - x - 13.0f, r.getHeight()), juce::Justification::centredLeft);
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (! e.mouseWasClicked())
            return;
        const bool on = ctx.param ("pc_trim_auto") >= 0.5f;
        if (on)
            ctx.setParam ("in_trim", std::round (ctx.proc.getChain().getPreClean().autoTrimDb() * 10.0f) / 10.0f); // no jump when Auto goes off
        attachment->setValueAsCompleteGesture (on ? 0.0f : 1.0f);
    }

private:
    Context& ctx;
    std::unique_ptr<juce::ParameterAttachment> attachment;
};

// ---- a switch with a title (Options card) -------------------------------------------------------------
class PcSwitch final : public juce::Component
{
public:
    PcSwitch (Context& c, const juce::String& paramId, juce::String t, juce::String sub, juce::String subCompact, bool phones)
        : ctx (c), id (paramId), title (std::move (t)), subtitle (std::move (sub)), subtitleCompact (std::move (subCompact)), withPhones (phones)
    {
        attachment = std::make_unique<juce::ParameterAttachment> (*ctx.apvts.getParameter (id), [this] (float) { repaint(); });
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }
    bool compact = false;
    juce::String titleCompact;

    void paint (juce::Graphics& g) override
    {
        const bool on = ctx.param (id) >= 0.5f;
        auto r = getLocalBounds().toFloat();
        auto sw = r.removeFromLeft (34.0f).withSizeKeepingCentre (34.0f, 18.0f);
        g.setColour (on ? juce::Colour (0xff1f6f8a) : juce::Colour (0xff2d323c));
        g.fillRoundedRectangle (sw, 9.0f);
        g.setColour (on ? col::text : juce::Colour (0xff8a93a2));
        g.fillEllipse (on ? sw.getRight() - 16.0f : sw.getX() + 2.0f, sw.getY() + 2.0f, 14.0f, 14.0f);
        r.removeFromLeft (9.0f);
        const auto t = tr (compact && titleCompact.isNotEmpty() ? titleCompact : title);
        g.setColour (col::text);
        g.setFont (font (12.5f));
        auto top = r.removeFromTop (18.0f);
        g.drawText (t, top, juce::Justification::centredLeft, true);
        if (withPhones)
        {
            const float tw = juce::GlyphArrangement::getStringWidth (font (12.5f), t);
            if (top.getX() + tw + 20.0f < top.getRight())
                drawPhones (g, top.getX() + tw + 5.0f, top.getCentreY() - 8.0f, on ? sideColour : col::text3);
        }
        g.setColour (col::text3);
        g.setFont (font (11.0f));
        g.drawFittedText (tr (compact ? subtitleCompact : subtitle), r.toNearestInt(), juce::Justification::topLeft, compact ? 1 : 2, 1.0f);
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (e.mouseWasClicked())
            attachment->setValueAsCompleteGesture (ctx.param (id) >= 0.5f ? 0.0f : 1.0f);
    }

private:
    Context& ctx;
    juce::String id, title, subtitle, subtitleCompact;
    bool withPhones;
    std::unique_ptr<juce::ParameterAttachment> attachment;
};

// ---- a card: title, mini graph, knobs, depth bar, Q ------------------------------------------------
class PcCard final : public juce::Component
{
public:
    enum Kind
    {
        sub,
        mud,
        fizz,
        options
    };
    PcCard (Context& c, Kind k) : ctx (c), kind (k) {}

    juce::Colour colour() const { return kind == sub ? subColour : (kind == mud ? mudColour : (kind == fizz ? fizzColour : sideColour)); }
    bool listening() const { return (kind == mud && ctx.preCleanListening() == 1) || (kind == fizz && ctx.preCleanListening() == 2); }

    std::vector<Knob*> knobs;
    std::vector<juce::Component*> switches;
    bool compact = false;

    static constexpr int graphH = 72;

    void resized() override
    {
        auto r = getLocalBounds().reduced (10, 8);
        r.removeFromTop (34); // title and subtitle
        if (! compact && kind != options)
        {
            graphArea = r.removeFromTop (graphH);
            r.removeFromTop (6);
        }
        else
            graphArea = {};
        if (kind == options)
        {
            r.removeFromTop (compact ? 2 : 6);
            for (auto* s : switches)
            {
                s->setBounds (r.removeFromTop (compact ? 34 : 48));
                r.removeFromTop (compact ? 6 : 8);
            }
            statusArea = compact ? juce::Rectangle<int>() : r.withTrimmedTop (4);
            return;
        }
        auto kr = r.removeFromTop (knobs.empty() ? 0 : (int) knobs.front()->preferredHeight());
        const int n = (int) knobs.size();
        for (int i = 0; i < n; ++i)
        {
            const int w = (int) knobs[(size_t) i]->getProperties().getWithDefault ("w", 56);
            const int cx = kr.getX() + kr.getWidth() * (2 * i + 1) / (2 * n);
            knobs[(size_t) i]->setBounds (cx - w / 2, kr.getY(), w, kr.getHeight());
        }
        rangeArea = compact ? juce::Rectangle<int>() : r.removeFromTop (14);
        r.removeFromTop (compact ? 4 : 8);
        if (kind == sub)
        {
            noteArea = compact ? juce::Rectangle<int>() : r;
            barArea = {};
            qArea = {};
        }
        else
        {
            barArea = r.removeFromTop (24);
            qArea = r.removeFromTop (15);
        }
    }

    void paint (juce::Graphics& g) override
    {
        const auto c = colour();
        const bool lis = listening();
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (col::panel2);
        g.fillRoundedRectangle (r, 9.0f);
        g.setColour (lis ? c : col::line);
        g.drawRoundedRectangle (r, 9.0f, lis ? 2.0f : 1.0f);

        auto in = getLocalBounds().reduced (10, 8);
        auto titleRow = in.removeFromTop (18);
        g.setColour (c);
        g.fillRoundedRectangle (juce::Rectangle<float> ((float) titleRow.getX(), titleRow.getCentreY() - 4.5f, 9.0f, 9.0f), 2.0f);
        g.setColour (col::text);
        g.setFont (semibold (13.0f));
        static const char* titles[] = { "Sub Clean", "Mud Control", "Fizz Tamer", "Options" };
        g.drawText (tr (titles[kind]), titleRow.withTrimmedLeft (16), juce::Justification::centredLeft, true);
        if (lis)
        {
            const auto t = tr ("listening");
            const float w = juce::GlyphArrangement::getStringWidth (font (11.5f, true), t) + 30.0f;
            juce::Rectangle<float> pill ((float) titleRow.getRight() - w, (float) titleRow.getY(), w, 18.0f);
            g.setColour (c);
            g.fillRoundedRectangle (pill, 9.0f);
            drawPhones (g, pill.getX() + 7.0f, pill.getY() + 2.0f, col::tipText);
            g.setColour (col::tipText);
            g.setFont (font (11.5f, true));
            g.drawText (t, pill.withTrimmedLeft (24.0f), juce::Justification::centredLeft);
        }
        static const char* subs[] = { "high-pass, 12 dB/oct", "bell, cut only, 8-string boom", "bell, cut only, harsh distortion", "" };
        static const char* subsCompact[] = { "high-pass", "bell, cut only", "bell, cut only", "" };
        g.setColour (col::text3);
        g.setFont (font (11.0f));
        g.drawText (tr (compact ? subsCompact[kind] : subs[kind]), in.removeFromTop (16), juce::Justification::centredLeft, true);

        if (! graphArea.isEmpty())
            paintGraph (g, graphArea.toFloat());

        const auto s = settings (ctx);
        if (! rangeArea.isEmpty())
        {
            g.setColour (col::text3);
            g.setFont (font (11.0f));
            const auto range = [&] (juce::Rectangle<int> under, const juce::String& t)
            { g.drawText (t, juce::Rectangle<int> (under.getX() - 20, rangeArea.getY(), under.getWidth() + 40, rangeArea.getHeight()), juce::Justification::centredTop, false); };
            const auto dots = u8 (" \xe2\x80\xa6 ");
            if (kind == sub && knobs.size() == 1)
                range (knobs[0]->getBounds(), "18" + dots + "35 Hz");
            if ((kind == mud || kind == fizz) && knobs.size() == 2)
            {
                range (knobs[0]->getBounds(), kind == mud ? "130" + dots + "450 Hz" : "2.2" + dots + "6.5 kHz");
                range (knobs[1]->getBounds(), "0" + dots + fmtMinus (kind == mud ? -4.5 : -4.0, 1) + " dB");
            }
        }
        // the headphones at the Freq knob: Auto-Listen plays this band while the knob is held
        if ((kind == mud || kind == fizz) && ! knobs.empty() && ctx.param ("pc_listen") >= 0.5f)
        {
            const auto kb = knobs[0]->getBounds();
            drawPhones (g, (float) kb.getCentreX() + 17.0f, (float) kb.getY() - 1.0f, lis ? c : col::text3);
        }
        if (! barArea.isEmpty())
        {
            const double cut = kind == mud ? -s.mudCut : -s.fizzCut, lim = kind == mud ? PreClean::mudCutMax : PreClean::fizzCutMax;
            auto b = barArea.toFloat();
            auto track = b.removeFromTop (8.0f).withTrimmedTop (1.0f);
            g.setColour (col::sunk);
            g.fillRoundedRectangle (track, 3.0f);
            g.setColour (col::line);
            g.drawRoundedRectangle (track, 3.0f, 1.0f);
            g.setColour (c);
            g.fillRoundedRectangle (track.withWidth (track.getWidth() * (float) juce::jlimit (0.0, 1.0, cut / lim)), 3.0f);
            g.setColour (col::text.withAlpha (0.6f));
            g.drawVerticalLine ((int) track.getRight() - 1, track.getY() - 2.0f, track.getBottom() + 2.0f);
            g.setColour (col::text3);
            g.setFont (font (11.0f));
            g.drawText ("0", b, juce::Justification::centredLeft);
            g.drawText ("max " + fmtMinus (-lim, 1) + " dB", b, juce::Justification::centredRight);
        }
        if (! qArea.isEmpty())
        {
            const double cut = kind == mud ? s.mudCut : s.fizzCut;
            const double q = kind == mud ? PreClean::mudQ (cut) : PreClean::fizzQ (cut);
            g.setColour (col::text3);
            g.setFont (font (11.0f));
            const auto qs = cut < -0.05 ? juce::String (q, 1) : u8 ("\xe2\x80\x94");
            g.drawText ("Q " + qs + (compact ? juce::String (" ") + tr ("auto") : u8 (" \xc2\xb7 ") + tr ("auto: narrower as the cut deepens")), qArea,
                        juce::Justification::centredLeft, true);
        }
        if (! noteArea.isEmpty())
        {
            g.setColour (col::text3);
            g.setFont (font (11.0f));
            g.drawFittedText (tr ("rumble below the kick goes; the kick stays"), noteArea.withTrimmedTop (4), juce::Justification::topLeft, 3, 1.0f);
        }
        if (! statusArea.isEmpty())
        {
            g.setColour (col::line);
            g.drawHorizontalLine (statusArea.getY(), (float) statusArea.getX(), (float) statusArea.getRight());
            const bool aut = ctx.param ("pc_trim_auto") >= 0.5f;
            auto st = statusArea.withTrimmedTop (8);
            g.setFont (font (11.0f));
            auto first = st.removeFromTop (15);
            g.setColour (col::text3);
            g.drawText (tr ("Trim") + " ", first, juce::Justification::centredLeft);
            g.setColour (aut ? col::ok : col::text3);
            g.drawText (aut ? tr ("Auto") : tr ("manual"), first.withTrimmedLeft (juce::roundToInt (juce::GlyphArrangement::getStringWidth (font (11.0f), tr ("Trim") + " "))),
                        juce::Justification::centredLeft);
            g.setColour (col::text2);
            const float lufs = ctx.proc.getChain().getPreClean().inputLufs();
            const auto line = aut ? (lufs > -99.0f ? tr ("input") + " " + fmtMinus (lufs, 1) + " LUFS " + u8 ("\xe2\x86\x92 ") + fmtMinus (PreClean::autoTarget, 0)
                                                  : tr ("measuring the input"))
                                  : tr ("by hand, -24 to +24 dB");
            g.drawFittedText (line, st.withTrimmedTop (2).withHeight (30), juce::Justification::topLeft, 2, 1.0f);
        }
    }

    void paintGraph (juce::Graphics& g, juce::Rectangle<float> area)
    {
        const double lo = kind == sub ? 10.0 : (kind == mud ? 60.0 : 1000.0), hi = kind == sub ? 200.0 : (kind == mud ? 1200.0 : 14000.0);
        const double zl = kind == sub ? 18.0 : (kind == mud ? 130.0 : 2200.0), zh = kind == sub ? 35.0 : (kind == mud ? 450.0 : 6500.0);
        const double lim = kind == mud ? -PreClean::mudCutMax : (kind == fizz ? -PreClean::fizzCutMax : 0.0);
        auto plot = area.withTrimmedBottom (13.0f);
        const auto x = [&] (double f) { return plot.getX() + (float) (std::log (f / lo) / std::log (hi / lo)) * plot.getWidth(); };
        const auto y = [&] (double db) { return plot.getY() + (float) ((1.5 - db) / 9.0) * plot.getHeight(); };
        const auto c = colour();
        const bool on = ctx.param ("in_on") >= 0.5f;
        g.setColour (col::sunk);
        g.fillRoundedRectangle (plot, 4.0f);
        g.setColour (c.withAlpha (0.10f));
        g.fillRect (juce::Rectangle<float> (x (zl), plot.getY(), x (zh) - x (zl), plot.getHeight()));
        const float dash[] = { 3.0f, 3.0f };
        g.setColour (col::line2);
        g.drawDashedLine ({ plot.getX(), y (0.0), plot.getRight(), y (0.0) }, dash, 2, 1.0f);
        if (lim < 0.0)
        {
            g.setColour (c.withAlpha (0.7f));
            g.drawDashedLine ({ x (zl), y (lim), x (zh), y (lim) }, dash, 2, 1.0f);
        }
        const auto s = settings (ctx);
        const double fs = sampleRate (ctx);
        dsp::Coeffs k;
        if (kind == sub)
            k = dsp::Coeffs::highpass (fs, s.subFreq, 0.70710678118654752);
        else
        {
            const double cut = kind == mud ? s.mudCut : s.fizzCut, f = kind == mud ? s.mudFreq : s.fizzFreq;
            k = dsp::Coeffs::peak (fs, f, kind == mud ? PreClean::mudQ (cut) : PreClean::fizzQ (cut), cut);
        }
        juce::Path p, fill;
        fill.startNewSubPath (plot.getX(), y (0.0));
        for (int i = 0; i <= 90; ++i)
        {
            const double f = lo * std::pow (hi / lo, i / 90.0);
            const float px = x (f), py = juce::jmin (plot.getBottom(), y (k.magnitudeDb (fs, f)));
            if (i == 0)
                p.startNewSubPath (px, py);
            else
                p.lineTo (px, py);
            fill.lineTo (px, py);
        }
        fill.lineTo (plot.getRight(), y (0.0));
        fill.closeSubPath();
        const auto cc = on ? c : col::text3;
        g.setColour (cc.withAlpha (0.18f));
        g.fillPath (fill);
        g.setColour (cc);
        g.strokePath (p, juce::PathStrokeType (1.8f));
        g.setColour (col::text3);
        g.setFont (font (11.0f));
        const auto label = [&] (double f)
        { g.drawText (hzText (f).removeCharacters (" "), juce::Rectangle<float> (x (f) - 30.0f, plot.getBottom() + 1.0f, 60.0f, 12.0f), juce::Justification::centred); };
        label (zl);
        label (zh);
    }

private:
    Context& ctx;
    Kind kind;
    juce::Rectangle<int> graphArea, rangeArea, barArea, qArea, noteArea, statusArea;
};

// ---- the editor --------------------------------------------------------------------------------------
class PreCleanEditor final : public ModuleEditor
{
public:
    explicit PreCleanEditor (Context& c)
        : ModuleEditor (c, cardPreClean, "cleans the mix before compression, cuts only, zero latency"), trim (c), autoPill (c),
          subCard (c, PcCard::sub), mudCard (c, PcCard::mud), fizzCard (c, PcCard::fizz), optCard (c, PcCard::options),
          sideSwitch (c, "pc_side_lc", "Side Low-Cut", u8 ("85 Hz \xc2\xb7 sides only"), "85 Hz", false),
          listenSwitch (c, "pc_listen", "Auto-Listen", "hold a Freq knob to hear its band", "hold Freq", true)
    {
        polL.attach (ctx.apvts, "in_pol_l");
        polR.attach (ctx.apvts, "in_pol_r");
        setTip (polL, "c:pc.polL");
        setTip (polR, "c:pc.polR");
        addRight (polR, 44);
        addRight (polL, 44);
        addRight (autoPill, 76);
        addRight (trim, 132);

        for (auto* card : { &subCard, &mudCard, &fizzCard, &optCard })
            addAndMakeVisible (*card);
        subCard.knobs.push_back (&makeKnob (subCard, "pc_sub_freq", "Sub Freq", "pc.sub", subColour));
        auto& mf = makeKnob (mudCard, "pc_mud_freq", "Freq", "pc.mudf", mudColour);
        auto& mc = makeKnob (mudCard, "pc_mud_cut", "Cut", "pc.mudc", mudColour);
        auto& ff = makeKnob (fizzCard, "pc_fizz_freq", "Freq", "pc.fizzf", fizzColour);
        auto& fc = makeKnob (fizzCard, "pc_fizz_cut", "Cut", "pc.fizzc", fizzColour);
        mudCard.knobs = { &mf, &mc };
        fizzCard.knobs = { &ff, &fc };
        for (auto* k : { subCard.knobs[0], &mf, &mc, &ff, &fc })
        {
            k->setDialSize (40.0f);
            k->getProperties().set ("w", 76);
        }
        // Auto-Listen: a held Freq knob plays its band; a wheel or keyboard turn plays it for a moment
        mf.onHold = [this] (bool h) { ctx.preCleanHold (h ? 1 : 0); };
        ff.onHold = [this] (bool h) { ctx.preCleanHold (h ? 2 : 0); };
        mf.onUserChange = [this] { ctx.preCleanNudge (1); };
        ff.onUserChange = [this] { ctx.preCleanNudge (2); };
        setTip (sideSwitch, "c:pc.side");
        setTip (listenSwitch, "c:pc.listen");
        sideSwitch.titleCompact = "Side LC";
        listenSwitch.titleCompact = "Listen";
        optCard.addAndMakeVisible (sideSwitch);
        optCard.addAndMakeVisible (listenSwitch);
        optCard.switches = { &sideSwitch, &listenSwitch };
        path.draw = [this] (juce::Graphics& g, juce::Rectangle<int> r) { paintPath (g, r); };
        addAndMakeVisible (path);
    }

    int naturalHeight (int) const override { return compact ? headH + 8 + cardHCompact + 8 : headH + 8 + cardH + 8 + 26 + 8; }

    void update() override
    {
        ModuleEditor::update();
        // D-061: repaint only when something shown changed
        juce::String sig;
        for (auto* id : { "pc_sub_freq", "pc_mud_freq", "pc_mud_cut", "pc_fizz_freq", "pc_fizz_cut", "pc_side_lc", "pc_listen", "pc_trim_auto", "in_trim", "in_on", "in_pol_l", "in_pol_r" })
            sig << ctx.param (id) << ',';
        const auto& pc = ctx.proc.getChain().getPreClean();
        sig << ctx.preCleanListening() << ',' << juce::roundToInt (pc.autoTrimDb() * 10.0f) << ',' << juce::roundToInt (pc.inputLufs() * 10.0f);
        if (sig != lastSig)
        {
            lastSig = sig;
            for (auto* c : { &subCard, &mudCard, &fizzCard, &optCard })
                c->repaint();
            trim.repaint();
            path.repaint();
        }
    }

protected:
    void compactChanged() override
    {
        for (auto* c : { &subCard, &mudCard, &fizzCard, &optCard })
            c->compact = compact;
        sideSwitch.compact = listenSwitch.compact = compact;
    }

    void layoutBody (juce::Rectangle<int> r) override
    {
        const int gap = compact ? 8 : 10;
        const int wSub = compact ? 112 : 166, wOpt = compact ? 112 : 160;
        const int wBand = (r.getWidth() - wSub - wOpt - 3 * gap) / 2;
        path.setVisible (! compact);
        auto cards = r;
        if (! compact)
        {
            path.setBounds (r.removeFromBottom (26));
            r.removeFromBottom (8);
            cards = r;
        }
        subCard.setBounds (cards.removeFromLeft (wSub));
        cards.removeFromLeft (gap);
        mudCard.setBounds (cards.removeFromLeft (wBand));
        cards.removeFromLeft (gap);
        fizzCard.setBounds (cards.removeFromLeft (wBand));
        cards.removeFromLeft (gap);
        optCard.setBounds (cards);
    }

private:
    void paintPath (juce::Graphics& g, juce::Rectangle<int> r)
    {
        const auto s = settings (ctx);
        const bool aut = ctx.param ("pc_trim_auto") >= 0.5f;
        const float trimDb = aut ? ctx.proc.getChain().getPreClean().autoTrimDb() : ctx.param ("in_trim");
        const bool pl = ctx.param ("in_pol_l") >= 0.5f, pr = ctx.param ("in_pol_r") >= 0.5f;
        struct Step
        {
            juce::String name, value;
            juce::Colour colour;
        };
        const auto off = tr ("off");
        const Step steps[] = { { tr ("Trim"), (aut ? tr ("Auto") + " " : juce::String()) + fmtSigned (trimDb, 1) + " dB", col::text },
                               { u8 ("\xc3\x98"), pl || pr ? juce::String (pl ? "L" : "") + (pl && pr ? " + " : "") + (pr ? "R" : "") : tr ("normal"), col::text },
                               { "Sub", juce::String (juce::roundToInt (s.subFreq)) + " Hz", subColour },
                               { "Mud", s.mudCut < -0.05f ? fmtMinus (s.mudCut, 1) + " dB" : off, mudColour },
                               { "Fizz", s.fizzCut < -0.05f ? fmtMinus (s.fizzCut, 1) + " dB" : off, fizzColour },
                               { "Side LC", s.sideLowCut ? juce::String ("85 Hz") : off, sideColour } };
        g.setFont (font (11.0f));
        g.setColour (col::text3);
        const auto label = tr ("signal path");
        const int lw = juce::roundToInt (juce::GlyphArrangement::getStringWidth (font (11.0f), label)) + 10;
        g.drawText (label, r.removeFromLeft (lw), juce::Justification::centredLeft);
        float x = (float) r.getX();
        const float h = 24.0f, y = (float) r.getCentreY() - h * 0.5f;
        for (size_t i = 0; i < std::size (steps); ++i)
        {
            const auto& st = steps[i];
            const float w1 = juce::GlyphArrangement::getStringWidth (font (11.5f), st.name), w2 = juce::GlyphArrangement::getStringWidth (semibold (11.5f), st.value);
            const float w = 10.0f + 7.0f + 6.0f + w1 + 6.0f + w2 + 10.0f;
            if (x + w > (float) r.getRight())
                break;
            juce::Rectangle<float> pill (x, y, w, h);
            g.setColour (col::sunk);
            g.fillRoundedRectangle (pill, 12.0f);
            g.setColour (col::line2);
            g.drawRoundedRectangle (pill.reduced (0.5f), 12.0f, 1.0f);
            g.setColour (st.colour);
            g.fillEllipse (x + 10.0f, pill.getCentreY() - 3.5f, 7.0f, 7.0f);
            g.setColour (col::text);
            g.setFont (font (11.5f));
            g.drawText (st.name, juce::Rectangle<float> (x + 23.0f, y, w1 + 2.0f, h), juce::Justification::centredLeft);
            g.setColour (col::text2);
            g.setFont (semibold (11.5f));
            g.drawText (st.value, juce::Rectangle<float> (x + 29.0f + w1, y, w2 + 2.0f, h), juce::Justification::centredLeft);
            x += w;
            if (i + 1 < std::size (steps))
            {
                g.setColour (juce::Colour (0xff4b5260));
                g.setFont (font (12.0f));
                g.drawText (u8 ("\xe2\x86\x92"), juce::Rectangle<float> (x, y, 18.0f, h), juce::Justification::centred);
                x += 18.0f;
            }
        }
    }

    static constexpr int cardH = 262, cardHCompact = 176;
    TrimDial trim;
    AutoPill autoPill;
    Btn polL { u8 ("\xc3\x98 L"), true }, polR { u8 ("\xc3\x98 R"), true };
    PcCard subCard, mudCard, fizzCard, optCard;
    PcSwitch sideSwitch, listenSwitch;
    struct PathPainter final : public juce::Component
    {
        std::function<void (juce::Graphics&, juce::Rectangle<int>)> draw;
        void paint (juce::Graphics& g) override
        {
            if (draw)
                draw (g, getLocalBounds());
        }
    } path;
    juce::String lastSig;
};
} // namespace

std::unique_ptr<ModuleEditor> createPreCleanEditor (Context& ctx) { return std::make_unique<PreCleanEditor> (ctx); }
} // namespace mm::ui
