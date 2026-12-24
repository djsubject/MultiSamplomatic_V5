#pragma once
#include "Theme.h"

namespace ui
{
class FlatButton final : public juce::Button
{
public:
    enum class Style { plain, solid, segment };
    enum class Icon { none, undo, redo, minus, plus, close };
    explicit FlatButton(const juce::String& name, Style = Style::plain, Icon = Icon::none);
    void setTextColour(juce::Colour colour) { textColour = colour; repaint(); }
    void showArrow() { arrow = true; } // the button opens a menu
    int idealWidth() const;
    void paintButton(juce::Graphics&, bool over, bool down) override;
private:
    juce::Font labelFont() const;
    const Style style;
    const Icon icon;
    bool arrow = false;
    juce::Colour textColour = colours::textSoft;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FlatButton)
};

// A value that is changed by dragging from where it is: a click alone never moves it, and the wheel
// changes it only while the button is held. Shift is fine, Ctrl-click resets, double-click types.
class ValueSlider final : public juce::Slider, private juce::TextEditor::Listener
{
public:
    enum class Style { bar, text };
    ValueSlider(const juce::String& name, Style, double low, double high, double interval, double resetValue);
    ~ValueSlider() override;
    std::function<void(bool newGesture)> onEdit; // newGesture: the first change since the button went down
    void show(double value); // follows the processor unless the user is changing the value

    void paint(juce::Graphics&) override;
    void mouseEnter(const juce::MouseEvent&) override { repaint(); }
    void mouseExit(const juce::MouseEvent&) override { repaint(); }
    void mouseMove(const juce::MouseEvent&) override {}
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
private:
    void valueChanged() override;
    void move(double amount);
    void finishTyping(bool accept);
    void textEditorReturnKeyPressed(juce::TextEditor&) override { finishTyping(true); }
    void textEditorEscapeKeyPressed(juce::TextEditor&) override { finishTyping(false); }
    void textEditorFocusLost(juce::TextEditor&) override { finishTyping(true); }
    static constexpr float fullRangePixels = 200.0f;
    const Style style;
    const double resetValue;
    bool held = false, changed = false;
    double exact = 0.0; // before rounding to the interval, so that slow drags are not lost
    juce::Point<float> last;
    std::unique_ptr<juce::TextEditor> editor;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ValueSlider)
};
}
