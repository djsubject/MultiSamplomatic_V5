#include "ControllerButton.h"

namespace ui
{
namespace
{
    bool isTaken(int number) { return number == 7 || number == 10; } // master level and pan

    // The controller and what its lowest and highest position mean, for the sounds that were selected when it opened.
    class RangeEditor final : public juce::Component, private juce::Timer
    {
    public:
        RangeEditor(juce::Component& owner, Processor& p, Sounds& s, Value v, const SlotSet& t, std::function<void()> changed)
            : safeOwner(&owner), processor(p), sounds(s), value(v), targets(t), onChange(std::move(changed)), wasShared(s.sharedFilter())
        {
            setName("Controller range");
            number.textFromValueFunction = [](double x)
            {
                const int n = juce::roundToInt(x);
                return n < 0 ? juce::String("None") : juce::String(n) + (n == 7 ? " (level)" : n == 10 ? " (pan)" : "");
            };
            number.valueFromTextFunction = [](const juce::String& text) { return (double)text.retainCharacters("0123456789").getIntValue(); };
            number.onEdit = [this](bool newGesture)
            {
                const int n = juce::roundToInt(number.getValue());
                if (newGesture) recorded = false;
                if (!isTaken(n)) sounds.setControllerNumber(value, n, targets, recorded); // 7 and 10 keep their meaning
                finish();
            };
            for (auto* end : { &atZero, &atFull })
            {
                end->textFromValueFunction = [this](double percent) { return textOf(value, valueAt(percent)); };
                end->valueFromTextFunction = [this](const juce::String& text) { const auto x = fromText(value, text); return x ? 100.0 * travelOf(*x) : 0.0; };
                end->onEdit = [this](bool newGesture) { if (newGesture) recorded = false; setRange(atZero.getValue(), atFull.getValue()); };
            }
            invert.onClick = [this] { recorded = false; setRange(atFull.getValue(), atZero.getValue()); };
            full.onClick = [this] { recorded = false; setRange(0.0, 100.0); };
            for (juce::Component* c : std::initializer_list<juce::Component*> { &number, &atZero, &atFull, &invert, &full }) addAndMakeVisible(c);
            setWantsKeyboardFocus(true); // rather than one of the buttons
            setSize(250, 164);
            timerCallback();
            startTimerHz(25);
        }

        void resized() override
        {
            auto area = getLocalBounds().reduced(12, 8);
            for (auto* v : { &number, &atZero, &atFull }) v->setBounds(area.removeFromTop(28).removeFromRight(100).withSizeKeepingCentre(100, 24));
            state = area.removeFromTop(28);
            auto buttons = area.removeFromTop(30);
            invert.setBounds(buttons.removeFromLeft(invert.idealWidth()).withSizeKeepingCentre(invert.idealWidth(), 26));
            buttons.removeFromLeft(8);
            full.setBounds(buttons.removeFromLeft(full.idealWidth()).withSizeKeepingCentre(full.idealWidth(), 26));
        }

        void paint(juce::Graphics& g) override
        {
            g.setColour(colours::textSoft); g.setFont(font(13.0f));
            const auto label = [&](const juce::String& text, const juce::Component& c) { g.drawText(text, 12, c.getY(), 130, c.getHeight(), juce::Justification::centredLeft, false); };
            label("Controller", number); label(nameOf(value) + " at 0", atZero); label(nameOf(value) + " at 127", atFull);
            g.setColour(colours::textDim); g.setFont(font(12.0f));
            g.drawText(now, state, juce::Justification::centredLeft, false);
        }

    private:
        // A controller moves the resonance in even steps, unlike the knob.
        double valueAt(double percent) const { return value == Value::resonance ? 0.1 + 9.9 * percent / 100.0 : rangeOf(value).fromTravel(percent / 100.0); }
        double travelOf(double x) const { return value == Value::resonance ? (juce::jlimit(0.1, 10.0, x) - 0.1) / 9.9 : rangeOf(value).toTravel(x); }

        int shownSound() const
        {
            if (sounds.isSelected(sounds.focused()) && targets[(size_t)sounds.focused()]) return sounds.focused();
            for (int i = 0; i < Processor::numSlots; ++i) if (targets[(size_t)i] && sounds.exists(i)) return i;
            return -1;
        }

        void setRange(double low, double high)
        {
            sounds.setControllerRange(value, juce::roundToInt(low), juce::roundToInt(high), targets, recorded);
            finish();
        }
        void finish() { timerCallback(); if (onChange) onChange(); }

        void timerCallback() override
        {
            // The window, or the sounds this was opened for, can be gone.
            if (safeOwner == nullptr) { stopTimer(); return; }
            const int slot = shownSound();
            if (slot < 0 || sounds.sharedFilter() != wasShared) { stopTimer(); if (auto* box = findParentComponentOfClass<juce::CallOutBox>()) box->dismiss(); return; }
            const auto c = sounds.controller(slot, value);
            number.show(c.number); atZero.show(c.atZero); atFull.show(c.atFull);
            juce::String text = "Not assigned";
            if (c.number >= 0)
            {
                const int position = processor.ccValues[(size_t)juce::jmin(119, c.number)].load();
                const double percent = c.atZero + (c.atFull - c.atZero) * position / 127.0;
                text = "Now at " + juce::String(position) + ": " + atZero.textFromValueFunction(percent);
            }
            if (std::exchange(now, text) != text) repaint();
        }

        juce::Component::SafePointer<juce::Component> safeOwner;
        Processor& processor;
        Sounds& sounds;
        const Value value;
        const SlotSet targets;
        std::function<void()> onChange;
        const bool wasShared;
        bool recorded = false;
        juce::String now;
        juce::Rectangle<int> state;
        ValueSlider number { "Controller number", ValueSlider::Style::text, -1.0, 119.0, 1.0, -1.0 };
        ValueSlider atZero { "Value at 0", ValueSlider::Style::text, 0.0, 100.0, 1.0, 0.0 }, atFull { "Value at 127", ValueSlider::Style::text, 0.0, 100.0, 1.0, 100.0 };
        FlatButton invert { "Invert", FlatButton::Style::solid }, full { "Full range", FlatButton::Style::solid };
        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(RangeEditor)
    };
}

ControllerButton::ControllerButton(Processor& p, Sounds& s, Value v) : FlatButton(nameOf(v) + " controller"), processor(p), sounds(s), value(v)
{
    setButtonText("CC");
    setTextColour(colours::textDim);
    setTooltip("MIDI controller for " + nameOf(v).toLowerCase() + ": learn, set or remove");
    onClick = [this] { if (!stopLearning()) showMenu(); };
}

bool ControllerButton::stopLearning()
{
    if (!std::exchange(learning, false)) return false;
    update();
    return true;
}

void ControllerButton::update()
{
    if (learning && sounds.sharedFilter() != learningShared) learning = false;
    if (learning && processor.filterCCSerial.load() != serial)
    {
        learning = false;
        bool recorded = false;
        sounds.setControllerNumber(value, processor.lastFilterCC.load(), learningFor, recorded);
        changed();
    }
    const int focus = sounds.focused();
    if (focus < 0) return;
    const int number = sounds.controller(focus, value).number;
    bool same = true;
    for (int i = 0; i < Processor::numSlots; ++i) same = same && (!sounds.isSelected(i) || sounds.controller(i, value).number == number);
    const auto shown = learning ? juce::String("Move a CC") : !same ? juce::String("CC mixed") : number < 0 ? juce::String("CC") : "CC " + juce::String(number);
    if (shown == getButtonText() && learning == getToggleState()) return;
    setButtonText(shown);
    setToggleState(learning, juce::dontSendNotification);
    setTextColour(same && number < 0 ? colours::textDim : colours::textSoft);
}

void ControllerButton::showMenu()
{
    if (sounds.focused() < 0) return;
    stopLearning();
    enum { learn = 1, range, remove, reset };
    const auto targets = sounds.selected();
    const int number = sounds.controller(sounds.focused(), value).number;
    bool any = false, same = true;
    for (int i = 0; i < Processor::numSlots; ++i)
        if (targets[(size_t)i]) { const int n = sounds.controller(i, value).number; any = any || n >= 0; same = same && n == number; }
    juce::PopupMenu menu;
    menu.setLookAndFeel(&getLookAndFeel());
    menu.addSectionHeader(nameOf(value) + (!any ? juce::String(": no controller") : same ? ": follows CC " + juce::String(number) : juce::String(": different controllers")));
    menu.addItem(learn, "Learn: move a controller");
    menu.addItem(range, "Number and range...");
    menu.addItem(remove, "Remove the controller", any);
    menu.addSeparator();
    menu.addItem(reset, "Reset to " + textOf(value, rangeOf(value).initial));
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this), [safe = juce::Component::SafePointer<ControllerButton>(this), targets](int result)
    {
        if (safe == nullptr || result == 0) return;
        auto& b = *safe;
        bool recorded = false;
        if (result == learn)
        {
            if (b.onLearn) b.onLearn();
            b.learning = true;
            b.learningFor = targets;
            b.learningShared = b.sounds.sharedFilter();
            b.serial = b.processor.filterCCSerial.load();
            b.update();
        }
        else if (result == range) { b.showRange(targets); return; }
        else if (result == remove) b.sounds.setControllerNumber(b.value, -1, targets, recorded);
        else if (result == reset) b.sounds.reset(b.value, targets);
        b.changed();
    });
}

void ControllerButton::showRange(const SlotSet& targets)
{
    // Inside the window, so that it is scaled with it and cannot fall behind the host.
    juce::Component* window = getParentComponent();
    while (window != nullptr && !window->getWantsKeyboardFocus()) window = window->getParentComponent();
    if (window == nullptr) return;
    auto editor = std::make_unique<RangeEditor>(*this, processor, sounds, value, targets, [safe = juce::Component::SafePointer<ControllerButton>(this)] { if (safe) safe->changed(); });
    juce::CallOutBox::launchAsynchronously(std::move(editor), window->getLocalArea(this, getLocalBounds()), window);
}
}
