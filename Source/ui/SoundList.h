#pragma once
#include "Controls.h"
#include "Sounds.h"

namespace ui
{
// All sounds by name, with search, mute and solo. Shares its selection with the map.
class SoundList final : public juce::Component
{
public:
    SoundList(Processor&, Sounds&);
    void update(); // call regularly: repaints only what changed since the last call
    void startSearch();
    void paint(juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override; // the search only counts while it can be seen

private:
    struct Look // everything that the picture of one row depends on
    {
        const void* sample = nullptr;
        int low = 0, high = 0;
        bool selected = false, missing = false, muted = false, soloed = false, quiet = false, sounding = false;
        bool operator==(const Look&) const = default;
    };
    struct Name { std::weak_ptr<const Processor::SampleData> sample; juce::String text, searched; };

    class Rows final : public juce::Component, public juce::TooltipClient
    {
    public:
        explicit Rows(SoundList&);
        juce::String getTooltip() override;
        void paint(juce::Graphics&) override;
        void mouseMove(const juce::MouseEvent& e) override { hover(e.getPosition()); }
        void mouseEnter(const juce::MouseEvent& e) override { hover(e.getPosition()); }
        void mouseExit(const juce::MouseEvent&) override { hover({ -1, -1 }); }
        void mouseDown(const juce::MouseEvent&) override;
        juce::Rectangle<int> rowArea(int row) const { return { 0, row * rowHeight, getWidth(), rowHeight }; }
        static constexpr int rowHeight = 26;
    private:
        enum class Part { none, name, mute, solo };
        void hover(juce::Point<int>);
        Part partAt(juce::Point<int>) const;
        juce::Rectangle<int> buttonArea(int row, Part) const;
        SoundList& list;
        int hovered = -1;
        Part hoveredPart = Part::none;
    };

    void searchChanged();
    void reveal(int slot);

    Processor& processor;
    Sounds& sounds;
    std::array<Look, (size_t)Processor::numSlots> looks;
    std::array<Name, (size_t)Processor::numSlots> names;
    std::vector<int> shown; // the slot of every row
    int focus = -1, total = -1;
    bool scrollToFocus = false;
    juce::uint32 lastScroll = 0;

    juce::TextEditor search;
    FlatButton clearSearch { "Clear the search", FlatButton::Style::plain, FlatButton::Icon::close };
    juce::Viewport viewport;
    Rows rows { *this };
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SoundList)
};
}
