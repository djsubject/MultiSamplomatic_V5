#include "PitchMenu.h"
#include "Theme.h"

namespace ui
{
using Processor = MultiSamplomaticAudioProcessor;

namespace
{
    // 0-4, from the table in the feature guide. An engine that is not in it gets no marks.
    juce::String loadOf(const juce::String& engine)
    {
        struct Load { const char *name, *variant; int load; };
        constexpr Load loads[] { { "Simple windowed", "", 1 }, { "SoundTouch", "", 1 }, { "lastique 2", "Pro", 2 }, { "lastique 2", "", 1 }, { "ReaReaRea", "", 2 },
                                 { "lastique 3", "Pro", 3 }, { "lastique 3", "", 2 }, { "Rrreeeaaa", "", 4 }, { "Rubber Band", "", 4 } };
        for (const auto& l : loads)
            if (engine.containsIgnoreCase(l.name) && engine.containsIgnoreCase(l.variant)) return loadMarks(l.load);
        return {};
    }

    void add(juce::PopupMenu& menu, int id, const juce::String& text, bool ticked, const juce::String& load, std::unique_ptr<juce::PopupMenu> subMenu = nullptr)
    {
        juce::PopupMenu::Item item(text);
        item.itemID = id;
        item.isTicked = ticked;
        item.shortcutKeyDescription = load;
        item.subMenu = std::move(subMenu);
        menu.addItem(std::move(item));
    }
}

void showPitchModeMenu(Processor& processor, juce::Component& target, std::function<void()> onChange)
{
    // Menu IDs are the pitch mode + 3, because 0 means that the menu was dismissed.
    constexpr int idOffset = 3;
    // Some engines encode every combination of their settings as a separate submode
    // (thousands of entries). Those are offered with their default settings only.
    constexpr int maxListedSubModes = 100;
    const auto& reaper = processor.getReaperPitchShift();
    const int current = processor.getPitchMode();
    juce::PopupMenu menu;
    menu.setLookAndFeel(&target.getLookAndFeel());
    juce::String name;
    menu.addSectionHeader("How notes are transposed, and CPU cost");
    add(menu, Processor::classicPitchMode + idOffset, "Classic (pitch changes length)", current == Processor::classicPitchMode, loadMarks(0));
    if (reaper.isSupported(reaper.getProjectMode()))
    {
        reaper.getMode(reaper.getProjectMode() >> 16, name);
        add(menu, Processor::projectPitchMode + idOffset, "Same as REAPER project (" + name + ")", current == Processor::projectPitchMode, loadOf(name));
    }
    menu.addSeparator();
    if (!reaper.isAvailable())
        menu.addItem("Length-preserving modes require REAPER", false, false, nullptr);
    for (int mode = 0; reaper.getMode(mode, name); ++mode)
    {
        if (name.isEmpty()) continue;
        const int quality = mode << 16;
        const bool ticked = current >= 0 && (current >> 16) == mode;
        const auto subModes = reaper.getSubModes(mode);
        if (subModes.size() <= 1 || subModes.size() > maxListedSubModes)
        {
            add(menu, quality + idOffset, name, ticked, loadOf(name));
            continue;
        }
        auto subMenu = std::make_unique<juce::PopupMenu>();
        for (int i = 0; i < subModes.size(); ++i)
            if (!subModes[i].containsIgnoreCase("multi-")) // variants for multichannel tracks; voices are stereo
                subMenu->addItem(quality + i + idOffset, subModes[i], true, current == quality + i);
        add(menu, 0, name, ticked, loadOf(name), std::move(subMenu));
    }
    juce::Component::SafePointer<juce::Component> safe(&target);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&target), [safe, &processor, onChange = std::move(onChange)](int result) {
        if (safe == nullptr || result == 0 || result - idOffset == processor.getPitchMode()) return;
        processor.recordUndoState();
        processor.setPitchMode(result - idOffset);
        onChange();
        processor.notifyStateChanged();
    });
}

PitchModeText describePitchMode(const Processor& processor)
{
    const auto& reaper = processor.getReaperPitchShift();
    const int mode = processor.getActivePitchMode(), shownPitchMode = processor.getPitchMode();
    juce::String text = "Classic", details = "Notes are resampled: transposing also changes the length.";
    if (shownPitchMode != Processor::classicPitchMode)
    {
        if (mode != Processor::classicPitchMode)
        {
            reaper.getMode(mode >> 16, text);
            const auto subMode = reaper.getSubModes(mode >> 16)[mode & 0xffff];
            details = text + ": " + subMode + "\nTransposing keeps the original length.";
            if ((mode & 0xffff) != 0) text << ": " << subMode;
            if (shownPitchMode == Processor::projectPitchMode)
            {
                text = "Project: " + text;
                details = "Follows the REAPER project's default pitch shift mode.\n" + details;
            }
        }
        else
        {
            text = "Classic (mode unavailable)";
            details = "The saved mode is not available in this host, so notes play in Classic mode. The choice is kept.";
        }
    }
    return { text, details };
}
}
