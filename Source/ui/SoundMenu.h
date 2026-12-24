#pragma once
#include "Sounds.h"

namespace ui
{
// The menu of the selected sounds, at the mouse. The same on the map and in the list.
// The sounds have to live at least as long as the component.
void showSoundMenu(juce::Component&, Sounds&);
}
