#pragma once
#include "Controls.h"
#include "Drop.h"
#include "Sounds.h"

namespace ui
{
// Keys x velocities with every zone, the keyboard that plays them, and an overview of all 128 keys.
// The part in view is the one saved in the project, shared with the classic window.
class KeyMap final : public juce::Component, public juce::TooltipClient
{
public:
    KeyMap(Processor&, Sounds&);
    ~KeyMap() override { release(); }
    void update(); // call regularly: repaints only what changed since the last call
    void setStage(bool); // for the live page: plays and scrolls, but selects and changes nothing
    void showAll();
    bool isPlaying() const { return playing >= 0; } // a key is held with the mouse
    bool cancelGesture(); // Esc: undoes the zone drag or selection frame in progress
    void zoom(float factor, float anchor = 0.5f); // anchor: the place that stays still, 0..1
    void showSounds(const std::vector<int>& slots); // scrolls and zooms only if they are not all in view
    void followFocus(); // scrolls to the focused sound if it was not chosen here and is out of view
    std::function<void(juce::Component& button)> onAdd; // the button of an empty map

    // Files that are being dragged over the window. Shows where they would go, and returns that.
    Drop showDrop(Drop, std::optional<juce::Point<float>> point);
    std::optional<juce::Point<float>> dropPoint() const { return dropAt; }
    void endDrop();

    juce::String getTooltip() override { return hint; }
    void paint(juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    using KeySet = std::bitset<128>;
    struct Key { int note = -1, velocity = 0; };
    struct View { float start, span; bool operator==(const View&) const = default; };
    // Everything that the picture of one zone depends on.
    struct Look
    {
        const void* sample = nullptr;
        int low = 0, high = 0, root = 0, bottom = 0, top = 0;
        bool selected = false, missing = false, quiet = false;
        bool operator==(const Look&) const = default;
        bool samePlace(const Look& o) const { return low == o.low && high == o.high && bottom == o.bottom && top == o.top; }
    };
    // Read from the sample once, because it takes longer than painting.
    struct Picture { std::weak_ptr<const Processor::SampleData> sample; juce::String name; std::array<float, 64> peaks {}; };
    struct Zone
    {
        int slot = -1;
        SlotSet stacked; // all sounds with exactly this zone, drawn as one
        juce::Rectangle<float> box;
        juce::String line1, line2;
        bool vertical = false;
    };

    View view() const;
    View fitted() const;
    void setView(View, bool tellHost = true);
    float xOf(float key) const { return plot.getX() + (key - painted.start) * plot.getWidth() / painted.span; }
    float keyAt(float x) const { return painted.start + (x - plot.getX()) * painted.span / plot.getWidth(); }
    float keyWidth() const { return plot.getWidth() / painted.span; }
    float overviewX(float key) const { return plot.getX() + key * plot.getWidth() / 128.0f; }
    juce::Rectangle<float> boxOf(const Look&) const;
    juce::Rectangle<float> keyArea(int note) const;
    Key keyUnder(juce::Point<float>) const;
    std::vector<int> soundsUnder(juce::Point<float>) const; // selected first, then the one on top

    void layOut();
    void placeText(Zone&) const;
    void refreshPicture(int slot, const std::shared_ptr<const Processor::SampleData>&);
    void hover(juce::Point<float>);
    void showLabel(const juce::String&, juce::Point<float>);
    void play(Key);
    void release();
    void stopGestures();
    void showMenu(juce::Point<float>);
    void showChanges();

    int edgesAt(int slot, juce::Point<float>) const;
    void setEditCursor(int edges);
    void moveZones();
    void scrollWhileEditing();
    void drawFrame(juce::Point<float> corner);

    void paintZones(juce::Graphics&) const;
    void paintZone(juce::Graphics&, const Zone&) const;
    void paintKeyboard(juce::Graphics&) const;
    void paintOverview(juce::Graphics&) const;
    void paintDrop(juce::Graphics&) const;

    Processor& processor;
    Sounds& sounds;
    bool stage = false;
    float textSize = 12.0f; // of the names on zones

    // What the last painted picture shows.
    std::array<Look, (size_t)Processor::numSlots> looks;
    std::array<Picture, (size_t)Processor::numSlots> pictures;
    std::vector<Zone> zones; // in painting order
    SlotSet sounding;
    KeySet heldKeys;
    View painted { 0.0f, 128.0f };
    int focus = -1;
    int followed = -2; // the focus that the view has taken into account, -2 before the first one
    juce::Rectangle<float> plot, keyboard, overview;

    enum class Gesture { none, click, play, scroll, overview, edit, frame };
    Gesture gesture = Gesture::none;
    bool moved = false, wasSelected = false;
    float viewAtStart = 0.0f;
    int playing = -1;
    int grabbed = -1, edges = Sounds::none; // the zone under the mouse
    bool copying = false;
    juce::Point<float> pressedAt, pointer;
    juce::Rectangle<float> marquee; // selects what it touches
    SlotSet selectedBefore;

    std::optional<Drop> drop;
    std::optional<juce::Point<float>> dropAt;
    std::optional<View> viewBeforeDrop; // if other keys are shown because of it

    juce::String hint, label;
    juce::Rectangle<int> labelArea;
    FlatButton add { "Add sounds", FlatButton::Style::solid };
    FlatButton zoomOut { "Zoom out", FlatButton::Style::plain, FlatButton::Icon::minus }, all { "Show all" }, zoomIn { "Zoom in", FlatButton::Style::plain, FlatButton::Icon::plus };
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(KeyMap)
};
}
