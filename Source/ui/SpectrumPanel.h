#pragma once

#include "ui/Context.h"
#include "ui/Widgets.h"

namespace mm::ui
{
/** Spectrum analyzer of the real signal (spec 5.1, 7.2, 7.3); the EQ curve is in the Pultec editor (D-051).
    D-063: one view. While the Pre-Clean, Multiband, Saturation or Low-End editor is open, the spectrum
    also shows the controls of that module (zones, curves, handles that can be dragged). */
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
    int shownModule = -1;
    std::unique_ptr<Plot> plot;
    juce::Rectangle<int> legendArea;
};
} // namespace mm::ui
