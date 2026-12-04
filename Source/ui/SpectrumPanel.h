#pragma once

#include "ui/Context.h"
#include "ui/Widgets.h"

namespace mm::ui
{
/** Spectrum analyzer of the real signal (spec 5.1, 7.2, 7.3); the EQ curve is in the Pultec editor (D-051).
    D-062: while the Pre-Clean EQ is selected, the Pre-Clean view shows its zones, curve and handles. */
class SpectrumPanel final : public juce::Component
{
public:
    explicit SpectrumPanel (Context& c, bool compact = false);
    ~SpectrumPanel() override;
    void update(); // timer
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    class Plot;
    void applySettings();

    Context& ctx;
    bool compact;
    Segmented mode { { "Real-time", "Average", "Peak hold" } };
    Segmented modeCompact { { "RT", "Avg" } };
    Dropdown fft, smoothing, tilt, channel;
    Segmented view { { "Curve", "Delta" } };
    // D-062: the Pre-Clean view (mockup v28) while the Pre-Clean EQ is selected
    Segmented pcView { { "Pre-Clean view", "Normal" } };
    Segmented pcTap { { "In + Out", "In", "Out" } };
    bool shownPre = false, shownSelected = false;
    bool preCleanSelected() const;
    bool preCleanView() const;
    std::unique_ptr<Plot> plot;
    juce::Rectangle<int> legendArea;
};
} // namespace mm::ui
