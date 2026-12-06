// Layout test harness (spec section 10): renders the editor at several sizes, fails if any
// control leaves the window or overlaps a neighbouring control, and writes PNG snapshots.
#include <functional>
#include <typeinfo>
#include "PluginProcessor.h"
#include "reference/ReferenceLibrary.h"
#include "reference/TrackAnalysis.h"
#include "ui/AutoMatch.h"
#include "state/Parameters.h"
#include "ui/Locale.h"
#include "ui/ModuleEditors.h"
#include "ui/PluginEditor.h"
#include "ui/TooltipText.h"
#include "ui/Widgets.h"
#include "state/GlobalSettings.h"
#include "state/WindowSizing.h"
#include <optional>

#include <juce_gui_basics/juce_gui_basics.h>

#include <cstdio>

namespace
{
bool isControl (juce::Component* c)
{
    return dynamic_cast<mm::ui::Knob*> (c) != nullptr || dynamic_cast<juce::Button*> (c) != nullptr || dynamic_cast<juce::ComboBox*> (c) != nullptr
        || dynamic_cast<mm::ui::Segmented*> (c) != nullptr || dynamic_cast<mm::ui::Led*> (c) != nullptr;
}

bool insideViewport (juce::Component* c)
{
    for (auto* p = c->getParentComponent(); p != nullptr; p = p->getParentComponent())
        if (dynamic_cast<juce::Viewport*> (p) != nullptr)
            return true;
    return false;
}

void collect (juce::Component* c, std::vector<juce::Component*>& out)
{
    if (! c->isVisible())
        return;
    if (isControl (c))
        out.push_back (c);
    for (auto* child : c->getChildren())
        collect (child, out);
}

/** Every visible knob has a tooltip text with advice (D-034, D-038): returns the number of misses. */
int checkKnobTips (juce::Component& root, const juce::String& label)
{
    std::vector<juce::Component*> all;
    std::function<void (juce::Component*)> walk = [&] (juce::Component* c)
    {
        for (auto* ch : c->getChildren())
        {
            if (ch->isVisible())
            {
                all.push_back (ch);
                walk (ch);
            }
        }
    };
    walk (&root);
    int misses = 0;
    for (auto* c : all)
        if (dynamic_cast<mm::ui::Knob*> (c) != nullptr)
        {
            const auto tip = c->getProperties()[mm::ui::tipProperty].toString();
            bool ok = false;
            if (tip.startsWith ("k:"))
                for (const auto& k : mm::ui::tips::knobs())
                    if (tip.substring (2) == k.id)
                        ok = juce::String (k.text).isNotEmpty() && juce::String (k.tip).isNotEmpty();
            if (! ok)
            {
                std::printf ("%s: knob without tooltip advice (%s)\n", label.toRawUTF8(), tip.toRawUTF8());
                ++misses;
            }
        }
    return misses;
}

int checkLayout (juce::Component& root, const juce::String& label)
{
    std::vector<juce::Component*> controls;
    collect (&root, controls);
    int failures = 0;
    const auto bounds = root.getLocalBounds();
    for (size_t i = 0; i < controls.size(); ++i)
    {
        auto* a = controls[i];
        if (insideViewport (a))
            continue;
        const auto ra = root.getLocalArea (a, a->getLocalBounds());
        if (ra.isEmpty() || ! bounds.contains (ra))
        {
            std::printf ("  [%s] outside the window: %s %s\n", label.toRawUTF8(), a->getName().toRawUTF8(), ra.toString().toRawUTF8());
            ++failures;
        }
        for (size_t j = i + 1; j < controls.size(); ++j)
        {
            auto* b = controls[j];
            if (insideViewport (b) || a->isParentOf (b) || b->isParentOf (a))
                continue;
            const auto rb = root.getLocalArea (b, b->getLocalBounds());
            if (ra.reduced (1).intersects (rb.reduced (1)))
            {
                auto describe = [] (juce::Component* c)
                {
                    if (auto* btn = dynamic_cast<juce::Button*> (c))
                        return "button '" + btn->getButtonText() + "'";
                    if (auto* k = dynamic_cast<mm::ui::Knob*> (c))
                        return "knob " + k->getParamId();
                    return juce::String (typeid (*c).name());
                };
                std::printf ("  [%s] overlap: %s %s and %s %s\n", label.toRawUTF8(), describe (a).toRawUTF8(), ra.toString().toRawUTF8(),
                             describe (b).toRawUTF8(), rb.toString().toRawUTF8());
                ++failures;
            }
        }
    }
    return failures;
}

void feedAudio (MasterMindProcessor& p, double seconds)
{
    const double fs = 48000.0;
    const int block = 512;
    juce::AudioBuffer<float> b (2, block);
    juce::MidiBuffer midi;
    juce::Random r (5);
    double phase = 0.0, b0 = 0, b1 = 0, b2 = 0;
    for (int n = 0; n < (int) (seconds * fs / block); ++n)
    {
        for (int i = 0; i < block; ++i)
        {
            const double w = r.nextDouble() * 2.0 - 1.0;
            b0 = 0.99765 * b0 + w * 0.0990460;
            b1 = 0.96300 * b1 + w * 0.2965164;
            b2 = 0.57000 * b2 + w * 1.0526913;
            const double pink = (b0 + b1 + b2 + w * 0.1848) * 0.06;
            phase += 2.0 * juce::MathConstants<double>::pi * 46.25 / fs;
            const double kick = 0.35 * std::sin (phase);
            b.setSample (0, i, (float) (pink + kick));
            b.setSample (1, i, (float) (pink * 0.8 + kick));
        }
        p.processBlock (b, midi);
        if (n % 20 == 0)
            juce::Thread::sleep (1);
    }
}
} // namespace


/** D-056 mockup gallery: three references, every module working, a snapshot of every tab and module
    (MM_GALLERY=<folder>). */
int runGallery (const juce::File& dir)
{
    dir.createDirectory();
    MasterMindProcessor proc;
    proc.setPlayConfigDetails (2, 2, 48000.0, 512);
    proc.prepareToPlay (48000.0, 512);
    // three references with different tonal balance: metal-like noise with a different low end and top
    const auto makeRef = [] (double subGain, double airGain, int seed)
    {
        mm::analysis::TapAnalyzer a;
        a.setLightweight (true);
        a.prepare (48000.0, 13);
        juce::Random r (seed);
        juce::IIRFilter lowShelf[2], highShelf[2];
        for (auto& f : lowShelf)
            f.setCoefficients (juce::IIRCoefficients::makeLowShelf (48000.0, 90.0, 0.7, (float) subGain));
        for (auto& f : highShelf)
            f.setCoefficients (juce::IIRCoefficients::makeHighShelf (48000.0, 5000.0, 0.7, (float) airGain));
        std::vector<float> l (4096), rr (4096);
        double b0 = 0, b1 = 0, b2 = 0, ph = 0;
        for (int block = 0; block < 240; ++block)
        {
            for (int i = 0; i < 4096; ++i)
            {
                const double w = r.nextDouble() * 2.0 - 1.0;
                b0 = 0.99765 * b0 + w * 0.0990460;
                b1 = 0.96300 * b1 + w * 0.2965164;
                b2 = 0.57000 * b2 + w * 1.0526913;
                ph += 2.0 * juce::MathConstants<double>::pi * 49.0 / 48000.0;
                const double v = (b0 + b1 + b2 + w * 0.1848) * 0.08 + 0.25 * std::sin (ph) * std::exp (-std::fmod (block * 4096 + i, 12000) / 3000.0);
                l[(size_t) i] = (float) v;
                rr[(size_t) i] = (float) (v * 0.95);
            }
            for (int c = 0; c < 2; ++c)
            {
                auto* d = c == 0 ? l.data() : rr.data();
                lowShelf[c].processSamples (d, 4096);
                highShelf[c].processSamples (d, 4096);
            }
            a.process (l.data(), rr.data(), 4096);
        }
        return mm::reference::fromAnalyzer (a, 240.0 * 4096.0 / 48000.0);
    };
    auto& refs = proc.getReferences();
    const char* names[] = { "Gojira - Amazonia.wav", "Meshuggah - Bleed.wav", "Spiritbox - Holy Roller.wav" };
    const double sub[] = { 1.4, 0.8, 1.9 }, air[] = { 1.0, 0.7, 1.4 };
    for (int i = 0; i < 3; ++i)
    {
        auto t = makeRef (sub[i], air[i], 11 + i);
        t.name = juce::File (names[i]).getFileNameWithoutExtension();
        refs.setAnalysed (i, dir.getChildFile (names[i]), t);
    }
    refs.choose (1);
    // every module working
    for (auto [id, v] : std::initializer_list<std::pair<const char*, double>> {
             { "in_on", 1 }, { "pc_mud_freq", 220 }, { "pc_mud_cut", 2.5 }, { "pc_fizz_freq", 3600 }, { "pc_fizz_cut", 1.8 }, { "pc_side_lc", 1 }, { "pc_trim_auto", 1 }, { "eq_on", 1 }, { "pq_lo_boost", 4 }, { "pq_lo_atten", 2 }, { "pq_hi_boost", 3 }, { "pq_hi_atten", 2 }, { "pq_lowcut", 25 },
             { "mb_on", 1 }, { "lem_on", 1 }, { "lem_sub_on", 1 }, { "lem_sub_amount", 30 }, { "lem_lift_db", 3 }, { "lem_tr_on", 1 }, { "lem_tr_amount", 25 },
             { "lem_harm_char", 2 }, { "lem_tight_amount", 40 }, { "bus_on", 1 }, { "sat_on", 1 }, { "sat_b2_drive", 3 }, { "sat_b4_drive", 1.5 }, { "st_on", 1 },
             { "st_high_width", 120 }, { "clip_on", 1 }, { "lim_on", 1 }, { "lim_drive", 5 } })
        if (auto* prm = proc.getValueTreeState().getParameter (id))
            prm->setValueNotifyingHost (prm->convertTo0to1 ((float) v));
    feedAudio (proc, 8.0);
    auto editor = std::unique_ptr<MasterMindEditor> (dynamic_cast<MasterMindEditor*> (proc.createEditor()));
    if (juce::SystemStats::getEnvironmentVariable ("MM_PAINT_BENCH", {}).isNotEmpty())
    {
        // D-059: software paint time per frame of each view (relative cost of the 30 Hz updates)
        editor->setSize (1280, 800);
        const auto bench = [&] (const char* tab, int module)
        {
            editor->showTab (tab);
            if (module >= 0)
                editor->selectModule (module);
            feedAudio (proc, 0.2);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (30);
            editor->forceUpdate();
            juce::Image img (juce::Image::ARGB, 1280, 800, true);
            const auto t0 = juce::Time::getMillisecondCounterHiRes();
            const int frames = 30;
            for (int i = 0; i < frames; ++i)
            {
                juce::Graphics g (img);
                editor->paintEntireComponent (g, true);
            }
            const auto upd0 = juce::Time::getMillisecondCounterHiRes();
            for (int i = 0; i < frames; ++i)
                editor->forceUpdate();
            const auto t1 = juce::Time::getMillisecondCounterHiRes();
            std::printf ("%-12s module %2d: paint %6.2f ms/frame, update %5.2f ms/frame\n", tab, module, (upd0 - t0) / frames, (t1 - upd0) / frames);
        };
        // the most expensive components of the Master view with the Multiband editor
        editor->showTab ("Master");
        editor->selectModule (3);
        editor->forceUpdate();
        std::function<void (juce::Component&, int)> walk = [&] (juce::Component& c, int depth)
        {
            for (auto* ch : c.getChildren())
            {
                if (! ch->isVisible() || ch->getWidth() <= 0 || ch->getHeight() <= 0)
                    continue;
                juce::Image img (juce::Image::ARGB, ch->getWidth(), ch->getHeight(), true);
                juce::Graphics g (img);
                ch->paintEntireComponent (g, true);
                const auto t0 = juce::Time::getMillisecondCounterHiRes();
                for (int i = 0; i < 20; ++i)
                    ch->paintEntireComponent (g, true);
                const double ms = (juce::Time::getMillisecondCounterHiRes() - t0) / 20.0;
                if (ms > 0.15)
                    std::printf ("%*s%s %s %dx%d: %.2f ms\n", depth * 2, "", typeid (*ch).name(), ch->getName().toRawUTF8(), ch->getWidth(), ch->getHeight(), ms);
                if (depth < 4 && ms > 0.3)
                    walk (*ch, depth + 1);
            }
        };
        walk (*editor, 0);
        for (const char* tab : { "Eyes", "Low-End", "Stereo", "Spectrogram", "References" })
            bench (tab, -1);
        for (int m = 0; m < mm::ui::numModuleCards; ++m)
            bench ("Master", m);
        return 0;
    }
    const auto shot = [&] (int w, int h, const char* tab, int module, const juce::String& file)
    {
        editor->setSize (w, h);
        editor->showTab (tab);
        if (module >= 0)
            editor->selectModule (module);
        for (int i = 0; i < 8; ++i)
        {
            feedAudio (proc, 0.2);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (30);
            editor->forceUpdate();
        }
        auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f);
        const auto f = dir.getChildFile (file);
        f.deleteFile();
        juce::FileOutputStream os (f);
        juce::PNGImageFormat().writeImageToStream (image, os);
        std::printf ("%s\n", f.getFileName().toRawUTF8());
    };
    for (int m = 0; m < mm::ui::numModuleCards; ++m)
        shot (1280, 800, "Master", m, "master-" + juce::String (mm::ui::moduleList()[(size_t) m].key) + ".png");
    for (const char* tab : { "Eyes", "Low-End", "Stereo", "Spectrogram", "References" })
        shot (1280, 800, tab, -1, juce::String (tab).toLowerCase() + ".png");
    refs.setAverage (true);
    shot (1280, 800, "References", -1, "references-average.png");
    shot (1280, 800, "Eyes", -1, "eyes-average.png");
    refs.setAverage (false);
    shot (1600, 1000, "Master", 5, "scale125-master-le.png");
    shot (1920, 1200, "Master", 8, "scale150-master-li.png");
    shot (640, 400, "Master", 5, "compact-master-le.png");
    // D-062: the Pre-Clean EQ (mockup v28): at work, Auto-Listen, at 125 %, compact, in Russian, off
    {
        auto& ctx = editor->getContext();
        shot (1280, 800, "Master", 0, "master-pc.png");
        ctx.setPreCleanSolo (1, true);
        shot (1280, 800, "Master", 0, "master-pc-solo.png");
        ctx.setPreCleanSolo (1, false);
        shot (1600, 1000, "Master", 0, "scale125-master-pc.png");
        shot (640, 400, "Master", 0, "compact-master-pc.png");
        mm::ui::setLanguage (mm::ui::Language::russian);
        shot (1280, 800, "Master", 0, "ru-master-pc.png");
        mm::ui::setLanguage (mm::ui::Language::english);
        auto* on = proc.getValueTreeState().getParameter ("in_on");
        on->setValueNotifyingHost (0.0f);
        shot (1280, 800, "Master", 0, "master-pc-off.png");
        on->setValueNotifyingHost (1.0f);
    }
    // D-060: Stereo (mockup v27) with the guard at work, at 125 %, compact and in Russian
    {
        const auto setP = [&proc] (const char* id, float v)
        {
            auto* prm = proc.getValueTreeState().getParameter (id);
            prm->setValueNotifyingHost (prm->convertTo0to1 (v));
        };
        setP ("st_guard_on", 1.0f);
        setP ("st_guard_thr", 0.995f);
        setP ("st_mid_width", 140.0f);
        setP ("st_high_width", 160.0f);
        setP ("st_ms_balance", 2.0f);
        setP ("st_lr_balance", -0.4f);
        shot (1280, 800, "Master", 6, "master-st-guard.png");
        shot (1600, 1000, "Master", 6, "scale125-master-st.png");
        shot (640, 400, "Master", 6, "compact-master-st.png");
        mm::ui::setLanguage (mm::ui::Language::russian);
        shot (1280, 800, "Master", 6, "ru-master-st.png");
        mm::ui::setLanguage (mm::ui::Language::english);
        for (const char* id : { "st_guard_on", "st_guard_thr", "st_mid_width", "st_high_width", "st_ms_balance", "st_lr_balance" })
        {
            auto* prm = proc.getValueTreeState().getParameter (id);
            prm->setValueNotifyingHost (prm->getDefaultValue());
        }
        shot (1280, 800, "Master", 6, "master-st-default.png");
        setP ("st_high_width", 120.0f);
    }
    // D-058: the tip card in place of Checks, inline under a row, floating where no Checks panel is shown
    {
        const std::function<juce::Component* (juce::Component&, const juce::String&, const char*, int)> find =
            [&] (juce::Component& c, const juce::String& tip, const char* prop, int val) -> juce::Component*
        {
            if (c.isVisible() && c.getProperties()[mm::ui::tipProperty].toString() == tip
                && (prop == nullptr || (int) c.getProperties()[prop] == val))
                return &c;
            for (auto* ch : c.getChildren())
                if (ch->isVisible())
                    if (auto* r = find (*ch, tip, prop, val))
                        return r;
            return nullptr;
        };
        const auto tipShot = [&] (int w, int h, const char* tab, int module, const char* tip, const char* prop, int val, const juce::String& file)
        {
            editor->setSize (w, h);
            editor->showTab (tab);
            if (module >= 0)
                editor->selectModule (module);
            for (int i = 0; i < 4; ++i)
            {
                feedAudio (proc, 0.2);
                juce::MessageManager::getInstance()->runDispatchLoopUntil (30);
                editor->forceUpdate();
            }
            auto* src = find (editor->getRoot(), tip, prop, val);
            if (src == nullptr)
            {
                std::printf ("FAIL no component with the tip %s\n", tip);
                return;
            }
            editor->showTipFor (src);
            auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f);
            editor->showTipFor (nullptr);
            const auto f = dir.getChildFile (file);
            f.deleteFile();
            juce::FileOutputStream os (f);
            juce::PNGImageFormat().writeImageToStream (image, os);
            std::printf ("%s\n", f.getFileName().toRawUTF8());
        };
        mm::ui::setLanguage (mm::ui::Language::russian);
        tipShot (1280, 800, "Master", 4, "k:sat.drive", "satBand", 1, "tip-master-sat-drive.png");
        tipShot (1280, 800, "Master", 4, "c:sat.mute", "satBand", 1, "tip-master-sat-mute.png");
        tipShot (1280, 800, "Master", 3, "k:mb.thresh", "band", 1, "tip-master-mb-thresh.png");
        tipShot (1280, 800, "Eyes", -1, "c:tb.mode", nullptr, 0, "tip-eyes-tbmode.png");
        tipShot (1280, 800, "Low-End", -1, "c:lo.listen", nullptr, 0, "tip-lowend-listen.png");
        tipShot (1600, 1000, "Master", 5, "k:le.lift", nullptr, 0, "tip-scale125-le-lift.png");
        tipShot (640, 400, "Master", 5, "k:le.lift", nullptr, 0, "tip-compact-le-lift.png");
        // a row of Checks: the advice opens under the row
        {
            editor->setSize (1280, 800);
            editor->showTab ("Eyes");
            for (int i = 0; i < 4; ++i)
            {
                feedAudio (proc, 0.2);
                juce::MessageManager::getInstance()->runDispatchLoopUntil (30);
                editor->forceUpdate();
            }
            std::function<mm::ui::ChecksPanel* (juce::Component&)> checks = [&] (juce::Component& c) -> mm::ui::ChecksPanel*
            {
                if (auto* cp = dynamic_cast<mm::ui::ChecksPanel*> (&c); cp != nullptr && cp->isVisible())
                    return cp;
                for (auto* ch : c.getChildren())
                    if (ch->isVisible())
                        if (auto* r = checks (*ch))
                            return r;
                return nullptr;
            };
            if (auto* cp = checks (editor->getRoot()))
            {
                const auto b = cp->getLocalBounds().withTrimmedTop (34).reduced (6, 2);
                const int rowH = b.getHeight() / 11;
                mm::ui::setTipRow (*cp, { b.getX(), b.getY() + 8 * rowH, b.getWidth(), rowH });
                mm::ui::setTip (*cp, juce::String::fromUTF8 ("t:PLR 7.8 LU\nМало пиков: барабаны сжаты. Уменьшите Drive лимитера на 1–2 dB или включите Transients."));
                editor->showTipFor (cp);
                auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f);
                editor->showTipFor (nullptr);
                mm::ui::setTip (*cp, {});
                const auto f = dir.getChildFile ("tip-eyes-checks-row.png");
                f.deleteFile();
                juce::FileOutputStream os (f);
                juce::PNGImageFormat().writeImageToStream (image, os);
                std::printf ("%s\n", f.getFileName().toRawUTF8());
            }
        }
        mm::ui::setLanguage (mm::ui::Language::english);
    }
    // D-057: the reference player with its volume bar
    {
        auto ra = std::make_unique<mm::monitoring::ReferenceAudio>();
        ra->audio.setSize (2, 48000 * 20);
        for (int i = 0; i < ra->audio.getNumSamples(); ++i)
        {
            const float v = 0.4f * std::sin ((float) i * 0.013f) * (0.5f + 0.5f * std::sin ((float) i * 0.00002f));
            ra->audio.setSample (0, i, v);
            ra->audio.setSample (1, i, v);
        }
        ra->integrated = -9.0;
        ra->name = "Darko US - Distant World";
        ra->slot = 1;
        ra->computeOverview();
        auto& mon = proc.getMonitoring();
        mon.setReference (std::move (ra));
        mon.refVolumeDb = -4.5f;
        mon.referenceActive = true;
        mon.refPlaying = true;
        shot (1280, 800, "References", -1, "player-volume.png");
        mon.referenceActive = false;
        mon.refPlaying = false;
    }
    editor.reset();
    proc.releaseResources();
    return 0;
}

/** Crackle hunt (MM_CRACKLE=1): the real processor with its threads, a two-sine input in host-like
    block sizes; prints the peak above 6 kHz (the clean output has nothing there). */
int runCrackle()
{
    for (double fs : { 44100.0, 48000.0, 96000.0 })
        for (int maxBlock : { 128, 512, 1024, 2048 })
            for (int variant = 0; variant < 3; ++variant)
            {
                MasterMindProcessor proc;
                proc.setPlayConfigDetails (2, 2, fs, maxBlock);
                proc.prepareToPlay (fs, maxBlock);
                auto& st = proc.getValueTreeState();
                const auto set = [&] (const char* id, float v) { if (auto* p = st.getParameter (id)) p->setValueNotifyingHost (p->convertTo0to1 (v)); };
                if (variant == 1)
                    for (auto* id : { "in_on", "bus_on", "eq_on", "mb_on", "sat_on", "lem_on", "st_on", "clip_on", "lim_on" })
                        set (id, 1.0f);
                juce::Thread::sleep (200);
                const int total = (int) (fs * 6.0);
                juce::AudioBuffer<float> out (2, total);
                juce::MidiBuffer midi;
                juce::Random r (3);
                const double twoPi = 6.283185307179586;
                for (int start = 0; start < total;)
                {
                    const int n = std::min (total - start, variant == 2 ? 1 + r.nextInt (maxBlock) : maxBlock);
                    juce::AudioBuffer<float> b (2, n);
                    for (int i = 0; i < n; ++i)
                    {
                        const double t = (start + i) / fs;
                        b.setSample (0, i, (float) (0.2 * std::sin (twoPi * 60.0 * t) + 0.1 * std::sin (twoPi * 250.0 * t)));
                        b.setSample (1, i, (float) (0.2 * std::sin (twoPi * 60.0 * t + 0.3) + 0.1 * std::sin (twoPi * 250.0 * t + 0.5)));
                    }
                    proc.processBlock (b, midi);
                    for (int ch = 0; ch < 2; ++ch)
                        out.copyFrom (ch, start, b, ch, 0, n);
                    start += n;
                    if ((start / maxBlock) % 8 == 0)
                        juce::Thread::sleep (1);
                }
                double peak = 0.0;
                int at = -1;
                for (int ch = 0; ch < 2; ++ch)
                {
                    juce::IIRFilter a, c;
                    a.setCoefficients (juce::IIRCoefficients::makeHighPass (fs, 6000.0, 0.54));
                    c.setCoefficients (juce::IIRCoefficients::makeHighPass (fs, 6000.0, 1.31));
                    for (int i = 0; i < total; ++i)
                    {
                        const double y = c.processSingleSampleRaw (a.processSingleSampleRaw (out.getSample (ch, i)));
                        if (i > total / 3 && std::abs (y) > peak)
                        {
                            peak = std::abs (y);
                            at = i;
                        }
                    }
                }
                std::printf ("fs %6.0f block %4d %-12s HF peak %7.1f dBFS at %d (lat %d)\n", fs, maxBlock,
                             variant == 0 ? "off" : variant == 1 ? "all on" : "off,random", 20.0 * std::log10 (std::max (peak, 1e-12)), at,
                             proc.getLatencySamples());
                proc.releaseResources();
            }
    return 0;
}

/** Real-time budget per host block (MM_RTBENCH=1): average and worst processBlock time as a share
    of the block duration. A block over 100 % is a dropout (a click) in the host. */
int runRtBench()
{
    const double fs = 48000.0;
    const char* ids[] = { "in_on", "bus_on", "eq_on", "mb_on", "sat_on", "lem_on", "st_on", "clip_on", "lim_on" };
    const auto only = juce::SystemStats::getEnvironmentVariable ("MM_RTBENCH", {});
    for (int variant = 0; variant < 12; ++variant)
        for (int block : { 32, 64, 256 })
        {
            if (only == "all" && variant != 10 && variant != 11)
                continue;
            MasterMindProcessor proc;
            proc.setPlayConfigDetails (2, 2, fs, block);
            proc.prepareToPlay (fs, block);
            auto& st = proc.getValueTreeState();
            const auto set = [&] (const char* id, float v) { if (auto* p = st.getParameter (id)) p->setValueNotifyingHost (p->convertTo0to1 (v)); };
            for (int m = 0; m < 9; ++m)
                set (ids[m], variant == m + 1 || variant >= 10 ? 1.0f : 0.0f);
            set ("pc_mud_cut", 2.0f);
            set ("pc_fizz_cut", 1.5f);
            set ("lim_drive", 6.0f);
            set ("clip_drive", 3.0f);
            if (variant == 11)
                set ("proc_mode", 1.0f);
            juce::Thread::sleep (300); // the worker builds the linear-phase kernels
            juce::AudioBuffer<float> b (2, block);
            juce::MidiBuffer midi;
            juce::Random r (5);
            const int blocks = (int) (fs * 4.0 / block);
            double sum = 0.0, worst = 0.0;
            int over50 = 0, over100 = 0;
            const double budget = block / fs;
            for (int n = 0; n < blocks; ++n)
            {
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < block; ++i)
                        b.setSample (ch, i, 0.3f * (r.nextFloat() * 2.0f - 1.0f));
                const auto t0 = juce::Time::getHighResolutionTicks();
                proc.processBlock (b, midi);
                const double t = juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0);
                if (n > blocks / 6)
                {
                    sum += t;
                    worst = std::max (worst, t);
                    over50 += t > 0.5 * budget;
                    over100 += t > budget;
                }
                const double left = budget - t;
                if (left > 0.002)
                    juce::Thread::sleep ((int) (left * 1000.0) - 1);
            }
            const int counted = blocks - blocks / 6 - 1;
            std::printf ("%-12s block %3d  avg %5.1f %%  worst %6.1f %%  >50%%: %d  >100%%: %d of %d  latency %d\n",
                         variant == 0 ? "off" : variant >= 10 ? (variant == 10 ? "all normal" : "all lowbuf") : ids[variant - 1], block,
                         100.0 * sum / counted / budget, 100.0 * worst / budget, over50, over100, counted, proc.getLatencySamples());
            proc.releaseResources();
        }
    return 0;
}

int main (int argc, char** argv)
{
    std::setvbuf (stdout, nullptr, _IONBF, 0); // progress stays visible if a step crashes
    juce::ScopedJuceInitialiser_GUI gui;
    // the harness opens many editors: keep the stored window size of the user and put it back at the end
    const mm::GlobalSettings userSettings (mm::GlobalSettings::defaultFile());
    const auto userSize = userSettings.loadWindowSize();
    struct RestoreSize
    {
        const mm::GlobalSettings& settings;
        std::optional<mm::window::Size> size;
        ~RestoreSize()
        {
            if (size.has_value())
                settings.saveWindowSize (*size);
        }
    } restoreSize { userSettings, userSize };
    if (juce::SystemStats::getEnvironmentVariable ("MM_RTBENCH", {}).isNotEmpty())
        return runRtBench();
    if (juce::SystemStats::getEnvironmentVariable ("MM_CRACKLE", {}).isNotEmpty())
        return runCrackle();
    if (const auto g = juce::SystemStats::getEnvironmentVariable ("MM_GALLERY", {}); g.isNotEmpty())
        return runGallery (juce::File (g));

    const juce::File outDir = argc > 1 ? juce::File (juce::String (argv[1])) : juce::File::getCurrentWorkingDirectory().getChildFile ("ui-snapshots");
    outDir.createDirectory();


    // D-065: the window size survives closing and opening the editor (a resize, then the scale presets)
    {
        MasterMindProcessor wp;
        juce::Rectangle<int> area;
        if (const auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
            area = d->userBounds.toNearestIntEdges();
        bool sizeOk = true;
        for (const mm::window::Size want : { mm::window::Size { 1111, 707 }, mm::window::Size { 1280, 800 }, mm::window::Size { 1024, 640 } })
        {
            {
                std::unique_ptr<juce::AudioProcessorEditor> e (wp.createEditor());
                e->setSize (want.width, want.height);
                juce::MessageManager::getInstance()->runDispatchLoopUntil (60);
            } // closed: the destructor stores the size
            std::unique_ptr<juce::AudioProcessorEditor> e (wp.createEditor());
            const auto expect = mm::window::clampToWorkArea (want, { area.getWidth(), area.getHeight() });
            if (e->getWidth() != expect.width || e->getHeight() != expect.height)
            {
                std::printf ("window size: closed at %dx%d, opened at %dx%d (expected %dx%d)\n", want.width, want.height, e->getWidth(), e->getHeight(), expect.width,
                             expect.height);
                sizeOk = false;
            }
        }
        std::printf (sizeOk ? "window size memory: ok\n" : "window size memory: FAILED\n");
        if (! sizeOk)
            return 1;
    }

    // like pluginval's Editor test: open and close the editor before any audio was prepared
    {
        MasterMindProcessor fresh;
        for (int i = 0; i < 2; ++i)
        {
            std::unique_ptr<juce::AudioProcessorEditor> e (fresh.createEditor());
            e->setSize (1280, 800);
            for (int k = 0; k < 10; ++k)
            {
                juce::MessageManager::getInstance()->runDispatchLoopUntil (35);
                dynamic_cast<MasterMindEditor*> (e.get())->forceUpdate();
            }
            for (const char* tab : { "Eyes", "Low-End", "Stereo", "Spectrogram", "References", "Master" })
            {
                dynamic_cast<MasterMindEditor*> (e.get())->showTab (tab);
                dynamic_cast<MasterMindEditor*> (e.get())->forceUpdate();
                (void) e->createComponentSnapshot (e->getLocalBounds(), true, 0.5f);
            }
            for (int m = 0; m < mm::ui::numModuleCards; ++m)
            {
                dynamic_cast<MasterMindEditor*> (e.get())->selectModule (m);
                dynamic_cast<MasterMindEditor*> (e.get())->forceUpdate();
                (void) e->createComponentSnapshot (e->getLocalBounds(), true, 0.5f);
            }
        }
        std::printf ("unprepared editor: ok\n");
    }

    // like pluginval's fuzz and state tests: random parameter values while processing, state round trips
    {
        MasterMindProcessor fz;
        std::unique_ptr<juce::AudioProcessorEditor> e (fz.createEditor());
        juce::Random rnd (77);
        int nonFinite = 0;
        for (double sr : { 44100.0, 96000.0, 48000.0 })
        {
            const int maxBlock = 1024;
            fz.setPlayConfigDetails (2, 2, sr, maxBlock);
            fz.prepareToPlay (sr, maxBlock);
            juce::AudioBuffer<float> b (2, maxBlock);
            juce::MidiBuffer midi;
            for (int it = 0; it < 120; ++it)
            {
                for (auto* p : fz.getParameters())
                    if (rnd.nextInt (4) == 0)
                        p->setValueNotifyingHost (rnd.nextFloat());
                const int n = 1 + rnd.nextInt (maxBlock);
                juce::AudioBuffer<float> view (b.getArrayOfWritePointers(), 2, n);
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < n; ++i)
                        view.setSample (ch, i, 0.8f * (rnd.nextFloat() * 2.0f - 1.0f));
                fz.processBlock (view, midi);
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < n; ++i)
                        if (! std::isfinite (view.getSample (ch, i)))
                            ++nonFinite;
                if (it % 30 == 0)
                {
                    juce::MemoryBlock state;
                    fz.getStateInformation (state);
                    fz.setStateInformation (state.getData(), (int) state.getSize());
                    juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
                    dynamic_cast<MasterMindEditor*> (e.get())->forceUpdate();
                }
            }
            fz.releaseResources();
        }
        e.reset();
        std::printf ("fuzz: %d non-finite samples\n", nonFinite);
        if (nonFinite > 0)
            return 1;
    }

    MasterMindProcessor proc;
    proc.setPlayConfigDetails (2, 2, 48000.0, 512);
    proc.prepareToPlay (48000.0, 512);
    // a realistic chain so meters show something
    for (auto [id, v] : std::initializer_list<std::pair<const char*, double>> { { "eq_on", 1 }, { "pq_lo_boost", 4 }, { "pq_lo_atten", 2 }, { "pq_hi_boost", 3 },
                                                                               { "pq_hi_atten", 2 }, { "lem_on", 1 }, { "bus_on", 1 }, { "clip_on", 1 }, { "lim_on", 1 },
                                                                               { "lim_drive", 4 }, { "hpf_on", 1 } })
        if (auto* p = proc.getValueTreeState().getParameter (id))
            p->setValueNotifyingHost (p->convertTo0to1 ((float) v));
    feedAudio (proc, 6.0);
    for (int i = 0; i < 40; ++i)
    {
        juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
    }

    auto editor = std::unique_ptr<MasterMindEditor> (dynamic_cast<MasterMindEditor*> (proc.createEditor()));
    struct Shot
    {
        int w, h;
        const char* tab;
        bool monitor;
        int module = 3; // Master editor: 0 Pre-Clean ... 8 Limiter (D-062 order) (D-050: no Output card)
    };
    const Shot shots[] = { { 1280, 800, "Master", false, 3 },     { 1280, 800, "Master", false, 2 },  { 1280, 800, "Master", false, 4 },
                           { 1280, 800, "Master", false, 1 },     { 1280, 800, "Master", false, 8 },  { 1280, 800, "Eyes", false },
                           { 1536, 960, "Master", true, 3 },      { 1536, 960, "Master", false, 4 },  { 1536, 960, "Eyes", false },
                           { 640, 400, "Overview", false },       { 640, 400, "Overview", true },     { 640, 400, "Master", false, 3 },
                           { 640, 400, "Master", false, 4 },      { 1280, 800, "Low-End", false },    { 1280, 800, "Stereo", false },
                           { 1280, 800, "Spectrogram", false },   { 960, 600, "Master", false, 3 },
                           { 960, 600, "Eyes", false },           { 480, 300, "Overview", false },    { 720, 460, "Master", false, 2 },
                           { 1000, 640, "Master", false, 3 },     { 1000, 640, "Master", false, 4 },  { 3840, 2160, "Master", false, 3 },
                           { 1280, 800, "References", false },   { 1536, 960, "References", false }, { 640, 400, "References", false },
                           { 960, 600, "Eyes", true },          { 1280, 800, "Master", false, 6 },
                           { 1536, 960, "Master", false, 6 },     { 640, 400, "Master", false, 6 },
                           { 1280, 800, "Master", false, 5 },     { 1536, 960, "Master", false, 5 }, { 640, 400, "Master", false, 5 },
                           { 1280, 800, "Master", false, 7 },     { 1280, 800, "Master", false, 8 }, { 1000, 640, "Master", false, 1 },
                           { 1536, 960, "Master", false, 8 },     { 1600, 1000, "Master", false, 5 }, { 1920, 1200, "Master", false, 8 },
                           { 1920, 1200, "References", false },   { 1280, 800, "Eyes", false } };
    int failures = 0;
    // every module editor at the reference size and at the smallest full-mode window
    for (auto [w, h] : { std::pair { 1280, 800 }, std::pair { 1000, 640 }, std::pair { 640, 400 } })
        for (int m = 0; m < mm::ui::numModuleCards; ++m)
        {
            editor->setSize (w, h);
            editor->showTab ("Master");
            editor->selectModule (m);
            for (int i = 0; i < 2; ++i)
            {
                juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
                editor->forceUpdate();
            }
            failures += checkLayout (editor->getRoot(), juce::String (w) + "x" + juce::String (h) + " Master " + mm::ui::moduleList()[(size_t) m].key);
            if (w == 1280)
                failures += checkKnobTips (editor->getRoot(), juce::String ("tips Master ") + mm::ui::moduleList()[(size_t) m].key);
        }
    for (const auto& s : shots)
    {
        proc.getMonitoring().listenMode = s.monitor ? 1 : 0;
        feedAudio (proc, 0.5);
        editor->setSize (s.w, s.h);
        editor->showTab (s.tab);
        if (juce::String (s.tab) == "Master")
            editor->selectModule (s.module);
        for (int i = 0; i < 6; ++i)
        {
            juce::MessageManager::getInstance()->runDispatchLoopUntil (40);
            editor->forceUpdate();
        }
        const juce::String mod = juce::String (s.tab) == "Master" ? juce::String ("-") + mm::ui::moduleList()[(size_t) s.module].key : juce::String();
        const juce::String label = juce::String (s.w) + "x" + juce::String (s.h) + " " + s.tab + mod + (s.monitor ? " monitor" : "");
        failures += checkLayout (editor->getRoot(), label);
        failures += checkKnobTips (editor->getRoot(), label);
        auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f);
        const auto file = outDir.getChildFile (juce::String (s.w) + "x" + juce::String (s.h) + "-" + juce::String (s.tab).toLowerCase() + mod + (s.monitor ? "-monitor" : "") + ".png");
        file.deleteFile();
        juce::FileOutputStream os (file);
        juce::PNGImageFormat().writeImageToStream (image, os);
        std::printf ("%s: %s\n", label.toRawUTF8(), file.getFullPathName().toRawUTF8());
    }
    // reference player with the waveform overview, and the grey Bypass (D-036)
    {
        auto ref = std::make_unique<mm::monitoring::ReferenceAudio>();
        const int n = 48000 * 40;
        ref->audio.setSize (2, n);
        juce::Random rnd (5);
        for (int i = 0; i < n; ++i)
        {
            const double t = i / 48000.0;
            const double env = (t < 4.0 ? 0.3 : (t < 18.0 ? 0.7 : (t < 22.0 ? 0.25 : 0.85))) * (0.75 + 0.25 * std::sin (t * 1.7));
            const float v = (float) (env * (rnd.nextFloat() * 2.0f - 1.0f) * (std::fmod (t, 0.5) < 0.06 ? 1.0 : 0.6));
            ref->audio.setSample (0, i, v);
            ref->audio.setSample (1, i, v * 0.95f);
        }
        ref->name = "Reference song";
        ref->file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Reference song.wav");
        ref->slot = 0;
        ref->computeOverview();
        auto& mon = proc.getMonitoring();
        mon.setReference (std::move (ref));
        mon.referenceActive = true;
        mon.refPlaying = true;
        mon.seekRequest = 13.0;
        struct State
        {
            int w, h;
            const char* tab;
            bool bypass;
        };
        for (const auto& s : { State { 1280, 800, "Master", false }, State { 1536, 960, "Eyes", false }, State { 640, 400, "Overview", false },
                               State { 1280, 800, "References", false }, State { 1280, 800, "Master", true }, State { 640, 400, "Master", true } })
        {
            mon.referenceActive = ! s.bypass;
            mon.chainBypass = s.bypass;
            feedAudio (proc, 0.5);
            editor->setSize (s.w, s.h);
            editor->showTab (s.tab);
            editor->selectModule (8);
            for (int i = 0; i < 6; ++i)
            {
                juce::MessageManager::getInstance()->runDispatchLoopUntil (40);
                editor->forceUpdate();
            }
            const juce::String label = juce::String (s.w) + "x" + juce::String (s.h) + " " + s.tab + (s.bypass ? " bypass" : " player");
            failures += checkLayout (editor->getRoot(), label);
            auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f);
            const auto file = outDir.getChildFile (juce::String (s.w) + "x" + juce::String (s.h) + "-" + juce::String (s.tab).toLowerCase() + (s.bypass ? "-bypass" : "-player") + ".png");
            file.deleteFile();
            juce::FileOutputStream os (file);
            juce::PNGImageFormat().writeImageToStream (image, os);
            std::printf ("%s: %s\n", label.toRawUTF8(), file.getFullPathName().toRawUTF8());
        }
        mon.referenceActive = false;
        mon.refPlaying = false;
        mon.chainBypass = false;
        mon.setReference (nullptr);
        feedAudio (proc, 0.1);
    }

    // D-053: the Low-End with every stage working (graph overlays, meters)
    {
        const std::initializer_list<std::pair<const char*, double>> le { { "lem_sub_on", 1 }, { "lem_sub_mode", 1 }, { "lem_sub_amount", 40 }, { "lem_lift_db", 4 },
                                                                         { "lem_tr_on", 1 }, { "lem_tr_amount", 40 }, { "lem_harm_char", 2 }, { "lem_tight_amount", 50 },
                                                                         { "lem_rot_on", 1 }, { "lem_rot_angle", 90 } };
        for (auto [id, v] : le)
            if (auto* prm = proc.getValueTreeState().getParameter (id))
                prm->setValueNotifyingHost (prm->convertTo0to1 ((float) v));
        for (auto [w, h] : { std::pair { 1280, 800 }, std::pair { 1000, 640 }, std::pair { 1536, 960 } })
        {
            editor->setSize (w, h);
            editor->showTab ("Master");
            editor->selectModule (5);
            for (int i = 0; i < 8; ++i)
            {
                feedAudio (proc, 0.25);
                juce::MessageManager::getInstance()->runDispatchLoopUntil (40);
                editor->forceUpdate();
            }
            const juce::String label = juce::String (w) + "x" + juce::String (h) + " Low-End active";
            failures += checkLayout (editor->getRoot(), label);
            failures += checkKnobTips (editor->getRoot(), label);
            auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f);
            const auto file = outDir.getChildFile (juce::String (w) + "x" + juce::String (h) + "-master-le-active.png");
            file.deleteFile();
            juce::FileOutputStream os (file);
            juce::PNGImageFormat().writeImageToStream (image, os);
            std::printf ("%s: %s\n", label.toRawUTF8(), file.getFullPathName().toRawUTF8());
        }
        for (auto [id, v] : le)
            if (auto* prm = proc.getValueTreeState().getParameter (id))
                prm->setValueNotifyingHost (prm->getDefaultValue());
        feedAudio (proc, 0.1);
    }

    // D-058: every v26 advice key belongs to a knob or a control (no typos in the table)
    for (const auto& d : mm::ui::tips::directions())
    {
        juce::String id (d.id);
        if (id.getLastCharacter() >= '1' && id.getLastCharacter() <= '6' && id.dropLastCharacters (1).endsWithChar ('.'))
            id = id.dropLastCharacters (2);
        bool found = false;
        for (const auto& k : mm::ui::tips::knobs())
            found = found || id == k.id;
        for (const auto& c : mm::ui::tips::controls())
            found = found || id == c.id;
        if (! found)
        {
            std::printf ("FAIL advice key without a knob or control: %s\n", d.id);
            ++failures;
        }
    }

    // D-058: print a few tips for the review (MM_TIP_DUMP=<file>)
    if (const auto dump = juce::SystemStats::getEnvironmentVariable ("MM_TIP_DUMP", {}); dump.isNotEmpty())
    {
        const juce::File dumpFile { dump };
        dumpFile.deleteFile();
        juce::FileOutputStream os (dumpFile);
        juce::Component fake;
        for (auto lang : { mm::ui::Language::russian, mm::ui::Language::english }) // D-064: both flags
        {
        mm::ui::setLanguage (lang);
        os << (lang == mm::ui::Language::russian ? "######## RU\n" : "######## EN\n");
        for (auto [tip, prop, val] : { std::tuple { "k:mb.thresh", "band", 1 }, { "k:sat.drive", "satBand", 1 }, { "k:sat.drive", "satBand", 5 },
                                        { "k:pq.loboost", "", 0 }, { "k:pq.lowcut", "", 0 }, { "k:le.sub.amount", "", 0 }, { "k:le.lift", "", 0 },
                                        { "k:le.trans", "", 0 }, { "k:st.mid", "", 0 }, { "k:li.again", "", 0 }, { "k:bc.thr", "", 0 }, { "c:le.solo", "", 0 },
                                        { "c:pc.auto", "", 0 }, { "c:mb.bypass", "band", 3 }, { "k:if.effect", "", 0 }, { "c:sat.mute", "satBand", 2 },
                                        { "c:sat.type", "satBand", 0 }, { "c:ref.avg", "", 0 }, { "c:le.solosub", "", 0 }, { "c:mb.xo", "", 0 }, { "m:in", "", 0 }, { "k:pc.mudf", "", 0 }, { "k:pc.fizzc", "", 0 }, { "c:pc.solomud", "", 0 }, { "c:opt.mode", "", 0 }, { "m:li", "", 0 }, { "k:st.lr", "", 0 }, { "c:st.solo", "", 0 },
                                        { "c:st.corrband", "", 0 }, { "c:st.lrmeter", "", 0 }, { "k:st.bal", "", 0 } })
        {
            fake.getProperties().clear();
            if (juce::String (prop).isNotEmpty())
                fake.getProperties().set (prop, val);
            const auto t = mm::ui::makeTip (tip, &fake, proc.getValueTreeState());
            os << "== " << tip << " " << prop << "=" << val << "\n  " << t.title << "   " << t.sub << "\n";
            if (t.status.isNotEmpty())
                os << "  ! " << t.status << "\n";
            os << "  [Description] " << t.description << "\n  [Advice] " << t.start << "\n";
            for (const auto& [l, x] : t.rows)
                os << "    " << l << ": " << x << "\n";
        }
        }
        mm::ui::setLanguage (mm::ui::Language::english);
    }

    // D-064: with the US flag no tip of the code shows Russian text; with the RU flag the tips are Russian
    {
        const auto cyrillic = [] (const juce::String& s)
        {
            for (auto p = s.getCharPointer(); ! p.isEmpty(); ++p)
                if (*p >= 0x400 && *p <= 0x4ff)
                    return true;
            return false;
        };
        juce::Component fake;
        juce::StringArray keys;
        for (const auto& k : mm::ui::tips::knobs())
            keys.add (juce::String ("k:") + k.id);
        for (const auto& c : mm::ui::tips::controls())
            keys.add (juce::String ("c:") + c.id);
        for (const auto& m : mm::ui::tips::modules())
            keys.add (juce::String ("m:") + m.key);
        const juce::String used[] = { "k:pc.trim", "k:sat.drive", "k:if.effect", "c:sat.type", "c:sat.mute", "c:mb.bypass", "c:mb.xo",
                                      "c:le.harmchar", "c:le.auto", "c:le.solosub", "c:le.sololift", "c:le.soloharm", "c:le.solotight",
                                      "c:le.solorot", "c:ref.avg", "c:lang.ru", "c:lang.en", "c:an.reset", "c:opt.mode", "m:in", "m:sat" };
        int checked = 0;
        for (const auto& key : keys)
        {
            mm::ui::setLanguage (mm::ui::Language::english);
            const auto t = mm::ui::makeTip (key, &fake, proc.getValueTreeState());
            juce::String all = t.title + t.sub + t.description + t.start;
            for (const auto& [l, x] : t.rows)
                all << l << x;
            const bool isUsed = std::find (std::begin (used), std::end (used), key) != std::end (used);
            if (isUsed && t.description.isEmpty())
            {
                std::printf ("FAIL tip without text: %s\n", key.toRawUTF8());
                ++failures;
            }
            if (isUsed && cyrillic (all))
            {
                std::printf ("FAIL Russian text with the US flag: %s\n", key.toRawUTF8());
                ++failures;
            }
            if (isUsed)
            {
                mm::ui::setLanguage (mm::ui::Language::russian);
                const auto r = mm::ui::makeTip (key, &fake, proc.getValueTreeState());
                if (! cyrillic (r.description))
                {
                    std::printf ("FAIL no Russian text with the RU flag: %s\n", key.toRawUTF8());
                    ++failures;
                }
                ++checked;
            }
        }
        mm::ui::setLanguage (mm::ui::Language::english);
        if (checked != (int) std::size (used))
        {
            std::printf ("FAIL tip keys not in the tables: %d of %d\n", (int) std::size (used) - checked, (int) std::size (used));
            ++failures;
        }
    }

    // Russian interface strings
    mm::ui::setLanguage (mm::ui::Language::russian);
    for (const char* tab : { "Eyes", "Spectrogram", "Master" })
    {
        editor->setSize (1280, 800);
        editor->showTab (tab);
        editor->selectModule (4);
        for (int i = 0; i < 4; ++i)
        {
            juce::MessageManager::getInstance()->runDispatchLoopUntil (40);
            editor->forceUpdate();
        }
        failures += checkLayout (editor->getRoot(), juce::String ("ru ") + tab);
        auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f);
        const auto file = outDir.getChildFile ("1280x800-" + juce::String (tab).toLowerCase() + "-ru.png");
        file.deleteFile();
        juce::FileOutputStream os (file);
        juce::PNGImageFormat().writeImageToStream (image, os);
    }
    mm::ui::setLanguage (mm::ui::Language::english);
    editor.reset();
    proc.releaseResources();
    std::printf (failures == 0 ? "LAYOUT OK\n" : "LAYOUT FAILURES: %d\n", failures);
    return failures == 0 ? 0 : 1;
}
