#pragma once
#include "Controls.h"
#include "Values.h"

namespace ui
{
// The columns that the list of sounds has on the mixer page: one row for each sound, with its values.
// A change in the row of a selected sound applies to the whole selection. The mouse works as in SoundValue,
// but without the button held the wheel always scrolls, and a bar follows only sideways movement.
class MixerColumns
{
public:
    enum Column { lamp, slot, name, keys, buttons, level, pan, pitch, velocity, output, choke, robin, mode, count };
    struct Look // everything that the picture of the values depends on
    {
        std::array<double, 4> bars {}; // level to velocity
        std::array<int, 3> groups {};  // output, choke and robin
        PlayMode mode = PlayMode::held;
        bool operator==(const Look&) const = default;
    };

    MixerColumns(juce::Component& rows, Sounds&);
    std::function<void()> onChange;

    void layOut(int width);
    juce::Rectangle<int> area(juce::Rectangle<int> row, Column) const;
    Column at(int x) const; // the name between the columns
    static bool isValue(Column c) { return c >= level && c < count; }

    Look look(int slot) const;
    void paintHeader(juce::Graphics&, juce::Rectangle<int>) const;
    void paint(juce::Graphics&, juce::Rectangle<int> row, const Look&, Column hovered) const;
    static juce::String tooltip(Column);
    static juce::MouseCursor cursor(Column);

    // For the focused sound, whose row was clicked, and all others that are selected.
    void press(const juce::MouseEvent&, Column, juce::Rectangle<int> cell);
    void drag(const juce::MouseEvent&);
    void release();
    bool turnWheel(const juce::MouseEvent&, const juce::MouseWheelDetails&); // false when no value is held
    void type(Column, juce::Rectangle<int> cell);
    bool cancel(); // Esc: back to the value from before the drag
    bool isBusy() const { return held || typing.isOpen(); }

private:
    void move(double travel, bool fine);
    void changed() { if (onChange) onChange(); }
    void showModes(juce::Rectangle<int> cell);

    juce::Component& rows;
    Sounds& sounds;
    std::array<juce::Range<int>, count> places;
    TypedText typing;
    Value value = Value::level; // the one that is held
    bool held = false, begun = false;
    float pressedAt = 0.0f, last = 0.0f, fullRange = 200.0f;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MixerColumns)
};
}
