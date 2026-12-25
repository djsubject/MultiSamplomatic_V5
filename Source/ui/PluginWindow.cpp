#include "PluginWindow.h"
#include "Settings.h"

namespace ui
{
namespace
{
    constexpr int minWidth = 680, minHeight = 460; // at 100 % scale
    struct WindowSize { const char* name; int width, height; };
    constexpr WindowSize sizes[] { { "Small", 820, 560 }, { "Medium", 1000, 680 }, { "Large", 1240, 780 } };
    constexpr int scales[] { 80, 100, 125, 150 };

    juce::Point<int> availableEditorSizeFor(const juce::Component& editor)
    {
        const auto& displays = juce::Desktop::getInstance().getDisplays();
        auto* display = editor.isShowing() ? displays.getDisplayForRect(editor.getScreenBounds())
                                           : displays.getDisplayForPoint(juce::Desktop::getMousePosition());
        const auto area = display != nullptr ? display->userArea : juce::Rectangle<int>(0, 0, 1920, 1080);
        // The host can apply a separate transform to the editor after construction.
        // Use the larger scale as a conservative bound, not their product.
        const float hostScale = juce::Component::getApproximateScaleFactorForComponent(&editor);
        const float dpi = juce::jmax(1.0f, juce::jmax(hostScale, display != nullptr ? (float)display->scale : 1.0f));
        return { juce::jmax(1, (int)std::floor((area.getWidth() - 32) / dpi)),
                 juce::jmax(1, (int)std::floor((area.getHeight() - 100) / dpi)) };
    }
}

PluginWindow::PluginWindow(MultiSamplomaticAudioProcessor& p) : AudioProcessorEditor(&p), view(p, theme)
{
    setLookAndFeel(&theme); // for the corner that resizes the window
    const juce::PropertiesFile prefs(settingsOptions());
    scale = (float)juce::jlimit(scales[0], std::end(scales)[-1], prefs.getIntValue("newScale", 100)) / 100.0f;
    view.onSizeMenu = [this](juce::Component& button) { showSizeMenu(button); };
    addAndMakeVisible(view);
    setResizable(true, true);
    applySize(prefs.getIntValue("newWidth", sizes[2].width), prefs.getIntValue("newHeight", sizes[2].height));
    startTimer(500);
}

PluginWindow::~PluginWindow()
{
    saveSize();
    setLookAndFeel(nullptr);
}

void PluginWindow::applySize(int width, int height)
{
    available = availableEditorSizeFor(*this);
    const int lowW = juce::jmin(available.x, juce::roundToInt(minWidth * scale)), lowH = juce::jmin(available.y, juce::roundToInt(minHeight * scale));
    preferred = { juce::jmax(lowW, width), juce::jmax(lowH, height) };
    const juce::ScopedValueSetter<bool> guard(sizing, true);
    setResizeLimits(lowW, lowH, available.x, available.y);
    setSize(juce::jmin(available.x, preferred.x), juce::jmin(available.y, preferred.y));
    resized(); // the scale can change without the size
}

void PluginWindow::resized()
{
    if (!sizing) preferred = { getWidth(), getHeight() };
    view.setTransform(juce::AffineTransform::scale(scale));
    view.setBounds(0, 0, (int)std::ceil((float)getWidth() / scale), (int)std::ceil((float)getHeight() / scale));
}

void PluginWindow::timerCallback()
{
    // The window was moved to another screen, or the resolution changed.
    if (isShowing() && !juce::ModifierKeys::getCurrentModifiersRealtime().isAnyMouseButtonDown() && availableEditorSizeFor(*this) != available)
        applySize(preferred.x, preferred.y);
}

void PluginWindow::saveSize()
{
    juce::PropertiesFile prefs(settingsOptions());
    prefs.setValue("newWidth", preferred.x);
    prefs.setValue("newHeight", preferred.y);
    prefs.setValue("newScale", juce::roundToInt(scale * 100.0f));
    prefs.saveIfNeeded();
}

void PluginWindow::showSizeMenu(juce::Component& button)
{
    constexpr int scaleIds = 100;
    juce::PopupMenu menu;
    menu.setLookAndFeel(&theme);
    menu.addSectionHeader("Window");
    for (int i = 0; i < (int)std::size(sizes); ++i)
        menu.addItem(i + 1, juce::String(sizes[i].name) + "  " + juce::String(sizes[i].width) + " x " + juce::String(sizes[i].height),
                     true, preferred == juce::Point<int>(sizes[i].width, sizes[i].height));
    menu.addSeparator();
    menu.addSectionHeader("Scale of text and controls");
    for (int s : scales) menu.addItem(scaleIds + s, juce::String(s) + " %", true, juce::roundToInt(scale * 100.0f) == s);
    juce::Component::SafePointer<PluginWindow> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&button), [safe](int result)
    {
        if (safe == nullptr || result == 0) return;
        if (result > scaleIds) { safe->scale = (float)(result - scaleIds) / 100.0f; safe->applySize(safe->preferred.x, safe->preferred.y); }
        else safe->applySize(sizes[result - 1].width, sizes[result - 1].height);
        safe->saveSize();
    });
}
}
