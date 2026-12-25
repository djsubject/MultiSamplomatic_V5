#include "Drop.h"
#include <algorithm>

namespace ui
{
namespace
{
    bool isAudio(const juce::File& file, const juce::String& wildcard) { return file.hasFileExtension(wildcard.removeCharacters("*")); }
}

SoundFiles::SoundFiles(const juce::StringArray& paths, const juce::String& wildcard) : juce::Thread("Sample files")
{
    const auto add = [&](const juce::File& file) { if (isAudio(file, wildcard)) found.push_back({ file }); else ++others; };
    for (const auto& path : paths)
    {
        const juce::File file(path);
        if (!file.isDirectory()) add(file);
        else for (const auto& inside : file.findChildFiles(juce::File::findFiles | juce::File::ignoreHiddenFiles, false)) add(inside);
    }
    // Windows starts with the file under the mouse.
    std::stable_sort(found.begin(), found.end(), [](const Part& a, const Part& b) { return a.file.getFileName().compareNatural(b.file.getFileName()) < 0; });
    if (found.empty() || !startThread()) run();
}

SoundFiles::SoundFiles(std::vector<Part> parts) : juce::Thread("Sample files"), found(std::move(parts))
{
    if (found.empty() || !startThread()) run();
}

SoundFiles::~SoundFiles()
{
    signalThreadShouldExit();
    waitForThreadToExit(-1); // for no longer than one file takes
}

bool SoundFiles::anyAudio(const juce::StringArray& paths, const juce::String& wildcard)
{
    return std::any_of(paths.begin(), paths.end(), [&](const juce::String& path) { const juce::File file(path); return isAudio(file, wildcard) || file.isDirectory(); });
}

const std::vector<notes::SampleFile>& SoundFiles::wait()
{
    waitForThreadToExit(-1);
    return infos;
}

void SoundFiles::run()
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::vector<notes::SampleFile> read;
    for (const auto& [file, start, end] : found)
    {
        if (threadShouldExit()) return;
        notes::SampleFile info { file.getFileName(), {}, {} };
        if (file.hasFileExtension("wav;wave;bwf"))
        {
            juce::FileInputStream in(file);
            if (in.openedOk()) info.header = notes::readWavHeader(in);
        }
        else if (file.hasFileExtension("aif;aiff"))
        {
            const std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
            if (reader != nullptr) info.header = notes::readAiffHeader(reader->metadataValues);
        }
        read.push_back(std::move(info));
    }

    // Only the sound can tell which octave the names mean. A few files are enough for that.
    const auto reading = notes::read(read);
    if (!reading.has(notes::Source::header))
    {
        std::vector<size_t> named;
        for (size_t i = 0; i < read.size(); ++i) if (reading.items[i].source == notes::Source::name) named.push_back(i);
        constexpr size_t enough = 12;
        const size_t listened = juce::jmin(enough, named.size());
        for (size_t i = 0; i < listened; ++i)
        {
            if (threadShouldExit()) return;
            const size_t at = named[i * named.size() / listened];
            read[at].pitch = hear(found[at], formats);
        }
        heard = notes::middleOctave(read);
    }
    infos = std::move(read);
    finished.store(true);
}

std::optional<double> SoundFiles::hear(const Part& part, juce::AudioFormatManager& formats) const
{
    const std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(part.file));
    if (reader == nullptr || reader->sampleRate <= 0.0 || reader->numChannels == 0) return {};
    const auto from = (juce::int64)(part.start * reader->sampleRate);
    // A very short part is not enough for the pitch, but its note usually goes on in the file.
    const auto to = part.end > part.start ? juce::jmin(reader->lengthInSamples, (juce::int64)(juce::jmax(part.end, part.start + 0.8) * reader->sampleRate)) : reader->lengthInSamples;
    const int length = (int)juce::jlimit((juce::int64)0, (juce::int64)(reader->sampleRate * 3.0), to - from);
    juce::AudioBuffer<float> audio(1, juce::jmax(1, length));
    if (length <= 0 || !reader->read(&audio, 0, length, from, true, false)) return {};
    // Half the usual sample rate is plenty for the pitch and four times faster.
    const int step = juce::jmax(1, juce::roundToInt(reader->sampleRate / 24000.0));
    float* samples = audio.getWritePointer(0);
    for (int i = 0; i < length / step; ++i)
    {
        float sum = 0.0f;
        for (int j = 0; j < step; ++j) sum += samples[i * step + j];
        samples[i] = sum / (float)step;
    }
    return notes::pitchOf(samples, length / step, reader->sampleRate / step);
}

//==============================================================================
std::vector<Drop::Area> Drop::areas() const
{
    // More layers than velocities would leave some files without any.
    const bool layered = files->count() <= 127;
    if (!byNote || !byNote->zones.empty())
    {
        if (!layered) return { { Band::byNote, 0.0f, 0.5f }, { Band::oneKeyEach, 0.5f, 1.0f } };
        return { { Band::byNote, 0.0f, 0.46f }, { Band::layers, 0.46f, 0.64f }, { Band::spread, 0.64f, 0.82f }, { Band::oneKeyEach, 0.82f, 1.0f } };
    }
    if (!layered) return { { Band::oneKeyEach, 0.0f, 1.0f } };
    return { { Band::layers, 0.0f, 0.24f }, { Band::spread, 0.24f, 0.76f }, { Band::oneKeyEach, 0.76f, 1.0f } };
}

void Drop::moveTo(int newNote, float y)
{
    note = juce::jlimit(0, 127, newNote);
    for (const auto& area : areas())
        if (y < area.bottom || area.bottom >= 1.0f)
        {
            band = area.band;
            height = juce::jlimit(0.0f, 1.0f, (y - area.top) / (area.bottom - area.top));
            return;
        }
}

std::vector<notes::Zone> Drop::zones() const
{
    const int n = files->count();
    std::vector<notes::Zone> zones;
    if (!band || n < 1 || n > 128) return zones;
    if (*band == Band::byNote) return byNote ? byNote->zones : zones;
    if (*band == Band::layers)
    {
        const int low = juce::jlimit(0, 115, note - 6);
        for (int i = 0; i < n; ++i) zones.push_back({ low, low + 12, low + 6, 1 + i * 127 / n, (i + 1) * 127 / n, 0 });
        return zones;
    }
    // An odd number of keys, so that the root is in the middle. Higher on the map means wider zones.
    const int widest = 128 / n, wanted = 1 + 2 * juce::roundToInt(1.0f + (1.0f - height) * 8.0f);
    const int width = *band == Band::oneKeyEach ? 1 : juce::jmin(wanted, juce::jmax(1, widest % 2 == 0 ? widest - 1 : widest));
    const int start = juce::jlimit(0, 128 - n * width, note);
    for (int i = 0; i < n; ++i) zones.push_back({ start + i * width, start + (i + 1) * width - 1, start + i * width + width / 2, 1, 127, 0 });
    return zones;
}
}
