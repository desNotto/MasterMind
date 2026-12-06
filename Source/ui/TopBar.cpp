#include "ui/TopBar.h"

#include "ui/Locale.h"
#include "ui/TooltipText.h"

namespace mm::ui
{
namespace
{
juce::String ru (const char* s) { return juce::String (juce::CharPointer_UTF8 (s)); }
} // namespace

/** D-064: a language flag (Russia or USA) drawn as a small picture; the selected one is lit. */
class TopBar::FlagButton final : public juce::Component
{
public:
    FlagButton (TopBar& o, Language l) : owner (o), lang (l) { setMouseCursor (juce::MouseCursor::PointingHandCursor); }
    void paint (juce::Graphics& g) override
    {
        const bool on = language() == lang;
        auto b = getLocalBounds().toFloat().reduced (1.0f);
        if (on)
        {
            g.setColour (col::selBlue);
            g.fillRoundedRectangle (b, 5.0f);
        }
        if (isMouseOver() && ! on)
        {
            g.setColour (col::panel2.brighter (0.08f));
            g.fillRoundedRectangle (b, 5.0f);
        }
        const auto f = b.withSizeKeepingCentre (std::min (b.getWidth() - 8.0f, 24.0f), std::min (b.getHeight() - 10.0f, 16.0f));
        juce::Path clip;
        clip.addRoundedRectangle (f, 2.5f);
        g.saveState();
        g.reduceClipRegion (clip);
        if (lang == Language::russian)
        {
            const float h3 = f.getHeight() / 3.0f;
            g.setColour (juce::Colours::white);
            g.fillRect (f.withHeight (h3));
            g.setColour (juce::Colour (0xff0039a6));
            g.fillRect (f.withTrimmedTop (h3).withHeight (h3));
            g.setColour (juce::Colour (0xffd52b1e));
            g.fillRect (f.withTrimmedTop (2.0f * h3));
        }
        else
        {
            const float sh = f.getHeight() / 13.0f;
            for (int k = 0; k < 13; ++k)
            {
                g.setColour (k % 2 == 0 ? juce::Colour (0xffb22234) : juce::Colours::white);
                g.fillRect (f.getX(), f.getY() + (float) k * sh, f.getWidth(), sh + 0.3f);
            }
            const auto canton = juce::Rectangle<float> (f.getX(), f.getY(), f.getWidth() * 0.42f, sh * 7.0f);
            g.setColour (juce::Colour (0xff3c3b6e));
            g.fillRect (canton);
            g.setColour (juce::Colours::white);
            for (int ry = 0; ry < 3; ++ry)
                for (int rx = 0; rx < 3; ++rx)
                    g.fillEllipse (canton.getX() + canton.getWidth() * (0.2f + 0.3f * (float) rx) - 0.7f, canton.getY() + canton.getHeight() * (0.2f + 0.3f * (float) ry) - 0.7f, 1.4f, 1.4f);
        }
        g.restoreState();
        g.setColour (on ? juce::Colours::white.withAlpha (0.7f) : juce::Colours::black.withAlpha (0.5f));
        g.drawRoundedRectangle (f, 2.5f, 1.0f);
        if (! on)
        {
            g.setColour (col::bg.withAlpha (0.45f));
            g.fillRoundedRectangle (f, 2.5f);
        }
    }
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (! e.mouseWasClicked() || language() == lang)
            return;
        setLanguage (lang);
        owner.ctx.settings.set ("tipLanguage", lang == Language::russian ? "ru" : "en");
        if (owner.onLanguage)
            owner.onLanguage();
    }
    TopBar& owner;
    Language lang;
};

/** Reference slot button 1..6, and X (D-064): the average of the loaded references. */
class TopBar::RefButton final : public juce::Component
{
public:
    RefButton (TopBar& o, int i) : owner (o), index (i) { setMouseCursor (juce::MouseCursor::PointingHandCursor); }
    bool isAverageButton() const { return index >= reference::ReferenceLibrary::numSlots; }
    bool anyReady() const
    {
        for (int i = 0; i < reference::ReferenceLibrary::numSlots; ++i)
            if (owner.ctx.refs.slot (i).state == reference::ReferenceLibrary::State::ready)
                return true;
        return false;
    }

    void paint (juce::Graphics& g) override
    {
        if (isAverageButton())
        {
            const bool on = owner.ctx.refs.isAverage() && anyReady();
            auto r = getLocalBounds().toFloat().reduced (0.5f);
            // mockup v38 (D-066): the chosen slot uses the selection blue
            g.setColour (on ? col::selBlue : col::panel2);
            g.fillRoundedRectangle (r, 5.0f);
            g.setColour (on ? juce::Colour (0xff3b6bab) : col::line2);
            g.drawRoundedRectangle (r, 5.0f, 1.0f);
            g.setColour (on ? juce::Colours::white : (anyReady() ? col::text : col::text3));
            g.setFont (font (13.0f, on));
            g.drawText ("X", getLocalBounds(), juce::Justification::centred);
            return;
        }
        const auto& slot = owner.ctx.refs.slot (index);
        const bool selected = owner.ctx.refs.selected() == index && ! owner.ctx.refs.isAverage();
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        if (selected && slot.state == reference::ReferenceLibrary::State::ready)
        {
            g.setGradientFill (juce::ColourGradient (juce::Colour (0xff31578a), 0.0f, r.getY(), col::selBlue, 0.0f, r.getBottom(), false));
            g.fillRoundedRectangle (r, 5.0f);
            g.setColour (juce::Colour (0xff3b6bab));
            g.drawRoundedRectangle (r, 5.0f, 1.0f);
        }
        else
        {
            g.setColour (slot.state == reference::ReferenceLibrary::State::empty ? col::sunk : col::panel2);
            g.fillRoundedRectangle (r, 5.0f);
            if (slot.state == reference::ReferenceLibrary::State::analysing)
            {
                g.setColour (col::blue.withAlpha (0.35f));
                g.fillRoundedRectangle (r.withWidth (r.getWidth() * slot.progress), 5.0f);
            }
            g.setColour (slot.state == reference::ReferenceLibrary::State::failed ? col::bad : col::line2);
            if (slot.state == reference::ReferenceLibrary::State::empty)
            {
                juce::Path p;
                p.addRoundedRectangle (r, 5.0f);
                const float dash[] = { 3.0f, 3.0f };
                juce::PathStrokeType (1.0f).createDashedStroke (p, p, dash, 2);
                g.fillPath (p);
            }
            else
                g.drawRoundedRectangle (r, 5.0f, 1.0f);
        }
        g.setColour (selected ? juce::Colours::white : (slot.state == reference::ReferenceLibrary::State::empty ? col::text3 : col::text));
        g.setFont (font (13.0f, selected));
        g.drawText (juce::String (index + 1), getLocalBounds(), juce::Justification::centred);
        if (owner.ctx.refs.isInTarget (index) && ! selected)
        {
            g.setColour (col::info);
            g.fillEllipse ((float) getWidth() - 6.0f, 3.0f, 3.0f, 3.0f);
        }
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (isAverageButton())
        {
            // D-064: X makes the target the average of every loaded reference; a second click goes back
            if (e.mods.isPopupMenu() || ! anyReady())
                return;
            owner.ctx.refs.setAverage (! owner.ctx.refs.isAverage());
            owner.ctx.proc.syncExtraState();
            owner.update();
            return;
        }
        // 1-6 only switch between loaded references; empty buttons and the right click do nothing (D-041)
        if (e.mods.isPopupMenu() || owner.ctx.refs.slot (index).state != reference::ReferenceLibrary::State::ready)
            return;
        owner.selectRef (index);
    }

    void refreshCursor()
    {
        if (isAverageButton())
        {
            setMouseCursor (anyReady() ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
            setAlpha (anyReady() ? 1.0f : 0.45f);
            return;
        }
        const bool ready = owner.ctx.refs.slot (index).state == reference::ReferenceLibrary::State::ready;
        setMouseCursor (ready ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        setAlpha (ready || owner.ctx.refs.slot (index).state == reference::ReferenceLibrary::State::analysing ? 1.0f : 0.45f);
    }

    TopBar& owner;
    int index;
};

TopBar::TopBar (Context& c) : ctx (c)
{
    for (auto* b : { &prev, &next, &presetBox, &save, &saveAsBtn, &bypass, &match })
        addAndMakeVisible (*b);
    addAndMakeVisible (sizeSeg);
    for (int i = 0; i <= reference::ReferenceLibrary::numSlots; ++i)
    {
        refButtons.push_back (std::make_unique<RefButton> (*this, i));
        addAndMakeVisible (*refButtons.back());
        setTip (*refButtons.back(), i < reference::ReferenceLibrary::numSlots ? "c:ref:" + juce::String (i + 1) : juce::String ("c:ref.avg"));
    }
    // D-064: the processing mode beside the references, the language flags beside the size switch
    mode.attach (ctx.apvts, "proc_mode");
    setTip (mode, "c:opt.mode");
    addAndMakeVisible (mode);
    for (auto l : { Language::russian, Language::english })
    {
        flags.push_back (std::make_unique<FlagButton> (*this, l));
        setTip (*flags.back(), l == Language::russian ? "c:lang.ru" : "c:lang.en");
        addAndMakeVisible (*flags.back());
    }
    setTip (prev, "c:pre.prev");
    setTip (next, "c:pre.next");
    setTip (presetBox, "c:pre.list");
    setTip (save, "c:pre.save");
    setTip (saveAsBtn, "c:pre.saveas");
    setTip (bypass, "c:bypass");
    setTip (match, "c:match");
    setTip (sizeSeg, "c:size");

    prev.onClick = [this] { juce::String e; ctx.presets.loadNext (-1, e); };
    next.onClick = [this] { juce::String e; ctx.presets.loadNext (1, e); };
    presetBox.onClick = [this] { showPresetMenu(); };
    save.onClick = [this]
    {
        juce::String err;
        if (ctx.presets.save (err) == presets::PresetManager::Result::factoryReadOnly)
            saveAs(); // Save on a factory preset opens Save As (spec 9)
        else if (err.isNotEmpty() && ctx.notify)
            ctx.notify (err);
    };
    saveAsBtn.onClick = [this] { saveAs(); };
    bypass.onClick = [this] { ctx.monitoring.chainBypass = bypass.getToggleState(); };
    match.setToggleState (true, juce::dontSendNotification);
    match.onClick = [this] { ctx.monitoring.matchOn = match.getToggleState(); };
    sizeSeg.onChange = [this] (int i) { if (onScale) onScale (i); };

    ctx.presets.addChangeListener (this);
    ctx.refs.addChangeListener (this);
}

TopBar::~TopBar()
{
    ctx.presets.removeChangeListener (this);
    ctx.refs.removeChangeListener (this);
}

void TopBar::changeListenerCallback (juce::ChangeBroadcaster*)
{
    update();
    repaint();
}

void TopBar::setCompact (bool c)
{
    compact = c;
    for (auto* b : { &prev, &next, &save, &saveAsBtn, &match })
        b->setVisible (! compact);
    save.setVisible (! compact && ! medium);
    saveAsBtn.setVisible (! compact && ! medium);
    for (auto& r : refButtons)
        r->setVisible (! compact);
    mode.setVisible (! compact);
    resized();
}

void TopBar::update()
{
    auto name = ctx.presets.currentName();
    if (name.length() > 16 && ! compact)
        name = name.substring (0, 15) + juce::String (juce::CharPointer_UTF8 ("\xe2\x80\xa6"));
    if (ctx.presets.isMissing())
        name += " (missing)";
    else if (ctx.presets.isModified())
        name += " *";
    presetBox.setButtonText (name);

    bypass.setToggleState (ctx.monitoring.chainBypass.load(), juce::dontSendNotification);
    for (auto& r : refButtons)
    {
        r->refreshCursor();
        r->repaint();
    }
    repaint (meterArea);
}

void TopBar::paint (juce::Graphics& g)
{
    g.fillAll (col::bg);
    g.setColour (col::line);
    g.drawHorizontalLine (getHeight() - 1, 0.0f, (float) getWidth());

    // logo (D-064: larger)
    const float logoPx = compact ? 18.0f : 23.0f;
    g.setFont (font (logoPx, true));
    if (compact)
    {
        const int mw = juce::roundToInt (juce::GlyphArrangement::getStringWidth (font (logoPx, true), "M"));
        g.setColour (col::text);
        g.drawText ("M", logoArea.withWidth (mw), juce::Justification::centredLeft);
        g.setColour (col::orange);
        g.drawText ("M", logoArea.withTrimmedLeft (mw - 1), juce::Justification::centredLeft);
    }
    else
    {
        g.setColour (col::text);
        g.drawText ("Master", logoArea, juce::Justification::centredLeft);
        g.setColour (col::orange);
        g.drawText ("Mind", logoArea.withTrimmedLeft (juce::roundToInt (juce::GlyphArrangement::getStringWidth (font (logoPx, true), "Master"))), juce::Justification::centredLeft);
    }

    for (auto r : { presetGroup, abGroup, refGroup, meterArea, flagGroup })
        if (! r.isEmpty())
        {
            g.setColour (col::panel);
            g.fillRoundedRectangle (r.toFloat(), 8.0f);
            g.setColour (col::line);
            g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 8.0f, 1.0f);
        }

    // meters: S-T, TP, PLR (out tap)
    if (! meterArea.isEmpty())
    {
        const auto& o = ctx.out();
        const double ceiling = ctx.param ("lim_ceiling");
        const auto tpCol = o.truePeak <= ceiling ? col::ok : (o.truePeak <= ceiling + 0.5 ? col::warn : col::bad);
        const auto plrCol = o.plr >= 8.0 ? col::ok : (o.plr >= 6.0 ? col::warn : col::bad);
        auto r = meterArea.reduced (10, 0);
        const auto drawMeter = [&] (const juce::String& key, const juce::String& value, juce::Colour c, int w, const juce::String& unit = {}, float frac = -1.0f,
                                    BarStyle style = BarStyle::ok)
        {
            auto cell = r.removeFromLeft (w);
            if (frac >= 0.0f && ! compact) // mockup v38: a thin glowing bar under the value
                drawMiniBar (g, juce::Rectangle<float> ((float) cell.getX(), (float) cell.getCentreY() + 11.0f, (float) w - 14.0f, 2.0f), frac, style);
            g.setFont (font (12.0f));
            g.setColour (col::text3);
            const int kw = key.isEmpty() ? 0 : juce::roundToInt (juce::GlyphArrangement::getStringWidth (font (12.0f), key)) + 4;
            g.drawText (key, cell.removeFromLeft (kw), juce::Justification::centredLeft);
            g.setFont (font (compact ? 14.0f : 17.0f, true));
            g.setColour (c);
            const int vw = juce::roundToInt (juce::GlyphArrangement::getStringWidth (font (compact ? 14.0f : 17.0f, true), value)) + 3;
            g.drawText (value, cell.removeFromLeft (vw), juce::Justification::centredLeft);
            if (unit.isNotEmpty())
            {
                g.setFont (font (12.0f));
                g.setColour (col::text3);
                g.drawText (unit, cell, juce::Justification::centredLeft);
            }
        };
        if (compact)
        {
            drawMeter ({}, fmtLufs (o.momentary), col::text, 72, "LUFS"); // Momentary 0.4 s: follows the music at once (mockup v18)
            drawMeter ({}, fmtLufs (o.truePeak), tpCol, 70, "dBTP");
        }
        else
        {
            const auto lufsFrac = [] (double v) { return v > -70.0 ? (float) ((v + 24.0) / 24.0) : 0.0f; };
            drawMeter ("M", fmtLufs (o.momentary), col::text, 72, {}, lufsFrac (o.momentary), BarStyle::orange);
            drawMeter ("TP", fmtLufs (o.truePeak), tpCol, 64, {}, lufsFrac (o.truePeak), BarStyle::ok);
            if (showPlr)
                drawMeter ("PLR", o.hasSignal ? juce::String (o.plr, 1) : juce::String (juce::CharPointer_UTF8 ("\xe2\x80\x93")), o.hasSignal ? plrCol : col::text2, 64, {},
                           o.hasSignal ? (float) (o.plr / 16.0) : 0.0f, BarStyle::ok);
        }
    }
}

void TopBar::resized()
{
    auto r = getLocalBounds().reduced (compact ? 6 : 10, compact ? 6 : 8);
    const int h = r.getHeight();
    const int bh = compact ? 22 : 28;
    const auto centreY = [&] (juce::Rectangle<int> b) { return b.withSizeKeepingCentre (b.getWidth(), bh); };
    flagGroup = {};

    logoArea = r.removeFromLeft (compact ? 34 : juce::roundToInt (juce::GlyphArrangement::getStringWidth (font (23.0f, true), "MasterMind")) + 6);
    r.removeFromLeft (6);

    // the flags right of the size switch (D-064)
    const auto placeFlags = [&]
    {
        flagGroup = r.removeFromRight (4 + 2 * 30 + 2 + 4);
        auto fg = flagGroup.reduced (4, 0);
        for (auto& f : flags)
        {
            f->setBounds (centreY (fg.removeFromLeft (30)));
            fg.removeFromLeft (2);
        }
        r.removeFromRight (8);
    };

    if (compact)
    {
        presetBox.setBounds (centreY (r.removeFromLeft (108)));
        r.removeFromLeft (6);
        bypass.setBounds (centreY (r.removeFromLeft (64)));
        r.removeFromLeft (6);
        placeFlags();
        flagGroup = {};
        sizeSeg.setBounds (centreY (r.removeFromRight (150)));
        r.removeFromRight (6);
        meterArea = r.getWidth() >= 150 ? r.removeFromRight (std::min (r.getWidth(), 158)).withSizeKeepingCentre (std::min (r.getWidth(), 158), h) : juce::Rectangle<int>();
        presetGroup = abGroup = refGroup = {};
        return;
    }

    // what fits: the Save buttons and PLR go first when the bar is short (Save is also in the preset menu)
    const int presetFull = 4 + 24 + 2 + 24 + 4 + 116 + 4 + 46 + 4 + 64 + 4, presetShort = 4 + 24 + 2 + 24 + 4 + 116 + 4;
    const int abW = 4 + 60 + 4 + 100 + 4, refW = 4 + 7 * 24 + 4, modeW = 4 + mode.preferredWidth (13.0f) + 4, sizeW = 150, flagW = 4 + 2 * 30 + 2 + 4;
    const int fixed = abW + 8 + refW + 8 + modeW + 8 + sizeW + 8 + flagW + 8;
    const int room = r.getWidth() - fixed;
    showSave = ! medium && room >= presetFull + 8 + 232;
    showPlr = room >= (showSave ? presetFull : presetShort) + 8 + 232;
    for (auto* b : { &save, &saveAsBtn })
        b->setVisible (showSave);

    presetGroup = r.removeFromLeft (showSave ? presetFull : presetShort);
    {
        auto g = presetGroup.reduced (4, 0);
        prev.setBounds (centreY (g.removeFromLeft (24)));
        g.removeFromLeft (2);
        next.setBounds (centreY (g.removeFromLeft (24)));
        g.removeFromLeft (4);
        presetBox.setBounds (centreY (g.removeFromLeft (116)));
        g.removeFromLeft (4);
        if (showSave)
        {
            save.setBounds (centreY (g.removeFromLeft (46)));
            g.removeFromLeft (4);
            saveAsBtn.setBounds (centreY (g.removeFromLeft (64)));
        }
    }
    r.removeFromLeft (8);
    abGroup = r.removeFromLeft (abW);
    {
        auto g = abGroup.reduced (4, 0);
        bypass.setBounds (centreY (g.removeFromLeft (60)));
        g.removeFromLeft (4);
        match.setBounds (centreY (g.removeFromLeft (100)));
    }
    r.removeFromLeft (8);
    // the references 1-6, X, and the processing mode in the same group
    refGroup = r.removeFromLeft (refW + modeW);
    {
        auto g = refGroup.reduced (4, 0);
        for (auto& b : refButtons)
        {
            b->setBounds (centreY (g.removeFromLeft (22)));
            g.removeFromLeft (2);
        }
        g.removeFromLeft (6);
        mode.setBounds (centreY (g.withTrimmedRight (0)));
    }
    r.removeFromLeft (8);
    placeFlags();
    sizeSeg.setBounds (centreY (r.removeFromRight (sizeW)));
    r.removeFromRight (8);
    // meters: all three, or M and TP when space is short
    const int mw = showPlr ? 232 : 156;
    meterArea = r.getWidth() >= mw ? r.removeFromRight (mw) : juce::Rectangle<int>();
}

void TopBar::showPresetMenu()
{
    auto& pm = ctx.presets;
    const auto& list = pm.refresh();
    juce::PopupMenu menu;
    juce::String lastCategory;
    std::map<juce::String, juce::PopupMenu> userMenus;
    for (size_t i = 0; i < list.size(); ++i)
    {
        const auto& e = list[i];
        if (e.category != lastCategory && (e.factory || e.category == "User"))
        {
            menu.addSectionHeader (e.category);
            lastCategory = e.category;
        }
        const bool current = e.name == pm.currentName() && e.factory == pm.currentIsFactory();
        if (e.factory || e.category == "User")
            menu.addItem ((int) i + 1, e.name, true, current);
        else
            userMenus[e.category.fromFirstOccurrenceOf ("User/", false, false)].addItem ((int) i + 1, e.name, true, current);
    }
    for (auto& [cat, sub] : userMenus)
        menu.addSubMenu (cat, sub);
    menu.addSeparator();
    juce::PopupMenu manage;
    for (size_t i = 0; i < list.size(); ++i)
        if (! list[i].factory)
        {
            juce::PopupMenu item;
            item.addItem (10000 + (int) i, "Rename...");
            item.addItem (20000 + (int) i, "Delete...");
            manage.addSubMenu (list[i].name, item);
        }
    if (manage.getNumItems() > 0)
        menu.addSubMenu ("Rename / Delete", manage);
    menu.addItem (30004, "Save", ! pm.currentIsFactory());
    menu.addItem (30005, "Save As...");
    menu.addItem (30001, "Import...");
    menu.addItem (30002, "Export current...");
    menu.addItem (30003, "Open presets folder");

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (presetBox), [this, list] (int r)
    {
        juce::String err;
        if (r >= 1 && r <= (int) list.size())
            ctx.presets.load (list[(size_t) r - 1], err);
        else if (r >= 10000 && r < 20000)
        {
            const auto e = list[(size_t) (r - 10000)];
            auto* w = new juce::AlertWindow ("Rename preset", "New name for \"" + e.name + "\"", juce::MessageBoxIconType::NoIcon);
            w->addTextEditor ("name", e.name);
            w->addButton ("Rename", 1, juce::KeyPress (juce::KeyPress::returnKey));
            w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
            w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w, e] (int res)
            {
                juce::String err2;
                if (res == 1 && ctx.presets.rename (e, w->getTextEditorContents ("name"), err2) != presets::PresetManager::Result::ok && ctx.notify)
                    ctx.notify (err2);
            }), true);
        }
        else if (r >= 20000 && r < 30000)
        {
            const auto e = list[(size_t) (r - 20000)];
            juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::WarningIcon, "Delete preset",
                                                "Delete \"" + e.name + "\"? The file is removed.", "Delete", "Cancel", nullptr,
                                                juce::ModalCallbackFunction::create ([this, e] (int res)
                                                {
                                                    juce::String err2;
                                                    if (res == 1)
                                                        ctx.presets.remove (e, err2);
                                                }));
        }
        else if (r == 30001)
        {
            chooser = std::make_unique<juce::FileChooser> ("Import preset", juce::File(), "*.mbpreset", true, false, getTopLevelComponent());
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc)
            {
                juce::String err2;
                if (fc.getResult().existsAsFile() && ctx.presets.importFile (fc.getResult(), err2) != presets::PresetManager::Result::ok && ctx.notify)
                    ctx.notify (err2);
            });
        }
        else if (r == 30002)
        {
            chooser = std::make_unique<juce::FileChooser> ("Export preset", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile (ctx.presets.currentName() + ".mbpreset"), "*.mbpreset", true, false, getTopLevelComponent());
            chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting, [this] (const juce::FileChooser& fc)
            {
                juce::String err2;
                if (fc.getResult() != juce::File())
                    ctx.presets.exportTo (fc.getResult().withFileExtension ("mbpreset"), err2);
            });
        }
        else if (r == 30003)
            ctx.presets.getUserFolder().startAsProcess();
        else if (r == 30004)
            save.onClick();
        else if (r == 30005)
            saveAs();
        if (err.isNotEmpty() && ctx.notify)
            ctx.notify (err);
    });
}

void TopBar::saveAs()
{
    auto* w = new juce::AlertWindow ("Save As", "Name of the new preset (1 to 64 characters)", juce::MessageBoxIconType::NoIcon);
    w->addTextEditor ("name", ctx.presets.currentIsFactory() ? ctx.presets.currentName() + " (my)" : ctx.presets.currentName());
    w->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w] (int res)
    {
        if (res != 1)
            return;
        const auto name = w->getTextEditorContents ("name").trim();
        juce::String err;
        const auto r = ctx.presets.saveAs (name, false, err);
        if (r == presets::PresetManager::Result::exists)
        {
            juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, "Save As", "\"" + name + "\" exists. Overwrite it?", "Overwrite", "Cancel", nullptr,
                                                juce::ModalCallbackFunction::create ([this, name] (int res2)
                                                {
                                                    juce::String err2;
                                                    if (res2 == 1)
                                                        ctx.presets.saveAs (name, true, err2);
                                                }));
        }
        else if (r != presets::PresetManager::Result::ok && ctx.notify)
            ctx.notify (err);
    }), true);
}

void TopBar::selectRef (int slot)
{
    // 1-6 switch between the loaded references (D-041): the analysis, the checks and Auto match use
    // the new one. They never start playback; when a reference is in the player, the player moves to
    // the new song and keeps playing or pausing.
    if (ctx.refs.isAverage())
        ctx.refs.setAverage (false); // D-064: a number leaves X (the average)
    if (ctx.monitoring.referenceActive.load())
        ctx.refs.select (slot);
    else
        ctx.refs.choose (slot);
    update();
}

bool TopBar::isInterestedInFileDrag (const juce::StringArray& files)
{
    // presets only: references are loaded on the References tab (D-041)
    for (const auto& f : files)
        if (juce::File (f).hasFileExtension ("mbpreset"))
            return true;
    return false;
}

void TopBar::filesDropped (const juce::StringArray& files, int, int)
{
    for (const auto& path : files)
    {
        const juce::File f (path);
        if (! f.hasFileExtension ("mbpreset"))
            continue;
        juce::String err;
        if (ctx.presets.importFile (f, err) != presets::PresetManager::Result::ok && ctx.notify)
            ctx.notify (err);
    }
}
} // namespace mm::ui
