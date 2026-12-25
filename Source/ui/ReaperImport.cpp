#include "ReaperImport.h"

namespace ui
{
namespace
{
    // Where the plug-in and the scripts leave files for each other.
    juce::File bridgeFolder()
    {
        return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("MultiSamplOmaticV4");
    }

    juce::File requestFile() { return bridgeFolder().getChildFile("reaper_import_request.txt"); }
    juce::File answerFile() { return bridgeFolder().getChildFile("reaper_import.txt"); }
    juce::int64 now() { return juce::Time::currentTimeMillis() / 1000; }
    constexpr int silentTooLong = 5; // seconds, as in the script

    // The script counts how many slots there are after this one.
    int slotWithMostRoom(const Sounds& sounds)
    {
        int best = -1, most = 0;
        for (int i = 0, free = 0; i < Processor::numSlots; ++i)
        {
            free = sounds.exists(i) ? 0 : free + 1;
            if (free > most) { most = free; best = i - free + 1; }
        }
        return best;
    }
}

void publishActiveSlot(int slot)
{
    const auto folder = bridgeFolder();
    folder.createDirectory();
    folder.getChildFile("active_slot.txt").replaceWithText(juce::String(slot));
}

ReaperImport::ReaperImport(Processor& p, Sounds& s, Adding& a, Strip& t) : processor(p), sounds(s), adding(a), strip(t) {}

ReaperImport::~ReaperImport()
{
    if (!isWaiting()) return;
    requestFile().deleteFile();
    waiting = nullptr;
}

juce::int64 ReaperImport::lastSignOfLife() const
{
    const auto folder = bridgeFolder();
    if (!folder.getChildFile("listener_ready.txt").existsAsFile()) return 0;
    return folder.getChildFile("listener_heartbeat.txt").loadFileAsString().trim().getLargeIntValue();
}

void ReaperImport::request()
{
    if (isAnyWaiting()) return;
    if (sounds.room() == 0) { strip.say("Nothing was added. ", "All 128 slots are in use.", true); return; }
    if (now() - lastSignOfLife() > silentTooLong)
    {
        strip.say("REAPER is not listening. ", "In REAPER, run the action \"MultiSamplOmatic V4 - Start REAPER Bridge Listener\", then try again.", true);
        return;
    }
    publishActiveSlot(slotWithMostRoom(sounds));
    if (!requestFile().replaceWithText("MSOM_REQUEST_MULTI_V1\n")) { strip.say("Nothing was added. ", "The request for REAPER cannot be written.", true); return; }
    waiting = this;
    askedAt = juce::Time::getMillisecondCounter();
    aliveWhenTaken = 0;
    strip.say("Waiting for REAPER. ", "It may ask about items with a changed pitch or speed.");
}

void ReaperImport::finish() { waiting = nullptr; }

void ReaperImport::update()
{
    if (isAnyWaiting() && !isWaiting()) return;
    if (++calls % 4 != 0) return;

    // The order matters: a later sign of life means that the script has already written its answer, if there is one.
    const auto alive = isWaiting() ? lastSignOfLife() : 0;
    if (const auto file = answerFile(); file.existsAsFile())
    {
        const auto items = parse(file.loadFileAsString());
        file.deleteFile();
        if (items.empty()) { finish(); strip.say("Nothing was added. ", "REAPER has sent something incomplete.", true); }
        else take(items);
        return;
    }
    if (!isWaiting()) return;
    if (requestFile().existsAsFile())
    {
        if (juce::Time::getMillisecondCounter() - askedAt < silentTooLong * 1000) return;
        requestFile().deleteFile();
        finish();
        strip.say("REAPER does not answer. ", "Start its bridge listener again from the action list.", true);
    }
    else if (aliveWhenTaken == 0) aliveWhenTaken = juce::jmax((juce::int64)1, lastSignOfLife());
    else if (alive > aliveWhenTaken || alive == 0) // while REAPER asks something, there are no signs
    {
        finish();
        strip.say("Nothing came from REAPER. ", "Select audio items in the arrange view. The console of REAPER can tell more.", true);
    }
}

std::vector<ReaperImport::Item> ReaperImport::parse(const juce::String& answer)
{
    juce::StringArray lines;
    lines.addLines(answer);
    const auto version = lines[0].trim();
    const bool several = version == "MSOM_IMPORT_MULTI_V1";
    if (!several && version != "MSOM_IMPORT_V1") return {};
    const int first = several ? 2 : 1, count = several ? lines[1].trim().getIntValue() : 1;
    if (count < 1 || count > Processor::numSlots || lines.size() < first + count * 4) return {};
    std::vector<Item> items;
    for (int i = 0; i < count; ++i)
    {
        const int at = first + i * 4;
        const auto path = lines[at + 3].trim();
        const auto slot = lines[at].trim();
        Item item { slot.getIntValue(), lines[at + 1].trim().getDoubleValue(), lines[at + 2].trim().getDoubleValue(), {} };
        if (slot.isEmpty() || !slot.containsOnly("0123456789") || item.slot >= Processor::numSlots || (i > 0 && item.slot != items.back().slot + 1)
            || !std::isfinite(item.start) || !std::isfinite(item.end) || item.start < 0.0 || item.end <= item.start || !juce::File::isAbsolutePath(path)) return {};
        item.file = juce::File(path);
        items.push_back(item);
    }
    return items;
}

void ReaperImport::take(const std::vector<Item>& items)
{
    if (isWaiting())
    {
        finish();
        std::vector<SoundFiles::Part> parts;
        for (const auto& item : items) parts.push_back({ item.file, item.start, item.end });
        adding.addParts(std::move(parts));
        return;
    }

    // Started by a script in REAPER: it has chosen the slots, and their sounds are replaced.
    const int first = items.front().slot;
    std::vector<Processor::NewSound> added;
    std::vector<int> unused;
    for (const auto& item : items)
    {
        if (processor.isSampleMissing(item.slot))
        {
            strip.say("Nothing was added. ", "The import from REAPER would replace a sound whose file is missing.", true);
            return;
        }
        if (!processor.hasSlotBeenAssigned(item.slot)) unused.push_back(item.slot);
        Processor::NewSound sound;
        sound.file = item.file;
        sound.startSeconds = item.start;
        sound.endSeconds = item.end;
        added.push_back(sound);
    }
    sounds.endDrag();
    juce::File unreadable;
    const auto slots = processor.addSounds(added, unreadable, first);
    if (slots.empty()) { strip.say("Nothing was added. ", unreadable.getFileName() + " cannot be read, or the item starts after its end.", true); return; }
    for (const int slot : unused) processor.assignNextAvailableKey(slot);
    SlotSet wanted;
    for (const int slot : slots) wanted.set((size_t)slot);
    sounds.select(wanted);
    sounds.focusOn(first);
    const int count = (int)slots.size();
    strip.say(juce::String(count) + (count == 1 ? " sound" : " sounds") + " from REAPER. ", count == 1 ? "In slot " + juce::String(first + 1) : "In slots " + juce::String(first + 1) + " to " + juce::String(first + count));
    if (onAdded) onAdded();
}
}
