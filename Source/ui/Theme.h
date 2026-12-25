#pragma once
#include <JuceHeader.h>

namespace ui
{
// One dark palette. Colour marks state only: teal for selected or active, amber for loop and solo,
// red for muted or missing.
namespace colours
{
    const juce::Colour well { 0xff131518 }, base { 0xff1b1e22 }, raised { 0xff262a30 }, strong { 0xff323840 }, line { 0xff2c3137 };
    const juce::Colour text { 0xffeceef0 }, textSoft { 0xffb0b7bf }, textDim { 0xff8b939d };
    const juce::Colour accent { 0xff45d3bc }, amber { 0xffecb654 }, red { 0xfff27a70 };
}

// Inter is embedded so that the window looks the same on every computer. Sizes are em heights in pixels.
juce::Font font(float size, bool semiBold = false);

// The CPU load of a menu item, 0-4, as the text at its right. Theme draws it as small bars.
juce::String loadMarks(int load);

// Menus in the style of the window.
class Theme final : public juce::LookAndFeel_V4
{
public:
    Theme();
    juce::Font getPopupMenuFont() override { return font(13.0f); }
    void drawPopupMenuBackgroundWithOptions(juce::Graphics&, int width, int height, const juce::PopupMenu::Options&) override;
    int getPopupMenuBorderSizeWithOptions(const juce::PopupMenu::Options&) override { return 6; }
    void drawPopupMenuItem(juce::Graphics&, const juce::Rectangle<int>&, bool isSeparator, bool isActive, bool isHighlighted, bool isTicked, bool hasSubMenu,
                           const juce::String& text, const juce::String& shortcut, const juce::Drawable* icon, const juce::Colour* textColour) override;
    void drawPopupMenuSectionHeader(juce::Graphics&, const juce::Rectangle<int>&, const juce::String&) override;
    void drawCallOutBoxBackground(juce::CallOutBox&, juce::Graphics&, const juce::Path&, juce::Image&) override;
    int getCallOutBoxBorderSize(const juce::CallOutBox&) override { return 16; }
    void drawCornerResizer(juce::Graphics&, int width, int height, bool over, bool dragging) override;
};
}
