#pragma once
#include <JuceHeader.h>
#include <optional>
#include <vector>

// Where sample files belong on the keyboard, read from their headers and names. Works on a whole
// batch: a value that differs between the files is information, a value they share usually is not.
// Knows nothing about the processor or the window.
namespace ui::notes
{
// What the file itself says about its key. Editors often write 60 when nobody has set a note.
struct Header
{
    int root = 60;
    std::optional<juce::Range<int>> keys, velocities; // both ends belong to the range
    bool operator==(const Header&) const = default;
};

struct SampleFile
{
    juce::String name; // with or without a path and an extension
    std::optional<Header> header;
    std::optional<double> pitch; // MIDI note number of what is heard
};

struct Zone
{
    int low = 60, high = 60, root = 60, bottom = 1, top = 127;
    int robin = 0; // round robin group, 0 = none
    bool operator==(const Zone&) const = default;
};

enum class Source { none, name, number, header };

struct Item
{
    std::optional<int> root, velocity, repeat;
    std::optional<double> dynamics; // pp, soft and so on: only their order counts
    Source source = Source::none;
    std::optional<Header> header; // empty if it was not trusted
};

struct Reading
{
    std::vector<Item> items; // one for each file, in the same order
    int found = 0;           // files with a note
    bool has(Source) const;
};

// The number that names give to the octave of MIDI note 60. The names cannot tell, so the header decides,
// then the pitch of the sound, and otherwise the numbers are those of this plug-in.
constexpr int usualOctave = 4;

Reading read(const std::vector<SampleFile>&, int middleOctave = usualOctave);

// The octave number of MIDI note 60 for which the names agree with the sound: 4, 3, 5, or 1 as in German
// notation. Nothing if the sound does not agree for most files.
std::optional<int> middleOctave(const std::vector<SampleFile>&);

struct Layout
{
    Reading reading;
    std::vector<Zone> zones; // one for each file, empty if no file has a note
    bool repeats = false;    // several files for the same keys and velocities share a round robin group
};
// Each root reaches half-way to its neighbours, and layers share the velocities.
Layout layOut(const std::vector<SampleFile>&, int middleOctave = usualOctave, int freeRobin = 1);

std::optional<Header> readWavHeader(juce::InputStream&);              // inst, smpl and acid chunks
std::optional<Header> readAiffHeader(const juce::StringPairArray&);   // INST chunk, from the metadata of JUCE's reader
std::optional<double> pitchOf(const float* samples, int count, double sampleRate); // nothing for a sound without a clear pitch
}
