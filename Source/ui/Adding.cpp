#include "Adding.h"
#include "Names.h"

namespace ui
{
namespace
{
    constexpr int octaveChoices[] { 1, 3, 4, 5 };
    juce::String countOf(int n, const char* what) { return juce::String(n) + " " + what + (n == 1 ? "" : "s"); }

    juce::String roomLeft(int room)
    {
        return room == 0 ? juce::String("all 128 slots are in use.") : juce::String(room) + " of 128 slots " + (room == 1 ? "is" : "are") + " empty.";
    }

    notes::Layout layOut(const std::vector<notes::SampleFile>& files, int octave, const Sounds& sounds) { return notes::layOut(files, octave, sounds.freeRobin()); }

    bool samePlace(const notes::Zone& a, const notes::Zone& b)
    {
        return a.low == b.low && a.high == b.high && a.root == b.root && a.bottom == b.bottom && a.top == b.top;
    }
}

Adding::Adding(Processor& p, Sounds& s, KeyMap& m, Strip& t) : processor(p), sounds(s), map(m), strip(t)
{
    strip.onOctave = [this](int octave) { chooseOctave(octave); };
}

bool Adding::accepts(const juce::StringArray& paths) const { return SoundFiles::anyAudio(paths, processor.audioFileWildcard()); }

void Adding::prepare(const juce::StringArray& paths)
{
    if (current && dragged == paths) return;
    dragged = paths;
    current = Drop();
    current->files = std::make_shared<SoundFiles>(paths, processor.audioFileWildcard());
}

void Adding::readNotes()
{
    if (!current || current->byNote || !current->files->isRead()) return;
    const auto& infos = current->files->wait();
    current->byNote = layOut(infos, current->files->heardOctave().value_or(notes::usualOctave), sounds);
}

void Adding::dragOver(const juce::StringArray& paths, std::optional<juce::Point<float>> onMap)
{
    prepare(paths);
    readNotes();
    current = map.showDrop(*current, onMap);
}

void Adding::dragEnded()
{
    current.reset();
    dragged.clear();
    map.endDrop();
}

void Adding::update()
{
    if (current && !current->byNote && current->files->isRead()) { readNotes(); current = map.showDrop(*current, map.dropPoint()); }
    if (placed && placed->message != strip.message()) placed.reset(); // closed, or there is another message
    if (placed && !isStillPlaced()) { placed.reset(); strip.close(); }
}

void Adding::drop(const juce::StringArray& paths, std::optional<juce::Point<float>> onMap)
{
    prepare(paths);
    current->files->wait();
    readNotes();
    auto wanted = map.showDrop(*current, onMap);
    dragEnded();
    add(wanted);
}

void Adding::addParts(std::vector<SoundFiles::Part> parts)
{
    Drop drop;
    drop.files = std::make_shared<SoundFiles>(std::move(parts));
    const auto& infos = drop.files->wait(); // before asking what has been heard
    drop.byNote = layOut(infos, drop.files->heardOctave().value_or(notes::usualOctave), sounds);
    add(drop);
}

void Adding::add(Drop& drop)
{
    const int count = drop.files->count();
    const auto leftOut = drop.files->leftOut() > 0 ? countOf(drop.files->leftOut(), "file") + " of other types left out" : juce::String();
    placed.reset();
    if (count == 0) { strip.say("Nothing was added. ", "There are no audio files that this plug-in can read.", true); return; }
    if (count > sounds.room())
    {
        strip.say("Nothing was added. ", countOf(count, "file") + " would not fit: " + roomLeft(sounds.room()), true);
        return;
    }

    if (!drop.band) drop.band = Band::byNote;
    const auto& parts = drop.files->parts();
    juce::StringArray different;
    for (const auto& part : parts) different.addIfNotAlreadyThere(part.file.getFullPathName());
    const bool repeated = different.size() < count; // then the name cannot tell their notes
    const bool byNote = *drop.band == Band::byNote, unknown = byNote && (repeated || drop.byNote->zones.empty());
    if (unknown)
    {
        // Above what is there, or from C3 up.
        int highest = -1;
        for (int i = 0; i < Processor::numSlots; ++i) if (sounds.exists(i)) highest = juce::jmax(highest, sounds.zoneOf(i).high);
        drop.band = repeated ? Band::oneKeyEach : Band::spread;
        drop.height = 0.9f;
        drop.note = highest < 0 || highest + count * (repeated ? 1 : 5) > 127 ? 48 : highest + 1;
    }
    const auto zones = drop.zones();
    std::vector<Processor::NewSound> added;
    for (int i = 0; i < count; ++i)
    {
        const auto& z = zones[(size_t)i];
        const auto& part = parts[(size_t)i];
        added.push_back({ part.file, z.low, z.root, z.high, z.bottom, z.top, z.robin, part.start, part.end });
    }
    juce::File unreadable;
    juce::MouseCursor::showWaitCursor();
    const auto slots = sounds.add(added, unreadable);
    juce::MouseCursor::hideWaitCursor();
    if (slots.empty()) { strip.say("Nothing was added. ", unreadable.getFileName() + " cannot be read as audio.", true); return; }
    lastFolder = parts.front().file.getParentDirectory();
    map.showSounds(slots);
    if (onAdded) onAdded();

    const auto& reading = drop.byNote->reading;
    Placed now;
    if (unknown && repeated) now.strong = countOf(count, "sound") + " added", now.rest = ", one key each from " + noteName(zones.front().low);
    else if (unknown) now.strong = "No notes in the names or headers", now.rest = ": " + countOf(count, "sound") + " spread from " + noteName(zones.front().low);
    else if (byNote)
    {
        now.strong = countOf(reading.found, "sound") + " placed by note";
        if (count > reading.found) now.rest << ", " << count - reading.found << " without a note on the next free keys";
        if (drop.byNote->repeats) now.rest << ", repeats in a round robin group";
        now.named = reading.has(notes::Source::name) && !reading.has(notes::Source::header);
        now.octave = drop.files->heardOctave().value_or(notes::usualOctave);
        now.heard = drop.files->heardOctave();
    }
    if (leftOut.isNotEmpty())
    {
        if (now.strong.isEmpty()) now.strong = countOf(count, "sound") + " added";
        now.rest << ", " << leftOut;
    }
    if (now.strong.isEmpty()) { strip.close(); return; }
    now.slots = slots;
    now.files = drop.files->wait();
    now.zones = zones;
    for (const int slot : slots) now.samples.push_back(std::atomic_load(&processor.getSlot(slot).sample).get());
    placed = std::move(now);
    showPlaced();
}

void Adding::showPlaced()
{
    placed->message = strip.say(placed->strong, placed->rest);
    if (placed->named) strip.offerOctaves(placed->octave, placed->heard == placed->octave);
}

// The message goes away when its sounds are moved or deleted. Undo can also bring back another octave.
bool Adding::isStillPlaced()
{
    const auto isAt = [this](const std::vector<notes::Zone>& zones)
    {
        for (size_t i = 0; i < zones.size(); ++i) if (!samePlace(sounds.zoneOf(placed->slots[i]), zones[i])) return false;
        return true;
    };
    for (size_t i = 0; i < placed->slots.size(); ++i)
        if (std::atomic_load(&processor.getSlot(placed->slots[i]).sample).get() != placed->samples[i]) return false;
    if (isAt(placed->zones)) return true;
    if (!placed->named) return false;
    for (const int octave : octaveChoices)
        if (auto other = notes::layOut(placed->files, octave); isAt(other.zones))
        {
            placed->zones = std::move(other.zones);
            placed->octave = octave;
            showPlaced();
            return true;
        }
    return false;
}

void Adding::chooseOctave(int octave)
{
    if (!placed || !placed->named || octave == placed->octave) return;
    placed->octave = octave;
    placed->zones = notes::layOut(placed->files, octave).zones;
    sounds.place(placed->slots, placed->zones);
    showPlaced();
    map.showSounds(placed->slots);
    if (onAdded) onAdded();
}

juce::File Adding::usualFolder() const
{
    if (lastFolder.isDirectory()) return lastFolder;
    for (int slot = juce::jmax(0, sounds.focused()); slot < Processor::numSlots; ++slot)
        if (const juce::File file(processor.getSamplePath(slot)); sounds.exists(slot) && file.existsAsFile()) return file.getParentDirectory();
    return juce::File::getSpecialLocation(juce::File::userMusicDirectory);
}

void Adding::chooseFiles()
{
    chooser = std::make_unique<juce::FileChooser>("Choose samples", usualFolder(), processor.audioFileWildcard());
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems,
        [safe = juce::WeakReference<Adding>(this)](const juce::FileChooser& fc)
    {
        juce::StringArray paths;
        for (const auto& file : fc.getResults()) paths.add(file.getFullPathName());
        if (safe != nullptr && !paths.isEmpty()) safe->drop(paths, {});
    });
}
}
