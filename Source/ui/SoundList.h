#pragma once
#include "Mixer.h"

namespace ui
{
// All sounds by name, with search, mute and solo. Shares its selection with the map.
// On the mixer page the rows also have columns with values.
class SoundList final : public juce::Component
{
public:
    SoundList(Processor&, Sounds&);
    void update(); // call regularly: repaints only what changed since the last call
    void startSearch();
    void endSearch() { search.setText({}); } // shows all sounds
    // While a value is being changed, the rows of the selected sounds show it as bars.
    // In a small window the list then appears for a moment, with nothing but these rows.
    void showMixer(bool);
    std::function<void()> onChange; // of a value in the mixer
    bool isBusy() const { return columns.isBusy(); } // a value is held or being typed
    bool cancelGesture() { return columns.cancel(); }
    void showValue(std::optional<Value>, bool onlySelected);
    void paint(juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override; // the search only counts while it can be seen

private:
    struct Look // everything that the picture of one row depends on
    {
        const void* sample = nullptr;
        int low = 0, high = 0;
        bool selected = false, missing = false, muted = false, soloed = false, quiet = false, sounding = false;
        double value = 0.0, seconds = 1.0; // the one being shown, and the length of the file if it needs that
        MixerColumns::Look columns;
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
        void mouseDrag(const juce::MouseEvent& e) override { list.columns.drag(e); }
        void mouseUp(const juce::MouseEvent&) override { list.columns.release(); }
        void mouseDoubleClick(const juce::MouseEvent&) override;
        void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
        juce::Rectangle<int> rowArea(int row) const { return { 0, row * rowHeight(), getWidth(), rowHeight() }; }
        int rowHeight() const { return list.mixer ? 30 : 26; }
    private:
        enum class Part { none, name, mute, solo };
        void hover(juce::Point<int>);
        Part partAt(juce::Point<int>) const;
        juce::Rectangle<int> buttonArea(int row, Part) const;
        SoundList& list;
        int hovered = -1;
        Part hoveredPart = Part::none;
        MixerColumns::Column hoveredColumn = MixerColumns::name; // only on the mixer page
    };

    void searchChanged();
    void paintValue(juce::Graphics&, juce::Rectangle<int> row, const Look&) const;
    void reveal(int slot);

    Processor& processor;
    Sounds& sounds;
    std::array<Look, (size_t)Processor::numSlots> looks;
    std::array<Name, (size_t)Processor::numSlots> names;
    std::vector<int> shown; // the slot of every row
    int focus = -1, total = -1;
    bool scrollToFocus = false;
    std::optional<Value> valueShown;
    bool onlySelected = false, mixer = false;
    juce::Rectangle<int> header; // of the columns
    juce::uint32 lastScroll = 0;

    juce::TextEditor search;
    FlatButton clearSearch { "Clear the search", FlatButton::Style::plain, FlatButton::Icon::close };
    juce::Viewport viewport;
    Rows rows { *this };
    MixerColumns columns { rows, sounds };
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SoundList)
};
}
