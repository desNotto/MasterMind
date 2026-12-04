#pragma once

#include "PluginProcessor.h"
#include "state/GlobalSettings.h"
#include "ui/Widgets.h"

#include <functional>

namespace mm::ui
{
/** Shared state of the editor: the processor's services, the latest analysis snapshot and
    view settings. Message thread only. */
struct Context
{
    explicit Context (MasterMindProcessor& p)
        : proc (p), apvts (p.getValueTreeState()), engine (p.getEngine()), monitoring (p.getMonitoring()),
          presets (p.getPresets()), refs (p.getReferences()), settings (GlobalSettings::defaultFile())
    {
    }

    MasterMindProcessor& proc;
    juce::AudioProcessorValueTreeState& apvts;
    analysis::Engine& engine;
    monitoring::Monitoring& monitoring;
    presets::PresetManager& presets;
    reference::ReferenceLibrary& refs;
    GlobalSettings settings;

    analysis::Snapshot snap;
    int tap = 2;             // analyse: 0 In, 1 Out, 2 Both
    int spectrumMode = 0;    // 0 real time, 1 average, 2 peak hold
    bool delta = false;      // spectrum delta view
    int selectedModule = 3;  // module shown in the Master editor (0 Pre-Clean ... 8 Limiter, D-062), Multiband first

    /** D-063: the soloed Pre-Clean band (0 none, 1 Mud, 2 Fizz), set by its Solo button. */
    int preCleanSolo() const { return param ("pc_solo_mud") >= 0.5f ? 1 : (param ("pc_solo_fizz") >= 0.5f ? 2 : 0); }
    /** The band the user hears now (0 none): a band soloed and the module on. */
    int preCleanListening() const { return param ("in_on") >= 0.5f ? preCleanSolo() : 0; }
    /** Solo of a Pre-Clean band on or off; the other band's solo goes off. */
    void setPreCleanSolo (int band, bool on)
    {
        setParam ("pc_solo_mud", band == 1 && on ? 1.0f : 0.0f);
        setParam ("pc_solo_fizz", band == 2 && on ? 1.0f : 0.0f);
    }

    /** Navigation (set by the editor). */
    std::function<void (const juce::String&)> showTab;
    std::function<void (const juce::String& message)> notify;

    const analysis::TapView& out() const { return snap.out; }
    const analysis::TapView& in() const { return snap.in; }
    float param (const juce::String& id) const { return apvts.getRawParameterValue (id)->load(); }
    void setParam (const juce::String& id, float plain)
    {
        if (auto* p = apvts.getParameter (id))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->convertTo0to1 (plain));
            p->endChangeGesture();
        }
    }

private:
};
} // namespace mm::ui
