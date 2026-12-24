#pragma once
#include "Sounds.h"
#include <optional>

namespace ui
{
// How values are written for the user, and read back when typed.
juce::String nameOf(Value);
juce::String textOf(Value, double value, double seconds = 1.0); // positions need the length of the file
juce::String textOf(const Sounds&, int slot, Value);
std::optional<double> fromText(Value, const juce::String& typed); // nothing if it makes no sense; positions in seconds
}
