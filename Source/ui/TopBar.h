#pragma once

#include "ui/Context.h"

namespace mm::ui
{
/** Top bar (mockup v10, D-036): logo, presets, Bypass/Match, references with A/B, meters and
    the size button. In compact mode it shows a reduced set. */
class TopBar final : public juce::Component, public juce::FileDragAndDropTarget, private juce::ChangeListener
{
public:
    explicit TopBar (Context& c);
    ~TopBar() override;

    void setCompact (bool c);
    void setMedium (bool m) { medium = m; setCompact (compact); }
    void update(); // called by the editor timer
    void paint (juce::Graphics&) override;
    void resized() override;

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;

    /** D-056: the scale switch, 0 = 100 %, 1 = 125 %, 2 = 150 %. */
    std::function<void (int)> onScale;
    /** The sector to light: 0..2, or -1 for a custom window size. */
    void setScaleSector (int i) { sizeSeg.setSelected (i, false); }
    /** D-064: the language flags were clicked (the editor repaints everything). */
    std::function<void()> onLanguage;

private:
    class RefButton;
    class FlagButton;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void showPresetMenu();
    void saveAs();
    void selectRef (int slot);

    Context& ctx;
    bool compact = false, medium = false;
    Btn prev { juce::String (juce::CharPointer_UTF8 ("\xe2\x80\xb9")) }, next { juce::String (juce::CharPointer_UTF8 ("\xe2\x80\xba")) };
    Btn presetBox { "Init" }, save { "Save" }, saveAsBtn { "Save As" };
    Btn bypass { "Bypass", true }, match { "Match Volume", true };
    std::vector<std::unique_ptr<RefButton>> refButtons;
    Segmented sizeSeg { juce::StringArray { "100%", "125%", "150%" } };
    Segmented mode { juce::StringArray { "Normal", "Low buffer" } }; // D-064: moved here from the footer
    std::vector<std::unique_ptr<FlagButton>> flags;
    bool showSave = true, showPlr = true;
    juce::Rectangle<int> logoArea, presetGroup, abGroup, refGroup, meterArea, flagGroup;
    std::unique_ptr<juce::FileChooser> chooser;
};
} // namespace mm::ui
