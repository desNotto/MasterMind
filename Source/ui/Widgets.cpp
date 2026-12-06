#include "ui/Widgets.h"

#include "analysis/Checks.h"
#include "state/Parameters.h"
#include "ui/TooltipText.h"

namespace mm::ui
{
// ---- Theme helpers --------------------------------------------------------------------------------
juce::Colour lightColour (int kind)
{
    switch (kind)
    {
        case 0: return col::ok;
        case 1: return col::warn;
        case 2: return col::bad;
        default: return col::info;
    }
}

void drawLight (juce::Graphics& g, juce::Rectangle<float> r, int kind)
{
    // mockup v38 (D-066): a rounded square badge with a soft glow and a dark glyph (still told apart by the glyph)
    const auto c = lightColour (kind);
    r = r.withSizeKeepingCentre (std::min (r.getWidth(), r.getHeight()), std::min (r.getWidth(), r.getHeight()));
    if (kind > 2)
    {
        g.setColour (c);
        g.drawEllipse (r.reduced (0.75f), 1.5f);
        g.setFont (font (r.getHeight() * 0.7f, true));
        g.drawText ("i", r, juce::Justification::centred);
        return;
    }
    const float rad = r.getWidth() * 0.28f;
    g.setColour (c.withAlpha (0.12f));
    g.fillRoundedRectangle (r.expanded (2.5f), rad + 2.5f);
    g.setColour (c.withAlpha (0.2f));
    g.fillRoundedRectangle (r.expanded (1.2f), rad + 1.2f);
    g.setColour (c);
    g.fillRoundedRectangle (r, rad);
    const juce::String glyph = kind == 0 ? juce::String (juce::CharPointer_UTF8 ("\xe2\x9c\x93")) : kind == 1 ? juce::String ("!") : juce::String (juce::CharPointer_UTF8 ("\xe2\x9c\x95"));
    g.setColour (juce::Colour (0xff0b0d10));
    g.setFont (font (r.getHeight() * 0.66f, true));
    g.drawText (glyph, r, juce::Justification::centred);
}

// ---- Look and feel -------------------------------------------------------------------------------
MasterLookAndFeel::MasterLookAndFeel()
{
    setColour (juce::ComboBox::backgroundColourId, col::sunk);
    setColour (juce::ComboBox::textColourId, col::text);
    setColour (juce::ComboBox::outlineColourId, juce::Colour (0xff252a33));
    setColour (juce::ComboBox::arrowColourId, col::text3);
    setColour (juce::PopupMenu::backgroundColourId, col::tipBg);
    setColour (juce::PopupMenu::textColourId, col::tipText);
    setColour (juce::PopupMenu::headerTextColourId, col::tipLabel);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, juce::Colour (0xffd8e4f4));
    setColour (juce::PopupMenu::highlightedTextColourId, col::tipText);
    setColour (juce::TextButton::buttonColourId, col::panel2);
    setColour (juce::TextButton::textColourOffId, col::text);
    setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    setColour (juce::TextEditor::backgroundColourId, col::sunk);
    setColour (juce::TextEditor::textColourId, col::text);
    setColour (juce::TextEditor::outlineColourId, col::line2);
    setColour (juce::TextEditor::focusedOutlineColourId, col::blue);
    setColour (juce::Label::textColourId, col::text);
    setColour (juce::AlertWindow::backgroundColourId, col::panel);
    setColour (juce::AlertWindow::textColourId, col::text);
    setColour (juce::AlertWindow::outlineColourId, col::line2);
    setColour (juce::ScrollBar::thumbColourId, juce::Colour (0xff3a414d));
    setColour (juce::ListBox::backgroundColourId, col::panel);
    setColour (juce::ToggleButton::textColourId, col::text2);
    setColour (juce::ToggleButton::tickColourId, juce::Colours::white);
    setColour (juce::ToggleButton::tickDisabledColourId, col::text3);
}

void MasterLookAndFeel::drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box)
{
    // mockup v36: a sunk field with radius 6 and a thin chevron
    const auto r = juce::Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f);
    g.setColour (box.findColour (juce::ComboBox::backgroundColourId));
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (box.findColour (juce::ComboBox::outlineColourId));
    g.drawRoundedRectangle (r, 6.0f, 1.0f);
    g.setColour (box.findColour (juce::ComboBox::arrowColourId).withMultipliedAlpha (box.isEnabled() ? 1.0f : 0.5f));
    const float ax = (float) w - 11.0f, ay = (float) h * 0.5f;
    juce::Path chevron;
    chevron.startNewSubPath (ax - 3.5f, ay - 1.8f);
    chevron.lineTo (ax, ay + 1.8f);
    chevron.lineTo (ax + 3.5f, ay - 1.8f);
    g.strokePath (chevron, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void MasterLookAndFeel::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    label.setBounds (6, 0, box.getWidth() - 20, box.getHeight());
    label.setFont (getComboBoxFont (box));
    label.setColour (juce::Label::textColourId, box.findColour (juce::ComboBox::textColourId));
}

void MasterLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down)
{
    // mockup v36: radius 6, a soft vertical gradient and a faint top light; on = the selection blue with a crisp edge
    const auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    const bool on = b.getToggleState();
    const auto* mb = dynamic_cast<Btn*> (&b);
    const bool tinted = mb != nullptr && ! mb->onColour.isTransparent();
    const bool monitor = b.getProperties().contains ("monitor") && on;
    juce::Colour top (0xff20242c), bottom (0xff1b1f26), edge (0xff2c313b);
    if (on && ! tinted && ! monitor)
    {
        top = juce::Colour (0xff31578a);
        bottom = col::selBlue;
        edge = juce::Colour (0xff3b6bab);
    }
    else if (on)
    {
        const auto c = monitor ? col::mon : mb->onColour;
        top = c.brighter (0.12f);
        bottom = c;
        edge = c.brighter (0.3f);
    }
    else if (tinted)
    {
        // mockup v38 (D-066): an unpressed S / M / A button is grey, only its letter keeps a hint of the colour
        top = juce::Colour (0xff15181d);
        bottom = juce::Colour (0xff13161b);
        edge = juce::Colour (0xff262a32);
    }
    if (over && ! on)
    {
        top = top.brighter (0.1f);
        bottom = bottom.brighter (0.1f);
    }
    if (down)
    {
        top = top.brighter (0.15f);
        bottom = bottom.brighter (0.15f);
    }
    g.setGradientFill (juce::ColourGradient (top, 0.0f, r.getY(), bottom, 0.0f, r.getBottom(), false));
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (edge);
    g.drawRoundedRectangle (r, 6.0f, 1.0f);
    g.setColour (juce::Colours::white.withAlpha (on ? 0.12f : 0.04f));
    g.drawHorizontalLine (juce::roundToInt (r.getY() + 1.0f), r.getX() + 5.0f, r.getRight() - 5.0f);
}

void MasterLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool)
{
    const auto* mb = dynamic_cast<Btn*> (&b);
    if (mb != nullptr && ! mb->onColour.isTransparent())
    {
        // D-064: dark text on the coloured fill, the colour itself when off
        g.setColour (b.getToggleState() ? juce::Colour (0xff0d0f13)
                                        : mb->onColour.interpolatedWith (col::text3, 0.6f).withAlpha (b.isEnabled() ? 1.0f : 0.45f));
        g.setFont (font (13.0f, true));
        g.drawFittedText (b.getButtonText(), b.getLocalBounds().reduced (2, 0), juce::Justification::centred, 1);
        return;
    }
    g.setColour (b.getToggleState() ? juce::Colours::white : (b.isEnabled() ? col::text2.brighter (0.2f) : col::text3));
    g.setFont (b.getToggleState() ? semibold (13.0f) : font (13.0f));
    g.drawFittedText (b.getButtonText(), b.getLocalBounds().reduced (4, 0), juce::Justification::centred, 1);
}

void MasterLookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int w, int h)
{
    g.fillAll (col::tipBg);
    g.setColour (juce::Colour (0xffc9ced6));
    g.drawRect (0, 0, w, h);
}

void MasterLookAndFeel::drawTickBox (juce::Graphics& g, juce::Component&, float x, float y, float w, float h, bool ticked, bool, bool, bool)
{
    const juce::Rectangle<float> r (x, y, w, h);
    g.setColour (ticked ? col::selBlue : col::sunk);
    g.fillRoundedRectangle (r.reduced (1.0f), 4.0f);
    g.setColour (ticked ? juce::Colour (0xff3b6bab) : juce::Colour (0xff2c313b));
    g.drawRoundedRectangle (r.reduced (1.0f), 4.0f, 1.0f);
    if (ticked)
    {
        g.setColour (juce::Colours::white);
        g.setFont (font (h * 0.8f, true));
        g.drawText (juce::String (juce::CharPointer_UTF8 ("\xe2\x9c\x93")), r, juce::Justification::centred);
    }
}

// ---- Knob ----------------------------------------------------------------------------------------
Knob::Knob (juce::AudioProcessorValueTreeState& state, const juce::String& paramId, const juce::String& l, juce::Colour c, bool bi)
    : apvts (state), id (paramId), label (l), colour (c), bipolar (bi)
{
    param = apvts.getParameter (id);
    jassert (param != nullptr);
    spec = params::find (id);
    autoStep = spec != nullptr ? params::knobStep (*spec) : 0.0f;
    attachment = std::make_unique<juce::ParameterAttachment> (*param, [this] (float) { repaint(); });
    attachment->sendInitialUpdate();
    setRepaintsOnMouseActivity (true);
}

void Knob::rebind (const juce::String& paramId)
{
    id = paramId;
    param = apvts.getParameter (id);
    spec = params::find (id);
    autoStep = spec != nullptr ? params::knobStep (*spec) : 0.0f;
    attachment = std::make_unique<juce::ParameterAttachment> (*param, [this] (float) { repaint(); });
    attachment->sendInitialUpdate();
    repaint();
}

float Knob::valueNorm() const { return param != nullptr ? param->getValue() : 0.0f; }

void Knob::setNorm (float v)
{
    if (param == nullptr)
        return;
    const float plain = snap (param->convertFrom0to1 (juce::jlimit (0.0f, 1.0f, v)));
    attachment->setValueAsPartOfGesture (plain);
    if (onUserChange)
        onUserChange();
}

float Knob::snap (float plain) const
{
    const float s = step();
    if (s <= 0.0f || param == nullptr)
        return plain;
    const auto range = param->getNormalisableRange();
    if (plain <= range.start || plain >= range.end) // the ends stay reachable (e.g. 0.5 ms, 0.1 Q)
        return juce::jlimit (range.start, range.end, plain);
    return juce::jlimit (range.start, range.end, std::round (plain / s) * s);
}

juce::String Knob::valueText() const
{
    if (param == nullptr)
        return {};
    const float plain = param->convertFrom0to1 (valueNorm());
    if (formatter)
        return formatter (plain);
    if (spec != nullptr && step() > 0.0f)
        return params::formatStepped (*spec, plain, step());
    return param->getCurrentValueAsText();
}

void Knob::resized()
{
    valueArea = getLocalBounds().withTrimmedTop ((int) dial + 2).removeFromTop (16);
}

void Knob::updateMeter()
{
    if (! meterLevel || param == nullptr)
        return;
    const float v = meterLevel();
    const auto range = param->getNormalisableRange();
    float next = shownLevel;
    if (std::isnan (v))
        next = std::numeric_limits<float>::quiet_NaN();
    else
    {
        const float span = range.end - range.start;
        const float clamped = juce::jlimit (range.start, range.end, v);
        // fast rise, slow fall (about 20 % of the scale per second at 30 Hz)
        next = std::isnan (shownLevel) || clamped > shownLevel || meterInverse ? clamped : std::max (clamped, shownLevel - span * 0.007f);
    }
    const bool changed = std::isnan (next) != std::isnan (shownLevel) || (! std::isnan (next) && std::abs (next - shownLevel) > 1.0e-4f);
    shownLevel = next;
    if (changed)
        repaint();
}

void Knob::paint (juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    if (isMouseOverOrDragging() || hovered)
    {
        g.setColour (juce::Colour (0xff262b34));
        g.fillRoundedRectangle (b.reduced (1.0f), 6.0f);
    }
    const bool ring = hasRing();
    // with a signal ring the dial is drawn smaller so that the ring fits the same footprint
    const float s = ring ? dial - 5.0f : dial;
    const float cx = b.getCentreX(), cy = 2.0f + dial / 2;
    float r = s / 2 - 3;
    const float v = valueNorm();
    const float a = juce::degreesToRadians (-135.0f + 270.0f * v);
    const float a0 = juce::degreesToRadians (-135.0f), a1 = juce::degreesToRadians (135.0f), aMid = 0.0f;

    if (ring && param != nullptr)
    {
        // outer ring: the live signal on the threshold scale (green below, red above the threshold)
        const float rr = r + 4.5f, mw = 2.5f;
        juce::Path back;
        back.addCentredArc (cx, cy, rr, rr, 0.0f, a0, a1, true);
        g.setColour (juce::Colour (0xff20252d));
        g.strokePath (back, juce::PathStrokeType (mw));
        if (! std::isnan (shownLevel))
        {
            const float ln = param->convertTo0to1 (shownLevel);
            const float la = juce::degreesToRadians (-135.0f + 270.0f * ln);
            const auto seg = [&] (float from, float to, juce::Colour c)
            {
                if (to - from < 0.01f)
                    return;
                juce::Path p;
                p.addCentredArc (cx, cy, rr, rr, 0.0f, from, to, true);
                g.setColour (c);
                g.strokePath (p, juce::PathStrokeType (mw));
            };
            if (meterInverse)
                seg (a0, la, la < a ? col::bad : col::ok);
            else
            {
                seg (a0, std::min (la, a), col::ok);
                seg (a, la, col::bad);
            }
        }
        g.setColour (juce::Colours::white);
        g.drawLine (cx + (rr - mw / 2 - 1) * std::sin (a), cy - (rr - mw / 2 - 1) * std::cos (a), cx + (rr + mw / 2 + 1) * std::sin (a), cy - (rr + mw / 2 + 1) * std::cos (a), 1.5f);
    }

    // mockup v38 (D-066): eleven ticks around the dial (lit in the knob colour inside the value arc), a thick track
    // with round ends, the value arc with a soft glow, a soft cap and a white pointer
    const float rArc = ring ? r : (s / 2.0f + 1.0f) / 1.33f;
    const float sw = std::max (3.0f, rArc * 0.18f);
    const float from = bipolar ? aMid : a0, lo = std::min (from, a), hi = std::max (from, a);
    const bool hasArc = hi - lo > 0.01f;
    const auto kc = isEnabled() ? colour : colour.withAlpha (0.4f);
    if (! ring)
        for (int i = 0; i <= 10; ++i)
        {
            const float ta = a0 + (a1 - a0) * (float) i / 10.0f;
            const bool lit = hasArc && ta >= lo - 0.01f && ta <= hi + 0.01f;
            const bool major = i % 5 == 0;
            const float t0 = rArc * (major ? 1.21f : 1.25f), t1 = rArc * 1.33f;
            g.setColour (lit ? kc.withAlpha (0.85f) : juce::Colour (0xff363c48));
            g.drawLine (cx + t0 * std::sin (ta), cy - t0 * std::cos (ta), cx + t1 * std::sin (ta), cy - t1 * std::cos (ta), major ? 1.5f : 1.1f);
        }
    juce::Path track;
    track.addCentredArc (cx, cy, rArc, rArc, 0.0f, a0, a1, true);
    g.setColour (juce::Colour (0xff262b34));
    g.strokePath (track, juce::PathStrokeType (sw, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    if (hasArc)
    {
        juce::Path arc;
        arc.addCentredArc (cx, cy, rArc, rArc, 0.0f, lo, hi, true);
        if (isEnabled())
        {
            g.setColour (kc.withAlpha (0.12f));
            g.strokePath (arc, juce::PathStrokeType (sw + 5.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setColour (kc.withAlpha (0.22f));
            g.strokePath (arc, juce::PathStrokeType (sw + 2.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        g.setColour (kc);
        g.strokePath (arc, juce::PathStrokeType (sw, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    r = rArc;

    const float capR = r * 0.68f;
    const auto cap = juce::Rectangle<float> (capR * 2, capR * 2).withCentre ({ cx, cy });
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.fillEllipse (cap.translated (0.0f, 1.5f).expanded (0.5f));
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff323844), 0.0f, cap.getY(), juce::Colour (0xff1a1e25), 0.0f, cap.getBottom(), false));
    g.fillEllipse (cap);
    g.setColour (juce::Colours::white.withAlpha (0.08f));
    g.drawEllipse (cap.reduced (0.5f), 1.0f);
    const float p0 = r * 0.24f, p1 = r * 0.58f;
    juce::Path pointer;
    pointer.startNewSubPath (cx + p0 * std::sin (a), cy - p0 * std::cos (a));
    pointer.lineTo (cx + p1 * std::sin (a), cy - p1 * std::cos (a));
    g.setColour (isEnabled() ? juce::Colours::white : col::text3);
    g.strokePath (pointer, juce::PathStrokeType (std::max (2.0f, r * 0.11f), juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const auto text = textOverride ? textOverride() : valueText();
    g.setFont (semibold (12.5f));
    g.setColour (col::text);
    g.drawText (text, juce::Rectangle<float> (0, dial + 3, b.getWidth(), 15), juce::Justification::centred, false);
    g.setFont (font (12.0f));
    g.setColour (col::text3);
    g.drawText (label, juce::Rectangle<float> (0, dial + 18, b.getWidth(), 14), juce::Justification::centred, false);
}

void Knob::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
    {
        if (menuItems.empty())
        {
            showEditor();
            return;
        }
        juce::PopupMenu m;
        m.addItem (1, "Type a value...");
        for (size_t i = 0; i < menuItems.size(); ++i)
            m.addItem ((int) i + 2, menuItems[i].text, true, menuItems[i].ticked ? menuItems[i].ticked() : false);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this), [safe = juce::Component::SafePointer<Knob> (this)] (int r)
        {
            if (safe == nullptr || r <= 0)
                return;
            if (r == 1)
                safe->showEditor();
            else if (r - 2 < (int) safe->menuItems.size() && safe->menuItems[(size_t) r - 2].action)
                safe->menuItems[(size_t) r - 2].action();
            safe->repaint();
        });
        return;
    }
    lastDrag = e.position;
    dragging = true;
    dragNorm = valueNorm();
    attachment->beginGesture();
    if (onHold)
        onHold (true);
}

void Knob::mouseDrag (const juce::MouseEvent& e)
{
    if (! dragging)
        return;
    const float sens = e.mods.isShiftDown() ? 0.0008f : 0.005f; // Shift: fine adjustment
    const float delta = ((lastDrag.y - e.position.y) + (e.position.x - lastDrag.x) * 0.5f) * sens;
    lastDrag = e.position;
    // accumulate unrounded, so that whole-number steps still follow slow drags
    dragNorm = juce::jlimit (0.0f, 1.0f, dragNorm + delta);
    setNorm (dragNorm);
}

void Knob::mouseUp (const juce::MouseEvent&)
{
    if (dragging)
    {
        attachment->endGesture();
        if (onHold)
            onHold (false);
    }
    dragging = false;
}

void Knob::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (valueArea.contains (e.getPosition()))
    {
        showEditor();
        return;
    }
    if (param != nullptr) // double-click resets to default
    {
        attachment->beginGesture();
        attachment->setValueAsPartOfGesture (param->convertFrom0to1 (param->getDefaultValue()));
        attachment->endGesture();
    }
}

void Knob::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const float dir = (w.deltaY > 0 ? 1.0f : -1.0f) * (w.isReversed ? -1.0f : 1.0f);
    attachment->beginGesture();
    if (spec != nullptr && ! spec->snapValues.empty() && param != nullptr)
    {
        // a parameter with its own values (D-052): one notch, one value
        const auto& vals = spec->snapValues;
        const float now = param->convertFrom0to1 (valueNorm());
        size_t i = 0;
        for (size_t k = 1; k < vals.size(); ++k)
            if (std::abs (vals[k] - now) < std::abs (vals[i] - now))
                i = k;
        const int j = juce::jlimit (0, (int) vals.size() - 1, (int) i + (dir > 0.0f ? 1 : -1));
        attachment->setValueAsPartOfGesture (vals[(size_t) j]);
        if (onUserChange)
            onUserChange();
    }
    else if (step() > 0.0f && param != nullptr)
    {
        // a wheel notch moves about 2 % of the travel, rounded to the step, and never less than one
        // step; Shift moves exactly one step
        const auto range = param->getNormalisableRange();
        const float now = param->convertFrom0to1 (valueNorm());
        float next = e.mods.isShiftDown() ? now + dir * step() : snap (param->convertFrom0to1 (juce::jlimit (0.0f, 1.0f, valueNorm() + 0.02f * dir)));
        if ((next - now) * dir < step() * 0.5f)
            next = now + dir * step();
        next = snap (juce::jlimit (range.start, range.end, next));
        attachment->setValueAsPartOfGesture (next);
        if (onUserChange)
            onUserChange();
    }
    else
        setNorm (valueNorm() + (e.mods.isShiftDown() ? 0.002f : 0.02f) * dir);
    attachment->endGesture();
}

void Knob::showEditor()
{
    if (param == nullptr)
        return;
    editor = std::make_unique<juce::TextEditor>();
    addAndMakeVisible (*editor);
    editor->setBounds (valueArea.expanded (2, 1));
    editor->setFont (font (12.5f));
    editor->setJustification (juce::Justification::centred);
    editor->setText (valueText().retainCharacters ("0123456789.-+" + minusSign()).replace (minusSign(), "-"), false);
    editor->selectAll();
    editor->grabKeyboardFocus();
    auto commit = [this]
    {
        if (editor == nullptr)
            return;
        const auto text = editor->getText().replace (minusSign(), "-");
        auto value = text.getFloatValue();
        if (valueText().containsIgnoreCase ("kHz") && ! text.containsIgnoreCase ("hz"))
            value *= 1000.0f;
        if (text.isNotEmpty())
        {
            attachment->beginGesture();
            const auto plain = snap (param->getNormalisableRange().snapToLegalValue (value));
            attachment->setValueAsPartOfGesture (plain);
            attachment->endGesture();
        }
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<Knob> (this)] { if (safe) safe->editor.reset(); });
    };
    editor->onReturnKey = commit;
    editor->onFocusLost = commit;
    editor->onEscapeKey = [this] { juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<Knob> (this)] { if (safe) safe->editor.reset(); }); };
}

// ---- Buttons, dropdowns, segmented, LED ---------------------------------------------------------------
Btn::Btn (const juce::String& text, bool toggle) : juce::TextButton (text)
{
    setClickingTogglesState (toggle);
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void Btn::attach (juce::AudioProcessorValueTreeState& state, const juce::String& paramId)
{
    setClickingTogglesState (true);
    attachment = std::make_unique<juce::ButtonParameterAttachment> (*state.getParameter (paramId), *this);
}

Dropdown::Dropdown() { setMouseCursor (juce::MouseCursor::PointingHandCursor); }

void Dropdown::attach (juce::AudioProcessorValueTreeState& state, const juce::String& paramId)
{
    auto* p = state.getParameter (paramId);
    clear (juce::dontSendNotification);
    addItemList (p->getAllValueStrings(), 1);
    attachment = std::make_unique<juce::ComboBoxParameterAttachment> (*p, *this);
}

// ---- Model picker (D-064) ----------------------------------------------------------------------------
ModelPicker::ModelPicker (juce::AudioProcessorValueTreeState& state, const juce::String& paramId, juce::Colour c) : colour (c)
{
    auto* p = state.getParameter (paramId);
    names = p->getAllValueStrings();
    attachment = std::make_unique<juce::ParameterAttachment> (*p, [this] (float v) { selected = juce::roundToInt (v); repaint(); });
    attachment->sendInitialUpdate();
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

int ModelPicker::cellAt (float x) const
{
    const int n = std::max (1, names.size());
    return juce::jlimit (0, n - 1, (int) (x / std::max (1.0f, (float) getWidth()) * (float) n));
}

void ModelPicker::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (col::sunk);
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (col::line);
    g.drawRoundedRectangle (r, 6.0f, 1.0f);
    const int n = std::max (1, names.size());
    const float cw = r.getWidth() / (float) n;
    const auto f = font (11.0f);
    bool fits = showNames && r.getHeight() >= 34.0f;
    for (const auto& name : names)
        fits = fits && juce::GlyphArrangement::getStringWidth (f, name) + 6.0f <= cw;
    for (int i = 0; i < n; ++i)
    {
        auto cell = juce::Rectangle<float> (r.getX() + (float) i * cw, r.getY(), cw, r.getHeight()).reduced (2.0f);
        const bool sel = i == selected;
        if (sel)
        {
            g.setColour (colour.withAlpha (0.18f));
            g.fillRoundedRectangle (cell, 4.5f);
            g.setColour (colour.withAlpha (0.85f));
            g.drawRoundedRectangle (cell.reduced (0.5f), 4.5f, 1.2f);
        }
        else if (i == hover)
        {
            g.setColour (col::panel2.brighter (0.05f));
            g.fillRoundedRectangle (cell, 4.5f);
        }
        const auto ic = sel ? colour : (i == hover ? col::text2 : col::text3);
        if (fits)
        {
            auto iconArea = cell.withTrimmedBottom (13.0f);
            const float s = std::min (iconArea.getHeight() - 2.0f, std::min (cell.getWidth() - 6.0f, 20.0f));
            drawModelIcon (g, names[i], iconArea.withSizeKeepingCentre (s, s).translated (0.0f, 1.0f), ic);
            g.setColour (sel ? col::text : col::text3);
            g.setFont (f);
            g.drawText (names[i], cell.removeFromBottom (14.0f), juce::Justification::centred, false);
        }
        else
        {
            const float s = std::min (cell.getHeight() - 4.0f, std::min (cell.getWidth() - 4.0f, 18.0f));
            drawModelIcon (g, names[i], cell.withSizeKeepingCentre (s, s), ic);
        }
        if (i > 0 && ! sel && i - 1 != selected)
        {
            g.setColour (col::line);
            g.fillRect (r.getX() + (float) i * cw - 0.5f, r.getY() + 7.0f, 1.0f, r.getHeight() - 14.0f);
        }
    }
}

void ModelPicker::mouseDown (const juce::MouseEvent& e)
{
    const int i = cellAt (e.position.x);
    if (i != selected)
        attachment->setValueAsCompleteGesture ((float) i);
}

void ModelPicker::mouseMove (const juce::MouseEvent& e)
{
    const int i = cellAt (e.position.x);
    if (i != hover)
    {
        hover = i;
        getProperties().set ("model", names[i]); // the tooltip names the cell under the mouse
        repaint();
    }
}

void ModelPicker::mouseExit (const juce::MouseEvent&)
{
    hover = -1;
    repaint();
}

void drawModelIcon (juce::Graphics& g, const juce::String& name, juce::Rectangle<float> r, juce::Colour c)
{
    const float w = r.getWidth(), h = r.getHeight(), x = r.getX(), y = r.getY();
    const float lw = std::max (1.2f, w / 13.0f);
    const juce::PathStrokeType st (lw, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    g.setColour (c);
    juce::Path p;
    if (name == "Tube")
    {
        // a vacuum tube: the glass with a round top, the base and the pins, a glowing filament
        p.startNewSubPath (x + 0.25f * w, y + 0.72f * h);
        p.lineTo (x + 0.25f * w, y + 0.32f * h);
        p.addCentredArc (x + 0.5f * w, y + 0.32f * h, 0.25f * w, 0.25f * w, 0.0f, -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi, false);
        p.lineTo (x + 0.75f * w, y + 0.72f * h);
        g.strokePath (p, st);
        g.fillRoundedRectangle (x + 0.2f * w, y + 0.72f * h, 0.6f * w, 0.1f * h, 1.0f);
        for (float px : { 0.35f, 0.5f, 0.65f })
            g.drawLine (x + px * w, y + 0.82f * h, x + px * w, y + 0.95f * h, lw * 0.8f);
        juce::Path fil;
        fil.startNewSubPath (x + 0.4f * w, y + 0.62f * h);
        fil.lineTo (x + 0.4f * w, y + 0.42f * h);
        fil.lineTo (x + 0.5f * w, y + 0.32f * h);
        fil.lineTo (x + 0.6f * w, y + 0.42f * h);
        fil.lineTo (x + 0.6f * w, y + 0.62f * h);
        g.strokePath (fil, juce::PathStrokeType (lw * 0.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    else if (name == "Tape")
    {
        // two reels and the tape between them
        const float rr = 0.2f * w;
        for (float cx : { 0.28f, 0.72f })
        {
            g.drawEllipse (x + cx * w - rr, y + 0.42f * h - rr, 2.0f * rr, 2.0f * rr, lw);
            g.fillEllipse (x + cx * w - 0.05f * w, y + 0.42f * h - 0.05f * w, 0.1f * w, 0.1f * w);
        }
        p.startNewSubPath (x + 0.28f * w, y + 0.42f * h + rr);
        p.lineTo (x + 0.4f * w, y + 0.85f * h);
        p.lineTo (x + 0.6f * w, y + 0.85f * h);
        p.lineTo (x + 0.72f * w, y + 0.42f * h + rr);
        g.strokePath (p, st);
    }
    else if (name == "Transformer")
    {
        // two windings on an iron core
        g.drawLine (x + 0.46f * w, y + 0.1f * h, x + 0.46f * w, y + 0.9f * h, lw);
        g.drawLine (x + 0.54f * w, y + 0.1f * h, x + 0.54f * w, y + 0.9f * h, lw);
        for (int side = 0; side < 2; ++side)
        {
            juce::Path coil;
            const float cx = side == 0 ? x + 0.36f * w : x + 0.64f * w;
            const float dir = side == 0 ? -1.0f : 1.0f;
            coil.startNewSubPath (cx, y + 0.12f * h);
            for (int k = 0; k < 3; ++k)
            {
                const float y0 = y + (0.12f + 0.25f * (float) k) * h;
                coil.cubicTo (cx + dir * 0.26f * w, y0, cx + dir * 0.26f * w, y0 + 0.25f * h, cx, y0 + 0.25f * h);
            }
            g.strokePath (coil, st);
        }
    }
    else if (name == "Diode")
    {
        // the diode symbol: a triangle against a bar, the wire through it
        g.drawLine (x + 0.06f * w, y + 0.5f * h, x + 0.94f * w, y + 0.5f * h, lw);
        p.addTriangle (x + 0.3f * w, y + 0.24f * h, x + 0.3f * w, y + 0.76f * h, x + 0.64f * w, y + 0.5f * h);
        g.fillPath (p);
        g.drawLine (x + 0.68f * w, y + 0.22f * h, x + 0.68f * w, y + 0.78f * h, lw * 1.3f);
    }
    else
    {
        // a wave: Clean a sine, Warm rounded, Growl clipped with an edge
        const bool warm = name == "Warm", growl = name == "Growl";
        for (int k = 0; k <= 40; ++k)
        {
            const float t = (float) k / 40.0f;
            float v = std::sin (t * juce::MathConstants<float>::twoPi);
            if (warm)
                v = std::tanh (2.2f * v) / std::tanh (2.2f) * (v > 0.0f ? 1.0f : 0.75f);
            if (growl)
                v = juce::jlimit (-0.7f, 0.7f, 1.6f * v + 0.25f * std::sin (t * 5.0f * juce::MathConstants<float>::twoPi)) / 0.7f;
            const float px = x + (0.08f + 0.84f * t) * w, py = y + (0.5f - 0.36f * v) * h;
            k == 0 ? p.startNewSubPath (px, py) : p.lineTo (px, py);
        }
        g.strokePath (p, st);
    }
}

Segmented::Segmented (juce::StringArray opts) : options (std::move (opts)) { setMouseCursor (juce::MouseCursor::PointingHandCursor); }

void Segmented::attach (juce::AudioProcessorValueTreeState& state, const juce::String& paramId)
{
    auto* p = state.getParameter (paramId);
    attachment = std::make_unique<juce::ParameterAttachment> (*p, [this] (float v) { selected = juce::roundToInt (v); repaint(); });
    attachment->sendInitialUpdate();
    onChange = [this] (int i) { attachment->setValueAsCompleteGesture ((float) i); };
}

void Segmented::setSelected (int index, bool notify)
{
    selected = juce::jlimit (0, options.size() - 1, index);
    repaint();
    if (notify && onChange)
        onChange (selected);
}

int Segmented::preferredWidth (float px) const
{
    int w = 0;
    const auto f = font (px);
    for (const auto& o : options)
        w += juce::roundToInt (juce::GlyphArrangement::getStringWidth (f, o)) + 18;
    return w;
}

void Segmented::paint (juce::Graphics& g)
{
    // mockup v36: a sunk tray (radius 8) with raised cells (radius 6) inside a 2 px padding
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    const float rad = std::min (8.0f, r.getHeight() * 0.5f);
    g.setColour (col::sunk);
    g.fillRoundedRectangle (r, rad);
    g.setColour (juce::Colour (0xff232831));
    g.drawRoundedRectangle (r, rad, 1.0f);
    const auto f = font (13.0f);
    const auto onCell = [&g] (juce::Rectangle<float> c)
    {
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff31578a), 0.0f, c.getY(), col::selBlue, 0.0f, c.getBottom(), false));
        g.fillRoundedRectangle (c, 6.0f);
        g.setColour (juce::Colour (0xff3b6bab));
        g.drawRoundedRectangle (c.reduced (0.5f), 6.0f, 1.0f);
        g.setColour (juce::Colours::white.withAlpha (0.12f));
        g.drawHorizontalLine (juce::roundToInt (c.getY() + 1.0f), c.getX() + 5.0f, c.getRight() - 5.0f);
    };
    const auto all = cells();
    float total = 0.0f;
    std::vector<float> widths;
    for (const auto& o : all)
    {
        widths.push_back (juce::GlyphArrangement::getStringWidth (f, o) + 18.0f);
        total += widths.back();
    }
    const float scale = r.getWidth() / std::max (1.0f, total);
    float x = r.getX();
    for (int i = 0; i < all.size(); ++i)
    {
        const float w = widths[(size_t) i] * scale;
        const juce::Rectangle<float> cell (x, r.getY(), w, r.getHeight());
        const bool action = i >= options.size();
        if (action)
        {
            // the joined action cell: a raised key, pressed (blue) while the mouse is down
            if (actionDown)
                onCell (cell.reduced (2.0f));
            else
            {
                g.setColour (juce::Colour (0xff1f232b));
                g.fillRoundedRectangle (cell.reduced (2.0f), 6.0f);
                g.setColour (juce::Colour (0xff2c313b));
                g.drawRoundedRectangle (cell.reduced (2.5f), 6.0f, 1.0f);
            }
        }
        else if (i == selected)
            onCell (cell.reduced (2.0f));
        if (i > 0 && ! action && i != selected && i - 1 != selected)
        {
            g.setColour (juce::Colour (0xff232831));
            g.drawVerticalLine ((int) x, r.getY() + 6, r.getBottom() - 6);
        }
        g.setColour (action ? (isEnabled() ? col::text : col::text3) : (i == selected ? juce::Colours::white : (isEnabled() ? col::text2 : col::text3)));
        g.setFont (i == selected && ! action ? semibold (13.0f) : f);
        g.drawText (all[i], cell, juce::Justification::centred, false);
        x += w;
    }
}

int Segmented::cellAt (float px) const
{
    const auto f = font (13.0f);
    const auto all = cells();
    float total = 0.0f;
    for (const auto& o : all)
        total += juce::GlyphArrangement::getStringWidth (f, o) + 18.0f;
    const float scale = (float) getWidth() / std::max (1.0f, total);
    float x = 0.0f;
    for (int i = 0; i < all.size(); ++i)
    {
        x += (juce::GlyphArrangement::getStringWidth (f, all[i]) + 18.0f) * scale;
        if (px < x)
            return i;
    }
    return all.size() - 1;
}

void Segmented::mouseDown (const juce::MouseEvent& e)
{
    if (! isEnabled())
        return;
    const int i = cellAt (e.position.x);
    if (i >= options.size())
    {
        actionDown = true;
        repaint();
        if (onAction)
            onAction();
        juce::Timer::callAfterDelay (150, [safe = juce::Component::SafePointer<Segmented> (this)]
        {
            if (safe != nullptr)
            {
                safe->actionDown = false;
                safe->repaint();
            }
        });
        return;
    }
    setSelected (i);
}

void Segmented::mouseMove (const juce::MouseEvent& e)
{
    if (actionText.isEmpty())
        return;
    if (mainTip.isEmpty())
        mainTip = getProperties()[tipProperty].toString();
    setTip (*this, cellAt (e.position.x) >= options.size() ? actionTip : mainTip);
}

Led::Led (juce::AudioProcessorValueTreeState& state, const juce::String& paramId)
{
    attachment = std::make_unique<juce::ParameterAttachment> (*state.getParameter (paramId), [this] (float v) { on = v >= 0.5f; repaint(); });
    attachment->sendInitialUpdate();
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void Led::paint (juce::Graphics& g)
{
    const auto c = getLocalBounds().toFloat().getCentre();
    const juce::Rectangle<float> r (c.x - 3.5f, c.y - 3.5f, 7.0f, 7.0f);
    // mockup v36: a soft glow and a thin ring when on
    if (on)
    {
        g.setColour (col::ok.withAlpha (0.18f));
        g.fillEllipse (r.expanded (4.0f));
        g.setColour (col::ok.withAlpha (0.2f));
        g.drawEllipse (r.expanded (2.0f), 1.5f);
    }
    g.setColour (on ? col::ok : juce::Colour (0xff3a404b));
    g.fillEllipse (r);
    if (on)
    {
        g.setColour (juce::Colours::white.withAlpha (0.35f));
        g.fillEllipse (r.reduced (2.2f).translated (-0.6f, -0.8f));
    }
}

void Led::mouseDown (const juce::MouseEvent&) { attachment->setValueAsCompleteGesture (on ? 0.0f : 1.0f); }

void drawIcon (juce::Graphics& g, Icon icon, juce::Rectangle<float> box, juce::Colour colour)
{
    // the paths of the mockup (viewBox 16 x 16, stroke 1.6, round caps)
    juce::Path p;
    const auto line = [&p] (float x0, float y0, float x1, float y1) { p.startNewSubPath (x0, y0); p.lineTo (x1, y1); };
    const auto circle = [&p] (float cx, float cy, float r) { p.addEllipse (cx - r, cy - r, 2 * r, 2 * r); };
    switch (icon)
    {
        case Icon::spectrum: line (2, 13, 2, 9); line (5, 13, 5, 5); line (8, 13, 8, 7); line (11, 13, 11, 3); line (14, 13, 14, 8); break;
        case Icon::tonal: line (3, 4, 13, 4); line (3, 8, 13, 8); line (3, 12, 13, 12); circle (6, 4, 1.4f); circle (10, 8, 1.4f); circle (7, 12, 1.4f); break;
        case Icon::loudness: line (2, 12, 2, 9); line (5, 12, 5, 6); line (8, 12, 8, 4); line (11, 12, 11, 7); line (14, 12, 14, 10); line (2, 14.5f, 14, 14.5f); break;
        case Icon::checks:
            p.startNewSubPath (8, 1.8f); p.lineTo (13.5f, 4); p.lineTo (13.5f, 8); p.cubicTo (13.5f, 11, 11, 13.3f, 8, 14.2f); p.cubicTo (5, 13.3f, 2.5f, 11, 2.5f, 8);
            p.lineTo (2.5f, 4); p.closeSubPath(); p.startNewSubPath (5.6f, 8); p.lineTo (7.3f, 9.7f); p.lineTo (10.5f, 6.4f); break;
        case Icon::lowEnd: p.startNewSubPath (1.5f, 9); p.cubicTo (3.5f, 3, 5.5f, 3, 7.5f, 9); p.cubicTo (9.5f, 15, 11.5f, 15, 14.5f, 6); break;
        case Icon::stereo: circle (6, 8, 4.5f); circle (10, 8, 4.5f); break;
        case Icon::spectrogram: p.addRoundedRectangle (2.0f, 2.5f, 12.0f, 11.0f, 2.0f); line (5, 11, 5, 8); line (8, 11, 8, 5); line (11, 11, 11, 7); break;
        case Icon::references: p.startNewSubPath (3, 3); p.lineTo (10, 3); p.lineTo (13, 6); p.lineTo (13, 13); p.lineTo (3, 13); p.closeSubPath(); line (6, 8, 10, 8); line (6, 10.5f, 10, 10.5f); break;
        case Icon::wave: p.startNewSubPath (1.5f, 8); p.cubicTo (3, 3, 4.5f, 3, 6, 8); p.cubicTo (7.5f, 13, 9, 13, 10.5f, 8); p.cubicTo (12, 3, 13.5f, 3, 14.5f, 6); break;
        case Icon::match: circle (8, 8, 5.5f); line (8, 4.5f, 8, 8); p.lineTo (10.5f, 9.5f); break;
        case Icon::none: return;
    }
    p.applyTransform (juce::AffineTransform::scale (box.getWidth() / 16.0f, box.getHeight() / 16.0f).translated (box.getX(), box.getY()));
    g.setColour (colour);
    g.strokePath (p, juce::PathStrokeType (1.6f * box.getWidth() / 16.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

juce::Rectangle<int> paintPanelHeader (juce::Graphics& g, juce::Rectangle<int> panel, const juce::String& title, const juce::String& sub, int reserveRight, Icon icon)
{
    auto head = panel.removeFromTop (32);
    // mockup v36: the divider under the title fades out at both ends
    const float y0 = (float) head.getBottom() - 1.0f, x0 = (float) head.getX() + 1.0f, x1 = (float) head.getRight() - 1.0f;
    juce::ColourGradient fade (col::line.withAlpha (0.0f), x0, y0, col::line.withAlpha (0.0f), x1, y0, false);
    fade.addColour (0.06, col::line);
    fade.addColour (0.94, col::line);
    g.setGradientFill (fade);
    g.fillRect (x0, y0, x1 - x0, 1.0f);
    auto t = head.reduced (12, 0);
    if (icon != Icon::none)
    {
        drawIcon (g, icon, juce::Rectangle<float> (14.0f, 14.0f).withCentre ({ (float) t.getX() + 7.0f, (float) t.getCentreY() }), juce::Colour (0xff8b93a1));
        t.removeFromLeft (21);
    }
    g.setColour (juce::Colour (0xffeef0f3));
    g.setFont (semibold (14.0f));
    const int tw = juce::roundToInt (juce::GlyphArrangement::getStringWidth (semibold (14.0f), title)) + 8;
    g.drawText (title, t.removeFromLeft (tw), juce::Justification::centredLeft, false);
    if (sub.isNotEmpty())
    {
        g.setColour (col::text3);
        g.setFont (font (12.5f));
        g.drawText (sub, t.withTrimmedRight (reserveRight), juce::Justification::centredLeft, true);
    }
    return panel;
}

// ---- Tip card (D-058, mockup v26) ---------------------------------------------------------------------
void TipCard::setContent (TipContent c, Style s)
{
    content = std::move (c);
    style = s;
    repaint();
}

int TipCard::heightFor (int width) const
{
    return layout (nullptr, juce::Rectangle<float> (0.0f, 0.0f, (float) width, 10000.0f));
}

int TipCard::layout (juce::Graphics* g, juce::Rectangle<float> area) const
{
    using tips::u;
    const float fs = 12.5f;
    const bool inl = style == Style::inline_;
    float y = area.getY();
    const auto text = [&] (const juce::String& t, const juce::Font& f, juce::Colour c, float x, float w) -> float
    {
        if (t.isEmpty() || w <= 4.0f)
            return 0.0f;
        juce::AttributedString as;
        as.append (t, f, c);
        as.setLineSpacing (1.5f);
        juce::TextLayout tl;
        tl.createLayout (as, w);
        if (g != nullptr)
            tl.draw (*g, { x, y, w, tl.getHeight() + 1.0f });
        return std::ceil (tl.getHeight());
    };
    const float padX = inl ? 12.0f : 14.0f;
    const float x0 = area.getX() + padX, w0 = area.getWidth() - 2.0f * padX;
    if (! inl && content.title.isNotEmpty())
    {
        // header: "Module - Control" and the band in grey
        y += 10.0f;
        juce::AttributedString as;
        as.append (content.title, semibold (13.5f), col::text);
        if (content.sub.isNotEmpty())
            as.append ("   " + content.sub, font (11.5f), col::text3);
        juce::TextLayout tl;
        tl.createLayout (as, w0);
        if (g != nullptr)
            tl.draw (*g, { x0, y, w0, tl.getHeight() + 1.0f });
        y += std::ceil (tl.getHeight()) + 9.0f;
        if (g != nullptr)
        {
            g->setColour (col::line);
            g->fillRect (area.getX(), y, area.getWidth(), 1.0f);
        }
        y += 1.0f;
    }
    y += inl ? 7.0f : 10.0f;
    const auto label = [&] (const juce::String& t, juce::Colour c)
    {
        y += text (t, semibold (fs), c, x0, w0);
    };
    bool first = true;
    const auto gap = [&] { if (! first) y += 7.0f; first = false; };
    if (content.status.isNotEmpty())
    {
        gap();
        y += text (content.status, font (fs), col::bad, x0, w0);
    }
    if (content.description.isNotEmpty())
    {
        gap();
        label (u ("Описание"), col::text2);
        y += 2.0f + text (content.description, font (fs), inl ? col::text2 : col::text, x0, w0);
    }
    if (content.start.isNotEmpty() || ! content.rows.empty())
    {
        gap();
        label (u ("Совет"), col::orange);
        if (content.start.isNotEmpty())
            y += 2.0f + text (content.start, font (fs), content.startWarning ? col::bad : col::text, x0, w0);
        // rows: "▲ Больше", "▼ Меньше", "● Вкл", "○ Выкл" or an option name, then the text
        std::vector<std::pair<juce::String, juce::Colour>> labels;
        float lw = 0.0f;
        for (const auto& [l, t] : content.rows)
        {
            juce::String s = l;
            juce::Colour c = col::text2;
            if (l == "+") { s = u ("▲ Больше"); c = col::ok; }
            else if (l == "-") { s = u ("▼ Меньше"); c = col::blue; }
            else if (l == "on") { s = u ("● Вкл"); c = col::ok; }
            else if (l == "off") { s = u ("○ Выкл"); c = col::blue; }
            labels.push_back ({ s, c });
            lw = std::max (lw, juce::GlyphArrangement::getStringWidth (semibold (fs), s));
        }
        lw = juce::jlimit (56.0f, w0 * 0.42f, lw + 10.0f);
        for (size_t i = 0; i < content.rows.size(); ++i)
        {
            y += 4.0f;
            const float hl = text (labels[i].first, semibold (fs), labels[i].second, x0, lw);
            const float ht = text (content.rows[i].second, font (fs), col::text, x0 + lw, w0 - lw);
            y += std::max (hl, ht);
        }
    }
    y += inl ? 8.0f : 12.0f;
    return juce::roundToInt (y - area.getY());
}

void TipCard::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    if (style == Style::floating)
    {
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.fillRoundedRectangle (r.reduced (2.0f).translated (0.0f, 4.0f), 8.0f);
        r = r.reduced (2.0f);
    }
    if (style == Style::inline_)
    {
        g.setColour (col::panel2.brighter (0.04f));
        g.fillRoundedRectangle (r, 5.0f);
        g.setColour (col::orange);
        g.fillRect (r.removeFromLeft (2.0f));
    }
    else
    {
        g.setColour (col::panel);
        g.fillRoundedRectangle (r, 8.0f);
        g.setColour (col::line2);
        g.drawRoundedRectangle (r.reduced (0.5f), 8.0f, 1.0f);
    }
    g.saveState();
    g.reduceClipRegion (getLocalBounds());
    layout (&g, r);
    g.restoreState();
}

juce::String tonalAdviceTip (int band, double dev, double corridor, const juce::String& eqStep)
{
    return "a:" + juce::String (band) + "|" + juce::String (dev, 2) + "|" + juce::String (corridor, 2) + "|" + eqStep;
}

namespace
{
/** "120 Hz", "5.5 kHz", "10 kHz". */
juce::String hzLabel (double f)
{
    if (f < 1000.0)
        return juce::String (juce::roundToInt (f)) + " Hz";
    const double k = f / 1000.0;
    return (std::abs (k - std::round (k)) < 0.05 ? juce::String (juce::roundToInt (k)) : juce::String (k, 1)) + " kHz";
}

/** Module or panel name for the key prefix of a tip ("sat.drive" -> "Saturation"), or empty. */
juce::String moduleNameFor (const juce::String& key)
{
    static const std::vector<std::pair<const char*, const char*>> names {
        { "pq", "Pultec EQ" }, { "in", "Pre-Clean EQ" }, { "pc", "Pre-Clean EQ" }, { "le", "Low-End" }, { "bc", "Bus Comp" }, { "sat", "Saturation" },
        { "if", "Inflator" }, { "li", "Limiter" }, { "mb", "Multiband" }, { "st", "Stereo" }, { "out", "Output" },
        { "pre", "Preset" }, { "lib", "References" }, { "hex", "References" }, { "ref", "Reference" }, { "am", "Auto match" },
        { "an", "Analyse" }, { "sp", "Spectrum" }, { "tb", "Tonal balance" }, { "lo", "Low-band listen" }, { "sg", "Spectrogram" } };
    const auto prefix = key.upToFirstOccurrenceOf (".", false, false);
    if (! key.containsChar ('.'))
        return {};
    for (const auto& [p, n] : names)
        if (prefix == p)
            return n;
    return {};
}

/** The module card key whose power switch matters for a tip key prefix. */
juce::String cardKeyFor (const juce::String& prefix)
{
    if (prefix == "pq")
        return "eq";
    if (prefix == "if")
        return "cl";
    if (prefix == "pc")
        return "in";
    return prefix;
}

/** Band of a Multiband or Saturation control: index (or -1) and "полоса Bass · 60–150 Hz". */
std::pair<int, juce::String> bandOf (const juce::String& key, juce::Component* source, juce::AudioProcessorValueTreeState& state)
{
    using tips::u;
    if (source == nullptr)
        return { -1, {} };
    const auto p = [&] (const char* id) { auto* v = state.getRawParameterValue (id); return v != nullptr ? v->load() : 0.0f; };
    const auto rangeText = [] (double lo, double hi)
    {
        if (lo <= 0.0)
            return "< " + hzLabel (hi);
        if (hi <= 0.0)
            return "> " + hzLabel (lo);
        return hzLabel (lo) + u (" – ") + hzLabel (hi);
    };
    if (key.startsWith ("mb.") && source->getProperties().contains ("band"))
    {
        const int b = juce::jlimit (0, params::mbBands - 1, (int) source->getProperties()["band"]);
        const double xo[3] = { p ("mb_xo1_freq"), p ("mb_xo2_freq"), p ("mb_xo3_freq") };
        return { b, u ("полоса ") + params::mbBandNames[b] + u (" · ") + rangeText (b == 0 ? 0.0 : xo[b - 1], b == params::mbBands - 1 ? 0.0 : xo[b]) };
    }
    if (key.startsWith ("sat.") && source->getProperties().contains ("satBand"))
    {
        const int b = juce::jlimit (0, params::satBands - 1, (int) source->getProperties()["satBand"]);
        static constexpr double edges[] = { 60.0, 150.0, 500.0, 2000.0, 6000.0 }; // dsp::Saturation::edges
        return { b, u ("полоса ") + params::satBandNames[b] + u (" · ") + rangeText (b == 0 ? 0.0 : edges[b - 1], b == params::satBands - 1 ? 0.0 : edges[b]) };
    }
    return { -1, {} };
}

/** The v26 advice of a key: the band-specific entry first ("sat.drive.2"), then the key itself. */
const tips::DirText* directionFor (juce::String key, int band)
{
    if (key.startsWith ("pc.pol"))
        key = "pc.pol";
    if (band >= 0)
        for (const auto& d : tips::directions())
            if (key + "." + juce::String (band + 1) == d.id)
                return &d;
    for (const auto& d : tips::directions())
        if (key == d.id)
            return &d;
    return nullptr;
}

void applyDirection (TipContent& t, const tips::DirText* d)
{
    if (d == nullptr)
        return;
    if (juce::String (d->start).isNotEmpty())
        t.start = tips::u (d->start);
    for (const auto& [l, x] : d->rows)
        t.rows.push_back ({ tips::u (l), tips::u (x) });
}
} // namespace

TipContent makeTip (const juce::String& tip, juce::Component* source, juce::AudioProcessorValueTreeState& state)
{
    using namespace tips;
    TipContent t;
    const auto kind = tip.upToFirstOccurrenceOf (":", false, false);
    const auto key = tip.fromFirstOccurrenceOf (":", false, false);
    static const std::map<juce::String, juce::String> moduleOn { { "in", "in_on" }, { "eq", "eq_on" }, { "mb", "mb_on" }, { "le", "lem_on" },
                                                                 { "bc", "bus_on" }, { "sat", "sat_on" }, { "st", "st_on" }, { "cl", "clip_on" },
                                                                 { "li", "lim_on" } };
    const auto isOff = [&] (const juce::String& cardKey)
    {
        const auto it = moduleOn.find (cardKey);
        return it != moduleOn.end() && state.getRawParameterValue (it->second)->load() < 0.5f;
    };
    const auto titled = [] (const juce::String& module, const juce::String& name) { return module.isEmpty() ? name : module + u (" — ") + name; };
    const auto offText = u ("Модуль выключен (Bypassed). Сейчас этот элемент не изменяет звук.");

    if (kind == "k")
    {
        const auto prefix = key.upToFirstOccurrenceOf (".", false, false);
        const auto [band, sub] = bandOf (key, source, state);
        for (const auto& k : knobs())
            if (key == k.id)
            {
                t.title = titled (moduleNameFor (key), u (k.label));
                t.sub = sub;
                if (isOff (cardKeyFor (prefix)))
                    t.status = offText;
                t.description = u (k.text);
                if (auto* knob = dynamic_cast<Knob*> (source); knob != nullptr && knob->hasRing())
                    for (const auto& c : controls())
                        if (juce::String (c.id) == (knob->meterInverse ? "thr.ring.inv" : "thr.ring"))
                            t.description << " " << u (c.text);
                t.start = u (k.tip);
                t.startWarning = u (k.kind) == u ("Внимание");
                applyDirection (t, directionFor (key, band));
                if (band >= 0 && key.startsWith ("mb."))
                    for (const auto& a : multibandAdvice())
                        if (key == a.id)
                            t.start << " " << u (a.perBand[(size_t) band]);
                return t;
            }
        // a knob without an approved text: name and range only
        if (auto* knob = dynamic_cast<Knob*> (source))
            if (const auto* spec = params::find (knob->getParamId()))
            {
                t.title = spec->name;
                t.sub = params::formatValue (*spec, spec->minValue) + u (" … ") + params::formatValue (*spec, spec->maxValue);
                return t;
            }
    }
    if (kind == "m")
    {
        for (const auto& mt : modules())
            if (key == mt.key)
            {
                t.title = u (mt.name);
                t.description = u (mt.text);
            }
        if (t.title.isEmpty())
            t.title = key;
        t.sub = isOff (key) ? "off" : "on";
        t.start = u ("Клик по зелёной точке включает и выключает модуль. Двойной клик по имени возвращает все параметры модуля. Сравнивайте звук на одном и том же месте песни.");
        t.rows = { { "on", u ("Модуль обрабатывает звук.") }, { "off", u ("Модуль пропускает звук без изменений.") } };
        return t;
    }
    if (kind == "a")
    {
        // tonal balance advice (mockup v7)
        const auto parts = juce::StringArray::fromTokens (key, "|", "");
        const int b = juce::jlimit (0, analysis::numTonalBands - 1, parts[0].getIntValue());
        const double dev = parts[1].getDoubleValue(), cor = parts[2].getDoubleValue();
        const auto& adv = tonalAdvice()[(size_t) b];
        const bool up = dev > 0.0;
        juce::StringArray steps;
        if (parts[3].isNotEmpty())
            steps.add (parts[3]);
        for (const auto* st : up ? adv.upSteps : adv.dnSteps)
            if (steps.size() < 3)
                steps.add (u (st));
        juce::String list;
        for (int i = 0; i < steps.size(); ++i)
            list << (i > 0 ? "\n" : "") << juce::String (i + 1) << ". " << steps[i];
        t.title = juce::String (analysis::tonalBandName (b));
        t.sub = u (analysis::tonalBandRange (b)) + u (" · ") + fmtSigned (dev) + " dB";
        t.description = (up ? u ("Выше цели на ") : u ("Ниже цели на ")) + juce::String (std::abs (dev), 1) + u (" dB. Норма: ±") + juce::String (cor, 1)
                        + " dB. " + u (up ? adv.upHeard : adv.dnHeard);
        t.start = list;
        return t;
    }
    if (kind == "c")
    {
        const auto id = key.upToFirstOccurrenceOf (":", false, false);
        const auto n = key.fromFirstOccurrenceOf (":", false, false);
        const auto [band, sub] = bandOf (id, source, state);
        for (const auto& c : controls())
            if (id == c.id)
            {
                const auto f = [&] (const juce::String& s) { return s.replace ("{n}", n); };
                t.title = titled (moduleNameFor (id), f (u (c.title)));
                t.sub = sub;
                if (moduleNameFor (id).isNotEmpty() && isOff (cardKeyFor (id.upToFirstOccurrenceOf (".", false, false))))
                    t.status = offText;
                t.description = f (u (c.text));
                t.start = f (u (c.tip));
                t.startWarning = u (c.kind) == u ("Внимание");
                applyDirection (t, directionFor (id, band));
                return t;
            }
    }
    // free text: "t:Title\nBody" (the Checks rows)
    t.title = key.upToFirstOccurrenceOf ("\n", false, false);
    t.start = key.fromFirstOccurrenceOf ("\n", false, false);
    return t;
}
} // namespace mm::ui
