#include "Live.h"
#include "Names.h"

namespace ui
{
namespace
{
    juce::String voicesText(int count) { return count == 1 ? "voice" : "voices"; }
}

LiveBar::LiveBar(Processor& p) : processor(p)
{
    setName("Live status");
    setOpaque(true);
    for (size_t i = 0; i < triggers.size(); ++i) triggers[i] = processor.slotTriggerCount[i].load();
    lastPlayed = processor.lastMidiTriggeredSlot.load();
    stop.setTextSize(15.0f);
    stop.setTriggeredOnMouseDown(true); // in a hurry
    stop.setTooltip("Fades out everything that sounds, also notes held by the pedal, loops and one-shot sounds");
    stop.onClick = [this] { processor.stopAllNotes(); };
    addAndMakeVisible(stop);
}

float LiveBar::largeSize() const { return getWidth() < 900 ? 19.0f : 24.0f; }

void LiveBar::update()
{
    int sounds = 0, missing = 0;
    for (int i = 0; i < Processor::numSlots; ++i)
    {
        const auto sample = std::atomic_load(&processor.getSlot(i).sample);
        const auto now = processor.slotTriggerCount[(size_t)i].load(std::memory_order_relaxed);
        if (std::exchange(triggers[(size_t)i], now) != now) lastPlayed = i;
        if (!sample) continue;
        ++sounds;
        missing += sample->audio.getNumSamples() == 0;
    }
    juce::String name;
    if (lastPlayed >= 0) name = juce::File(processor.getSamplePath(lastPlayed)).getFileNameWithoutExtension();
    const int playing = processor.voiceCount.load();

    std::array<Text, count> now;
    now[kit] = { missing > 0 ? juce::String(missing) + (missing == 1 ? " file missing" : " files missing") : sounds > 0 ? "Ready" : "No sounds",
                 juce::String(sounds - missing) + " of " + juce::String(sounds) + (sounds == 1 ? " sound loaded" : " sounds loaded"),
                 missing > 0 || sounds == 0 ? colours::red : colours::accent };
    now[voices] = { juce::String(playing), voicesText(playing), colours::text };
    now[pedal] = { processor.sustainPedalDown.load() ? "Down" : "Up", "sustain pedal", colours::text };
    now[played] = { name.isEmpty() ? juce::String::charToString(0x2013) : name, "last played", colours::text };
    const bool widthsChanged = !(now[kit] == texts[kit]);
    for (size_t i = 0; i < count; ++i)
        if (!(std::exchange(texts[i], now[i]) == now[i])) repaint(areas[i]);
    if (widthsChanged) { resized(); repaint(); }
}

void LiveBar::resized()
{
    const bool narrow = getWidth() < 900;
    const int gap = narrow ? 24 : 40;
    auto area = getLocalBounds().withTrimmedBottom(1).reduced(24, 0);
    const int stopWidth = stop.idealWidth() + 12;
    stop.setBounds(area.removeFromRight(stopWidth).withSizeKeepingCentre(stopWidth, 44));
    area.removeFromRight(gap);
    // Changing numbers must not move their neighbours, so each has room for its longest text.
    const auto width = [&](const juce::String& value, const juce::String& caption)
    { return (int)std::ceil(juce::jmax(textWidth(value, largeSize(), true), textWidth(caption, 13.0f))) + 4; };
    const int widths[] { width(texts[kit].value, texts[kit].caption), width("64", "voices"), width("Down", "sustain pedal") };
    for (size_t i = 0; i < std::size(widths); ++i)
    {
        areas[i] = area.removeFromLeft(widths[i]);
        area.removeFromLeft(gap);
    }
    areas[played] = area;
}

void LiveBar::paint(juce::Graphics& g)
{
    g.fillAll(colours::base);
    g.setColour(juce::Colours::black);
    g.fillRect(0, 0, getWidth(), 1);
    const int valueHeight = (int)std::ceil(largeSize() * 1.2f), captionHeight = 18;
    for (size_t i = 0; i < count; ++i)
    {
        if (areas[i].getWidth() < 16 || !g.clipRegionIntersects(areas[i])) continue;
        auto area = areas[i].withSizeKeepingCentre(areas[i].getWidth(), valueHeight + captionHeight);
        g.setColour(texts[i].colour); g.setFont(font(largeSize(), true));
        g.drawText(i == played ? shortened(texts[i].value, (float)area.getWidth(), largeSize(), true) : texts[i].value,
                   area.removeFromTop(valueHeight), juce::Justification::centredLeft, false);
        g.setColour(colours::textDim); g.setFont(font(13.0f));
        g.drawText(texts[i].caption, area, juce::Justification::centredLeft, false);
    }
}

//==============================================================================
PlayingStatus::PlayingStatus(Processor& p) : processor(p)
{
    setName("Playing status");
    setTooltip("Voices playing now, and the sustain pedal");
}

int PlayingStatus::idealWidth() const
{
    return (int)std::ceil(textWidth("64", 13.0f) + textWidth(" voices", 13.0f) + 14.0f + textWidth("Pedal", 13.0f)) + 16;
}

void PlayingStatus::update()
{
    const int count = processor.voiceCount.load();
    const bool down = processor.sustainPedalDown.load();
    if (std::exchange(voices, count) != count) repaint();
    if (std::exchange(pedal, down) != down) repaint();
}

void PlayingStatus::paint(juce::Graphics& g)
{
    auto area = getLocalBounds().toFloat();
    const float number = textWidth("64", 13.0f), word = textWidth(" voices", 13.0f) + 14.0f;
    g.setFont(font(13.0f));
    g.setColour(colours::text);
    g.drawText(juce::String(voices), area.removeFromLeft(number), juce::Justification::centredRight, false);
    g.setColour(colours::textDim);
    g.drawText(" " + voicesText(voices), area.removeFromLeft(word), juce::Justification::centredLeft, false);
    g.drawText("Pedal", area, juce::Justification::centredLeft, false);
    g.setColour(pedal ? colours::accent : colours::strong);
    g.fillEllipse(area.getX() + textWidth("Pedal", 13.0f) + 7.0f, area.getCentreY() - 3.5f, 7.0f, 7.0f);
}
}
