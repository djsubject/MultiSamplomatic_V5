#include "SoundPanel.h"
#include "Names.h"
#include "../PluginEditor.h"

namespace ui
{
namespace
{
    constexpr int margin = 16;
    constexpr juce::uint32 pointingDelay = 250, stayAfterPointing = 200, stayAfterChange = 900; // ms
    constexpr float nameSize = 16.0f;
    const char* const foldedKey = "newPanelFolded";

    juce::uint32 clock() { return juce::Time::getMillisecondCounter(); }
}

template <typename F> void SoundPanel::forEachValue(F&& f)
{
    for (auto* v : { &lowKey, &highKey, &root, &lowVelocity, &highVelocity, &level, &pan, &pitch, &velocity,
                     &start, &end, &loopStart, &loopEnd, &crossfade, &output, &choke, &robin, &voices, &bend }) f(*v);
}
template <typename F> void SoundPanel::forEachValue(F&& f) const { const_cast<SoundPanel*>(this)->forEachValue([&](const SoundValue& v) { f(v); }); }

SoundPanel::SoundPanel(Processor& p, Sounds& s) : processor(p), sounds(s),
    lowKey(s, Value::lowKey, SoundValue::Style::text, "Keys"), highKey(s, Value::highKey, SoundValue::Style::text, juce::String::charToString(0x2013)),
    root(s, Value::root, SoundValue::Style::text, "Root"),
    lowVelocity(s, Value::lowVelocity, SoundValue::Style::text, "Velocity"), highVelocity(s, Value::highVelocity, SoundValue::Style::text, juce::String::charToString(0x2013)),
    level(s, Value::level, SoundValue::Style::knob, "Level"), pan(s, Value::pan, SoundValue::Style::knob, "Pan"),
    pitch(s, Value::pitch, SoundValue::Style::knob, "Pitch"), velocity(s, Value::velocity, SoundValue::Style::knob, "Velocity"),
    waveform(p, s),
    start(s, Value::start, SoundValue::Style::text, "Start"), end(s, Value::end, SoundValue::Style::text, "End"),
    loopStart(s, Value::loopStart, SoundValue::Style::text, "Loop"), loopEnd(s, Value::loopEnd, SoundValue::Style::text, juce::String::charToString(0x2013)),
    crossfade(s, Value::crossfade, SoundValue::Style::text, "Crossfade"),
    output(s, Value::output, SoundValue::Style::text, "Output"), choke(s, Value::choke, SoundValue::Style::text, "Choke"),
    robin(s, Value::robin, SoundValue::Style::text, "Robin"), voices(s, Value::voices, SoundValue::Style::text, "Voices"),
    bend(s, Value::bend, SoundValue::Style::text, "Bend")
{
    setName("Sound panel");
    folded = juce::PropertiesFile(layoutOptions()).getBoolValue(foldedKey, false);

    const juce::String how = ". Shift is fine, Ctrl-click resets, double-click types";
    level.setTooltip("Level" + how);
    pan.setTooltip("Position in the stereo field" + how);
    pitch.setTooltip("Drag for semitones, with Shift for cents. Ctrl-click resets, double-click types");
    velocity.setTooltip("How much velocity changes the level. Below zero, harder playing is quieter");
    lowKey.setTooltip("Lowest key. Double-click to type a note or a number");
    highKey.setTooltip("Highest key. Double-click to type a note or a number");
    root.setTooltip("The key that plays the original pitch. Double-click to type a note or a number");
    lowVelocity.setTooltip("Lowest velocity that plays this sound");
    highVelocity.setTooltip("Highest velocity that plays this sound");
    start.setTooltip("Start of the used part of the file" + how);
    end.setTooltip("End of the used part of the file" + how);
    loopStart.setTooltip("Start of the loop" + how);
    loopEnd.setTooltip("End of the loop" + how);
    crossfade.setTooltip("Smooths the jump of the loop, over at most half of its length" + how);
    reverse.setTooltip("Plays the sound backwards");
    snap.setTooltip("Markers dragged on the waveform stop only where all channels cross zero, which avoids clicks");
    output.setTooltip("Stereo output of the plug-in");
    choke.setTooltip("Sounds in the same choke group cut each other off");
    robin.setTooltip("Sounds in the same round robin group take turns");
    voices.setTooltip("How many notes of this sound can play at once" + how);
    bend.setTooltip("Range of the pitch wheel, in semitones" + how);
    held.setTooltip("Plays while the key is held, then fades by the release time");
    oneShot.setTooltip("Plays to the end, also after the key is released");
    loop.setTooltip("Repeats the loop, also during the release");
    loopTail.setTooltip("Repeats the loop while the key is held, then plays on to the end");
    play.setTooltip("Hold to listen to this sound");
    mute.setTooltip("Mute. Shift-click clears all mutes");
    solo.setTooltip("Solo. Shift-click clears all solos");
    mute.setTitle("Mute"); solo.setTitle("Solo");
    mute.setOnColours(colours::red, juce::Colour(0xff2a0b08));
    solo.setOnColours(colours::amber, juce::Colour(0xff2b1e02));

    forEachValue([this](SoundValue& v)
    {
        v.onChange = [this] { if (onChange) onChange(); };
        addChildComponent(v);
    });
    for (auto* v : { &output, &choke, &robin }) { v->onMenu = [this, v] { showChoices(*v); }; v->setMouseCursor(juce::MouseCursor::PointingHandCursor); }

    for (auto* b : { &play, &mute, &solo, &fold }) addChildComponent(b);
    for (auto* b : { &mute, &solo }) b->setCompact();
    play.onStateChange = [this] { listen(play.isDown()); };
    mute.onClick = [this] { if (juce::ModifierKeys::currentModifiers.isShiftDown()) sounds.clearMutes(); else sounds.toggleMute(sounds.focused()); if (onChange) onChange(); };
    solo.onClick = [this] { if (juce::ModifierKeys::currentModifiers.isShiftDown()) sounds.clearSolos(); else sounds.toggleSolo(sounds.focused()); if (onChange) onChange(); };
    waveform.onChange = [this] { if (onChange) onChange(); };
    addChildComponent(waveform);
    for (auto* b : { &reverse, &snap, &enlarge }) addChildComponent(b);
    reverse.onClick = [this] { sounds.setReversed(!sounds.allReversed(sounds.selected()), sounds.selected()); if (onChange) onChange(); };
    snap.onClick = [this] { processor.waveformSnapZero.store(!processor.waveformSnapZero.load()); processor.notifyStateChanged(); if (onChange) onChange(); };
    enlarge.onClick = [this] { setEnlarged(!enlarged); };
    setEnlarged(false);
    fold.onClick = [this] { setFolded(!folded); };
    for (size_t i = 0; i < modes.size(); ++i)
    {
        modes[i]->setCompact();
        modes[i]->onClick = [this, i] { sounds.setPlayMode((PlayMode)i, sounds.selected()); if (onChange) onChange(); };
        addChildComponent(modes[i]);
    }
    fold.setVisible(true);
    fold.setIcon(folded ? FlatButton::Icon::foldUp : FlatButton::Icon::foldDown);
}

int SoundPanel::idealHeight(int windowHeight)
{
    if (std::exchange(low, windowHeight < 600) != (windowHeight < 600)) resized();
    return folded ? headerHeight : headerHeight + bodyHeight() + footerHeight;
}

void SoundPanel::setEnlarged(bool e)
{
    enlarge.setIcon(e ? FlatButton::Icon::reduce : FlatButton::Icon::enlarge);
    enlarge.setTooltip(e ? "Back to the map (Esc)" : "Enlarge the waveform for precise trimming (Esc to return)");
    enlarge.setTitle(e ? "Back to the map" : "Enlarge the waveform");
    if (std::exchange(enlarged, e) == e) return;
    resized();
    if (onFold) onFold();
}

void SoundPanel::setFolded(bool f)
{
    folded = f;
    fold.setIcon(f ? FlatButton::Icon::foldUp : FlatButton::Icon::foldDown);
    fold.setTooltip(f ? "Unfold the panel" : "Fold the panel to give the map more room");
    juce::PropertiesFile prefs(layoutOptions());
    prefs.setValue(foldedKey, f);
    prefs.saveIfNeeded();
    resized();
    if (onFold) onFold();
}

void SoundPanel::listen(bool down)
{
    if (down && listening < 0 && processor.requestAudition(sounds.focused())) listening = sounds.focused();
    else if (!down && std::exchange(listening, -1) >= 0) processor.releaseAudition();
}

bool SoundPanel::isTyping() const { bool typing = false; forEachValue([&](const SoundValue& v) { typing = typing || v.isTyping(); }); return typing; }

bool SoundPanel::cancelGesture()
{
    bool done = waveform.cancel();
    forEachValue([&](SoundValue& v) { done = v.cancel() || done; });
    if (!done && enlarged) { setEnlarged(false); return true; }
    return done;
}

std::optional<Value> SoundPanel::valueInUse(bool pointingCounts)
{
    const auto time = clock();
    const SoundValue* used = nullptr;
    const SoundValue* under = nullptr;
    forEachValue([&](const SoundValue& v)
    {
        const bool onMap = v.value >= Value::lowKey; // zones are changed where they can be seen
        if (onMap || !v.isShowing()) return;
        if (v.isHeld() || v.isTyping()) used = &v;
        if (v.isMouseOver(true)) under = &v;
    });
    if (std::exchange(pointedAt, under) != under) pointedSince = time;
    if (sounds.selected().count() < 2) { shownValue.reset(); return {}; }
    if (used != nullptr) { shownValue = used->value; shownUntil = time + stayAfterChange; }
    else if (pointingCounts && under != nullptr && (shownValue || time - pointedSince >= pointingDelay))
    {
        if (shownValue != under->value || shownUntil < time + stayAfterPointing) shownUntil = time + stayAfterPointing;
        shownValue = under->value;
    }
    else if (shownValue && (int)(time - shownUntil) >= 0) shownValue.reset();
    return shownValue;
}

void SoundPanel::showChoices(SoundValue& v)
{
    constexpr int offId = 1, orderIds = 100;
    const auto kind = v.value;
    const auto targets = sounds.selected(); // a note played meanwhile can select another sound
    const int now = (int)sounds.get(sounds.focused(), kind);
    bool same = true;
    for (int i = 0; i < Processor::numSlots; ++i) same = same && (!targets[(size_t)i] || (int)sounds.get(i, kind) == now);

    juce::PopupMenu menu;
    menu.setLookAndFeel(&getLookAndFeel());
    menu.addSectionHeader(kind == Value::output ? "Stereo output" : kind == Value::choke ? "Choke group: cut each other off" : "Round robin group: take turns");
    if (kind != Value::output) menu.addItem(offId, "Off", true, same && now == 0);
    for (int i = 1; i <= 16; ++i) menu.addItem(offId + i, juce::String(i), true, same && now == i);
    const int group = kind == Value::robin && same ? now : 0;
    if (group > 0)
    {
        menu.addSeparator();
        menu.addSectionHeader("Order in group " + juce::String(group));
        const char* const orders[] { "Sequential", "Random", "Random, no repeat", "Shuffle" };
        for (int i = 0; i < 4; ++i) menu.addItem(orderIds + i, orders[i], true, sounds.robinOrder(group) == i);
    }
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&v),
        [safe = juce::Component::SafePointer<SoundPanel>(this), kind, targets, group](int result)
    {
        if (safe == nullptr || result == 0) return;
        if (result >= orderIds) safe->sounds.setRobinOrder(group, result - orderIds);
        else safe->sounds.setAll(kind, result - offId, targets);
        if (safe->onChange) safe->onChange();
    });
}

//==============================================================================
void SoundPanel::update()
{
    const auto& selected = sounds.selected();
    const int focus = sounds.focused();
    const bool nowEmpty = focus < 0;
    juce::String nowName, nowNumber;
    bool nowMissing = false, nowLooping = false;
    juce::String nowWaveName;
    if (!nowEmpty)
    {
        const auto sample = std::atomic_load(&processor.getSlot(focus).sample);
        const bool one = selected.count() == 1;
        nowMissing = one && processor.isSampleMissing(focus);
        nowName = one && sample ? juce::File(sample->path).getFileNameWithoutExtension() + (nowMissing ? " (file missing)" : "")
                                : juce::String((int)selected.count()) + " sounds";
        nowNumber = one ? "Slot " + juce::String(focus + 1) : juce::String();
        if (!one && sample) nowWaveName = juce::File(sample->path).getFileNameWithoutExtension(); // the waveform shows one of them
        play.setEnabled(!processor.isSampleMissing(focus));
        bool allMuted = true, allSoloed = true, sameMode = true;
        const auto mode = sounds.playMode(focus);
        nowLooping = mode == PlayMode::loop || mode == PlayMode::loopThenTail;
        reverse.setToggleState(sounds.allReversed(selected), juce::dontSendNotification);
        snap.setToggleState(processor.waveformSnapZero.load(), juce::dontSendNotification);
        for (int i = 0; i < Processor::numSlots; ++i)
        {
            if (!selected[(size_t)i]) continue;
            allMuted = allMuted && processor.getSlot(i).muted.load();
            allSoloed = allSoloed && processor.getSlot(i).soloed.load();
            sameMode = sameMode && sounds.playMode(i) == mode;
        }
        mute.setToggleState(allMuted, juce::dontSendNotification);
        solo.setToggleState(allSoloed, juce::dontSendNotification);
        for (size_t i = 0; i < modes.size(); ++i) modes[i]->setToggleState(sameMode && (size_t)mode == i, juce::dontSendNotification);
    }
    if (listening >= 0 && listening != focus) listen(false);
    if (nowEmpty && enlarged) setEnlarged(false);
    if (waveform.isVisible()) waveform.update();

    unsigned int width = 0;
    forEachValue([&](SoundValue& v) { v.update(); width = width * 31u + (unsigned int)v.idealWidth(); });
    const bool changed = nowName != name || nowNumber != number || nowEmpty != empty || nowMissing != missing || nowLooping != looping || nowWaveName != waveName;
    if (!changed && width == contentWidth) return;
    name = nowName; number = nowNumber; empty = nowEmpty; missing = nowMissing; looping = nowLooping; waveName = nowWaveName; contentWidth = width;
    resized();
    if (waveform.isVisible()) waveform.update();
    if (changed) repaint();
}

void SoundPanel::resized()
{
    auto area = getLocalBounds().withTrimmedTop(1).reduced(margin, 0);
    const bool wide = area.getWidth() >= 620, open = !folded || enlarged;
    const auto show = [](juce::Component& c, bool visible) { c.setVisible(visible); };
    const auto place = [](juce::Rectangle<int>& row, juce::Component& c, int width, int height, bool fromRight = false)
    {
        c.setBounds((fromRight ? row.removeFromRight(width) : row.removeFromLeft(width)).withSizeKeepingCentre(width, height));
    };

    for (juce::Component* c : std::initializer_list<juce::Component*> { &play, &mute, &solo, &lowKey, &highKey, &root }) show(*c, !empty);
    for (auto* v : { &lowVelocity, &highVelocity }) show(*v, !empty && wide);
    for (juce::Component* c : std::initializer_list<juce::Component*> { &output, &choke, &robin, &voices, &bend, &waveform, &reverse, &snap, &enlarge, &start, &end }) show(*c, !empty && open);
    for (auto* v : { &level, &pan, &pitch, &velocity }) show(*v, !empty && open);
    for (auto* v : { &loopStart, &loopEnd, &crossfade }) show(*v, !empty && open && looping);
    for (auto* b : modes) show(*b, !empty && open);
    show(fold, !enlarged);

    auto top = area.removeFromTop(headerHeight - 1);
    place(top, fold, 28, 28, true);
    if (empty) { repaint(); return; }

    top.removeFromRight(8);
    const auto pair = [&](SoundValue& low, SoundValue& high) { place(top, high, high.idealWidth(), 26, true); top.removeFromRight(3); place(top, low, low.idealWidth(), 26, true); top.removeFromRight(12); };
    if (wide) pair(lowVelocity, highVelocity);
    place(top, root, root.idealWidth(), 26, true);
    top.removeFromRight(12);
    pair(lowKey, highKey);

    place(top, play, 30, 30);
    top.removeFromLeft(8);
    const int numberWidth = number.isEmpty() ? 0 : (int)std::ceil(textWidth(number, 13.0f)) + 10;
    const int room = top.getWidth() - numberWidth - 52;
    const auto oldName = nameArea.getUnion(numberArea);
    nameArea = top.removeFromLeft(juce::jlimit(0, juce::jmax(0, room), (int)std::ceil(textWidth(name, nameSize, true)) + 2));
    top.removeFromLeft(8);
    numberArea = top.removeFromLeft(numberWidth);
    if (oldName != nameArea.getUnion(numberArea)) repaint(oldName.getUnion(nameArea).getUnion(numberArea));
    place(top, mute, 22, 20);
    top.removeFromLeft(2);
    place(top, solo, 22, 20);
    if (!open) return;

    auto body = area.removeFromTop(enlarged ? juce::jmax(bodyHeight(), area.getHeight() - footerHeight) : bodyHeight());
    if (enlarged)
    {
        auto knobs = body.removeFromBottom(low ? 72 : 92).withTrimmedTop(4);
        for (auto* v : { &level, &pan, &pitch, &velocity }) v->setBounds(knobs.removeFromLeft(84).withTrimmedBottom(4));
    }
    else
    {
        const bool roomy = body.getWidth() >= 800;
        auto knobs = body.removeFromLeft(roomy ? 168 : 150);
        body.removeFromLeft(roomy ? 24 : 16);
        const int height = low ? 68 : 84;
        auto upper = knobs.removeFromTop(height), lower = knobs.removeFromBottom(height + 2).withTrimmedBottom(2);
        const int width = (knobs.getWidth() - 10) / 2;
        level.setBounds(upper.removeFromLeft(width)); pan.setBounds(upper.removeFromRight(width));
        pitch.setBounds(lower.removeFromLeft(width)); velocity.setBounds(lower.removeFromRight(width));
    }
    auto header = body.removeFromTop(low ? 26 : 28);
    place(header, enlarge, 28, 24, true);
    header.removeFromRight(4);
    place(header, snap, snap.idealWidth(), 24, true);
    header.removeFromRight(4);
    place(header, reverse, reverse.idealWidth(), 24, true);
    header.removeFromRight(12);
    header.removeFromLeft((int)std::ceil(textWidth("Sample", 13.0f, true)) + 8);
    waveNameArea = header.removeFromLeft(juce::jmin(header.getWidth(), waveName.isEmpty() ? 0 : (int)std::ceil(textWidth(waveName, 13.0f)) + 14));
    noteArea = header;
    auto values = body.removeFromBottom(low ? 24 : 26).withTrimmedTop(2);
    waveform.setBounds(body);
    values.setX(values.getX() - 2);
    const auto valuesWidth = [&]
    {
        int w = 3;
        for (auto* v : { &start, &end, &loopStart, &loopEnd, &crossfade }) if (v->isVisible()) w += v->idealWidth();
        return w;
    };
    crossfade.setLabel("Crossfade");
    if (valuesWidth() + 3 * 10 > values.getWidth()) crossfade.setLabel("Fade");
    const int valueGap = juce::jlimit(2, 10, (values.getWidth() - valuesWidth()) / 3);
    for (auto* v : { &start, &end, &loopStart, &loopEnd, &crossfade })
    {
        if (!v->isVisible()) continue;
        place(values, *v, juce::jmin(values.getWidth(), v->idealWidth()), 22);
        values.removeFromLeft(v == &loopStart ? 3 : valueGap);
    }

    // Full words where there is room for them.
    auto bottom = area.removeFromTop(footerHeight);
    loopTail.setButtonText("Loop, then tail"); output.setLabel("Output"); robin.setLabel("Robin");
    const auto needed = [&]
    {
        int w = 4;
        for (auto* b : modes) w += b->idealWidth();
        for (auto* v : { &output, &choke, &robin, &voices, &bend }) w += v->idealWidth();
        return w;
    };
    if (needed() + 5 * 6 > bottom.getWidth()) { loopTail.setButtonText("Loop + tail"); output.setLabel("Out"); robin.setLabel("RR"); }
    const int gap = juce::jlimit(2, 20, (bottom.getWidth() - needed()) / 5);
    int modesWidth = 4;
    for (auto* b : modes) modesWidth += b->idealWidth();
    modesArea = bottom.removeFromLeft(modesWidth).withSizeKeepingCentre(modesWidth, 28);
    auto inner = modesArea.reduced(2);
    for (auto* b : modes) b->setBounds(inner.removeFromLeft(b->idealWidth()));
    for (auto* v : { &output, &choke, &robin, &voices, &bend }) { bottom.removeFromLeft(gap); place(bottom, *v, v->idealWidth(), 26); }
}

void SoundPanel::paint(juce::Graphics& g)
{
    g.fillAll(colours::base);
    g.setColour(juce::Colours::black);
    g.fillRect(0, 0, getWidth(), 1);
    if (empty)
    {
        g.setColour(colours::textDim); g.setFont(font(13.0f));
        g.drawText("Click a zone, or play a key, to edit its sound", getLocalBounds().reduced(48, 0), juce::Justification::centred, true);
        return;
    }
    g.setColour(missing ? colours::red : colours::text); g.setFont(font(nameSize, true));
    g.drawText(shortened(name, (float)nameArea.getWidth(), nameSize, true), nameArea, juce::Justification::centredLeft, false);
    g.setColour(colours::textDim); g.setFont(font(13.0f));
    g.drawText(number, numberArea, juce::Justification::centredLeft, false);
    if (folded && !enlarged) return;
    const juce::String note = "Envelope and filter: Size > Classic window";
    if (noteArea.getWidth() > textWidth(note, 12.0f)) { g.setFont(font(12.0f)); g.drawText(note, noteArea, juce::Justification::centredRight, false); }
    g.setFont(font(13.0f));
    g.drawText(shortened(waveName, (float)waveNameArea.getWidth(), 13.0f), waveNameArea, juce::Justification::centredLeft, false);
    g.setColour(colours::text); g.setFont(font(13.0f, true));
    g.drawText("Sample", waveNameArea.withX(waveform.getX()).withWidth(80), juce::Justification::centredLeft, false);
    g.setColour(colours::line);
    g.fillRect(margin, modesArea.getY() - 5, getWidth() - 2 * margin, 1);
    g.setColour(colours::well);
    g.fillRoundedRectangle(modesArea.toFloat(), 6.0f);
}
}
