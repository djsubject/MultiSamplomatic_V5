#pragma once
#include "../PluginProcessor.h"
#include <bitset>
#include <vector>

namespace ui
{
using Processor = MultiSamplomaticAudioProcessor;
using SlotSet = std::bitset<(size_t)Processor::numSlots>;

// The values that the new window changes by dragging or typing, in the units shown to the user.
enum class Value
{
    level,          // gain, 1 = 0 dB
    pan, pitch,
    velocity,       // -1..1: how much velocity changes the level, below zero harder is quieter
    attack, decay, sustain, release, cutoff, resonance, crossfade,
    bend, voices, output, choke, robin, // output counts from 1, group 0 = off
    lowKey, highKey, root, lowVelocity, highVelocity,
    count
};

struct ValueRange
{
    double low, high, initial;
    enum class Scale { linear, power, logarithmic } scale = Scale::linear;
    bool whole = false;
    double toTravel(double value) const;   // 0..1 along a knob
    double fromTravel(double travel) const;
};
const ValueRange& rangeOf(Value);

enum class Arrange { oneKeyEach, spread, layersByName, layersByLoudness, layersByPeak, reverseLayers, fullVelocity, wholeKeyboard };

// Which sounds are selected, and every change made to them. Knows nothing about the window, so that
// the map, the list and the mixer share one selection and behave the same. Message thread only.
class Sounds
{
public:
    explicit Sounds(Processor& p) : processor(p) {}

    // A sound is a slot with a file, also when that file is missing. Empty slots are never selected.
    bool exists(int slot) const;
    SlotSet all() const;

    const SlotSet& selected() const { return selection; }
    bool isSelected(int slot) const { return slot >= 0 && slot < Processor::numSlots && selection[(size_t)slot]; }
    int focused() const { return focus; } // the sound that single displays show, -1 = none
    void click(int slot, bool toggle, bool range, const SlotSet& visible);
    void select(const SlotSet&);
    void prune(); // after undo, a deleted sound or another project

    double get(int slot, Value) const;

    // Dragging moves every target by the same amount, so differences between sounds survive, and one
    // drag is one undo step. The reference is the sound under the mouse: only it snaps to round values.
    void beginDrag(Value, const SlotSet& targets, int reference);
    bool drag(double travel, bool fine = false); // travel since the last call, 1 = the whole range

    enum Edge { none = 0, low = 1, high = 2, top = 4, bottom = 8 };
    void beginZoneDrag(int edges, const SlotSet& targets); // none moves whole zones
    bool dragZones(int keys, int velocities);              // since the start of the drag
    void endDrag();

    // Typed or chosen values are the same for every target.
    bool setAll(Value, double value, const SlotSet& targets);
    bool reset(Value v, const SlotSet& targets) { return setAll(v, rangeOf(v).initial, targets); }
    bool arrange(Arrange, const SlotSet& targets);

private:
    struct Zone { int slot, low, high, root, bottom, top; };
    std::vector<Zone> zonesOf(const SlotSet&) const;
    bool write(const std::vector<Zone>&, bool& recorded);
    void write(int slot, Value, double);
    bool apply(const std::vector<std::pair<int, double>>&, Value, bool& recorded);

    Processor& processor;
    SlotSet selection;
    int focus = -1;

    struct Start { int slot; double value; };
    Value dragged = Value::level;
    std::vector<Start> starts; // the reference comes first
    double travelled = 0.0;
    std::vector<Zone> zoneStarts;
    int zoneEdges = none;
    bool dragRecorded = false;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Sounds)
};
}
