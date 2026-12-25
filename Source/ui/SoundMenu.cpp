#include "SoundMenu.h"

namespace ui
{
namespace
{
    juce::PopupMenu::Item item(int id, const juce::String& text, const juce::String& key = {}, bool enabled = true)
    {
        juce::PopupMenu::Item i(text);
        i.itemID = id;
        i.isEnabled = enabled;
        i.shortcutKeyDescription = key;
        return i;
    }
    int idOf(Arrange how) { return 100 + (int)how; }
}

void showSoundMenu(juce::Component& target, Sounds& sounds)
{
    enum { duplicate = 1, all, remove, file };
    const auto targets = sounds.selected(); // a note played meanwhile can select another sound
    const int count = (int)targets.count();
    if (count == 0) return;

    juce::PopupMenu menu;
    menu.setLookAndFeel(&target.getLookAndFeel());
    if (count > 1)
    {
        menu.addSectionHeader("Arrange " + juce::String(count) + " sounds");
        menu.addItem(idOf(Arrange::oneKeyEach), "One key each");
        menu.addItem(idOf(Arrange::spread), "Spread evenly over their range");
        const bool fits = count <= 127; // one velocity each
        menu.addItem(idOf(Arrange::layersByName), "Velocity layers, by file name", fits);
        menu.addItem(idOf(Arrange::layersByLoudness), "Velocity layers, by loudness (RMS)", fits);
        menu.addItem(idOf(Arrange::layersByPeak), "Velocity layers, by peak", fits);
        menu.addItem(idOf(Arrange::reverseLayers), "Reverse layer order");
        menu.addSeparator();
    }
    menu.addItem(idOf(Arrange::fullVelocity), "Full velocity range");
    menu.addItem(idOf(Arrange::wholeKeyboard), "Stretch over the whole keyboard");
    menu.addSeparator();
    menu.addItem(item(duplicate, "Duplicate", "Alt-drag", sounds.canDuplicate(targets)));
    const int one = sounds.focused();
    if (sounds.onFileAction)
    {
        const bool missing = sounds.isMissing(one);
        const auto fileItem = [&](Sounds::FileAction action, const juce::String& text, bool enabled) { menu.addItem(file + (int)action, text, enabled && count == 1); };
        fileItem(Sounds::FileAction::replace, juce::String(missing ? "Locate file" : "Replace file") + juce::String::charToString(0x2026), true);
        fileItem(Sounds::FileAction::showPath, "Show file path", true);
        fileItem(Sounds::FileAction::openFolder, "Open its folder", !missing);
    }
    menu.addSeparator();
    menu.addItem(item(all, "Select all", "Ctrl+A"));
    menu.addItem(item(remove, count > 1 ? "Delete " + juce::String(count) + " sounds" : juce::String("Delete"), "Del"));

    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&target).withMousePosition(),
        [safe = juce::Component::SafePointer<juce::Component>(&target), &sounds, targets, one](int result)
    {
        if (safe == nullptr || result == 0) return;
        if (result == duplicate) sounds.duplicate(targets);
        else if (result == all) sounds.select(sounds.found());
        else if (result == remove) sounds.remove(targets);
        else if (result >= file && result < 100) sounds.onFileAction((Sounds::FileAction)(result - file), one);
        else sounds.arrange((Arrange)(result - idOf((Arrange)0)), targets);
    });
}
}
