#include "Mixer.h"
#include "SoundMenu.h"
#include <cmath>

namespace ui
{
namespace
{
    constexpr float textSize = 12.5f, headerSize = 12.0f;
    constexpr int roomyWidth = 965, tightWidth = 778, cellHeight = 20, padding = 6;
    const char* const modeNames[] { "While held", "One-shot", "Loop", "Loop, then tail" };

    struct Width { int least; float share; }; // of the room that is left; a column without a width is hidden
    constexpr Width roomy[] { { 14, 0 }, { 24, 0 }, { 110, 1.5f }, { 92, 0 }, { 50, 0 }, { 90, 1.3f }, { 70, .8f }, { 65, .7f }, { 70, .8f }, { 52, 0 }, { 48, 0 }, { 48, 0 }, { 96, 0 } };
    constexpr Width tight[] { { 14, 0 }, { 24, 0 }, { 90, 1.4f }, { 72, 0 }, { 46, 0 }, { 70, 1.0f }, { 56, 0 }, { 65, 0 }, { 58, 0 }, { 46, 0 }, { 42, 0 }, { 42, 0 }, { 76, 0 } };
    constexpr Width smallest[] { { 14, 0 }, { 0, 0 }, { 90, 1.4f }, { 0, 0 }, { 46, 0 }, { 70, 1.0f }, { 56, 0 }, { 65, 0 }, { 58, 0 }, { 46, 0 }, { 42, 0 }, { 42, 0 }, { 76, 0 } };
    static_assert(std::size(roomy) == MixerColumns::count && std::size(tight) == MixerColumns::count && std::size(smallest) == MixerColumns::count);

    Value valueOf(MixerColumns::Column c)
    {
        constexpr Value values[] { Value::level, Value::pan, Value::pitch, Value::velocity, Value::output, Value::choke, Value::robin };
        return values[c - MixerColumns::level];
    }
    bool isBar(MixerColumns::Column c) { return c >= MixerColumns::level && c <= MixerColumns::velocity; }
}

MixerColumns::MixerColumns(juce::Component& r, Sounds& s) : rows(r), sounds(s) { layOut(roomyWidth); }

void MixerColumns::layOut(int width)
{
    const auto& widths = width >= roomyWidth ? roomy : width >= tightWidth ? tight : smallest;
    const int gap = width >= roomyWidth ? 10 : 5;
    float x = 4.0f, left = (float)width - x, shares = 0.0f;
    for (const auto& w : widths) if (w.least > 0) { left -= (float)(w.least + gap); shares += w.share; } // also a gap at the right edge
    const float each = juce::jmax(0.0f, left) / shares;
    for (size_t i = 0; i < places.size(); ++i)
    {
        const float w = (float)widths[i].least + widths[i].share * each;
        places[i] = { juce::roundToInt(x), juce::roundToInt(x + w) };
        if (w > 0.0f) x += w + (float)gap;
    }
}

juce::Rectangle<int> MixerColumns::area(juce::Rectangle<int> row, Column c) const
{
    const auto place = places[(size_t)c];
    return row.withX(row.getX() + place.getStart()).withWidth(place.getLength());
}

MixerColumns::Column MixerColumns::at(int x) const
{
    for (size_t i = 0; i < places.size(); ++i) if (places[i].contains(x)) return (Column)i;
    return name;
}

MixerColumns::Look MixerColumns::look(int s) const
{
    Look l;
    for (int i = 0; i < 4; ++i) l.bars[(size_t)i] = sounds.get(s, valueOf((Column)(level + i)));
    for (int i = 0; i < 3; ++i) l.groups[(size_t)i] = (int)sounds.get(s, valueOf((Column)(output + i)));
    l.mode = sounds.playMode(s);
    return l;
}

//==============================================================================
void MixerColumns::paintHeader(juce::Graphics& g, juce::Rectangle<int> row) const
{
    const char* const names[] { "", "Slot", "Sound", "Keys", "", "Level", "Pan", "Pitch", "Velocity", "Output", "Choke", "Robin", "Plays" };
    g.setColour(colours::textDim);
    g.setFont(font(headerSize));
    for (int i = 0; i < count; ++i)
    {
        auto place = area(row, (Column)i);
        if (place.isEmpty()) continue;
        if (isValue((Column)i)) place.removeFromLeft(padding);
        g.drawText(names[i], place.withTrimmedRight(-5), // into the gap, if needed
                   juce::Justification::centredLeft, false);
    }
}

void MixerColumns::paint(juce::Graphics& g, juce::Rectangle<int> row, const Look& l, Column hovered) const
{
    g.setFont(font(textSize));
    for (int i = level; i < count; ++i)
    {
        const auto c = (Column)i;
        const auto cell = area(row, c).withSizeKeepingCentre(places[(size_t)i].getLength(), cellHeight);
        const auto box = cell.toFloat();
        const bool over = c == hovered;
        bool initial = false;
        juce::String text;
        if (over || isBar(c)) { g.setColour(over ? colours::strong : colours::well); g.fillRoundedRectangle(box, 4.0f); }
        if (isBar(c))
        {
            const auto v = valueOf(c);
            const double x = l.bars[(size_t)(i - level)];
            initial = std::abs(x - rangeOf(v).initial) < 1.0e-6;
            const auto bar = barOf(v, x);
            g.setColour(initial ? juce::Colours::white.withAlpha(0.11f) : colours::accent.withAlpha(0.4f));
            g.fillRoundedRectangle(box.withX(box.getX() + bar.getStart() * box.getWidth()).withWidth(bar.getLength() * box.getWidth()), 3.0f);
            text = textOf(v, x);
        }
        else if (c == mode) { initial = l.mode == PlayMode::held; text = l.mode == PlayMode::loopThenTail ? "Loop + tail" : modeNames[(int)l.mode]; }
        else
        {
            const auto v = valueOf(c);
            const int x = l.groups[(size_t)(i - output)];
            initial = x == (int)rangeOf(v).initial;
            text = textOf(v, x);
        }
        g.setColour(initial ? colours::textDim : colours::text);
        g.drawText(text, cell.withTrimmedLeft(padding), juce::Justification::centredLeft, false);
    }
}

juce::String MixerColumns::tooltip(Column c)
{
    if (c == mode) return "What a key does while it is held and after: click to choose";
    if (isBar(c)) return nameOf(valueOf(c)) + ": drag sideways, or double-click to type. Shift is finer, Ctrl-click resets";
    return nameOf(valueOf(c)) + ": click to choose";
}

juce::MouseCursor MixerColumns::cursor(Column c)
{
    return isBar(c) ? juce::MouseCursor::LeftRightResizeCursor : isValue(c) ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor;
}

//==============================================================================
void MixerColumns::press(const juce::MouseEvent& e, Column c, juce::Rectangle<int> cell)
{
    if (typing.isOpen() || sounds.focused() < 0) return;
    if (c == mode) { showModes(cell); return; }
    value = valueOf(c);
    if (!isBar(c)) { showGroupMenu(rows, cell, sounds, value, [this] { changed(); }); return; }
    if (e.mods.isCtrlDown()) { sounds.reset(value, sounds.selected()); changed(); return; }
    held = true; begun = false;
    pressedAt = last = e.position.x;
    fullRange = juce::jmax(200.0f, (float)cell.getWidth()); // short bars would be too coarse
}

void MixerColumns::move(double travel, bool fine)
{
    if (!std::exchange(begun, true)) sounds.beginDrag(value, sounds.selected(), sounds.focused());
    sounds.drag(travel, fine);
    changed();
}

void MixerColumns::drag(const juce::MouseEvent& e)
{
    if (!held || (!begun && std::abs(e.position.x - pressedAt) < 2.0f)) return;
    const float pixels = e.position.x - std::exchange(last, e.position.x);
    const bool fine = e.mods.isShiftDown();
    if (pixels != 0.0f) move(pixels / fullRange * (fine ? 0.1 : 1.0), fine);
}

void MixerColumns::release()
{
    if (std::exchange(held, false) && begun) sounds.endDrag();
}

bool MixerColumns::turnWheel(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (!held) return false;
    if (wheel.deltaY != 0.0f) move((wheel.deltaY > 0.0f ? 1.0 : -1.0) * wheelStep(value, e.mods.isShiftDown()), e.mods.isShiftDown());
    return true;
}

bool MixerColumns::cancel()
{
    if (!std::exchange(held, false)) return false;
    if (begun) sounds.cancelDrag();
    changed();
    return true;
}

void MixerColumns::type(Column c, juce::Rectangle<int> cell)
{
    if (!isBar(c) || typing.isOpen() || sounds.focused() < 0) return;
    release();
    const auto v = valueOf(c);
    const auto targets = sounds.selected(); // whatever is selected when the text is finished
    typing.open(rows, cell.withSizeKeepingCentre(cell.getWidth(), cellHeight), textOf(v, sounds.get(sounds.focused(), v)), targets.count() > 1,
                [this, v, targets](const juce::String& text)
    {
        if (const auto x = fromText(v, text)) { sounds.setAll(v, *x, targets); changed(); }
    });
}

void MixerColumns::showModes(juce::Rectangle<int> cell)
{
    const auto targets = sounds.selected();
    const auto now = sounds.playMode(sounds.focused());
    bool same = true;
    for (int i = 0; i < Processor::numSlots; ++i) same = same && (!targets[(size_t)i] || sounds.playMode(i) == now);
    juce::PopupMenu menu;
    menu.setLookAndFeel(&rows.getLookAndFeel());
    for (int i = 0; i < 4; ++i) menu.addItem(1 + i, modeNames[i], true, same && (int)now == i);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&rows).withTargetScreenArea(rows.localAreaToGlobal(cell)),
        [this, safe = juce::Component::SafePointer<juce::Component>(&rows), targets](int result)
    {
        if (safe == nullptr || result == 0) return;
        sounds.setPlayMode((PlayMode)(result - 1), targets);
        changed();
    });
}
}
