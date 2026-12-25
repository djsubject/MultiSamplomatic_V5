#pragma once
#include "Controls.h"
#include "Values.h"

namespace ui
{
// One value of all selected sounds. Dragging changes them by the same amount, typing makes them equal.
// The mouse works as in ValueSlider: a click alone never changes anything.
class SoundValue final : public juce::Component, public juce::SettableTooltipClient
{
public:
    enum class Style { knob, text };
    SoundValue(Sounds&, Value, Style, const juce::String& label);
    std::function<void()> onChange;
    std::function<void()> onRightClick;
    std::function<void()> onMenu; // when set, a click opens a menu instead of starting a drag
    const Value value;

    void update(); // call regularly: repaints only after a change
    void setLabel(const juce::String&);
    int idealWidth() const; // for the present text
    bool isHeld() const { return held; }
    bool isTyping() const { return typing.isOpen(); }
    bool cancel(); // Esc: back to the value from before the drag

    void paint(juce::Graphics&) override;
    void mouseEnter(const juce::MouseEvent&) override { repaint(); }
    void mouseExit(const juce::MouseEvent&) override { repaint(); }
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    struct Look
    {
        double value = 0.0, lowest = 0.0, highest = 0.0; // the focused sound, and all selected ones
        juce::String text;
        bool mixed = false, initial = false;
        bool operator==(const Look&) const = default;
    };
    void move(double travel, bool fine);
    void begin();
    void changed() { if (onChange) onChange(); }
    int edge() const; // for values that are part of a zone
    void paintKnob(juce::Graphics&);

    Sounds& sounds;
    const Style style;
    juce::String label;
    Look look;
    mutable int width = 0; // of the present text, 0 = not measured yet
    TypedText typing;
    bool held = false, begun = false;
    juce::Point<float> pressedAt, last;
    double steps = 0.0, valueAtStart = 0.0; // zones move in whole steps
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SoundValue)
};
}
