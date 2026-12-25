#pragma once
#include "Sounds.h"
#include "Strip.h"

namespace ui
{
// Kits on disk and the files that the sounds refer to: opens and saves kits, and finds files that have moved.
class KitFiles final
{
public:
    KitFiles(Processor&, Sounds&, Strip&);
    ~KitFiles();
    std::function<void()> onNewSounds; // another kit, or files that were missing

    void showMenu(juce::Component& target);
    void startNew();
    void open(const juce::File&);
    void save(const juce::File&);
    void saveWithSamples(const juce::File& parentFolder);

    void chooseSearchFolder();
    void searchIn(const juce::File& folder); // for all missing files, in the background
    void locate(const juce::String& missingPath, const juce::File&); // for every sound that refers to it
    void replace(int slot, const juce::File&); // the sound keeps its keys and settings
    void act(Sounds::FileAction, int slot);

    void update(); // call regularly
    juce::String name() const;
    bool isChanged() const { return changed; } // since the kit file was opened or saved
    int missing() const { return missingCount; }

    // Files that could be the missing one, best first: the more of the end of the path is the same, the better.
    struct Match { juce::File file; int score = 0; };
    static std::vector<Match> rank(const juce::String& missingPath, const juce::Array<juce::File>& sameName);

private:
    class Search;
    struct Finding { juce::String path; juce::File file; };
    struct Question { juce::String path; std::vector<Match> matches; };
    void finishSearch();
    void askNext();
    void applyFindings();
    void choose(const juce::String& title, const juce::File& start, const juce::String& wildcard, int flags, std::function<void(const juce::File&)>);
    juce::File kitFolder() const;
    juce::StringArray missingPaths() const;

    Processor& processor;
    Sounds& sounds;
    Strip& strip;
    juce::Component::SafePointer<juce::Component> menuTarget;
    std::unique_ptr<Search> search;
    std::vector<Finding> findings;
    std::vector<Question> questions;
    int searchMessage = 0;
    juce::String searchedFolder;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::File lastKitFolder;
    bool changed = false;
    int missingCount = 0, untilCompared = 0;
    juce::File comparedFile;
    JUCE_DECLARE_WEAK_REFERENCEABLE(KitFiles)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(KitFiles)
};
}
