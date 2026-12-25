#pragma once
#include "../PluginProcessor.h"

namespace ui
{
struct PitchModeText { juce::String name, details; };
PitchModeText describePitchMode(const MultiSamplomaticAudioProcessor&);
void showPitchModeMenu(MultiSamplomaticAudioProcessor&, juce::Component& target, std::function<void()> onChange);
}
