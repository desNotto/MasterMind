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
    bool preCleanView = true; // D-062: the spectrum shows the Pre-Clean view while the Pre-Clean is selected

    /** D-062 Auto-Listen: a Mud (1) or Fizz (2) Freq control held by the mouse, or turned by the
        wheel or the keyboard (the band then plays for a short moment). pushPreListen() hands the
        band to the chain (editor timer). */
    void preCleanHold (int band)
    {
        preHold = band;
        pushPreListen();
    }
    void preCleanNudge (int band)
    {
        preNudge = band;
        preNudgeUntil = juce::Time::getMillisecondCounterHiRes() + 450.0;
        pushPreListen();
    }
    int preCleanListenBand() const
    {
        if (preHold != 0)
            return preHold;
        return juce::Time::getMillisecondCounterHiRes() < preNudgeUntil ? preNudge : 0;
    }
    /** The band the user hears now (0 none): Auto-Listen on and the module on. */
    int preCleanListening() const { return param ("pc_listen") >= 0.5f && param ("in_on") >= 0.5f ? preCleanListenBand() : 0; }
    void pushPreListen() { proc.getChain().setPreCleanListen (preCleanListenBand()); }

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
    int preHold = 0, preNudge = 0;
    double preNudgeUntil = 0.0;
};
} // namespace mm::ui
