#pragma once
#include "Theme.h"

namespace ui
{
juce::String noteName(int note); // 60 = C4

// Fitting names measures many shortened versions, so widths of single characters are added up.
float textWidth(const juce::String&, float size, bool semiBold = false);

// Names in a kit usually differ at the end, so they are shortened in the middle.
juce::String shortened(const juce::String& name, float width, float size, bool semiBold = false);
}
