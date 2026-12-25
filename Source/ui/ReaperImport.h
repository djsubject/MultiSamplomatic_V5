#pragma once
#include "Adding.h"

namespace ui
{
void publishActiveSlot(int slot); // where the scripts in REAPER import to

// Takes audio items that are selected in REAPER, with the part of the file that each one plays. A script
// that runs in REAPER, the bridge listener, answers through files in a folder.
class ReaperImport final
{
public:
    ReaperImport(Processor&, Sounds&, Adding&, Strip&);
    ~ReaperImport();
    std::function<void()> onAdded;

    void request();
    void update(); // call regularly
    bool isWaiting() const { return waiting == this; } // do not publish the active slot meanwhile
    static bool isAnyWaiting() { return waiting != nullptr; }

    struct Item { int slot = 0; double start = 0.0, end = 0.0; juce::File file; };
    static std::vector<Item> parse(const juce::String& answer); // nothing if any part of it is wrong

private:
    juce::int64 lastSignOfLife() const; // of the listener, in seconds, 0 = none
    void take(const std::vector<Item>&);
    void finish();

    Processor& processor;
    Sounds& sounds;
    Adding& adding;
    Strip& strip;
    int calls = 0;
    juce::uint32 askedAt = 0;
    juce::int64 aliveWhenTaken = 0; // the listener has taken the request, 0 = not yet
    static inline ReaperImport* waiting = nullptr; // windows of all instances share the folder
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ReaperImport)
};
}
