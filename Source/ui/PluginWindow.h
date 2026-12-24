#pragma once
#include "MainView.h"

namespace ui
{
// The window given to the host. It holds the classic or the new interface and can swap them while open.
// Which one, its size and its scale are the user's preferences and never part of a project.
class PluginWindow final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit PluginWindow(MultiSamplomaticAudioProcessor&);
    ~PluginWindow() override;
    void resized() override;
    void childBoundsChanged(juce::Component*) override;
private:
    void timerCallback() override;
    void open(bool useNewInterface);
    void switchTo(bool useNewInterface);
    void closeContent();
    void applySize(int width, int height);
    void saveSize();
    void showSizeMenu(juce::Component& button);

    MultiSamplomaticAudioProcessor& sampler;
    Theme theme;
    std::unique_ptr<juce::AudioProcessorEditor> classic;
    std::unique_ptr<MainView> view;
    float scale = 1.0f;
    juce::Point<int> available, preferred; // preferred: what the user chose, even if the screen is too small for it
    bool sizing = false;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginWindow)
};
}
