#pragma once
#include "Theme.h"

namespace ui
{
class FlatButton : public juce::Button
{
public:
    enum class Style { plain, solid, segment, round, title };
    enum class Icon { none, undo, redo, minus, plus, close, play, foldDown, foldUp, enlarge, reduce, power };
    explicit FlatButton(const juce::String& name, Style = Style::plain, Icon = Icon::none);
    void setTextColour(juce::Colour colour) { textColour = colour; repaint(); }
    void setIcon(Icon i) { if (std::exchange(icon, i) != i) repaint(); }
    void showArrow() { arrow = true; } // the button opens a menu
    void setDot(bool shown) { if (std::exchange(dot, shown) != shown) repaint(); } // after the text of a title
    void setTextSize(float size) { textSize = size; repaint(); }
    void setCompact() { compact = true; } // less room at the sides
    void setOnColours(juce::Colour back, juce::Colour front) { onBack = back; onText = front; } // a lamp, like M and S
    int idealWidth() const;
    void paintButton(juce::Graphics&, bool over, bool down) override;
private:
    juce::Font labelFont() const;
    const Style style;
    Icon icon;
    bool arrow = false, compact = false, dot = false;
    float textSize = 13.0f;
    juce::Colour onBack, onText;
    juce::Colour textColour = colours::textSoft;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FlatButton)
};

// After a click, keys such as Delete and Esc go to the window, not to a text field or the first button nearby.
void giveKeysToWindow(juce::Component* from);

// A text field over a value while it is being typed.
class TypedText final : private juce::TextEditor::Listener
{
public:
    TypedText() = default;
    ~TypedText() override;
    // Unchanged text is only reported after Return, and only if asked for.
    void open(juce::Component& parent, juce::Rectangle<int> area, const juce::String& text, bool alsoUnchanged,
              std::function<void(const juce::String&)> onAccept);
    bool isOpen() const { return editor != nullptr; }
private:
    void close(bool accept, bool byReturn);
    void textEditorReturnKeyPressed(juce::TextEditor&) override { close(true, true); }
    void textEditorEscapeKeyPressed(juce::TextEditor&) override { close(false, false); }
    void textEditorFocusLost(juce::TextEditor&) override { close(true, false); }
    std::unique_ptr<juce::TextEditor> editor;
    juce::String before;
    bool unchangedToo = false;
    std::function<void(const juce::String&)> accepted;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TypedText)
};

// A value that is changed by dragging from where it is: a click alone never moves it, and the wheel
// changes it only while the button is held. Shift is fine, Ctrl-click resets, double-click types.
class ValueSlider final : public juce::Slider
{
public:
    enum class Style { bar, text };
    ValueSlider(const juce::String& name, Style, double low, double high, double interval, double resetValue);
    std::function<void(bool newGesture)> onEdit; // newGesture: the first change since the button went down
    void show(double value); // follows the processor unless the user is changing the value
    void setLarge(bool); // for the stage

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
    static constexpr float fullRangePixels = 200.0f;
    const Style style;
    const double resetValue;
    bool held = false, changed = false, large = false;
    double exact = 0.0; // before rounding to the interval, so that slow drags are not lost
    juce::Point<float> last;
    TypedText typing;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ValueSlider)
};
}
