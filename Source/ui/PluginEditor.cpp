#include "ui/PluginEditor.h"
#include "ui/Locale.h"

#include "mm_build_info.h"

namespace mm::ui
{
LayoutMode layoutModeFor (int w, int h)
{
    if (w >= 1000 && h >= 640)
        return LayoutMode::full;
    if (w >= 720 && h >= 460)
        return LayoutMode::medium;
    return LayoutMode::compact;
}

juce::Point<int> referenceSize (LayoutMode m)
{
    switch (m)
    {
        case LayoutMode::full: return { 1280, 800 };
        case LayoutMode::medium: return { 960, 600 };
        default: return { 640, 400 };
    }
}

float layoutScale (int w, int h)
{
    const auto ref = referenceSize (layoutModeFor (w, h));
    const float s = std::min ((float) w / (float) ref.x, (float) h / (float) ref.y);
    // the smallest UI text is 12 px: keep it at 11 px or more on screen (spec section 8)
    return juce::jlimit (11.0f / 12.0f, 4.0f, s);
}
} // namespace mm::ui

using namespace mm::ui;

namespace
{
constexpr double saveDebounceMs = 400.0;

mm::window::Size primaryWorkArea()
{
    if (const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
    {
        const auto area = display->userBounds.toNearestIntEdges();
        return { area.getWidth(), area.getHeight() };
    }
    return {};
}
} // namespace

// ---- Root ----------------------------------------------------------------------------------------------
class MasterMindEditor::Root final : public juce::Component
{
public:
    void paint (juce::Graphics& g) override { g.fillAll (col::bg); }
};

// ---- Tab bar ---------------------------------------------------------------------------------------------
class MasterMindEditor::TabBar final : public juce::Component, private juce::Timer
{
public:
    TabBar (Context& c, MasterMindEditor& e) : ctx (c), editor (e)
    {
        addAndMakeVisible (analyse);
        addAndMakeVisible (reset);
        addAndMakeVisible (resetOnPlay);
        setTip (analyse, "c:an.seg");
        setTip (reset, "c:an.reset");
        setTip (resetOnPlay, "c:an.rop");
        analyse.setSelected (ctx.tap, false);
        analyse.onChange = [this] (int i) { ctx.tap = i; };
        reset.onClick = [this]
        {
            ctx.engine.requestReset();
            ctx.proc.getChain().resetOvers();
        };
        resetOnPlay.setButtonText ("Reset on play");
        resetOnPlay.setToggleState (ctx.proc.resetOnPlay.load(), juce::dontSendNotification);
        resetOnPlay.onClick = [this]
        {
            ctx.proc.resetOnPlay = resetOnPlay.getToggleState();
            ctx.settings.set ("resetOnPlay", resetOnPlay.getToggleState());
        };
        startTimerHz (10);
    }

    void setTabs (juce::StringArray names)
    {
        tabs = std::move (names);
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (col::bg);
        g.setColour (col::line);
        g.drawHorizontalLine (getHeight() - 1, 0.0f, (float) getWidth());
        tabAreas.clear();
        int x = 8;
        for (const auto& t : tabs)
        {
            const bool more = t.endsWith (juce::String (juce::CharPointer_UTF8 ("\xe2\x96\xbe")));
            const bool on = t == editor.currentTab || (more && ! editor.isCompactTab (editor.currentTab));
            const int w = juce::roundToInt (juce::GlyphArrangement::getStringWidth (font (13.5f, on), t)) + 28;
            const juce::Rectangle<int> r (x, 0, w, getHeight());
            tabAreas.push_back ({ t, r });
            g.setColour (on ? juce::Colours::white : col::text2);
            g.setFont (font (13.5f, on));
            g.drawText (t, r, juce::Justification::centred);
            if (on)
            {
                g.setColour (col::orange);
                g.fillRect (r.getX() + 4, getHeight() - 3, r.getWidth() - 8, 2);
            }
            x += w;
        }
        g.setColour (col::text2);
        g.setFont (font (13.0f));
        resetOnPlay.setButtonText (tr ("Reset on play"));
        g.drawText (tr ("Analyse"), analyse.getBounds().translated (-62, 0).withWidth (58), juce::Justification::centredRight);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8, 3);
        resetOnPlay.setBounds (r.removeFromRight (118));
        r.removeFromRight (6);
        reset.setBounds (r.removeFromRight (56));
        r.removeFromRight (6);
        analyse.setBounds (r.removeFromRight (130));
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        for (const auto& [name, r] : tabAreas)
            if (r.contains (e.getPosition()))
            {
                if (name.endsWith (juce::String (juce::CharPointer_UTF8 ("\xe2\x96\xbe"))))
                {
                    juce::PopupMenu m;
                    const juce::StringArray more { "Low-End", "Stereo", "Spectrogram", "References" };
                    for (int i = 0; i < more.size(); ++i)
                        m.addItem (i + 1, more[i], true, editor.currentTab == more[i]);
                    m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (r)), [this, more] (int res)
                    {
                        if (res > 0)
                            editor.showTab (more[res - 1]);
                    });
                }
                else
                    editor.showTab (name);
            }
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        for (const auto& [name, r] : tabAreas)
            if (r.contains (e.getPosition()))
            {
                const auto id = name.toLowerCase().replace ("-", "").upToFirstOccurrenceOf (" ", false, false);
                setTip (*this, "c:tab." + id);
                return;
            }
        setTip (*this, {});
    }

    void timerCallback() override
    {
        analyse.setSelected (ctx.tap, false);
        repaint();
    }

    Context& ctx;
    MasterMindEditor& editor;
    juce::StringArray tabs;
    std::vector<std::pair<juce::String, juce::Rectangle<int>>> tabAreas;
    Segmented analyse { { "In", "Out", "Both" } };
    Btn reset { "Reset" };
    juce::ToggleButton resetOnPlay;
};

// ---- Footer ---------------------------------------------------------------------------------------------
class MasterMindEditor::Footer final : public juce::Component
{
public:
    Footer (Context& c) : ctx (c)
    {
        addAndMakeVisible (options);
        setTip (options, "c:opt");
        options.onClick = [this] { showOptions(); };
        // D-063: the processing mode for small host buffers, next to the CPU figure
        mode.attach (ctx.apvts, "proc_mode");
        setTip (mode, "c:opt.mode");
        addAndMakeVisible (mode);
    }

    void showOptions()
    {
        juce::PopupMenu m;
        juce::PopupMenu quality;
        const int q = juce::roundToInt (ctx.param ("quality"));
        quality.addItem (1, "Auto (2x real time, 4x offline)", true, q == 0);
        quality.addItem (2, "Normal (2x)", true, q == 1);
        quality.addItem (3, "High (4x)", true, q == 2);
        m.addSubMenu ("Quality", quality);
        // D-050: the dither moved here from the Output card; it is the last stage of the chain
        juce::PopupMenu dither;
        const int d = juce::roundToInt (ctx.param ("out_dither")), bitsNow = juce::roundToInt (ctx.param ("out_bits"));
        dither.addItem (50, "Off", true, d == 0);
        dither.addItem (51, "TPDF", true, d == 1);
        dither.addItem (52, "Noise-shaped", true, d == 2);
        dither.addSeparator();
        dither.addItem (55, "16 bit", true, bitsNow == 0);
        dither.addItem (56, "24 bit", true, bitsNow == 1);
        m.addSubMenu ("Dither (only for a 16-bit export)", dither);
        m.addItem (10, "Reset analysis on transport start", true, ctx.proc.resetOnPlay.load());
        // moved here from the right click of the buttons 1-6 (D-041)
        juce::PopupMenu refMatch;
        refMatch.addItem (41, "Auto: whole track, fixed per song (integrated)", true, ctx.monitoring.refMatchMode == 1);
        refMatch.addItem (40, "Auto: follows the sections (short-term, the level moves)", true, ctx.monitoring.refMatchMode == 0);
        refMatch.addItem (42, "Manual (0 dB)", true, ctx.monitoring.refMatchMode == 2);
        m.addSubMenu ("Reference loudness matching", refMatch);
        juce::PopupMenu lang;
        lang.addItem (30, "English", true, language() == Language::english);
        lang.addItem (31, juce::String (juce::CharPointer_UTF8 ("\xd0\xa0\xd1\x83\xd1\x81\xd1\x81\xd0\xba\xd0\xb8\xd0\xb9")), true, language() == Language::russian);
        m.addSubMenu ("Language", lang);
        m.addSeparator();
        m.addItem (20, "Open settings folder (settings.json, presets, emulations)");
        m.addItem (21, "Open reference cache folder");
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (options), [this] (int r)
        {
            if (r >= 1 && r <= 3)
                ctx.setParam ("quality", (float) (r - 1));
            else if (r >= 50 && r <= 52)
                ctx.setParam ("out_dither", (float) (r - 50));
            else if (r == 55 || r == 56)
                ctx.setParam ("out_bits", (float) (r - 55));
            else if (r >= 40 && r <= 42)
            {
                ctx.monitoring.refMatchMode = r - 40;
                ctx.proc.syncExtraState();
            }
            else if (r == 10)
            {
                ctx.proc.resetOnPlay = ! ctx.proc.resetOnPlay.load();
                ctx.settings.set ("resetOnPlay", ctx.proc.resetOnPlay.load());
            }
            else if (r == 20)
                mm::GlobalSettings::userDataDirectory().startAsProcess();
            else if (r == 30 || r == 31)
            {
                setLanguage (r == 31 ? Language::russian : Language::english);
                ctx.settings.set ("language", r == 31 ? "ru" : "en");
                if (auto* top = getTopLevelComponent())
                    top->repaint();
            }
            else if (r == 21)
                mm::GlobalSettings::userDataDirectory().getChildFile ("refcache").startAsProcess();
        });
    }

    void paint (juce::Graphics& g) override
    {
        const bool small = getHeight() < 34;
        const float fsz = small ? 10.5f : 12.0f;
        g.fillAll (col::bg);
        g.setColour (col::line);
        g.drawHorizontalLine (0, 0.0f, (float) getWidth());
        auto r = getLocalBounds().reduced (small ? 8 : 12, 0).withTrimmedRight (26 + 18);

        // right block: CPU and sample rate, latency
        const int latency = ctx.proc.getLatencySamples();
        const double fs = ctx.proc.getSampleRate();
        const double ms = fs > 0.0 ? 1000.0 * latency / fs : 0.0;
        juce::String r1 = "CPU " + juce::String (100.0f * ctx.proc.getCpuLoad(), 1) + "%";
        if (fs > 0.0)
            r1 << juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) << juce::String (fs / 1000.0, fs == 44100.0 || fs == 88200.0 ? 1 : 0) << " kHz";
        if (ctx.snap.droppedFrames > 0)
            r1 << "  analysis dropped " << juce::String ((juce::int64) ctx.snap.droppedFrames);
        const juce::String r2 = tr ("Latency") + " " + juce::String (latency) + " " + tr ("samples") + " (" + (ms < 10.0 ? juce::String (ms, 2) : juce::String (juce::roundToInt (ms))) + " ms)";
        const auto f = font (fsz);
        const int rw = juce::roundToInt (std::max (juce::GlyphArrangement::getStringWidth (f, r1), juce::GlyphArrangement::getStringWidth (f, r2))) + 4;
        auto right = r.removeFromRight (rw);
        r.removeFromRight (16);
        if (mode.isVisible())
            r.setRight (mode.getX() - 12); // the mode switch sits left of the CPU block
        const int lineH = small ? 13 : 15;
        auto lines = right.withSizeKeepingCentre (right.getWidth(), 2 * lineH + 2);
        g.setColour (col::text3);
        g.setFont (f);
        g.drawText (r1, lines.removeFromTop (lineH), juce::Justification::centredRight, true);
        lines.removeFromTop (2);
        g.drawText (r2, lines.removeFromTop (lineH), juce::Justification::centredRight, true);
        bypassArea = r.withTrimmedLeft (r.getWidth() / 2);

        // left block: the version (D-058: the tips are in the tip card, not in this bar)
        g.setColour (col::text3);
        g.setFont (f);
        g.drawText (juce::String (mm::build::productName) + " " + mm::build::version + " (" + mm::build::gitHash + ")",
                    r.withSizeKeepingCentre (r.getWidth(), lineH), juce::Justification::centredLeft);
    }

    juce::Rectangle<int> bypassArea;

    void resized() override
    {
        options.setBounds (getWidth() - 26 - 18, 2, 24, getHeight() - 4);
        // D-063: room for the widest CPU and latency lines, then the mode switch
        const bool small = getHeight() < 34;
        const auto f = font (small ? 10.5f : 12.0f);
        const int rw = juce::roundToInt (juce::GlyphArrangement::getStringWidth (f, tr ("Latency") + " 99999 " + tr ("samples") + " (999 ms)")) + 4;
        const int mw = mode.preferredWidth (small ? 10.5f : 11.5f);
        const int right = getWidth() - (small ? 8 : 12) - 26 - 18 - rw - 16;
        mode.setVisible (right - mw > getWidth() / 2);
        mode.setBounds (juce::Rectangle<int> (right - mw, 0, mw, getHeight()).withSizeKeepingCentre (mw, small ? 20 : 22));
    }

    Context& ctx;
    Btn options { juce::String (juce::CharPointer_UTF8 ("\xe2\x9a\x99")) };
    Segmented mode { { "Normal", "Low buffer" } };
};

// ---- Editor ---------------------------------------------------------------------------------------------
MasterMindEditor::MasterMindEditor (MasterMindProcessor& p) : AudioProcessorEditor (p), processorRef (p), ctx (p)
{
    setLookAndFeel (&lookAndFeel);
    juce::LookAndFeel::setDefaultLookAndFeel (&lookAndFeel);

    // analysis defaults from settings.json
    const auto a = ctx.settings.get ("analysis");
    if (a.isObject())
    {
        ctx.engine.fftOrder = juce::jlimit (12, 14, (int) a.getProperty ("fftOrder", 13));
        ctx.engine.smoothing = juce::jlimit (0, 4, (int) a.getProperty ("smoothing", 3));
        ctx.engine.tilt = (float) (double) a.getProperty ("tilt", 4.5);
        ctx.engine.channel = juce::jlimit (0, 4, (int) a.getProperty ("channel", 4));
    }
    processorRef.resetOnPlay = (bool) ctx.settings.get ("resetOnPlay", true);
    setLanguage (ctx.settings.get ("language", "en").toString() == "ru" ? Language::russian : Language::english);
    auto targets = ctx.engine.getTargets();
    targets.integratedLufs = (double) ctx.settings.get ("loudnessTarget", -14.0);
    ctx.engine.setTargets (targets);

    ctx.showTab = [this] (const juce::String& t) { showTab (t); };
    ctx.notify = [this] (const juce::String& m) { notify (m); };

    root = std::make_unique<Root>();
    addAndMakeVisible (*root);
    root->addMouseListener (this, true); // every click, for closing a value field (D-046)
    topBar = std::make_unique<TopBar> (ctx);
    tabBar = std::make_unique<TabBar> (ctx, *this);
    footer = std::make_unique<Footer> (ctx);
    spectrumCompact = std::make_unique<SpectrumPanel> (ctx, true);
    master = std::make_unique<MasterView> (ctx);
    eyes = std::make_unique<EyesView> (ctx);
    checksCompact = std::make_unique<ChecksPanel> (ctx, true);
    lowEnd = std::make_unique<LowEndView> (ctx);
    stereo = std::make_unique<StereoView> (ctx);
    spectrogram = std::make_unique<SpectrogramView> (ctx);
    refsView = std::make_unique<ReferencesView> (ctx);
    player = std::make_unique<RefPlayer> (ctx);
    for (juce::Component* c : std::initializer_list<juce::Component*> { topBar.get(), tabBar.get(), footer.get(), spectrumCompact.get(), master.get(),
                                                                         eyes.get(), checksCompact.get(), lowEnd.get(), stereo.get(), spectrogram.get(), refsView.get(),
                                                                         player.get() })
        root->addChildComponent (c);
    tipCard = std::make_unique<TipCard>();
    root->addChildComponent (*tipCard); // last: above every view (D-058)
    topBar->onScale = [this] (int i)
    {
        // D-056: 100 / 125 / 150 %, never larger than the screen
        const auto want = mm::window::sizeOf ((mm::window::SizePreset) juce::jlimit (0, 2, i));
        const auto next = mm::window::clampToWorkArea (want, primaryWorkArea());
        setSize (next.width, next.height);
    };
    processorRef.onStateRestored = [this] { topBar->update(); repaint(); };

    setResizable (true, true);
    setResizeLimits (mm::window::minimumSize.width, mm::window::minimumSize.height, mm::window::maximumSize.width, mm::window::maximumSize.height);
    const auto stored = ctx.settings.loadWindowSize().value_or (mm::window::size100);
    const auto initial = mm::window::clampToWorkArea (stored, primaryWorkArea());
    lastSavedSize = stored;
    setSize (initial.width, initial.height);
    initialised = true;
    for (auto* prm : processorRef.getParameters())
        prm->addListener (this);
    startTimerHz (30);
}

MasterMindEditor::~MasterMindEditor()
{
    stopTimer();
    for (auto* prm : processorRef.getParameters())
        prm->removeListener (this);
    processorRef.onStateRestored = nullptr;
    saveSizeIfChanged();
    processorRef.syncExtraState();
    root.reset();
    juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    setLookAndFeel (nullptr);
}

juce::Component& MasterMindEditor::getRoot() noexcept { return *root; }

bool MasterMindEditor::isCompactTab (const juce::String& t) const
{
    return t == "Overview" || t == "Master" || t == "Eyes";
}

void MasterMindEditor::showTab (const juce::String& name)
{
    currentTab = name;
    layoutContent();
    tabBar->repaint();
}

void MasterMindEditor::notify (const juce::String& message)
{
    toast = message;
    toastUntil = juce::Time::getMillisecondCounterHiRes() + 4000.0;
    repaint();
}

void MasterMindEditor::selectModule (int index)
{
    master->selectModule (index);
}

void MasterMindEditor::paint (juce::Graphics& g) { g.fillAll (col::bg); }

void MasterMindEditor::mouseDown (const juce::MouseEvent& e)
{
    // a value field of a knob (or any text field) closes when the click is outside it: the field
    // loses the keyboard focus and commits its text, as with Enter
    auto* focused = juce::Component::getCurrentlyFocusedComponent();
    if (dynamic_cast<juce::TextEditor*> (focused) == nullptr || e.eventComponent == nullptr)
        return;
    if (e.eventComponent == focused || focused->isParentOf (e.eventComponent))
        return;
    focused->giveAwayKeyboardFocus();
}

void MasterMindEditor::paintOverChildren (juce::Graphics& g)
{
    // Bypass greys out the plugin below the top bar; the controls stay usable (D-036). The red
    // monitoring frame and the MONITOR ON badge were removed at the user's request.
    if (ctx.monitoring.chainBypass.load() && ! (ctx.monitoring.referenceActive.load() && ctx.monitoring.refPlaying.load()))
    {
        const float sc = layoutScale (getWidth(), getHeight());
        const int top = juce::roundToInt ((float) topBar->getBottom() * sc);
        const auto area = getLocalBounds().withTrimmedTop (top);
        g.setColour (juce::Colour (0xff3a3d44).withAlpha (0.62f));
        g.fillRect (area);
        // label in the middle of the footer, where it covers no control
        const auto f = font (12.5f * sc, true);
        const juce::String label = root->getWidth() >= 900 ? tr ("BYPASS: you hear the input") : juce::String ("BYPASS");
        const int w = juce::roundToInt (juce::GlyphArrangement::getStringWidth (f, label) + 28.0f * sc);
        const auto fb = (footer->bypassArea + footer->getPosition()).toFloat() * sc;
        const auto pill = juce::Rectangle<int> (w, juce::roundToInt (22.0f * sc)).withCentre (fb.getCentre().roundToInt());
        g.setColour (juce::Colour (0xff23262c));
        g.fillRoundedRectangle (pill.toFloat(), pill.getHeight() * 0.5f);
        g.setColour (juce::Colour (0xffb9bec8));
        g.drawRoundedRectangle (pill.toFloat().reduced (0.5f), pill.getHeight() * 0.5f, 1.0f);
        g.setFont (f);
        g.drawText (label, pill, juce::Justification::centred);
    }
    if (toast.isNotEmpty() && juce::Time::getMillisecondCounterHiRes() < toastUntil)
    {
        const auto f = font (13.0f * layoutScale (getWidth(), getHeight()));
        const int w = std::min (getWidth() - 40, juce::roundToInt (juce::GlyphArrangement::getStringWidth (f, toast)) + 30);
        const juce::Rectangle<int> r ((getWidth() - w) / 2, getHeight() - 70, w, 32);
        g.setColour (col::tipBg);
        g.fillRoundedRectangle (r.toFloat(), 8.0f);
        g.setColour (col::tipText);
        g.setFont (f);
        g.drawFittedText (toast, r.reduced (12, 2), juce::Justification::centred, 2);
    }
}

void MasterMindEditor::resized()
{
    const float s = layoutScale (getWidth(), getHeight());
    mode = layoutModeFor (getWidth(), getHeight());
    const int lw = juce::roundToInt (getWidth() / s), lh = juce::roundToInt (getHeight() / s);
    root->setTransform (juce::AffineTransform::scale (s));
    root->setBounds (0, 0, lw, lh);

    const bool compact = mode == LayoutMode::compact;
    topBar->setMedium (mode == LayoutMode::medium);
    topBar->setCompact (compact || lw < 900); // narrow medium windows use the compact top bar
    topBar->setVisible (true);
    tabBar->setVisible (true);
    footer->setVisible (true);
    auto r = root->getLocalBounds();
    topBar->setBounds (r.removeFromTop (compact || lw < 900 ? 38 : 52));
    tabBar->setBounds (r.removeFromTop (compact ? 28 : 34));
    footer->setBounds (r.removeFromBottom (compact ? 30 : 38)); // two-line hint bar (mockup v18)
    tabBar->setTabs (compact ? juce::StringArray { "Overview", "Master", "Eyes", juce::String ("More ") + juce::String (juce::CharPointer_UTF8 ("\xe2\x96\xbe")) }
                             : juce::StringArray { "Master", "Eyes", "Low-End", "Stereo", "Spectrogram", "References" });
    if ((! compact && currentTab == "Overview") || currentTab == "Album") // D-062: no Album tab any more
        currentTab = "Master";
    const auto preset = mm::window::presetFor (currentSize());
    topBar->setScaleSector (preset == mm::window::SizePreset::custom ? -1 : (int) preset);
    layoutContent();
    if (initialised)
        saveDueAtMs = juce::Time::getMillisecondCounterHiRes() + saveDebounceMs;
}

void MasterMindEditor::layoutContent()
{
    for (juce::Component* c : std::initializer_list<juce::Component*> { spectrumCompact.get(), master.get(), eyes.get(), checksCompact.get(),
                                                                         lowEnd.get(), stereo.get(), spectrogram.get(), refsView.get() })
        c->setVisible (false);

    const bool compact = mode == LayoutMode::compact;
    auto r = root->getLocalBounds().withTrimmedTop (tabBar->getBottom()).withTrimmedBottom (compact ? 20 : 24).reduced (compact ? 6 : 8);
    const int gap = compact ? 6 : 8;
    const auto t = currentTab;

    // reference player while B plays (D-036)
    lastPlayer = ctx.monitoring.referenceActive.load();
    player->setVisible (lastPlayer);
    if (lastPlayer)
    {
        player->setCompact (compact);
        player->setBounds (r.removeFromTop (compact ? RefPlayer::heightCompact : RefPlayer::heightFull));
        r.removeFromTop (gap);
    }

    if (t == "Master")
    {
        master->setMode (compact ? MasterView::Mode::compact : (mode == LayoutMode::full ? MasterView::Mode::full : MasterView::Mode::medium));
        master->setBounds (r);
        master->setVisible (true);
    }
    else if (t == "Overview")
    {
        auto left = r.removeFromLeft (r.getWidth() * 61 / 100);
        spectrumCompact->setBounds (left);
        spectrumCompact->setVisible (true);
        r.removeFromLeft (gap);
        checksCompact->setBounds (r);
        checksCompact->setVisible (true);
    }
    else if (t == "Eyes")
    {
        eyes->setMedium (mode != LayoutMode::full);
        eyes->setBounds (r);
        eyes->setVisible (true);
    }
    else if (t == "Low-End")
    {
        lowEnd->setBounds (r);
        lowEnd->setVisible (true);
    }
    else if (t == "Stereo")
    {
        stereo->setBounds (r);
        stereo->setVisible (true);
    }
    else if (t == "Spectrogram")
    {
        spectrogram->setBounds (r);
        spectrogram->setVisible (true);
    }
    else if (t == "References")
    {
        refsView->setCompact (compact);
        refsView->setBounds (r);
        refsView->setVisible (true);
    }
    else
    {
        currentTab = compact ? "Overview" : "Master";
        layoutContent();
        return;
    }
    if (tipCard != nullptr && tipCard->isVisible())
        placeTip(); // the panels moved
}

void MasterMindEditor::saveSizeIfChanged()
{
    saveDueAtMs = 0.0;
    const auto size = currentSize();
    if (size == lastSavedSize || size.width <= 0 || size.height <= 0)
        return;
    if (ctx.settings.saveWindowSize (size))
        lastSavedSize = size;
}

void MasterMindEditor::updateTooltip()
{
    // the tooltip of the control under the mouse goes into the hint bar at once (mockup v18)
    const auto mouse = juce::Desktop::getMousePosition();
    auto* under = juce::Desktop::getInstance().findComponentAt (mouse);
    juce::Component* source = nullptr;
    juce::String text;
    for (auto* c = under; c != nullptr && c != root.get(); c = c->getParentComponent())
        if (c->getProperties().contains (tipProperty) && c->getProperties()[tipProperty].toString().isNotEmpty())
        {
            source = c;
            text = c->getProperties()[tipProperty].toString();
            break;
        }
    if (source != nullptr && ! root->isParentOf (source))
        source = nullptr;
    if (source == tipSource && text == tipText)
        return;
    tipSource = source;
    tipText = text;
    placeTip();
}

void MasterMindEditor::placeTip()
{
    // D-058 (mockup v26): the tip card takes the place of the Checks panel; a row of Checks or Tonal
    // balance gets its advice inline under the row; without a Checks panel the card floats in a corner
    // visible inside the root (isShowing() is false in the off-screen harness)
    const auto shown = [this] (const juce::Component* c)
    {
        for (; c != nullptr && c != root.get(); c = c->getParentComponent())
            if (! c->isVisible())
                return false;
        return c == root.get();
    };
    if (tipSource == nullptr || ! shown (tipSource))
    {
        tipCard->setVisible (false);
        return;
    }
    auto content = makeTip (tipText, tipSource, ctx.apvts);
    if (content.empty())
    {
        tipCard->setVisible (false);
        return;
    }
    const auto sourceArea = root->getLocalArea (tipSource, tipSource->getLocalBounds());
    if (const auto rowText = tipSource->getProperties()[tipRowProperty].toString(); rowText.isNotEmpty())
    {
        const auto row = root->getLocalArea (tipSource, juce::Rectangle<int>::fromString (rowText));
        tipCard->setContent (std::move (content), TipCard::Style::inline_);
        const int w = row.getWidth();
        const int h = tipCard->heightFor (w);
        const bool below = row.getBottom() + h <= sourceArea.getBottom() - 2 || row.getY() - h < sourceArea.getY();
        tipCard->setBounds (row.getX(), below ? row.getBottom() + 1 : row.getY() - h - 1, w, h);
    }
    else
    {
        const auto content0 = root->getLocalBounds().withTrimmedTop (tabBar->getBottom()).withTrimmedBottom (footer->getHeight());
        ChecksPanel* checks = nullptr;
        for (auto* c : { &master->getChecks(), &eyes->getChecks(), checksCompact.get() })
            if (shown (c) && c->getWidth() > 0)
                checks = c;
        if (checks != nullptr)
        {
            tipCard->setContent (std::move (content), TipCard::Style::panel);
            auto area = root->getLocalArea (checks, checks->getLocalBounds());
            const int h = tipCard->heightFor (area.getWidth());
            if (h > area.getHeight()) // a long tip grows upwards over the panels above
                area.setTop (std::max (content0.getY() + 4, area.getBottom() - h));
            tipCard->setBounds (area);
        }
        else
        {
            if (mode == LayoutMode::compact) // small window: the first sentence of the description (mockup v26)
                if (const int dot = content.description.indexOf (". "); dot > 0)
                    content.description = content.description.substring (0, dot + 1);
            tipCard->setContent (std::move (content), TipCard::Style::floating);
            const auto zone = content0.reduced (8);
            const int w = std::min (zone.getWidth(), std::max (300, std::min (400, zone.getWidth() * 45 / 100)));
            const int h = std::min (zone.getHeight(), tipCard->heightFor (w - 4) + 4);
            const juce::Rectangle<int> spots[] = { { zone.getRight() - w, zone.getBottom() - h, w, h }, { zone.getRight() - w, zone.getY(), w, h },
                                                   { zone.getX(), zone.getBottom() - h, w, h } };
            auto pick = spots[0];
            for (const auto& sp : spots)
                if (! sp.intersects (sourceArea))
                {
                    pick = sp;
                    break;
                }
            tipCard->setBounds (pick);
        }
    }
    tipCard->setVisible (true);
    tipCard->toFront (false);
}

void MasterMindEditor::timerCallback()
{
    // D-059: while the host is stopped no new analysis arrives; the views then repaint only after a
    // parameter change, a mouse move, or at the 4 Hz keep-alive (nothing they show can change)
    const bool newSnapshot = ctx.engine.copySnapshot (ctx.snap, lastSerial);
    if (newSnapshot)
        lastSerial = ctx.snap.serial;
    const auto mouse = juce::Desktop::getInstance().getMainMouseSource().getScreenPosition();
    // D-061: a plain mouse move changes nothing the views draw from (hover effects repaint themselves);
    // a drag still counts
    const bool mouseMoved = mouse != lastMouse && juce::Desktop::getInstance().getMainMouseSource().isDragging();
    lastMouse = mouse;
    const bool busy = newSnapshot || paramsTouched.exchange (false, std::memory_order_relaxed) || mouseMoved || forceNext
                      || frame % 8 == 0;
    forceNext = false;
    ctx.engine.setTargets ([&]
    {
        auto t = ctx.refs.checkTargets();
        t.integratedLufs = ctx.engine.getTargets().integratedLufs;
        return t;
    }());
    ctx.monitoring.collectGarbage();

    if (ctx.monitoring.referenceActive.load() != lastPlayer)
    {
        layoutContent();
        repaint();
    }
    if (player->isVisible())
        player->update();
    // grey while the bypassed project is heard (a paused reference lets the project play)
    if (const bool byp = ctx.monitoring.chainBypass.load() && ! (ctx.monitoring.referenceActive.load() && ctx.monitoring.refPlaying.load()); byp != lastBypass)
    {
        lastBypass = byp;
        repaint();
    }
    ++frame;
    if (frame % 3 == 0 && busy)
        topBar->update();
    if (frame % 5 == 0)
        footer->repaint(); // the CPU figure at 6 Hz
    if (busy)
    {
        if (spectrumCompact->isVisible())
            spectrumCompact->update();
        if (master->isVisible())
            master->update();
        if (eyes->isVisible())
            eyes->update();
        if (checksCompact->isVisible())
            checksCompact->repaint();
        if (lowEnd->isVisible())
            lowEnd->update();
        if (stereo->isVisible())
            stereo->update();
        if (spectrogram->isVisible())
            spectrogram->update();
    }
    if (! tipPinned)
        updateTooltip();
    if (toast.isNotEmpty() && juce::Time::getMillisecondCounterHiRes() > toastUntil)
    {
        toast.clear();
        repaint();
    }
    if (saveDueAtMs > 0.0 && juce::Time::getMillisecondCounterHiRes() >= saveDueAtMs)
        saveSizeIfChanged();
}
