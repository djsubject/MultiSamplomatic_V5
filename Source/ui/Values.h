#pragma once
#include "Sounds.h"
#include <optional>

namespace ui
{
// How values are written for the user, and read back when typed.
juce::String nameOf(Value);
juce::String textOf(Value, double value, double seconds = 1.0); // positions need the length of the file
juce::String textOf(const Sounds&, int slot, Value);
bool isTwoSided(Value); // less and more than the middle, such as pan
juce::Range<float> barOf(Value, double value); // the filled part of a bar, 0..1 of its width
double wheelStep(Value, bool fine); // in travel, for one step of a wheel while the value is held
std::optional<double> fromText(Value, const juce::String& typed); // nothing if it makes no sense; positions in seconds
}
