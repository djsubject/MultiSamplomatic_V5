#pragma once
#include "SoundValue.h"

namespace ui
{
// The settings of the selected sounds, below the map.
class SoundPanel final : public juce::Component
{
public:
    SoundPanel(Processor&, Sounds&);
    ~SoundPanel() override { listen(false); }
    std::function<void()> onChange;
    std::function<void()> onFold;  // the height has changed

    void update(); // call regularly
    int idealHeight() const { return folded ? headerHeight : headerHeight + bodyHeight + footerHeight; }
    bool isTyping() const;
    bool cancelGesture(); // Esc

    // The value being changed, or pointed at for a moment, when several sounds could differ in it.
    std::optional<Value> valueInUse(bool pointingCounts);

    void paint(juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override { if (!isVisible()) listen(false); }

private:
    void setFolded(bool);
    void listen(bool down);
    void showChoices(SoundValue&);
    template <typename F> void forEachValue(F&&);
    template <typename F> void forEachValue(F&&) const;

    static constexpr int headerHeight = 44, bodyHeight = 92, footerHeight = 38;

    Processor& processor;
    Sounds& sounds;
    bool folded = false, empty = true, missing = false;
    int listening = -1;
    juce::String name, number;
    juce::Rectangle<int> nameArea, numberArea, noteArea, modesArea;

    FlatButton play { "Listen", FlatButton::Style::round, FlatButton::Icon::play };
    FlatButton mute { "M" }, solo { "S" };
    FlatButton fold { "Fold the panel", FlatButton::Style::plain, FlatButton::Icon::foldDown };
    FlatButton held { "While held", FlatButton::Style::segment }, oneShot { "One-shot", FlatButton::Style::segment };
    FlatButton loop { "Loop", FlatButton::Style::segment }, loopTail { "Loop, then tail", FlatButton::Style::segment };
    std::array<FlatButton*, 4> modes { &held, &oneShot, &loop, &loopTail }; // in the order of PlayMode

    SoundValue lowKey, highKey, root, lowVelocity, highVelocity;
    SoundValue level, pan, pitch, velocity;
    SoundValue output, choke, robin, voices, bend;

    std::optional<Value> shownValue;
    const SoundValue* pointedAt = nullptr;
    juce::uint32 pointedSince = 0, shownUntil = 0;
    unsigned int contentWidth = 0; // a checksum of the texts, which decide the layout
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SoundPanel)
};
}
