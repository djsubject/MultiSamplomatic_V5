#pragma once
#include "NoteMap.h"
#include <memory>

namespace ui
{
// The files of one drop or choice. What they say about their keys is read in the background, because
// they can be many, or on a slow drive.
class SoundFiles final : private juce::Thread
{
public:
    // Of a folder, the files directly in it. Other files than audio are left out and counted.
    SoundFiles(const juce::StringArray& paths, const juce::String& audioWildcard);
    struct Part { juce::File file; double start = 0.0, end = 0.0; }; // in seconds, both zero = the whole file
    explicit SoundFiles(std::vector<Part>); // in this order, one file can be there several times
    ~SoundFiles() override;
    static bool anyAudio(const juce::StringArray& paths, const juce::String& audioWildcard); // folders count

    const std::vector<Part>& parts() const { return found; } // files are sorted by name
    int count() const { return (int)found.size(); }
    int leftOut() const { return others; }

    bool isRead() const { return finished.load(); }
    const std::vector<notes::SampleFile>& wait(); // until they have been read
    std::optional<int> heardOctave() const { return heard; } // once they have been read

private:
    void run() override;
    std::optional<double> hear(const Part&, juce::AudioFormatManager&) const;
    std::vector<Part> found;
    int others = 0;
    std::vector<notes::SampleFile> infos;
    std::optional<int> heard;
    std::atomic<bool> finished { false };
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SoundFiles)
};

// How new files are laid out. On the map this depends on the height at which they are dropped.
enum class Band { byNote, layers, spread, oneKeyEach };

struct Drop
{
    std::shared_ptr<SoundFiles> files;
    std::optional<notes::Layout> byNote; // once the files have been read; without zones if they have no notes
    std::optional<Band> band; // none = not over the map
    int note = 48;            // under the mouse
    float height = 0.0f;      // within the band, 0 = top
    bool operator==(const Drop& o) const { return files == o.files && byNote.has_value() == o.byNote.has_value() && band == o.band && note == o.note && juce::exactlyEqual(height, o.height); }

    struct Area { Band band; float top, bottom; }; // parts of the height of the map
    std::vector<Area> areas() const;
    void moveTo(int note, float height); // of the map, 0 = top
    std::vector<notes::Zone> zones() const;
};
}
