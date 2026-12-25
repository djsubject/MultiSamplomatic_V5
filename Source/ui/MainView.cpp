#include "MainView.h"
#include "../PluginEditor.h"

namespace ui
{
namespace
{
    constexpr int topHeight = 48, bottomHeight = 36;
    constexpr int framesPerSecond = 20;
    constexpr int narrowWindow = 900, mediumWindow = 1040; // below this the list is hidden, or narrower

    void styleLabel(juce::Label& label, const juce::String& text, juce::Font f, juce::Colour colour)
    {
        label.setText(text, juce::dontSendNotification);
        label.setFont(f);
        label.setColour(juce::Label::textColourId, colour);
        label.setBorderSize({});
        label.setMinimumHorizontalScale(1.0f);
        label.setInterceptsMouseClicks(false, false);
    }
}

MainView::Placeholder::Placeholder()
{
    addAndMakeVisible(classic);
}

void MainView::Placeholder::resized()
{
    classic.setBounds(getLocalBounds().withSizeKeepingCentre(classic.idealWidth(), 30).translated(0, 48));
}

void MainView::Placeholder::paint(juce::Graphics& g)
{
    g.fillAll(colours::well);
    auto area = getLocalBounds().withSizeKeepingCentre(getWidth() - 32, 60).translated(0, -16);
    g.setColour(colours::text); g.setFont(font(20.0f, true));
    g.drawText("The live view will be here", area.removeFromTop(32), juce::Justification::centred, true);
    g.setColour(colours::textSoft); g.setFont(font(13.0f));
    g.drawText("This window is a preview. Until it is finished, use the map or the classic window.", area.removeFromTop(24), juce::Justification::centred, true);
}

MainView::MainView(MultiSamplomaticAudioProcessor& p, juce::LookAndFeel& lookAndFeel) : processor(p), theme(lookAndFeel)
{
    setLookAndFeel(&theme);
    setWantsKeyboardFocus(true);
    filterChanges = processor.filterChangeSerial.load();
    setOpaque(true);

    styleLabel(pitchLabel, "Pitch", font(13.0f), colours::textDim);
    styleLabel(masterLabel, "Master", font(13.0f), colours::textDim);
    styleLabel(hint, {}, font(12.5f), colours::textDim);
    hint.setJustificationType(juce::Justification::centred);
    for (auto* c : { &pitchLabel, &hint, &masterLabel }) addAndMakeVisible(c);

    undoButton.setTooltip("Undo (Ctrl+Z)");
    redoButton.setTooltip("Redo (Ctrl+Shift+Z)");
    mapButton.setTooltip("Which key plays what");
    mixerButton.setTooltip("Compare levels, outputs and groups of all sounds");
    liveButton.setTooltip("For the stage: large status, nothing to change by accident");
    followButton.setTooltip("Playing a key selects its sound");
    sizeButton.setTooltip("Window size and scale");
    masterBar.setTooltip("Master level (CC 7). Shift is fine, Ctrl-click resets");
    masterValue.setTooltip("Master level (CC 7). Double-click to type");
    masterPan.setTooltip("Master pan (CC 10). Double-click to type");
    pitchButton.showArrow();
    pitchButton.setTextColour(colours::text);
    addButton.setTooltip("Choose files, or take the selected items from REAPER. Files can also be dropped on the map");
    addButton.showArrow();
    kitButton.setTooltip("Kit: open, save, locate missing files");
    kitButton.showArrow();
    missingButton.setTooltip("Choose a folder to look for the files that have moved");
    missingButton.setTextColour(colours::red);
    for (juce::Component* c : std::initializer_list<juce::Component*> { &kitButton, &addButton, &undoButton, &redoButton, &mapButton, &mixerButton, &liveButton, &keyMap, &panel, &soundList, &placeholder,
                                                                       &pitchButton, &followButton, &sizeButton, &masterBar, &masterValue, &masterPan })
        addAndMakeVisible(c);
    addChildComponent(strip);
    addChildComponent(missingButton);

    undoButton.onClick = [this] { undoOrRedo(false); };
    redoButton.onClick = [this] { undoOrRedo(true); };
    mapButton.onClick = [this] { showPage(Page::map); };
    mixerButton.onClick = [this] { showPage(Page::mixer); };
    liveButton.onClick = [this] { showPage(Page::live); };
    placeholder.classic.onClick = [this] { if (onClassicWindow) onClassicWindow(); };
    sizeButton.onClick = [this] { if (onSizeMenu) onSizeMenu(sizeButton); };
    pitchButton.onClick = [this] { showPitchModeMenu(processor, pitchButton, [this] { refresh(); }, &theme); };
    followButton.onClick = [this]
    {
        processor.recordUndoState();
        processor.midiFollowSelection.store(!processor.midiFollowSelection.load());
        processor.notifyStateChanged();
        refresh();
    };

    for (auto* s : { &masterBar, &masterValue })
    {
        s->textFromValueFunction = [](double v) { return juce::String(juce::roundToInt(v)) + " %"; };
        s->valueFromTextFunction = [](const juce::String& t) { return t.retainCharacters("0123456789.").getDoubleValue(); };
        s->onEdit = [this, s](bool newGesture)
        {
            const float v = (float)s->getValue() / 100.0f;
            if (juce::exactlyEqual(v, processor.masterVolume.load())) return;
            if (newGesture) processor.recordMasterUndoState(1);
            processor.editMasterFromUI(1, v);
            refresh();
        };
    }
    masterPan.textFromValueFunction = [](double v) { return textOf(Value::pan, v / 100.0); };
    masterPan.valueFromTextFunction = [](const juce::String& t) { return 100.0 * fromText(Value::pan, t).value_or(0.0); };
    masterPan.onEdit = [this](bool newGesture)
    {
        const float v = (float)masterPan.getValue() / 100.0f;
        if (juce::exactlyEqual(v, processor.masterPan.load())) return;
        if (newGesture) processor.recordMasterUndoState(2);
        processor.editMasterFromUI(2, v);
        refresh();
    };

    kitButton.onClick = [this] { kits.showMenu(kitButton); };
    missingButton.onClick = [this] { kits.chooseSearchFolder(); };
    addButton.onClick = [this] { showAddMenu(addButton); };
    keyMap.onAdd = [this](juce::Component& button) { showAddMenu(button); };
    sounds.onFileAction = [this](Sounds::FileAction action, int slot) { kits.act(action, slot); };
    adding.onAdded = kits.onNewSounds = reaper.onAdded = [this] { newSoundsShown(); };
    strip.onChange = [this] { strip.setVisible(strip.isOpen()); resized(); };
    panel.onChange = [this] { refresh(); };
    soundList.onChange = [this] { refresh(); };
    panel.onFold = [this] { resized(); };

    showPage(Page::map);
    shownPitchMode = processor.getPitchMode() - 1; // forces the first text
    refresh();
    startTimerHz(framesPerSecond);
}

void MainView::showPage(Page p)
{
    page = p;
    panel.setEnlarged(false);
    mapButton.setToggleState(p == Page::map, juce::dontSendNotification);
    mixerButton.setToggleState(p == Page::mixer, juce::dontSendNotification);
    liveButton.setToggleState(p == Page::live, juce::dontSendNotification);
    placeholder.setVisible(p == Page::live);
    soundList.showValue({}, false); // these belong to the panel
    soundList.showMixer(p == Page::mixer);
    panel.setVisible(p == Page::map);
    resized();
}

void MainView::undoOrRedo(bool redo)
{
    sounds.endDrag(); // or the drag would go on from values that are no longer there
    if (redo) processor.redo(); else processor.undo();
    refresh();
}

void MainView::newSoundsShown()
{
    soundList.endSearch(); // it could hide them
    if (panel.isEnlarged()) { panel.setEnlarged(false); resized(); }
    refresh();
}

void MainView::showAddMenu(juce::Component& target)
{
    juce::PopupMenu menu;
    menu.setLookAndFeel(&theme);
    juce::PopupMenu::Item files("Choose files" + juce::String::charToString(0x2026));
    files.itemID = 1;
    files.shortcutKeyDescription = "placed by note, if known";
    menu.addItem(files);
    menu.addItem(2, "From REAPER: selected items", !reaper.isAnyWaiting());
    menu.addSeparator();
    menu.addSectionHeader("Or drop files straight onto the map");
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&target), [safe = SafePointer<MainView>(this)](int result)
    {
        if (safe == nullptr) return;
        if (result == 1) safe->adding.chooseFiles();
        else if (result == 2) safe->reaper.request();
    });
}

std::optional<juce::Point<float>> MainView::pointOnMap(int x, int y) const
{
    if (!keyMap.isVisible()) return {};
    return keyMap.getLocalPoint(this, juce::Point<int>(x, y).toFloat());
}

bool MainView::isInterestedInFileDrag(const juce::StringArray& files) { return page != Page::live && adding.accepts(files); }

void MainView::fileDragMove(const juce::StringArray& files, int x, int y) { adding.dragOver(files, pointOnMap(x, y)); }

void MainView::filesDropped(const juce::StringArray& files, int x, int y)
{
    adding.drop(files, pointOnMap(x, y));
    grabKeyboardFocus();
}

bool MainView::keyPressed(const juce::KeyPress& key)
{
    const auto mods = key.getModifiers();
    if (mods.isCtrlDown() && !mods.isAltDown() && (key.getKeyCode() == 'Z' || key.getKeyCode() == 'z'))
    {
        undoOrRedo(mods.isShiftDown()); // consumed even with nothing to undo, so that the host does not undo instead
        return true;
    }
    if (key == juce::KeyPress::escapeKey) return keyMap.cancelGesture() || panel.cancelGesture() || soundList.cancelGesture();
    if (key == juce::KeyPress::deleteKey && (keyMap.isVisible() || page == Page::mixer)) { sounds.remove(sounds.selected()); refresh(); return true; }
    if (page == Page::live) return false;
    const bool commandOnly = mods.isCtrlDown() && !mods.isAltDown() && !mods.isShiftDown();
    if (commandOnly && (key.getKeyCode() == 'A' || key.getKeyCode() == 'a')) { sounds.select(sounds.found()); refresh(); return true; }
    if (commandOnly && (key.getKeyCode() == 'F' || key.getKeyCode() == 'f') && soundList.isVisible()) { soundList.startSearch(); return true; }
    if (key == juce::KeyPress::upKey || key == juce::KeyPress::downKey) { sounds.step(key == juce::KeyPress::upKey ? -1 : 1); refresh(); return true; }
    return false;
}

// REAPER's import scripts read the slot from a file. With nothing selected they get an empty slot,
// so that they do not replace a sound. Written only after the selection has settled.
void MainView::shareActiveSlot()
{
    if (reaper.isAnyWaiting()) { activeSlot = -1; return; } // it needs another slot
    int slot = sounds.focused();
    if (slot < 0) for (slot = 0; slot < Processor::numSlots && sounds.exists(slot);) ++slot;
    if (slot >= Processor::numSlots) return;
    if (std::exchange(activeSlot, slot) != slot) activeSlotAge = 0;
    if (activeSlotAge <= framesPerSecond / 5 && ++activeSlotAge > framesPerSecond / 5) publishActiveSlot(slot);
}

// Everything here can also change from outside: automation, MIDI, undo or another project state.
void MainView::refresh()
{
    undoButton.setEnabled(processor.canUndo());
    redoButton.setEnabled(processor.canRedo());
    followButton.setToggleState(processor.midiFollowSelection.load(), juce::dontSendNotification);
    masterBar.show(100.0 * processor.masterVolume.load());
    masterValue.show(100.0 * processor.masterVolume.load());
    masterPan.show(100.0 * processor.masterPan.load());
    sounds.prune();
    adding.update();
    kits.update();
    const auto missingText = kits.missing() > 0 ? juce::String(kits.missing()) + " missing, locate" : juce::String();
    kitButton.setDot(kits.isChanged());
    if (kitButton.getButtonText() != kits.name() || missingButton.getButtonText() != missingText)
    {
        kitButton.setButtonText(kits.name());
        missingButton.setButtonText(missingText);
        resized();
    }
    if (page == Page::map) { panel.update(); showValueInList(); }
    if (soundList.isVisible()) soundList.update(); // first, because its search dims zones on the map
    if (keyMap.isVisible()) keyMap.update();
    if (processor.getPitchMode() != shownPitchMode || processor.getActivePitchMode() != shownActivePitchMode)
    {
        shownPitchMode = processor.getPitchMode();
        shownActivePitchMode = processor.getActivePitchMode();
        const auto mode = describePitchMode(processor);
        pitchButton.setButtonText(mode.name);
        pitchButton.setTitle("Pitch mode: " + mode.name);
        pitchButton.setTooltip(mode.details.replaceCharacter('\n', ' '));
        resized();
    }
}

// In a window without a list it appears next to the map only while something is being changed.
void MainView::showValueInList()
{
    if (panel.isEnlarged()) { soundList.showValue({}, false); return; }
    const bool hasList = getWidth() >= narrowWindow;
    const auto value = panel.valueInUse(hasList);
    soundList.showValue(value, !hasList && value.has_value());
    if (hasList) return;
    if (value) soundList.setBounds(keyMap.getBounds().withWidth(juce::jmin(240, keyMap.getWidth() / 2)));
    soundList.setVisible(value.has_value());
}

juce::String MainView::hintUnderMouse() const
{
    auto* c = juce::Desktop::getInstance().getMainMouseSource().getComponentUnderMouse();
    if (c == nullptr || !isParentOf(c)) return {};
    for (; c != nullptr && c != this; c = c->getParentComponent())
        if (auto* client = dynamic_cast<juce::TooltipClient*>(c)) return client->getTooltip();
    return {};
}

void MainView::timerCallback()
{
    if (!isShowing()) return;
    // Playing never takes the selection away from something that is being changed with the mouse.
    sounds.follow(processor.midiFollowSelection.load() && page != Page::live && !panel.isTyping() && !soundList.isBusy()
                  && (keyMap.isPlaying() || !juce::ModifierKeys::getCurrentModifiersRealtime().isAnyMouseButtonDown()));
    // The project has changed when a MIDI controller has moved a filter or the master.
    if (const auto now = processor.filterChangeSerial.load(); std::exchange(filterChanges, now) != now) processor.notifyStateChanged();
    reaper.update();
    refresh();
    shareActiveSlot();
    hint.setText(hintUnderMouse(), juce::dontSendNotification);
}

void MainView::paint(juce::Graphics& g)
{
    g.fillAll(colours::base);
    g.setColour(juce::Colours::black);
    g.fillRect(0, getHeight() - bottomHeight, getWidth(), 1);
    g.setColour(colours::well);
    g.fillRoundedRectangle(pagesArea.toFloat(), 7.0f);
}

void MainView::resized()
{
    auto area = getLocalBounds();
    auto top = area.removeFromTop(topHeight).reduced(12, 0);
    auto bottom = area.removeFromBottom(bottomHeight).withTrimmedTop(1);
    strip.setBounds(area.withTop(area.getBottom() - Strip::height)); // on the map page, above the panel
    placeholder.setBounds(strip.isOpen() ? area.withTrimmedBottom(Strip::height) : area);
    keyMap.setVisible(page == Page::map && !panel.isEnlarged());
    soundList.setVisible(page == Page::mixer || (keyMap.isVisible() && getWidth() >= narrowWindow));
    if (page == Page::mixer) soundList.setBounds(placeholder.getBounds());
    else if (soundList.isVisible()) soundList.setBounds(area.removeFromLeft(getWidth() < mediumWindow ? 190 : 232));
    const int panelHeight = panel.idealHeight(getHeight());
    panel.setBounds(panel.isEnlarged() ? area : area.removeFromBottom(panelHeight));
    if (page == Page::map && strip.isOpen())
    {
        if (panel.isEnlarged()) panel.setBounds(panel.getBounds().withTrimmedBottom(Strip::height));
        else strip.setBounds(area.removeFromBottom(Strip::height));
    }
    if (keyMap.isVisible()) keyMap.setBounds(area);

    const auto place = [](juce::Rectangle<int>& row, juce::Component& c, int width, int height, bool fromRight = false)
    {
        c.setBounds((fromRight ? row.removeFromRight(width) : row.removeFromLeft(width)).withSizeKeepingCentre(width, height));
    };
    const auto labelWidth = [](const juce::Label& l) { return juce::GlyphArrangement::getStringWidthInt(l.getFont(), l.getText()) + 2; };

    FlatButton* pages[] { &mapButton, &mixerButton, &liveButton };
    int pagesWidth = 4;
    for (auto* b : pages) pagesWidth += b->idealWidth();
    pagesArea = juce::Rectangle<int>(pagesWidth, 30).withCentre({ getWidth() / 2, topHeight / 2 });
    auto inner = pagesArea.reduced(2);
    for (auto* b : pages) b->setBounds(inner.removeFromLeft(b->idealWidth()));

    // A long kit name gives way to everything else.
    missingButton.setVisible(kits.missing() > 0 && page != Page::live);
    const int missingWidth = missingButton.isVisible() ? missingButton.idealWidth() + 4 : 0;
    top = top.withLeft(4); // the text of the name starts at the edge, not its button
    const int roomForName = pagesArea.getX() - 12 - top.getX() - missingWidth - 12 - undoButton.idealWidth() - 4 - redoButton.idealWidth();
    place(top, kitButton, juce::jlimit(60, juce::jmax(60, juce::jmin(320, roomForName)), kitButton.idealWidth()), 32);
    if (missingButton.isVisible()) { top.removeFromLeft(4); place(top, missingButton, missingWidth - 4, 28); }
    addButton.setVisible(page != Page::live);
    place(top, addButton, addButton.idealWidth(), 30, true);
    top.removeFromLeft(12);
    place(top, undoButton, undoButton.idealWidth(), 28);
    top.removeFromLeft(4);
    place(top, redoButton, redoButton.idealWidth(), 28);

    // The right end stays clear of the corner that resizes the window.
    bottom.removeFromLeft(12); bottom.removeFromRight(20);
    place(bottom, sizeButton, sizeButton.idealWidth(), 28, true);
    bottom.removeFromRight(8);
    place(bottom, masterPan, 52, 22, true);
    bottom.removeFromRight(4);
    place(bottom, masterValue, 48, 22, true);
    bottom.removeFromRight(8);
    place(bottom, masterBar, 96, 20, true);
    bottom.removeFromRight(8);
    place(bottom, masterLabel, labelWidth(masterLabel), 20, true);
    bottom.removeFromRight(12);

    place(bottom, pitchLabel, labelWidth(pitchLabel), 20);
    bottom.removeFromLeft(4);
    const int followWidth = followButton.idealWidth();
    place(bottom, pitchButton, juce::jlimit(60, juce::jmax(60, bottom.getWidth() - followWidth - 8), pitchButton.idealWidth()), 28);
    bottom.removeFromLeft(8);
    place(bottom, followButton, followWidth, 28);
    bottom.removeFromLeft(12);
    hint.setBounds(bottom);
    hint.setVisible(bottom.getWidth() >= 140);
    repaint();
}
}
