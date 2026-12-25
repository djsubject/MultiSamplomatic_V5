#pragma once
#include "KeyMap.h"
#include "Strip.h"

namespace ui
{
// Brings files into the kit: dropped on the window or chosen. They always go to empty slots, so nothing
// is replaced, not even a sound whose file is missing.
class Adding final
{
public:
    Adding(Processor&, Sounds&, KeyMap&, Strip&);
    std::function<void()> onAdded;

    bool accepts(const juce::StringArray& paths) const;
    void dragOver(const juce::StringArray& paths, std::optional<juce::Point<float>> onMap);
    void dragEnded(); // without a drop
    void drop(const juce::StringArray& paths, std::optional<juce::Point<float>> onMap);
    void addParts(std::vector<SoundFiles::Part>); // by note, or one key each if they are parts of the same file
    void chooseFiles();
    void update(); // call regularly

private:
    void prepare(const juce::StringArray& paths);
    void readNotes();
    void add(Drop&);
    void chooseOctave(int);
    juce::File usualFolder() const;

    // Files that were placed by note, while they are still where they were put.
    struct Placed
    {
        std::vector<int> slots;
        std::vector<const void*> samples;
        std::vector<notes::SampleFile> files;
        std::vector<notes::Zone> zones;
        int octave = notes::usualOctave;
        std::optional<int> heard;
        bool named = false; // the octave is open
        juce::String strong, rest;
        int message = 0;
    };
    void showPlaced();
    bool isStillPlaced();

    Processor& processor;
    Sounds& sounds;
    KeyMap& map;
    Strip& strip;
    juce::StringArray dragged;
    std::optional<Drop> current;
    std::optional<Placed> placed;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::File lastFolder;
    JUCE_DECLARE_WEAK_REFERENCEABLE(Adding)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Adding)
};
}
