#pragma once
#include "Sounds.h"

namespace ui
{
// The menu of the selected sounds, at the mouse. The same on the map and in the list.
// The sounds have to live at least as long as the component.
void showSoundMenu(juce::Component&, Sounds&);

// The outputs, or the choke or round robin groups, of the selected sounds, next to a part of the component.
void showGroupMenu(juce::Component&, juce::Rectangle<int> area, Sounds&, Value, std::function<void()> onChange);
}
