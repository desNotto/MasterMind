#include "ui/MasterView.h"
#include "ui/Locale.h"

namespace mm::ui
{
namespace
{
constexpr int barH = 58, caretH = 8, gap = 8;
} // namespace

// ---- LoudnessCompact -------------------------------------------------------------------------------------
void LoudnessCompact::paint (juce::Graphics& g)
{
    markPanel (*this);
    drawPanel (g, getLocalBounds().toFloat());
    paintPanelHeader (g, getLocalBounds(), tr ("Loudness"), {}, 0, Icon::loudness);
    g.setColour (col::text3);
    g.setFont (font (12.5f));
    g.drawText (tr ("open Eyes for history"), getLocalBounds().removeFromTop (32).reduced (12, 0), juce::Justification::centredRight, true);
    const auto& t = viewTap (ctx);
    auto r = getLocalBounds().withTrimmedTop (32).reduced (10, 6);
    const int cw = (r.getWidth() - 12) * 10 / 33;
    auto mainCell = r.removeFromLeft (r.getWidth() - 2 * cw - 12).toFloat().reduced (0.0f, 1.0f);

    // mockup v38 (D-066): the integrated loudness as a big number over a ruler from -24 to 0 LUFS with the
    // information-only reference mark (-14 by default) and a white marker at the measured value
    drawScreen (g, mainCell);
    {
        auto in = mainCell.reduced (10.0f, 6.0f);
        g.setColour (col::text3);
        g.setFont (font (12.0f));
        g.drawText (tr ("Integrated##loudness"), in.removeFromTop (16.0f), juce::Justification::centredLeft, true);
        const auto value = fmtLufs (t.integrated);
        g.setColour (juce::Colours::white);
        g.setFont (font (28.0f, true));
        auto vr = in.removeFromTop (32.0f);
        const int vw = juce::roundToInt (juce::GlyphArrangement::getStringWidth (font (28.0f, true), value)) + 5;
        g.drawText (value, vr.removeFromLeft ((float) vw), juce::Justification::centredLeft, false);
        g.setColour (col::text3);
        g.setFont (font (12.0f));
        g.drawText ("LUFS", vr.translated (0.0f, 4.0f), juce::Justification::centredLeft, false);

        const auto ruler = juce::Rectangle<float> (in.getX(), in.getY() + 4.0f, in.getWidth(), 6.0f);
        const auto xOf = [&] (double v) { return ruler.getX() + (float) juce::jlimit (0.0, 1.0, (v + 24.0) / 24.0) * ruler.getWidth(); };
        {
            juce::ColourGradient back (juce::Colour (0xff2a4f80).withAlpha (0.35f), ruler.getX(), 0.0f, juce::Colour (0xffff5468).withAlpha (0.35f), ruler.getRight(), 0.0f, false);
            back.addColour (0.55, col::ok.withAlpha (0.35f));
            back.addColour (0.8, col::orange.withAlpha (0.35f));
            g.setGradientFill (back);
            g.fillRoundedRectangle (ruler, 3.0f);
        }
        const bool has = t.integrated > -70.0;
        if (has)
        {
            const auto fill = ruler.withRight (std::max (ruler.getX() + 6.0f, xOf (t.integrated)));
            g.setColour (col::orange.withAlpha (0.25f));
            g.fillRoundedRectangle (fill.expanded (1.5f), 4.0f);
            juce::ColourGradient grad (juce::Colour (0xff3a6fb0), ruler.getX(), 0.0f, col::orange, ruler.getRight(), 0.0f, false);
            grad.addColour (0.75 * 0.7, col::ok);
            g.setGradientFill (grad);
            g.fillRoundedRectangle (fill, 3.0f);
        }
        const double tgt = ctx.snap.targets.integratedLufs;
        g.setColour (juce::Colour (0xffcfd4dc));
        g.fillRoundedRectangle (xOf (tgt) - 1.0f, ruler.getY() - 4.0f, 2.0f, ruler.getHeight() + 8.0f, 1.0f);
        if (has)
        {
            const auto m = juce::Rectangle<float> (10.0f, 12.0f).withCentre ({ xOf (t.integrated), ruler.getCentreY() });
            g.setColour (juce::Colours::white.withAlpha (0.25f));
            g.fillRoundedRectangle (m.expanded (2.0f), 4.0f);
            g.setColour (juce::Colour (0xfff2f4f7));
            g.fillRoundedRectangle (m, 3.0f);
        }
        g.setFont (font (11.0f));
        for (const double v : { -24.0, tgt, 0.0 })
        {
            g.setColour (v == tgt ? juce::Colour (0xffcfd4dc) : col::text3);
            const auto lr = juce::Rectangle<float> (xOf (v) - 14.0f, ruler.getBottom() + 3.0f, 28.0f, 13.0f);
            g.drawText (fmtMinus (v, 0), v == -24.0 ? lr.withX (ruler.getX()) : (v == 0.0 ? lr.withRightX (ruler.getRight()) : lr),
                        v == -24.0 ? juce::Justification::left : (v == 0.0 ? juce::Justification::right : juce::Justification::centred), false);
        }
    }

    // four small cells: the value on the left and a thin glowing bar on the right
    const auto cell = [&] (juce::Rectangle<float> c, const juce::String& label, const juce::String& value, juce::Colour colour, float frac, BarStyle style)
    {
        drawScreen (g, c);
        auto in = c.reduced (10.0f, 5.0f);
        g.setColour (col::text3);
        g.setFont (font (12.0f));
        g.drawText (label, in.removeFromTop (16.0f), juce::Justification::centredLeft, true);
        g.setColour (colour);
        g.setFont (font (16.0f, true));
        g.drawText (value, in, juce::Justification::centredLeft, false);
        const float bx = in.getX() + std::max (46.0f, in.getWidth() * 0.48f);
        drawMiniBar (g, juce::Rectangle<float> (bx, in.getCentreY() - 1.5f, in.getRight() - bx, 3.0f), frac, style);
    };
    r.removeFromLeft (6);
    const float h = (r.getHeight() - 6.0f) / 2.0f;
    const double ceiling = ctx.param ("lim_ceiling");
    // Momentary (0.4 s) and the true peak of the last 3 s follow the music at once (mockup v18)
    const auto tpCol = t.recentTruePeak <= ceiling ? col::ok : (t.recentTruePeak <= ceiling + 0.5 ? col::warn : col::bad);
    const auto plrCol = t.plr >= 8 ? col::text : (t.plr >= 6 ? col::warn : col::bad);
    const auto c1 = r.removeFromLeft (cw).toFloat();
    r.removeFromLeft (6);
    const auto c2 = r.toFloat();
    const auto lufsFrac = [] (double v) { return (float) ((v + 24.0) / 24.0); };
    cell (c1.withHeight (h), tr ("Momentary"), fmtLufs (t.momentary), col::text, t.momentary > -70.0 ? lufsFrac (t.momentary) : 0.0f, BarStyle::orange);
    cell (c2.withHeight (h), juce::String (juce::CharPointer_UTF8 ("True peak \xc2\xb7 3 s")), fmtLufs (t.recentTruePeak), tpCol,
          t.recentTruePeak > -70.0 ? lufsFrac (t.recentTruePeak) : 0.0f, BarStyle::ok);
    cell (c1.withTrimmedTop (h + 6.0f), "PLR", juce::String (t.plr, 1), plrCol, (float) (t.plr / 16.0), BarStyle::blue);
    cell (c2.withTrimmedTop (h + 6.0f), "LRA", juce::String (t.lra, 1), col::text, (float) (t.lra / 15.0), BarStyle::blue);
}

// ---- MasterView ------------------------------------------------------------------------------------------
MasterView::MasterView (Context& c) : ctx (c), spectrum (c, false), bar (c), tonal (c, true), loudness (c), checks (c, false, true)
{
    for (juce::Component* comp : { (juce::Component*) &spectrum, (juce::Component*) &bar, (juce::Component*) &tonal, (juce::Component*) &loudness, (juce::Component*) &checks })
        addAndMakeVisible (comp);
    addChildComponent (editorView);
    editorView.setScrollBarsShown (true, false);
    for (int i = 0; i < numModuleCards; ++i)
    {
        editors.push_back (createModuleEditor (ctx, i));
        addChildComponent (*editors.back());
    }
}

MasterView::~MasterView()
{
    editorView.setViewedComponent (nullptr, false);
}

void MasterView::setMode (Mode m)
{
    if (m == mode)
        return;
    mode = m;
    bar.setCompact (m == Mode::compact);
    for (auto& e : editors)
        e->setCompact (m == Mode::compact);
    resized();
}

void MasterView::selectModule (int index)
{
    ctx.selectedModule = juce::jlimit (0, numModuleCards - 1, index);
    update();
}

void MasterView::placeEditor (juce::Rectangle<int> area)
{
    const int sel = juce::jlimit (0, numModuleCards - 1, ctx.selectedModule);
    auto& ed = *editors[(size_t) sel];
    for (size_t i = 0; i < editors.size(); ++i)
        if ((int) i != sel)
            editors[i]->setVisible (false);
    const int need = ed.naturalHeight (area.getWidth());
    if (need <= area.getHeight())
    {
        if (editorView.getViewedComponent() == &ed)
            editorView.setViewedComponent (nullptr, false);
        if (ed.getParentComponent() != this)
            addChildComponent (ed);
        editorView.setVisible (false);
        ed.setBounds (area);
        ed.setVisible (true);
    }
    else
    {
        // smaller windows: the editor scrolls (medium and compact layout modes)
        editorView.setBounds (area);
        editorView.setViewedComponent (&ed, false);
        ed.setBounds (0, 0, area.getWidth() - editorView.getScrollBarThickness(), need);
        ed.setVisible (true);
        editorView.setVisible (true);
    }
    shownModule = sel;
}

void MasterView::resized()
{
    auto r = getLocalBounds();
    if (mode == Mode::compact)
    {
        spectrum.setVisible (false);
        tonal.setVisible (false);
        loudness.setVisible (false);
        checks.setVisible (false);
        bar.setBounds (r.removeFromTop (44));
        r.removeFromTop (6);
        caretArea = {};
        placeEditor (r);
        return;
    }
    spectrum.setVisible (true);
    const bool column = mode == Mode::full;
    tonal.setVisible (column);
    loudness.setVisible (column);
    checks.setVisible (column);
    if (column)
    {
        const int rw = juce::jlimit (300, 392, r.getWidth() * 31 / 100);
        auto right = r.removeFromRight (rw);
        r.removeFromRight (gap);
        tonal.setBounds (right.removeFromTop (tonal.preferredHeight()));
        right.removeFromTop (gap);
        loudness.setBounds (right.removeFromTop (140));
        right.removeFromTop (gap);
        checks.setBounds (right);
    }
    int need = 0;
    for (auto& e : editors)
        need = std::max (need, e->naturalHeight (r.getWidth()));
    const int specH = juce::jlimit (150, 360, r.getHeight() - gap - barH - caretH - need); // D-064: up to 360
    spectrum.setBounds (r.removeFromTop (specH));
    r.removeFromTop (gap);
    bar.setBounds (r.removeFromTop (barH));
    caretArea = r.removeFromTop (caretH);
    placeEditor (r);
    repaint();
}

void MasterView::paint (juce::Graphics& g)
{
    if (caretArea.isEmpty())
        return;
    // caret under the selected tile
    const float w = (bar.getWidth() - 6.0f * (numModuleCards - 1)) / (float) numModuleCards;
    const float cx = bar.getX() + juce::jlimit (0, numModuleCards - 1, ctx.selectedModule) * (w + 6.0f) + w / 2.0f;
    juce::Path p;
    p.addTriangle (cx - 7.0f, (float) caretArea.getY(), cx + 7.0f, (float) caretArea.getY(), cx, (float) caretArea.getY() + 7.0f);
    g.setColour (juce::Colour (0xff3b6bab)); // mockup v36: the selection blue
    g.fillPath (p);
}

void MasterView::update()
{
    if (ctx.selectedModule != shownModule)
    {
        resized();
        repaint();
    }
    spectrum.update();
    bar.update();
    if (shownModule >= 0)
        editors[(size_t) shownModule]->update();
    if (tonal.isVisible())
    {
        tonal.repaint();
        loudness.repaint();
        checks.repaint();
    }
}
} // namespace mm::ui
