#include "Theme.h"
#include <UiFonts.h>

namespace ui
{
namespace
{
    // Kept for as long as JUCE itself: fonts must not outlive its typeface cache.
    struct Faces final : public juce::DeletedAtShutdown
    {
        juce::Typeface::Ptr regular = juce::Typeface::createSystemTypefaceFor(UiFonts::InterRegular_ttf, UiFonts::InterRegular_ttfSize);
        juce::Typeface::Ptr semiBold = juce::Typeface::createSystemTypefaceFor(UiFonts::InterSemiBold_ttf, UiFonts::InterSemiBold_ttfSize);
        ~Faces() override { clearSingletonInstance(); }
        JUCE_DECLARE_SINGLETON_SINGLETHREADED_MINIMAL_INLINE(Faces)
    };
}

juce::Font font(float size, bool semiBold)
{
    auto& faces = *Faces::getInstance();
    return juce::Font(juce::FontOptions(semiBold ? faces.semiBold : faces.regular).withPointHeight(size));
}

Theme::Theme()
{
    setColour(juce::PopupMenu::backgroundColourId, colours::raised);
    setColour(juce::PopupMenu::textColourId, colours::text);
    setColour(juce::PopupMenu::headerTextColourId, colours::textDim);
    setColour(juce::PopupMenu::highlightedBackgroundColourId, colours::strong);
    setColour(juce::PopupMenu::highlightedTextColourId, colours::text);
    setColour(juce::TextEditor::backgroundColourId, colours::well);
    setColour(juce::TextEditor::textColourId, colours::text);
    setColour(juce::TextEditor::highlightColourId, colours::accent.withAlpha(0.35f));
    setColour(juce::TextEditor::highlightedTextColourId, colours::text);
    setColour(juce::TextEditor::outlineColourId, colours::accent);
    setColour(juce::TextEditor::focusedOutlineColourId, colours::accent);
    setColour(juce::CaretComponent::caretColourId, colours::accent);
    setColour(juce::ScrollBar::thumbColourId, colours::strong);
}

void Theme::drawPopupMenuBackgroundWithOptions(juce::Graphics& g, int width, int height, const juce::PopupMenu::Options&)
{
    g.fillAll(colours::raised);
    g.setColour(colours::strong);
    g.drawRect(0, 0, width, height);
}

void Theme::drawPopupMenuSectionHeader(juce::Graphics& g, const juce::Rectangle<int>& area, const juce::String& name)
{
    g.setColour(colours::textDim);
    g.setFont(font(12.0f));
    g.drawText(name, area.reduced(12, 0), juce::Justification::centredLeft, true);
}

void Theme::drawCallOutBoxBackground(juce::CallOutBox&, juce::Graphics& g, const juce::Path& path, juce::Image&)
{
    g.setColour(colours::raised); g.fillPath(path);
    g.setColour(juce::Colours::black); g.strokePath(path, juce::PathStrokeType(1.0f));
}

void Theme::drawCornerResizer(juce::Graphics& g, int width, int height, bool over, bool dragging)
{
    g.setColour(over || dragging ? colours::textSoft : colours::textDim.withAlpha(0.6f));
    const auto w = (float)width - 3.0f, h = (float)height - 3.0f;
    for (float offset : { 4.0f, 8.0f }) g.drawLine(w - offset, h, w, h - offset, 1.2f);
}
}
