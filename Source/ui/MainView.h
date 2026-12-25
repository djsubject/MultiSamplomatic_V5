#pragma once
#include "Adding.h"
#include "KeyMap.h"
#include "KitFiles.h"
#include "ReaperImport.h"
#include "SoundList.h"
#include "SoundPanel.h"

namespace ui
{
// The new interface. PluginWindow decides its size and scale.
class MainView final : public juce::Component, public juce::FileDragAndDropTarget, private juce::Timer
{
public:
    explicit MainView(MultiSamplomaticAudioProcessor&, juce::LookAndFeel&);
    std::function<void(juce::Component& button)> onSizeMenu;
    std::function<void()> onClassicWindow;
    void paint(juce::Graphics&) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress&) override;
    bool isInterestedInFileDrag(const juce::StringArray&) override;
    void fileDragEnter(const juce::StringArray& files, int x, int y) override { fileDragMove(files, x, y); }
    void fileDragMove(const juce::StringArray&, int x, int y) override;
    void fileDragExit(const juce::StringArray&) override { adding.dragEnded(); }
    void filesDropped(const juce::StringArray&, int x, int y) override;
private:
    enum class Page { map, mixer, live };

    // Holds the place of the pages that are not built yet.
    class Placeholder final : public juce::Component
    {
    public:
        Placeholder();
        void setPage(Page);
        void paint(juce::Graphics&) override;
        void resized() override;
        FlatButton classic { "Open the classic window", FlatButton::Style::solid };
    private:
        juce::String heading, details;
    };

    void timerCallback() override;
    void showPage(Page);
    void undoOrRedo(bool redo);
    void refresh();
    void showValueInList();
    void showAddMenu(juce::Component& target);
    void newSoundsShown();
    void shareActiveSlot();
    std::optional<juce::Point<float>> pointOnMap(int x, int y) const;
    juce::String hintUnderMouse() const;

    MultiSamplomaticAudioProcessor& processor;
    juce::LookAndFeel& theme;
    Page page = Page::map;
    int activeSlot = -1, activeSlotAge = 0; // for the REAPER bridge
    unsigned int filterChanges = 0; // by MIDI controllers
    int shownPitchMode = 0, shownActivePitchMode = 0;
    juce::Rectangle<int> pagesArea;

    juce::Label pitchLabel, hint, masterLabel;
    FlatButton undoButton { "Undo", FlatButton::Style::plain, FlatButton::Icon::undo };
    FlatButton redoButton { "Redo", FlatButton::Style::plain, FlatButton::Icon::redo };
    FlatButton mapButton { "Map", FlatButton::Style::segment }, mixerButton { "Mixer", FlatButton::Style::segment }, liveButton { "Live", FlatButton::Style::segment };
    Sounds sounds { processor };
    SoundList soundList { processor, sounds };
    KeyMap keyMap { processor, sounds };
    SoundPanel panel { processor, sounds };
    Strip strip;
    Adding adding { processor, sounds, keyMap, strip };
    KitFiles kits { processor, sounds, strip };
    ReaperImport reaper { processor, sounds, adding, strip };
    FlatButton kitButton { "Kit", FlatButton::Style::title }, missingButton { "Missing files" };
    Placeholder placeholder;
    FlatButton addButton { "Add sounds", FlatButton::Style::solid };
    FlatButton pitchButton { "Pitch mode" }, followButton { "Follow keys" }, sizeButton { "Size" };
    ValueSlider masterBar { "Master level", ValueSlider::Style::bar, 0.0, 100.0, 0.1, 100.0 };
    ValueSlider masterValue { "Master level value", ValueSlider::Style::text, 0.0, 100.0, 0.1, 100.0 };
    ValueSlider masterPan { "Master pan", ValueSlider::Style::text, -100.0, 100.0, 1.0, 0.0 };
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MainView)
};
}
