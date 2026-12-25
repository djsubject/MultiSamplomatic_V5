#include "Strip.h"
#include "Names.h"

namespace ui
{
namespace
{
    constexpr float textSize = 13.0f;
    int widthOf(const juce::String& text, bool bold = false) { return (int)std::ceil(textWidth(text, textSize, bold)) + 2; }
    juce::String octaveLabel(bool heard) { return heard ? "Middle C in these names, matched to the sound" : "Middle C in these names"; }
}

Strip::Strip()
{
    setOpaque(true);
    for (size_t i = 0; i < choices.size(); ++i)
    {
        choices[i] = std::make_unique<FlatButton>("C" + juce::String(numbers[i]), FlatButton::Style::segment);
        choices[i]->setCompact();
        choices[i]->setTooltip("Names count octaves in different ways. Choose what they call middle C, MIDI note 60");
        choices[i]->onClick = [this, i] { if (onOctave) onOctave(numbers[i]); };
        addChildComponent(*choices[i]);
    }
    addAndMakeVisible(closeButton);
    closeButton.setTooltip("Close this message");
    closeButton.onClick = [this] { close(); };
}

int Strip::say(const juce::String& strong, const juce::String& rest, bool problem)
{
    const bool wasOpen = isOpen();
    main = strong; more = rest; isProblem = problem; octaves = false;
    setTooltip(strong + rest);
    setTitle(strong + rest);
    resized();
    repaint();
    if (!wasOpen && onChange) onChange();
    return ++number;
}

void Strip::offerOctaves(int chosen, bool heard)
{
    octaves = true; matched = heard;
    for (size_t i = 0; i < choices.size(); ++i) choices[i]->setToggleState(numbers[i] == chosen, juce::dontSendNotification);
    resized();
    repaint();
}

void Strip::close()
{
    if (!isOpen()) return;
    main = {}; more = {};
    if (onChange) onChange();
}

void Strip::resized()
{
    auto area = getLocalBounds().withTrimmedTop(1).reduced(6, 0).withTrimmedLeft(6);
    closeButton.setBounds(area.removeFromRight(28).withSizeKeepingCentre(28, 26));
    area.removeFromRight(8);
    for (auto& c : choices) c->setVisible(octaves);
    labelArea = choiceArea = {};
    if (octaves)
    {
        int width = 4;
        for (auto& c : choices) width += c->idealWidth();
        choiceArea = area.removeFromRight(width).withSizeKeepingCentre(width, 26);
        auto inner = choiceArea.reduced(2);
        for (auto& c : choices) c->setBounds(inner.removeFromLeft(c->idealWidth()));
        area.removeFromRight(8);
        // The message is more important than the label, and the buttons explain themselves in the hint.
        const int needed = widthOf(main, true) + widthOf(more) + 12;
        for (const bool heard : { matched, false })
            if (const int label = widthOf(octaveLabel(heard)); labelArea.isEmpty() && area.getWidth() - label >= needed) labelArea = area.removeFromRight(label);
        area.removeFromRight(12);
    }
    textArea = area;
}

void Strip::paint(juce::Graphics& g)
{
    g.fillAll(colours::base);
    g.setColour(juce::Colours::black);
    g.fillRect(0, 0, getWidth(), 1);
    if (!choiceArea.isEmpty()) { g.setColour(colours::well); g.fillRoundedRectangle(choiceArea.toFloat(), 6.0f); }
    auto area = textArea;
    g.setColour(isProblem ? colours::red : colours::text);
    g.setFont(font(textSize, true));
    g.drawText(main, area.removeFromLeft(juce::jmin(area.getWidth(), widthOf(main, true))), juce::Justification::centredLeft, true);
    g.setColour(colours::textSoft);
    g.setFont(font(textSize));
    g.drawText(more, area, juce::Justification::centredLeft, true);
    if (labelArea.isEmpty()) return;
    g.setColour(colours::textDim);
    g.drawText(octaveLabel(matched && labelArea.getWidth() >= widthOf(octaveLabel(true))), labelArea, juce::Justification::centredRight, false);
}
}
