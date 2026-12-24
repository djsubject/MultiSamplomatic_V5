#include "SoundList.h"
#include "Names.h"
#include "SoundMenu.h"
#include <algorithm>
#include <cmath>

namespace ui
{
namespace
{
    constexpr int searchHeight = 36, scrollBarWidth = 8;
    constexpr float nameSize = 13.0f, keySize = 12.0f;
    constexpr juce::uint32 scrollPause = 500; // ms, so that fast playing does not make the list jump
    const juce::Colour onRed { 0xff2a0b08 }, onAmber { 0xff2b1e02 };

    // REAPER keeps the space bar for itself, and file names use all of these for the same purpose.
    juce::String forSearch(const juce::String& text) { return text.toLowerCase().removeCharacters(" -_."); }
}

SoundList::SoundList(Processor& p, Sounds& s) : processor(p), sounds(s)
{
    setName("Sound list");
    search.setName("Find a sound");
    search.setTitle("Find a sound");
    search.setFont(font(nameSize));
    search.setIndents(4, 0);
    search.setJustification(juce::Justification::centredLeft);
    for (const int id : { juce::TextEditor::backgroundColourId, juce::TextEditor::outlineColourId, juce::TextEditor::focusedOutlineColourId })
        search.setColour(id, juce::Colours::transparentBlack);
    search.onTextChange = [this] { searchChanged(); };
    search.onReturnKey = [this] { if (auto* parent = getParentComponent()) parent->grabKeyboardFocus(); };
    search.onEscapeKey = [this] { clearSearch.onClick(); };
    clearSearch.setTooltip("Show all sounds again (Esc)");
    clearSearch.onClick = [this]
    {
        search.setText({}, juce::dontSendNotification);
        searchChanged();
        if (auto* parent = getParentComponent()) parent->grabKeyboardFocus();
    };
    viewport.setViewedComponent(&rows, false);
    viewport.setScrollBarsShown(true, false);
    viewport.setScrollBarThickness(scrollBarWidth);
    viewport.setSingleStepSizes(Rows::rowHeight, Rows::rowHeight);
    viewport.setWantsKeyboardFocus(false); // the arrows select, see MainView
    rows.setMouseClickGrabsKeyboardFocus(false); // it would go to the search
    addAndMakeVisible(search);
    addChildComponent(clearSearch);
    addAndMakeVisible(viewport);
}

void SoundList::startSearch()
{
    search.grabKeyboardFocus();
    search.selectAll();
}

void SoundList::showValue(std::optional<Value> value, bool selectedOnly)
{
    if (value == valueShown && selectedOnly == onlySelected) return;
    const bool started = value && !valueShown;
    valueShown = value;
    if (std::exchange(onlySelected, selectedOnly) != selectedOnly) resized();
    rows.repaint();
    update();
    if (!started || selectedOnly) return;
    // At least one of the changing rows should be in view.
    const auto view = viewport.getViewArea();
    int first = -1;
    for (int row = 0; row < (int)shown.size(); ++row)
    {
        if (!sounds.isSelected(shown[(size_t)row])) continue;
        if (view.contains(rows.rowArea(row))) return;
        if (first < 0) first = shown[(size_t)row];
    }
    if (first >= 0) reveal(first);
}

void SoundList::searchChanged()
{
    clearSearch.setVisible(!search.isEmpty());
    viewport.setViewPosition(0, 0);
    update();
}

void SoundList::visibilityChanged()
{
    if (isVisible()) update(); else sounds.leaveOut({});
}

// Notes, undo, the map and the classic window change things without telling this view.
void SoundList::update()
{
    const auto wanted = onlySelected ? juce::String() : forSearch(search.getText());
    std::array<Look, (size_t)Processor::numSlots> now;
    std::vector<int> nowShown;
    SlotSet leftOut;
    int count = 0;
    bool soloed = false;
    for (int i = 0; i < Processor::numSlots; ++i)
    {
        const auto& s = processor.getSlot(i);
        const auto sample = std::atomic_load(&s.sample);
        if (!sample) continue;
        auto& name = names[(size_t)i];
        if (name.sample.lock() != sample)
        {
            name.sample = sample;
            name.text = juce::File(sample->path).getFileNameWithoutExtension();
            name.searched = forSearch(name.text);
        }
        now[(size_t)i] = { sample.get(), s.lowKey.load(), s.highKey.load(), sounds.isSelected(i), sample->audio.getNumSamples() == 0,
                           s.muted.load(), s.soloed.load(), s.muted.load(), processor.activeSlotVoices[(size_t)i].load(),
                           valueShown && sounds.isSelected(i) ? sounds.get(i, *valueShown) : 0.0,
                           valueShown && isPosition(*valueShown) ? sounds.seconds(i) : 1.0 };
        soloed = soloed || s.soloed.load();
        ++count;
        if (onlySelected) { if (sounds.isSelected(i)) nowShown.push_back(i); }
        else if (name.searched.contains(wanted)) nowShown.push_back(i); else leftOut.set((size_t)i);
    }
    if (soloed) for (auto& l : now) l.quiet = l.quiet || !l.soloed;
    sounds.leaveOut(leftOut);

    if (std::exchange(total, count) != count)
    {
        search.setTextToShowWhenEmpty("Find in " + juce::String(count) + (count == 1 ? " sound" : " sounds"), colours::textDim);
        search.repaint();
    }
    const auto before = std::exchange(looks, now);
    if (nowShown != shown)
    {
        shown = std::move(nowShown);
        rows.setSize(rows.getWidth(), (int)shown.size() * Rows::rowHeight);
        rows.repaint();
        repaint();
    }
    else
        for (size_t row = 0; row < shown.size(); ++row)
            if (const auto slot = (size_t)shown[row]; !(looks[slot] == before[slot])) rows.repaint(rows.rowArea((int)row));

    if (std::exchange(focus, sounds.focused()) != sounds.focused()) scrollToFocus = focus >= 0;
    if (const auto time = juce::Time::getMillisecondCounter(); scrollToFocus && time - lastScroll >= scrollPause)
    {
        scrollToFocus = false;
        reveal(focus);
    }
}

void SoundList::reveal(int slot)
{
    const auto it = std::find(shown.begin(), shown.end(), slot);
    if (it == shown.end()) return;
    // As little as possible, but with the neighbours in view.
    const auto area = rows.rowArea((int)(it - shown.begin())).expanded(0, Rows::rowHeight);
    const int top = viewport.getViewPositionY(), height = viewport.getViewHeight();
    const int wanted = area.getY() < top ? area.getY() : area.getBottom() > top + height ? area.getBottom() - height : top;
    viewport.setViewPosition(0, wanted);
    if (viewport.getViewPositionY() != top) lastScroll = juce::Time::getMillisecondCounter();
}

void SoundList::resized()
{
    auto area = getLocalBounds().withTrimmedLeft(8).withTrimmedBottom(4);
    search.setVisible(!onlySelected);
    clearSearch.setVisible(!onlySelected && !search.isEmpty());
    if (onlySelected) { viewport.setBounds(area.withTrimmedTop(4)); rows.setSize(area.getWidth() - scrollBarWidth, rows.getHeight()); return; }
    auto top = area.removeFromTop(searchHeight).withSizeKeepingCentre(area.getWidth(), 28);
    clearSearch.setBounds(top.removeFromRight(32).reduced(2, 0));
    top.removeFromLeft(20);
    search.setBounds(top);
    viewport.setBounds(area);
    rows.setSize(area.getWidth() - scrollBarWidth, (int)shown.size() * Rows::rowHeight);
}

void SoundList::paint(juce::Graphics& g)
{
    g.fillAll(colours::base);
    if (onlySelected) { g.setColour(juce::Colours::black); g.fillRect(getLocalBounds().removeFromRight(1)); return; }
    juce::Path glass;
    glass.addEllipse(3.0f, 3.0f, 8.0f, 8.0f);
    glass.startNewSubPath(10.0f, 10.0f); glass.lineTo(13.0f, 13.0f);
    g.setColour(colours::textDim);
    g.strokePath(glass, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded),
                 juce::AffineTransform::translation(10.0f, (float)searchHeight / 2.0f - 8.0f));
    if (shown.empty() && total > 0)
    {
        g.setFont(font(nameSize));
        g.drawText("No sound has this name", getLocalBounds().withTrimmedTop(searchHeight).removeFromTop(48), juce::Justification::centred, true);
    }
}

void SoundList::paintValue(juce::Graphics& g, juce::Rectangle<int> row, const Look& l) const
{
    const auto v = *valueShown;
    const auto text = textOf(v, l.value, l.seconds);
    // Choices such as an output are not more or less, so they get no bar.
    if (v != Value::output && v != Value::choke && v != Value::robin)
    {
        const bool twoSided = v == Value::pan || v == Value::pitch || v == Value::velocity;
        const float at = (float)rangeOf(v).toTravel(l.value), from = twoSided ? juce::jmin(at, 0.5f) : 0.0f, to = twoSided ? juce::jmax(at, 0.5f) : at;
        const auto area = row.toFloat().reduced(0.0f, 2.0f);
        g.setColour(colours::accent.withAlpha(0.3f));
        g.fillRoundedRectangle(area.withX(area.getX() + from * area.getWidth()).withWidth(juce::jmax(2.0f, (to - from) * area.getWidth())), 3.0f);
        if (twoSided) { g.setColour(juce::Colours::white.withAlpha(0.25f)); g.fillRect(area.withX(area.getCentreX()).withWidth(1.0f)); }
    }
    g.setColour(colours::text);
    g.setFont(font(keySize));
    g.drawText(text, row.withTrimmedRight(6), juce::Justification::centredRight, false);
}

//==============================================================================
SoundList::Rows::Rows(SoundList& l) : list(l)
{
    setName("Sounds");
    setTitle("Sounds");
}

juce::Rectangle<int> SoundList::Rows::buttonArea(int row, Part part) const
{
    return rowArea(row).withTrimmedRight(4).removeFromRight(46).withSizeKeepingCentre(46, 20).withWidth(22).translated(part == Part::solo ? 24 : 0, 0);
}

SoundList::Rows::Part SoundList::Rows::partAt(juce::Point<int> p) const
{
    const int row = p.y / rowHeight;
    if (!getLocalBounds().contains(p) || row >= (int)list.shown.size()) return Part::none;
    return buttonArea(row, Part::mute).contains(p) ? Part::mute : buttonArea(row, Part::solo).contains(p) ? Part::solo : Part::name;
}

void SoundList::Rows::hover(juce::Point<int> p)
{
    const auto part = partAt(p);
    const int row = part == Part::none ? -1 : p.y / rowHeight;
    if (row == hovered && part == hoveredPart) return;
    for (const int changed : { hovered, row }) if (changed >= 0) repaint(rowArea(changed));
    hovered = row;
    hoveredPart = part;
}

juce::String SoundList::Rows::getTooltip()
{
    if (hovered < 0 || hovered >= (int)list.shown.size()) return {};
    if (hoveredPart == Part::mute) return "Mute. Shift-click clears all mutes";
    if (hoveredPart == Part::solo) return "Solo. Shift-click clears all solos";
    const int slot = list.shown[(size_t)hovered];
    return "Slot " + juce::String(slot + 1) + ": " + list.names[(size_t)slot].text + (list.looks[(size_t)slot].missing ? ", file missing" : "");
}

void SoundList::Rows::mouseDown(const juce::MouseEvent& e)
{
    giveKeysToWindow(this);
    hover(e.getPosition());
    if (hovered < 0) return;
    const int slot = list.shown[(size_t)hovered];
    if (e.mods.isPopupMenu())
    {
        if (!list.sounds.isSelected(slot)) list.sounds.click(slot, false, false, list.sounds.found());
        list.update();
        showSoundMenu(*this, list.sounds);
        return;
    }
    if (!e.mods.isLeftButtonDown()) return;
    const bool shift = e.mods.isShiftDown();
    if (hoveredPart == Part::mute) { if (shift) list.sounds.clearMutes(); else list.sounds.toggleMute(slot); }
    else if (hoveredPart == Part::solo) { if (shift) list.sounds.clearSolos(); else list.sounds.toggleSolo(slot); }
    else list.sounds.click(slot, e.mods.isCtrlDown(), shift, list.sounds.found());
    list.update();
}

void SoundList::Rows::paint(juce::Graphics& g)
{
    const auto clip = g.getClipBounds();
    const int last = juce::jmin((int)list.shown.size() - 1, (clip.getBottom() - 1) / rowHeight);
    for (int row = juce::jmax(0, clip.getY() / rowHeight); row <= last; ++row)
    {
        const auto slot = (size_t)list.shown[(size_t)row];
        const auto& l = list.looks[slot];
        auto area = rowArea(row);
        const bool over = row == hovered;
        if (l.selected || over)
        {
            g.setColour(l.selected ? colours::accent.withAlpha(over ? 0.2f : 0.14f) : juce::Colours::white.withAlpha(0.04f));
            g.fillRoundedRectangle(area.toFloat(), 5.0f);
        }
        g.setColour(l.sounding ? colours::accent : colours::strong);
        g.fillEllipse(juce::Rectangle<float>(6.0f, 6.0f).withCentre({ 11.0f, (float)area.getCentreY() }));

        const bool showsValue = list.valueShown && l.selected;
        if (showsValue) list.paintValue(g, area, l);
        area = area.withTrimmedLeft(24).withTrimmedRight(6);
        if (showsValue) area.removeFromRight((int)std::ceil(textWidth(textOf(*list.valueShown, l.value, l.seconds), keySize)) + 2);
        else if (over || l.muted || l.soloed)
        {
            for (const auto part : { Part::mute, Part::solo })
            {
                const bool mute = part == Part::mute, on = mute ? l.muted : l.soloed;
                if (!on && !over) continue;
                const auto button = buttonArea(row, part);
                if (on || hoveredPart == part) { g.setColour(!on ? colours::strong : mute ? colours::red : colours::amber); g.fillRoundedRectangle(button.toFloat(), 4.0f); }
                g.setColour(!on ? colours::textSoft : mute ? onRed : onAmber);
                g.setFont(font(11.0f, true));
                g.drawText(mute ? "M" : "S", button, juce::Justification::centred, false);
            }
            area.removeFromRight(46);
        }
        else
        {
            const auto keys = l.low == l.high ? noteName(l.low) : noteName(l.low) + juce::String::charToString(0x2013) + noteName(l.high);
            g.setColour(l.selected ? colours::textSoft : colours::textDim);
            g.setFont(font(keySize));
            g.drawText(keys, area.removeFromRight((int)std::ceil(textWidth(keys, keySize)) + 2), juce::Justification::centredRight, false);
        }
        area.removeFromRight(6);
        g.setColour((l.missing ? colours::red : l.selected ? colours::text : colours::textSoft).withMultipliedAlpha(l.quiet || (list.valueShown && !l.selected) ? 0.45f : 1.0f));
        g.setFont(font(nameSize));
        g.drawText(shortened(list.names[slot].text, (float)area.getWidth(), nameSize), area, juce::Justification::centredLeft, false);
    }
}
}
