#pragma once
#include "Controls.h"
#include <optional>

namespace ui
{
// A line below the page that says what has just happened, instead of a window that has to be closed.
// After files were placed by note, it also offers the octave that their names may have meant.
class Strip final : public juce::Component, public juce::SettableTooltipClient
{
public:
    Strip();
    std::function<void()> onChange;          // it has appeared or disappeared
    std::function<void(int octave)> onOctave;

    int say(const juce::String& strong, const juce::String& rest = {}, bool problem = false); // returns its number
    int message() const { return isOpen() ? number : 0; }
    void offerOctaves(int chosen, bool heard); // after say()
    void close();
    bool isOpen() const { return main.isNotEmpty(); }

    void paint(juce::Graphics&) override;
    void resized() override;
    static constexpr int height = 36;

private:
    juce::String main, more;
    int number = 0;
    bool isProblem = false, octaves = false, matched = false;
    juce::Rectangle<int> textArea, labelArea, choiceArea;
    std::array<int, 4> numbers { 1, 3, 4, 5 };
    std::array<std::unique_ptr<FlatButton>, 4> choices;
    FlatButton closeButton { "Close this message", FlatButton::Style::plain, FlatButton::Icon::close };
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Strip)
};
}
