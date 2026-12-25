#include "KeyMap.h"
#include "Names.h"
#include "SoundMenu.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <utility>

namespace ui
{
namespace
{
    constexpr float overviewHeight = 14.0f, narrowestView = 4.0f;
    constexpr float labelSize = 12.0f, smallText = 11.0f, wideZone = 58.0f;
    const juce::Colour zoneFill { 0x387f9cc4 }, zoneLine { 0x888aa6cd }, zoneText { 0xffd5dce6 }, missingText { 0xffffb4ad };
    const juce::Colour whiteKey { 0xffdfe3e7 }, blackKey { 0xff20252b }, whiteInZone { 0xffbfe9e2 }, blackInZone { 0xff2c6e64 }, rootDot { 0xff0d8f7c };

    bool isBlack(int note) { const int n = note % 12; return n == 1 || n == 3 || n == 6 || n == 8 || n == 10; }
    int whiteIndex(int note) { constexpr int index[] { 0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6 }; return index[note % 12]; }
}

KeyMap::KeyMap(Processor& p, Sounds& s) : processor(p), sounds(s)
{
    setName("Key map");
    setTitle("Key map");
    setOpaque(true);
    zoomOut.setTooltip("Zoom out. The wheel does the same");
    all.setTooltip("Show all zones. Double-click on the overview does the same");
    zoomIn.setTooltip("Zoom in. The wheel does the same");
    zoomOut.onClick = [this] { zoom(1.4f); };
    all.onClick = [this] { showAll(); };
    zoomIn.onClick = [this] { zoom(1.0f / 1.4f); };
    for (auto* b : { &zoomOut, &all, &zoomIn }) addAndMakeVisible(b);
    add.setTooltip("Choose sample files, or drop them on the map");
    add.showArrow();
    add.onClick = [this] { if (onAdd) onAdd(add); };
    addChildComponent(add);
}

//==============================================================================
KeyMap::View KeyMap::view() const
{
    const float span = juce::jlimit(narrowestView, 128.0f, processor.mappingSpan.load());
    return { juce::jlimit(0.0f, 128.0f - span, processor.mappingStart.load()), span };
}

KeyMap::View KeyMap::fitted() const
{
    int low = 128, high = -1;
    for (const auto& l : looks) if (l.sample) { low = juce::jmin(low, l.low); high = juce::jmax(high, l.high); }
    if (high < low) return { 0.0f, 128.0f };
    const float span = juce::jlimit(24.0f, 128.0f, (float)(high - low + 3));
    return { juce::jlimit(0.0f, 128.0f - span, ((float)(low + high + 1) - span) * 0.5f), span };
}

void KeyMap::setView(View v, bool tellHost)
{
    v.span = juce::jlimit(narrowestView, 128.0f, v.span);
    v.start = juce::jlimit(0.0f, 128.0f - v.span, v.start);
    if (v == view()) return;
    processor.mappingSpan.store(v.span);
    processor.mappingStart.store(v.start);
    if (tellHost) processor.notifyStateChanged();
    update();
}

void KeyMap::showAll() { setView(fitted()); }

void KeyMap::followFocus()
{
    const int slot = sounds.focused();
    if (stage || slot == followed || followed == -2 || slot < 0 || gesture != Gesture::none || drop || !processor.mappingFollow.load()) return;
    const auto& s = processor.getSlot(slot);
    const auto v = view();
    const float low = (float)s.lowKey.load(), high = (float)s.highKey.load() + 1.0f, end = v.start + v.span;
    if (high - low <= v.span)
    {
        // The shortest way, with one more key at the side if there is room for it.
        const float room = juce::jmin(1.0f, (v.span - (high - low)) / 2.0f);
        if (low < v.start) setView({ low - room, v.span }, false);
        else if (high > end) setView({ high + room - v.span, v.span }, false);
    }
    else if (high <= v.start || low >= end) setView({ (float)s.midiNote.load() + 0.5f - v.span / 2.0f, v.span }, false);
}

void KeyMap::showSounds(const std::vector<int>& slots)
{
    update();
    bool outside = (int)sounds.all().count() == (int)slots.size();
    for (const int i : slots)
        outside = outside || (float)looks[(size_t)i].low < painted.start || (float)looks[(size_t)i].high + 1.0f > painted.start + painted.span;
    if (outside) showAll();
}

void KeyMap::zoom(float factor, float anchor)
{
    const auto v = view();
    const float span = juce::jlimit(narrowestView, 128.0f, v.span * factor);
    setView({ v.start + anchor * (v.span - span), span });
}

//==============================================================================
void KeyMap::refreshPicture(int slot, const std::shared_ptr<const Processor::SampleData>& sample)
{
    auto& picture = pictures[(size_t)slot];
    if (picture.sample.lock() == sample) return;
    picture.sample = sample;
    picture.name = juce::File(sample->path).getFileNameWithoutExtension();
    picture.peaks.fill(0.0f);
    const auto& audio = sample->audio;
    const int bars = (int)picture.peaks.size(), length = audio.getNumSamples();
    if (length == 0 || audio.getNumChannels() == 0) return;
    // A picture a few pixels high needs no more than a couple of hundred values for each bar.
    const float* data = audio.getReadPointer(0);
    for (int i = 0; i < bars; ++i)
    {
        const int from = (int)((juce::int64)length * i / bars), to = (int)((juce::int64)length * (i + 1) / bars);
        const int step = juce::jmax(1, (to - from) / 256);
        for (int j = from; j < to; j += step) picture.peaks[(size_t)i] = juce::jmax(picture.peaks[(size_t)i], std::abs(data[j]));
    }
}

// Notes, automation, undo and the classic window change things without telling this view.
void KeyMap::setStage(bool on)
{
    if (std::exchange(stage, on) == on) return;
    stopGestures();
    textSize = on ? 15.0f : 12.0f;
    showLabel({}, {});
    if (!isVisible()) return;
    showChanges();
    layOut();
    repaint();
}

void KeyMap::update()
{
    scrollWhileEditing();
    showChanges();
}

void KeyMap::showChanges()
{
    std::array<Look, (size_t)Processor::numSlots> now;
    SlotSet nowSounding;
    KeySet nowHeld;
    bool soloed = false;
    const int nowFocus = stage ? -1 : sounds.focused();
    if (!stage) followed = nowFocus;
    for (int i = 0; i < Processor::numSlots; ++i)
    {
        const auto& s = processor.getSlot(i);
        const auto sample = std::atomic_load(&s.sample);
        if (!sample) continue;
        refreshPicture(i, sample);
        now[(size_t)i] = { sample.get(), s.lowKey.load(), s.highKey.load(), s.midiNote.load(), s.lowVelocity.load(), s.highVelocity.load(),
                           !stage && sounds.isSelected(i), sample->audio.getNumSamples() == 0, s.muted.load() || !(stage || sounds.isFound(i)) };
        nowSounding[(size_t)i] = processor.activeSlotVoices[(size_t)i].load();
        soloed = soloed || s.soloed.load();
    }
    if (soloed)
        for (int i = 0; i < Processor::numSlots; ++i)
            if (now[(size_t)i].sample && !processor.getSlot(i).soloed.load()) now[(size_t)i].quiet = true;
    for (int n = 0; n < 128; ++n)
        nowHeld[(size_t)n] = processor.heldMidiKeys[(size_t)n].load() != 0 || processor.heldKeyboardNote.load() == n;

    const auto v = view();
    const bool changed = now != looks || !(v == painted) || focus != nowFocus;
    const auto keys = nowHeld ^ heldKeys;
    const auto slots = nowSounding ^ sounding;
    heldKeys = nowHeld;
    sounding = nowSounding;
    if (changed)
    {
        const auto before = std::exchange(looks, now);
        const int focusBefore = std::exchange(focus, nowFocus);
        const bool sameView = v == std::exchange(painted, v);
        layOut();
        // While playing with MIDI follow, only the selection changes, many times a second.
        juce::RectangleList<int> dirty;
        bool selectionOnly = sameView;
        for (int i = 0; i < Processor::numSlots; ++i)
        {
            auto was = before[(size_t)i];
            const auto& is = looks[(size_t)i];
            if (was == is && i != focus && i != focusBefore) continue;
            was.selected = is.selected;
            selectionOnly = selectionOnly && was == is;
            if (is.sample) dirty.add(boxOf(is).getSmallestIntegerContainer());
        }
        if (selectionOnly)
        {
            dirty.add(keyboard.getSmallestIntegerContainer());
            dirty.add(overview.getSmallestIntegerContainer());
            for (const auto& area : dirty) repaint(area);
        }
        else repaint();
    }
    else
    {
        for (int n = 0; n < 128; ++n) if (keys[(size_t)n]) repaint(keyArea(n).getSmallestIntegerContainer());
        if (slots.any()) for (const auto& z : zones) if ((z.stacked & slots).any()) repaint(z.box.getSmallestIntegerContainer());
    }

    const bool empty = std::none_of(looks.begin(), looks.end(), [](const Look& l) { return l.sample != nullptr; });
    add.setVisible(!drop && !stage && empty);
    const bool buttons = !drop && !empty && (isMouseOver(true) || !(v == fitted()));
    for (auto* b : { &zoomOut, &all, &zoomIn }) b->setVisible(buttons);
}

void KeyMap::resized()
{
    auto row = getLocalBounds().reduced(8).removeFromTop(28);
    for (auto* b : { &zoomIn, &all, &zoomOut }) b->setBounds(row.removeFromRight(b->idealWidth()));
    layOut();
    add.setBounds(juce::Rectangle<int>(add.idealWidth(), 30).withCentre(plot.getCentre().toInt().translated(0, 40)));
    repaint();
}

void KeyMap::layOut()
{
    bool layers = false;
    for (const auto& l : looks) layers = layers || (l.sample && (l.bottom > 1 || l.top < 127));
    auto area = getLocalBounds().toFloat().withTrimmedLeft(layers ? 30.0f : 8.0f).withTrimmedRight(8.0f);
    overview = area.removeFromBottom(overviewHeight).withTrimmedTop(3.0f).withTrimmedBottom(2.0f);
    keyboard = area.removeFromBottom(juce::jlimit(40.0f, 72.0f, (float)getHeight() * 0.17f)).withTrimmedTop(-3.0f).withTrimmedBottom(4.0f);
    plot = area.withTrimmedTop(10.0f).withTrimmedBottom(6.0f);

    zones.clear();
    if (plot.getWidth() < 1.0f || plot.getHeight() < 1.0f) return;
    for (const bool selected : { false, true })
        for (int i = 0; i < Processor::numSlots; ++i)
        {
            const auto& l = looks[(size_t)i];
            if (!l.sample) continue;
            // Of sounds with exactly the same zone, show the focused one, or a selected one, or the first.
            Zone z;
            for (int j = 0; j < Processor::numSlots; ++j)
            {
                const auto& other = looks[(size_t)j];
                if (!other.sample || !other.samePlace(l)) continue;
                z.stacked.set((size_t)j);
                if (z.slot < 0 || j == focus || (z.slot != focus && other.selected && !looks[(size_t)z.slot].selected)) z.slot = j;
            }
            if (z.slot != i || l.selected != selected) continue;
            z.box = boxOf(l);
            if (z.box.getRight() < plot.getX() || z.box.getX() > plot.getRight()) continue;
            placeText(z);
            zones.push_back(std::move(z));
        }
}

juce::Rectangle<float> KeyMap::boxOf(const Look& l) const
{
    const float unit = plot.getHeight() / 127.0f;
    return { xOf((float)l.low), plot.getY() + (float)(127 - l.top) * unit, (float)(l.high - l.low + 1) * keyWidth(), (float)(l.top - l.bottom + 1) * unit };
}

void KeyMap::placeText(Zone& z) const
{
    const bool bold = looks[(size_t)z.slot].selected;
    const auto width = [this, bold](const juce::String& text) { return textWidth(text, textSize, bold); };
    auto name = pictures[(size_t)z.slot].name;
    if (z.stacked.count() > 1) name << "  " << juce::String::charToString(0x00d7) << (int)z.stacked.count();
    const float w = z.box.getWidth() - 2.0f, h = z.box.getHeight() - 2.0f;
    if (w >= wideZone)
    {
        if (h > 44.0f && width(name) > w - 14.0f)
            for (int i = 1; i < name.length(); ++i)
                if (juce::String("-_ ").containsChar(name[i - 1]) && width(name.substring(0, i)) <= w - 12.0f && width(name.substring(i)) <= w - 12.0f)
                {
                    z.line1 = name.substring(0, i); z.line2 = name.substring(i);
                    return;
                }
        if (h >= 16.0f) z.line1 = shortened(name, w - 14.0f, textSize, bold);
    }
    else if (w >= 13.0f && h > 40.0f)
    {
        z.vertical = true;
        z.line1 = shortened(name, h - 16.0f, textSize, bold);
    }
}

//==============================================================================
void KeyMap::paint(juce::Graphics& g)
{
    g.fillAll(colours::well);
    if (plot.getWidth() < 1.0f || plot.getHeight() < 1.0f) return;
    paintZones(g);
    paintKeyboard(g);
    paintOverview(g);
    if (all.isVisible()) // the buttons can stand on a zone
    {
        g.setColour(colours::base);
        g.fillRoundedRectangle(zoomOut.getBounds().getUnion(all.getBounds()).getUnion(zoomIn.getBounds()).toFloat(), 6.0f);
    }
    if (!marquee.isEmpty())
    {
        g.setColour(colours::accent.withAlpha(0.13f)); g.fillRect(marquee);
        g.setColour(colours::accent); g.drawRect(marquee, 1.0f);
    }
    if (drop) paintDrop(g);
    if (label.isNotEmpty())
    {
        g.setColour(colours::strong);
        g.fillRoundedRectangle(labelArea.toFloat(), 5.0f);
        g.setColour(colours::text);
        g.setFont(font(labelSize));
        g.drawText(label, labelArea.reduced(8, 0), juce::Justification::centredLeft, true);
    }
}

void KeyMap::paintZones(juce::Graphics& g) const
{
    if (plot.getX() > 9.0f)
    {
        g.setColour(colours::textDim);
        g.setFont(font(smallText));
        for (const int v : { 127, 64, 1 })
        {
            const float y = plot.getY() + (float)(127 - v) * plot.getHeight() / 127.0f + (v == 127 ? 5.0f : v == 1 ? -4.0f : 0.0f);
            g.drawText(juce::String(v), juce::Rectangle<float>(0.0f, y - 7.0f, plot.getX() - 6.0f, 14.0f), juce::Justification::centredRight, false);
        }
    }

    const juce::Graphics::ScopedSaveState state(g);
    g.reduceClipRegion(plot.withTrimmedBottom(-2.0f).getSmallestIntegerContainer());
    g.setColour(juce::Colours::white.withAlpha(0.02f));
    for (int n = (int)painted.start; n < 128 && (float)n < painted.start + painted.span; ++n)
        if (isBlack(n)) g.fillRect(xOf((float)n), plot.getY(), keyWidth(), plot.getHeight());

    if (std::none_of(looks.begin(), looks.end(), [](const Look& l) { return l.sample != nullptr; }))
    {
        if (drop) return;
        auto area = plot.withSizeKeepingCentre(plot.getWidth() - 16.0f, 68.0f).translated(0.0f, -20.0f);
        g.setColour(colours::text); g.setFont(font(20.0f, true));
        g.drawText(stage ? "No sounds" : "Drop samples here", area.removeFromTop(30.0f), juce::Justification::centred, true);
        g.setColour(colours::textSoft); g.setFont(font(13.0f));
        g.drawFittedText(stage ? "Open a kit, or add sounds on the Map page." : "The height at which you drop decides: by note, velocity layers, spread over keys, or one key each.",
                         area.toNearestInt(), juce::Justification::centredTop, 2, 1.0f);
        return;
    }

    // Zones hide the stripes of the black keys, but not each other.
    g.setColour(colours::well);
    for (const auto& z : zones) g.fillRect(z.box.reduced(1.0f));
    for (const auto& z : zones) if (g.clipRegionIntersects(z.box.getSmallestIntegerContainer())) paintZone(g, z);
}

void KeyMap::paintZone(juce::Graphics& g, const Zone& z) const
{
    const auto& l = looks[(size_t)z.slot];
    const auto box = z.box.reduced(1.0f);
    const auto tint = [&](juce::Colour c) { return l.quiet ? c.withMultipliedAlpha(0.35f) : c; };
    if (l.selected) { g.setColour(tint(colours::well.withAlpha(0.92f))); g.fillRoundedRectangle(box, 4.0f); }
    if (l.missing) g.setColour(tint(colours::red.withAlpha(0.15f)));
    else if (l.selected) g.setGradientFill(juce::ColourGradient::vertical(tint(colours::accent.withAlpha(0.28f)), box.getY(), tint(colours::accent.withAlpha(0.11f)), box.getBottom()));
    else g.setColour(tint(zoneFill));
    g.fillRoundedRectangle(box, 4.0f);
    if ((z.stacked & sounding).any()) { g.setColour(juce::Colours::white.withAlpha(0.2f)); g.fillRoundedRectangle(box, 4.0f); }

    if (l.missing)
    {
        juce::Path outline, dashed;
        outline.addRoundedRectangle(box, 4.0f);
        const float dashes[] { 4.0f, 3.0f };
        juce::PathStrokeType(1.0f).createDashedStroke(dashed, outline, dashes, 2);
        g.setColour(tint(colours::red));
        g.fillPath(dashed);
    }
    else
    {
        g.setColour(tint(l.selected ? colours::accent.withAlpha(0.8f) : zoneLine));
        g.drawRoundedRectangle(box, 4.0f, 1.0f);
    }

    if (!l.missing && box.getWidth() > 70.0f && box.getHeight() > 56.0f)
    {
        const auto& peaks = pictures[(size_t)z.slot].peaks;
        const float centre = box.getCentreY() + 8.0f, tallest = juce::jmin(34.0f, box.getHeight() / 2.0f - 16.0f);
        const float step = (box.getWidth() - 16.0f) / (float)peaks.size();
        juce::RectangleList<float> bars;
        bars.ensureStorageAllocated((int)peaks.size());
        for (size_t i = 0; i < peaks.size(); ++i)
        {
            const float h = juce::jmin(1.0f, peaks[i]) * tallest;
            bars.addWithoutMerging({ box.getX() + 8.0f + (float)i * step, centre - h, juce::jmax(1.0f, step - 1.0f), h * 2.0f + 0.5f });
        }
        g.setColour(tint(l.selected ? colours::accent.withAlpha(0.47f) : juce::Colour(0x449db6da)));
        g.fillRectList(bars);
    }

    g.setColour(tint(l.missing ? missingText : l.selected ? juce::Colours::white : zoneText));
    g.setFont(font(textSize, l.selected));
    if (z.vertical)
    {
        const juce::Graphics::ScopedSaveState state(g);
        g.addTransform(juce::AffineTransform::rotation(-juce::MathConstants<float>::halfPi).translated(box.getCentreX(), box.getBottom() - 8.0f));
        g.drawText(z.line1, juce::Rectangle<float>(0.0f, -8.0f, box.getHeight(), 16.0f), juce::Justification::centredLeft, false);
    }
    else
    {
        g.drawText(z.line1, juce::Rectangle<float>(box.getX() + 7.0f, box.getY() + (box.getHeight() < 24.0f ? box.getHeight() / 2.0f - 8.0f : 5.0f), box.getWidth(), 16.0f), juce::Justification::centredLeft, false);
        if (z.line2.isNotEmpty()) g.drawText(z.line2, juce::Rectangle<float>(box.getX() + 7.0f, box.getY() + 21.0f, box.getWidth(), 16.0f), juce::Justification::centredLeft, false);
    }

    // The root key, where the sound is not transposed.
    if (l.high > l.low && keyWidth() > 2.0f)
    {
        const float x = std::round(xOf((float)l.root) + keyWidth() / 2.0f) + 0.5f;
        const float top = z.vertical || z.line1.isEmpty() || box.getHeight() <= 40.0f ? 2.0f : z.line2.isNotEmpty() ? 38.0f : 24.0f;
        const float dashes[] { 2.0f, 3.0f };
        g.setColour(tint(juce::Colours::white.withAlpha(l.selected ? 0.5f : 0.28f)));
        g.drawDashedLine({ x, box.getY() + top, x, box.getBottom() }, dashes, 2, 1.0f);
    }
}

juce::Rectangle<float> KeyMap::keyArea(int note) const
{
    if (isBlack(note)) return { xOf((float)note), keyboard.getY(), keyWidth(), keyboard.getHeight() * 0.62f };
    const float width = keyWidth() * 12.0f / 7.0f;
    return { xOf((float)(note - note % 12)) + (float)whiteIndex(note) * width, keyboard.getY(), width, keyboard.getHeight() };
}

void KeyMap::paintKeyboard(juce::Graphics& g) const
{
    if (!g.clipRegionIntersects(keyboard.getSmallestIntegerContainer())) return;
    const juce::Graphics::ScopedSaveState state(g);
    g.reduceClipRegion(keyboard.getSmallestIntegerContainer());
    const Look* shown = focus >= 0 && looks[(size_t)focus].sample ? &looks[(size_t)focus] : nullptr;
    const auto inZone = [&](int n) { return shown && n >= shown->low && n <= shown->high; };
    const int first = juce::jmax(0, (int)painted.start - 1), last = juce::jmin(127, (int)std::ceil(painted.start + painted.span) + 1);
    g.setFont(font(smallText));
    for (int n = first; n <= last; ++n)
    {
        if (isBlack(n)) continue;
        const auto key = keyArea(n);
        if (!g.clipRegionIntersects(key.getSmallestIntegerContainer())) continue;
        g.setColour(heldKeys[(size_t)n] ? colours::accent : inZone(n) ? whiteInZone : whiteKey);
        g.fillRoundedRectangle(key.reduced(0.5f, 0.0f), juce::jmin(3.0f, key.getWidth() / 4.0f));
        if (n % 12 == 0 && textWidth(noteName(n), smallText) <= key.getWidth())
        {
            g.setColour(juce::Colour(0xff4c545d));
            g.drawText(noteName(n), key.withTrimmedTop(key.getHeight() - 16.0f), juce::Justification::centred, false);
        }
    }
    for (int n = first; n <= last; ++n)
        if (isBlack(n))
        {
            g.setColour(heldKeys[(size_t)n] ? colours::accent : inZone(n) ? blackInZone : blackKey);
            g.fillRoundedRectangle(keyArea(n), juce::jmin(2.0f, keyWidth() / 4.0f));
        }
    if (shown)
    {
        const auto key = keyArea(shown->root);
        const float radius = juce::jmin(5.0f, keyWidth() / 2.4f);
        const float y = isBlack(shown->root) ? key.getBottom() - 9.0f : juce::jmin(keyboard.getY() + keyboard.getHeight() * 0.62f + 7.0f, keyboard.getBottom() - 21.0f);
        const juce::Rectangle<float> dot(key.getCentreX() - radius, y - radius, radius * 2.0f, radius * 2.0f);
        g.setColour(rootDot); g.fillEllipse(dot);
        g.setColour(juce::Colours::white); g.drawEllipse(dot, 1.5f);
    }
}

void KeyMap::paintOverview(juce::Graphics& g) const
{
    if (!g.clipRegionIntersects(overview.getSmallestIntegerContainer())) return;
    g.setColour(juce::Colours::white.withAlpha(0.05f));
    g.fillRoundedRectangle(overview, 3.0f);
    for (const bool selected : { false, true })
    {
        g.setColour(selected ? colours::accent : juce::Colour(0x998aa6cd));
        for (const auto& l : looks)
            if (l.sample && l.selected == selected)
                g.fillRect(overviewX((float)l.low) + 0.5f, overview.getY() + 3.0f, juce::jmax(1.0f, overviewX((float)l.high + 1.0f) - overviewX((float)l.low) - 1.0f), overview.getHeight() - 6.0f);
    }
    const auto frame = juce::Rectangle<float>(overviewX(painted.start), overview.getY(), painted.span * plot.getWidth() / 128.0f, overview.getHeight()).reduced(0.5f);
    g.setColour(juce::Colours::white.withAlpha(moved && (gesture == Gesture::scroll || gesture == Gesture::overview) ? 0.2f : 0.12f));
    g.fillRoundedRectangle(frame, 3.0f);
    g.setColour(juce::Colours::white.withAlpha(0.4f));
    g.drawRoundedRectangle(frame, 3.0f, 1.0f);
}

//==============================================================================
Drop KeyMap::showDrop(Drop next, std::optional<juce::Point<float>> point)
{
    dropAt = point;
    if (!viewBeforeDrop && next.byNote && !next.byNote->zones.empty() && next.files->count() <= sounds.room())
    {
        // Show every zone that the files would get by note.
        auto v = view();
        float low = v.start, high = v.start + v.span;
        const auto include = [&](int first, int last) { low = juce::jmin(low, (float)first - 1.0f); high = juce::jmax(high, (float)last + 2.0f); };
        for (const auto& z : next.byNote->zones) if ((float)z.low < v.start || (float)z.high + 1.0f > v.start + v.span) include(z.low, z.high);
        if (low < v.start || high > v.start + v.span)
        {
            viewBeforeDrop = v;
            setView({ juce::jmax(0.0f, low), juce::jmin(128.0f, high) - juce::jmax(0.0f, low) }, false);
        }
    }
    next.band.reset();
    if (point && getLocalBounds().toFloat().contains(*point) && plot.getHeight() > 1.0f)
        next.moveTo((int)std::floor(keyAt(point->x)), (point->y - plot.getY()) / plot.getHeight());
    if (!drop || !(*drop == next))
    {
        drop = next;
        showLabel({}, {});
        update();
        repaint();
    }
    return next;
}

void KeyMap::endDrop()
{
    dropAt.reset();
    if (!drop) return;
    drop.reset();
    if (const auto before = std::exchange(viewBeforeDrop, {})) setView(*before, false);
    update();
    repaint();
}

void KeyMap::paintDrop(juce::Graphics& g) const
{
    const juce::Graphics::ScopedSaveState state(g);
    g.reduceClipRegion(plot.expanded(2.0f).getSmallestIntegerContainer());
    g.setColour(colours::well.withAlpha(0.85f));
    g.fillRect(plot);
    const auto write = [&](const juce::String& text, float size, bool bold, juce::Colour colour, float y)
    {
        // An outline keeps it readable on top of the zones.
        juce::GlyphArrangement glyphs;
        glyphs.addFittedText(font(size, bold), text, plot.getX() + 8.0f, y - 10.0f, plot.getWidth() - 16.0f, 20.0f, juce::Justification::centred, 1, 0.7f);
        juce::Path path;
        glyphs.createPath(path);
        g.setColour(colours::well);
        g.strokePath(path, juce::PathStrokeType(5.0f, juce::PathStrokeType::curved));
        g.setColour(colour);
        g.fillPath(path);
    };
    const int count = drop->files->count(), room = sounds.room();
    const auto samples = juce::String(count) + (count == 1 ? " sample" : " samples");
    if (count == 0 || count > room)
    {
        write(count == 0 ? juce::String("No audio files") : samples + " would not fit", 14.0f, true, colours::red, plot.getCentreY() - 9.0f);
        write(count == 0 ? juce::String("Nothing here can be read as audio") : room == 0 ? juce::String("All 128 slots are in use") : juce::String(room) + " of 128 slots left",
              13.0f, false, colours::textSoft, plot.getCentreY() + 11.0f);
        return;
    }

    const auto areas = drop->areas();
    const auto boxOfArea = [this](const Drop::Area& a) { return juce::Rectangle<float>(plot.getX(), plot.getY() + a.top * plot.getHeight(), plot.getWidth(), (a.bottom - a.top) * plot.getHeight()).reduced(2.0f); };
    for (const auto& a : areas)
    {
        const bool chosen = drop->band == a.band;
        g.setColour(chosen ? colours::accent.withAlpha(0.17f) : juce::Colours::white.withAlpha(0.04f));
        g.fillRoundedRectangle(boxOfArea(a), 6.0f);
        g.setColour(chosen ? colours::accent : juce::Colours::white.withAlpha(0.15f));
        g.drawRoundedRectangle(boxOfArea(a), 6.0f, 1.0f);
    }
    const auto places = drop->zones();
    for (const auto& z : places)
    {
        const auto box = boxOf({ nullptr, z.low, z.high, z.root, z.bottom, z.top }).reduced(1.0f);
        g.setColour(colours::accent.withAlpha(0.25f)); g.fillRoundedRectangle(box, 3.0f);
        g.setColour(colours::accent); g.drawRoundedRectangle(box, 3.0f, 1.0f);
    }

    const auto dash = juce::String::charToString(0x2013);
    for (const auto& a : areas)
    {
        const bool chosen = drop->band == a.band;
        juce::String title, details;
        switch (a.band)
        {
            case Band::byNote:
                title = "By note";
                details = "Reading the files";
                if (drop->byNote)
                {
                    juce::SortedSet<int> roots;
                    for (const auto& z : drop->byNote->zones) roots.add(z.root);
                    juce::StringArray names;
                    for (int i = 0; i < juce::jmin(6, roots.size()); ++i) names.add(noteName(roots[i]));
                    title = samples + " by note: " + names.joinIntoString(", ") + (roots.size() > 6 ? juce::String::charToString(0x2026) : juce::String());
                    details = drop->byNote->reading.has(notes::Source::header) ? "Notes from the file headers" : "Notes from the file names";
                }
                break;
            case Band::layers:
                title = "Velocity layers";
                details = "One zone, harder playing picks the next sample";
                if (chosen) title = samples + ", " + juce::String(count) + (count == 1 ? " layer" : " layers") + " on " + noteName(places.front().low) + dash + noteName(places.front().high);
                break;
            case Band::spread:
                title = "Spread over keys";
                details = "Higher on this band = wider zones";
                if (chosen) { const int width = places.front().high - places.front().low + 1; title = samples + ", " + juce::String(width) + (width == 1 ? " key" : " keys") + (count == 1 ? "" : " each") + " from " + noteName(places.front().low); }
                break;
            case Band::oneKeyEach:
                title = "One key each";
                details = "For drum kits";
                if (chosen) title = samples + (count == 1 ? " on " : ", one key each from ") + noteName(places.front().low);
                break;
        }
        const auto box = boxOfArea(a);
        const bool two = box.getHeight() > 42.0f && (chosen || !drop->band);
        write(title, 14.0f, true, chosen || !drop->band ? juce::Colours::white : colours::textSoft, box.getCentreY() - (two ? 9.0f : 0.0f));
        if (two) write(details, 13.0f, false, colours::textSoft, box.getCentreY() + 11.0f);
    }
}

//==============================================================================
KeyMap::Key KeyMap::keyUnder(juce::Point<float> p) const
{
    if (!keyboard.contains(p)) return {};
    const float at = keyAt(p.x), top = keyboard.getY();
    int note = (int)std::floor(at);
    float height = keyboard.getHeight();
    if (note >= 0 && note < 128 && isBlack(note) && p.y < keyArea(note).getBottom()) height = keyArea(note).getHeight();
    else
    {
        constexpr int whites[] { 0, 2, 4, 5, 7, 9, 11 };
        const int octave = (int)std::floor(at / 12.0f) * 12;
        note = octave + whites[juce::jlimit(0, 6, (int)((at - (float)octave) / 12.0f * 7.0f))];
    }
    if (note < 0 || note > 127) return {};
    return { note, juce::jlimit(1, 127, juce::roundToInt(30.0f + 97.0f * (p.y - top) / height)) };
}

std::vector<int> KeyMap::soundsUnder(juce::Point<float> p) const
{
    std::vector<int> found;
    if (!plot.contains(p)) return found;
    for (const bool selected : { true, false })
        for (int i = Processor::numSlots; --i >= 0;)
            if (const auto& l = looks[(size_t)i]; l.sample && l.selected == selected && boxOf(l).contains(p)) found.push_back(i);
    return found;
}

void KeyMap::showLabel(const juce::String& text, juce::Point<float> p)
{
    juce::Rectangle<int> area;
    if (text.isNotEmpty())
    {
        const int width = juce::jmin(getWidth() - 8, (int)std::ceil(textWidth(text, labelSize)) + 18);
        area = { juce::jlimit(4, juce::jmax(4, getWidth() - width - 4), (int)p.x + 14), juce::jlimit(4, juce::jmax(4, getHeight() - 28), (int)p.y - 34), width, 24 };
    }
    if (text == label && area == labelArea) return;
    repaint(labelArea);
    label = text; labelArea = area;
    repaint(labelArea);
}

void KeyMap::hover(juce::Point<float> p)
{
    const auto key = keyUnder(p);
    const auto found = soundsUnder(p);
    juce::String names;
    if (p.y >= overview.getY() - 1.0f)
    {
        hint = "All 128 keys: drag to scroll, double-click to show all zones";
        setMouseCursor(juce::MouseCursor::DraggingHandCursor);
    }
    else if (key.note >= 0)
    {
        hint = noteName(key.note) + ": click to play, lower on the key is louder. Right-drag to scroll";
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }
    else if (stage)
    {
        hint = "Wheel to zoom, right-drag to scroll";
        setMouseCursor(juce::MouseCursor::NormalCursor);
    }
    else
    {
        const int under = found.empty() ? 0 : edgesAt(found.front(), p);
        if (found.empty()) hint = "Drag to select several, wheel to zoom, right-drag to scroll";
        else hint = juce::String(under != Sounds::none ? "Drag to resize the zone" : "Drag to move, Alt-drag to copy, right-click for more")
                  + (found.size() > 1 ? ", click again for the sound below" : "");
        if (found.empty()) setMouseCursor(juce::MouseCursor::NormalCursor); else setEditCursor(under);
        // Name what the zone itself has no room for.
        if (!found.empty() && (found.size() > 1 || boxOf(looks[(size_t)found.front()]).getWidth() < wideZone))
        {
            juce::StringArray list;
            for (const int i : found) list.add(pictures[(size_t)i].name);
            if (list.size() > 6) { const int more = list.size() - 5; list.removeRange(5, more); list.add(juce::String(more) + " more"); }
            names = list.joinIntoString("  +  ");
        }
    }
    showLabel(names, p);
}

void KeyMap::play(Key key)
{
    if (key.note < 0 || key.note == playing) return; // between keys the last one keeps sounding
    playing = key.note;
    processor.keyboardRequest.store(1 + key.note * 128 + key.velocity);
}

void KeyMap::release()
{
    if (playing < 0) return;
    playing = -1;
    processor.keyboardRequest.store(0);
}

//==============================================================================
void KeyMap::mouseMove(const juce::MouseEvent& e) { hover(e.position); }

void KeyMap::mouseExit(const juce::MouseEvent&) { showLabel({}, {}); }

void KeyMap::mouseDown(const juce::MouseEvent& e)
{
    moved = false;
    gesture = Gesture::none;
    grabbed = -1;
    pressedAt = pointer = e.position;
    viewAtStart = view().start;
    showLabel({}, {});
    if (e.mods.isRightButtonDown() || e.mods.isMiddleButtonDown()) { gesture = Gesture::scroll; return; }
    if (e.position.y >= overview.getY() - 1.0f)
    {
        gesture = Gesture::overview;
        const float key = (e.position.x - plot.getX()) * 128.0f / plot.getWidth();
        if (key < painted.start || key > painted.start + painted.span) setView({ key - painted.span / 2.0f, painted.span });
        viewAtStart = view().start;
        return;
    }
    if (const auto key = keyUnder(e.position); key.note >= 0) { gesture = Gesture::play; play(key); return; }
    if (stage || !plot.contains(e.position)) return;
    const auto found = soundsUnder(e.position);
    if (found.empty())
    {
        gesture = Gesture::frame;
        selectedBefore = e.mods.isCtrlDown() || e.mods.isShiftDown() ? sounds.selected() : SlotSet();
        return;
    }
    gesture = Gesture::click;
    wasSelected = sounds.isSelected(found.front());
    if (!wasSelected || e.mods.isCtrlDown() || e.mods.isShiftDown())
        sounds.click(found.front(), e.mods.isCtrlDown(), e.mods.isShiftDown(), sounds.found());
    if (sounds.isSelected(found.front()))
    {
        grabbed = found.front();
        copying = e.mods.isAltDown();
        edges = copying ? Sounds::none : edgesAt(grabbed, e.position);
        sounds.focusOn(grabbed);
    }
    update();
}

void KeyMap::mouseDrag(const juce::MouseEvent& e)
{
    if (gesture == Gesture::play) { play(keyUnder(e.position)); return; }
    // A click with the right button opens the menu, so it has to survive a small movement.
    const float threshold = gesture == Gesture::overview || e.mods.isMiddleButtonDown() ? 1.0f : 4.0f;
    if (!moved && e.getOffsetFromDragStart().toFloat().getDistanceFromOrigin() < threshold) return;
    moved = true;
    pointer = e.position;
    if (gesture == Gesture::click && grabbed >= 0)
    {
        gesture = Gesture::edit;
        sounds.beginZoneDrag(edges, sounds.selected(), copying);
        if (copying) setMouseCursor(juce::MouseCursor::CopyingCursor);
    }
    if (gesture == Gesture::edit) { moveZones(); showChanges(); }
    if (gesture == Gesture::frame) drawFrame(e.position);
    if (gesture != Gesture::scroll && gesture != Gesture::overview) return;
    setMouseCursor(juce::MouseCursor::DraggingHandCursor);
    const float distance = e.position.x - e.mouseDownPosition.x;
    // The host is told once, at the end.
    setView({ viewAtStart + distance * (gesture == Gesture::overview ? 128.0f : -painted.span) / plot.getWidth(), painted.span }, false);
}

void KeyMap::mouseUp(const juce::MouseEvent& e)
{
    const auto finished = std::exchange(gesture, Gesture::none);
    if (finished == Gesture::play) release();
    else if (finished == Gesture::scroll || finished == Gesture::overview)
    {
        if (moved) { processor.notifyStateChanged(); repaint(overview.getSmallestIntegerContainer()); }
        else if (!stage && e.mods.isRightButtonDown()) { moved = false; showMenu(e.position); return; }
    }
    else if (finished == Gesture::edit)
    {
        sounds.endDrag();
        if (!juce::exactlyEqual(view().start, viewAtStart)) processor.notifyStateChanged();
    }
    else if (finished == Gesture::frame)
    {
        if (!moved) sounds.select(selectedBefore);
        repaint(std::exchange(marquee, {}).getSmallestIntegerContainer().expanded(1));
        update();
    }
    else if (finished == Gesture::click && !moved && !e.mods.isCtrlDown() && !e.mods.isShiftDown())
    {
        auto found = soundsUnder(e.position);
        if (wasSelected && !found.empty())
        {
            // One of several selected sounds becomes the only one; otherwise go on to the sound below.
            const int current = found.front();
            std::sort(found.begin(), found.end(), std::greater<int>());
            const auto it = std::find(found.begin(), found.end(), current);
            const int next = sounds.selected().count() > 1 ? current : std::next(it) == found.end() ? found.front() : *std::next(it);
            sounds.click(next, false, false, sounds.all());
        }
        update();
    }
    moved = false;
    hover(e.position);
}

void KeyMap::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (e.mods.isLeftButtonDown() && e.position.y >= overview.getY() - 1.0f) showAll();
}

void KeyMap::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (gesture != Gesture::none || plot.getWidth() < 1.0f) return;
    const auto v = view();
    if (e.mods.isShiftDown() || std::abs(wheel.deltaX) > std::abs(wheel.deltaY))
        setView({ v.start - (juce::approximatelyEqual(wheel.deltaX, 0.0f) ? wheel.deltaY : wheel.deltaX) * v.span * 0.5f, v.span });
    else
        zoom(std::pow(2.0f, -wheel.deltaY), juce::jlimit(0.0f, 1.0f, (e.position.x - plot.getX()) / plot.getWidth()));
    hover(e.position);
}

//==============================================================================
int KeyMap::edgesAt(int slot, juce::Point<float> p) const
{
    const auto box = boxOf(looks[(size_t)slot]);
    // Small zones keep a middle part that moves them.
    const float x = juce::jmin(7.0f, box.getWidth() * 0.28f), y = juce::jmin(7.0f, box.getHeight() * 0.28f);
    int found = Sounds::none;
    if (p.x - box.getX() <= x) found |= Sounds::low; else if (box.getRight() - p.x <= x) found |= Sounds::high;
    if (p.y - box.getY() <= y) found |= Sounds::top; else if (box.getBottom() - p.y <= y) found |= Sounds::bottom;
    return found;
}

void KeyMap::setEditCursor(int at)
{
    using Cursor = juce::MouseCursor;
    const bool side = (at & (Sounds::low | Sounds::high)) != 0, upright = (at & (Sounds::top | Sounds::bottom)) != 0;
    const bool falling = at == (Sounds::low | Sounds::top) || at == (Sounds::high | Sounds::bottom);
    setMouseCursor(side && upright ? (falling ? Cursor::TopLeftCornerResizeCursor : Cursor::TopRightCornerResizeCursor)
                   : side ? Cursor::LeftRightResizeCursor : upright ? Cursor::UpDownResizeCursor : Cursor::UpDownLeftRightResizeCursor);
}

void KeyMap::moveZones()
{
    const auto v = view();
    const float x = juce::jlimit(plot.getX(), plot.getRight(), pointer.x);
    sounds.dragZones(juce::roundToInt((x - pressedAt.x) * v.span / plot.getWidth() + v.start - viewAtStart),
                     juce::roundToInt((pressedAt.y - pointer.y) * 127.0f / plot.getHeight()));

    if (copying && !sounds.canDuplicate(sounds.selected()) && sounds.isSelected(grabbed)) { showLabel("No room for a copy: there are 128 slots", pointer); return; }
    const int shown = sounds.focused();
    if (shown < 0) { showLabel({}, {}); return; }
    const auto get = [&](Value value) { return (int)sounds.get(shown, value); };
    const auto dash = juce::String::charToString(0x2013);
    const int low = get(Value::lowKey), high = get(Value::highKey);
    showLabel((low == high ? noteName(low) : noteName(low) + dash + noteName(high) + ", root " + noteName(get(Value::root)))
              + ", velocity " + juce::String(get(Value::lowVelocity)) + dash + juce::String(get(Value::highVelocity)), pointer);
}

// Zones can be dragged beyond the part in view.
void KeyMap::scrollWhileEditing()
{
    if (gesture != Gesture::edit || (edges != Sounds::none && (edges & (Sounds::low | Sounds::high)) == 0)) return;
    const auto v = view();
    const float margin = juce::jmin(24.0f, plot.getWidth() * 0.2f);
    const float pull = juce::jlimit(0.0f, 1.0f, (pointer.x - plot.getRight() + margin) / margin) - juce::jlimit(0.0f, 1.0f, (plot.getX() + margin - pointer.x) / margin);
    const float start = juce::jlimit(0.0f, 128.0f - v.span, v.start + pull); // up to one key each time
    if (juce::exactlyEqual(start, v.start)) return;
    processor.mappingStart.store(start);
    moveZones();
}

void KeyMap::drawFrame(juce::Point<float> corner)
{
    const auto before = marquee;
    marquee = juce::Rectangle<float>(pressedAt, plot.getConstrainedPoint(corner)).expanded(0.5f); // never without a width or height
    auto wanted = selectedBefore;
    for (int i = 0; i < Processor::numSlots; ++i)
        if (looks[(size_t)i].sample && sounds.isFound(i) && boxOf(looks[(size_t)i]).intersects(marquee)) wanted.set((size_t)i);
    sounds.select(wanted);
    for (const auto& area : { before, marquee }) repaint(area.getSmallestIntegerContainer().expanded(1));
    showChanges();
}

bool KeyMap::cancelGesture()
{
    if (gesture != Gesture::edit && gesture != Gesture::frame) return false;
    if (gesture == Gesture::edit) sounds.cancelDrag(); else sounds.select(selectedBefore);
    gesture = Gesture::none;
    marquee = {};
    showLabel({}, {});
    setMouseCursor(juce::MouseCursor::NormalCursor);
    repaint();
    update();
    return true;
}

void KeyMap::visibilityChanged()
{
    if (!isVisible()) stopGestures();
}

void KeyMap::stopGestures()
{
    release();
    if (gesture == Gesture::edit) sounds.endDrag();
    gesture = Gesture::none;
    marquee = {};
}

void KeyMap::showMenu(juce::Point<float> p)
{
    if (const auto found = soundsUnder(p); !found.empty())
    {
        if (!sounds.isSelected(found.front())) sounds.click(found.front(), false, false, sounds.found());
        update();
        showSoundMenu(*this, sounds);
        return;
    }
    juce::PopupMenu menu;
    menu.setLookAndFeel(&getLookAndFeel());
    menu.addItem(1, "Show all zones");
    menu.addItem(2, "Show the whole keyboard");
    menu.addItem(3, "Select all sounds", sounds.found().any());
    menu.addSeparator();
    menu.addItem(4, "Scroll to the selected sound", true, processor.mappingFollow.load());
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withMousePosition(), [safe = SafePointer<KeyMap>(this)](int result)
    {
        if (safe == nullptr) return;
        if (result == 1) safe->showAll();
        if (result == 2) safe->setView({ 0.0f, 128.0f });
        if (result == 3) { safe->sounds.select(safe->sounds.found()); safe->update(); }
        if (result == 4)
        {
            safe->processor.mappingFollow.store(!safe->processor.mappingFollow.load());
            safe->processor.notifyStateChanged();
        }
    });
}
}
