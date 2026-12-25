#pragma once
#include "Controls.h"
#include "Values.h"

namespace ui
{
// Shows which MIDI controller moves the cutoff or the resonance of the selected sounds, and opens the
// menu to change it. The controller is learned from the first one that moves.
class ControllerButton final : public FlatButton
{
public:
    ControllerButton(Processor&, Sounds&, Value);
    std::function<void()> onChange;
    std::function<void()> onLearn; // so that only one of them learns at a time

    void update(); // call regularly
    void showMenu();
    bool stopLearning(); // false: it was not learning

private:
    void showRange(const SlotSet& targets);
    void changed() { if (onChange) onChange(); }

    Processor& processor;
    Sounds& sounds;
    const Value value;
    bool learning = false, learningShared = false;
    SlotSet learningFor; // a note played meanwhile can select another sound
    unsigned int serial = 0;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ControllerButton)
};
}
