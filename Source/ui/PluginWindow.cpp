#include "PluginWindow.h"
#include "../PluginEditor.h"

namespace ui
{
namespace
{
    constexpr int minWidth = 680, minHeight = 460; // at 100 % scale
    struct WindowSize { const char* name; int width, height; };
    constexpr WindowSize sizes[] { { "Small", 820, 560 }, { "Medium", 1000, 680 }, { "Large", 1240, 780 } };
    constexpr int scales[] { 80, 100, 125, 150 };
}

PluginWindow::PluginWindow(MultiSamplomaticAudioProcessor& p) : AudioProcessorEditor(&p), sampler(p)
{
    open(juce::PropertiesFile(layoutOptions()).getBoolValue("newInterface", false));
}

PluginWindow::~PluginWindow() { closeContent(); }

void PluginWindow::closeContent()
{
    stopTimer();
    if (view) saveSize();
    const juce::ScopedValueSetter<bool> guard(sizing, true);
    setConstrainer(nullptr); // it may belong to the classic window
    view.reset();
    classic.reset();
}

void PluginWindow::open(bool useNewInterface)
{
    closeContent();
    // The corner for resizing is a child of the window, so it needs the theme here.
    setLookAndFeel(useNewInterface ? &theme : nullptr);
    if (!useNewInterface)
    {
        auto editor = std::make_unique<MultiSamplomaticAudioProcessorEditor>(sampler);
        editor->onShowNewWindow = [this] { switchTo(true); };
        classic = std::move(editor);
        setResizable(true, false); // the classic window brings its own corner
        setConstrainer(classic->getConstrainer());
        addAndMakeVisible(*classic);
        setSize(classic->getWidth(), classic->getHeight());
        return;
    }
    juce::PropertiesFile prefs(layoutOptions());
    scale = (float)juce::jlimit(scales[0], std::end(scales)[-1], prefs.getIntValue("newScale", 100)) / 100.0f;
    view = std::make_unique<MainView>(sampler, theme);
    view->onSizeMenu = [this](juce::Component& button) { showSizeMenu(button); };
    view->onClassicWindow = [this] { switchTo(false); };
    addAndMakeVisible(*view);
    setResizable(true, true);
    applySize(prefs.getIntValue("newWidth", sizes[2].width), prefs.getIntValue("newHeight", sizes[2].height));
    startTimer(500);
}

void PluginWindow::switchTo(bool useNewInterface)
{
    // Called from a control of the interface that is about to be deleted.
    juce::Component::SafePointer<PluginWindow> safe(this);
    juce::MessageManager::callAsync([safe, useNewInterface]
    {
        if (safe == nullptr) return;
        { juce::PropertiesFile prefs(layoutOptions()); prefs.setValue("newInterface", useNewInterface); prefs.saveIfNeeded(); }
        safe->open(useNewInterface);
        if (safe->view) safe->view->grabKeyboardFocus(); else safe->classic->grabKeyboardFocus();
    });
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
    if (classic) { classic->setBounds(getLocalBounds()); return; }
    if (!view) return;
    if (!sizing) preferred = { getWidth(), getHeight() };
    view->setTransform(juce::AffineTransform::scale(scale));
    view->setBounds(0, 0, (int)std::ceil((float)getWidth() / scale), (int)std::ceil((float)getHeight() / scale));
}

void PluginWindow::childBoundsChanged(juce::Component* child)
{
    // The classic window resizes itself, for example when its layout is changed.
    if (child != nullptr && child == classic.get() && !sizing) setSize(child->getWidth(), child->getHeight());
}

void PluginWindow::timerCallback()
{
    // The window was moved to another screen, or the resolution changed.
    if (isShowing() && !juce::ModifierKeys::getCurrentModifiersRealtime().isAnyMouseButtonDown() && availableEditorSizeFor(*this) != available)
        applySize(preferred.x, preferred.y);
}

void PluginWindow::saveSize()
{
    juce::PropertiesFile prefs(layoutOptions());
    prefs.setValue("newWidth", preferred.x);
    prefs.setValue("newHeight", preferred.y);
    prefs.setValue("newScale", juce::roundToInt(scale * 100.0f));
    prefs.saveIfNeeded();
}

void PluginWindow::showSizeMenu(juce::Component& button)
{
    constexpr int scaleIds = 100, classicId = 1000;
    juce::PopupMenu menu;
    menu.setLookAndFeel(&theme);
    menu.addSectionHeader("Window");
    for (int i = 0; i < (int)std::size(sizes); ++i)
        menu.addItem(i + 1, juce::String(sizes[i].name) + "  " + juce::String(sizes[i].width) + " x " + juce::String(sizes[i].height),
                     true, preferred == juce::Point<int>(sizes[i].width, sizes[i].height));
    menu.addSeparator();
    menu.addSectionHeader("Scale of text and controls");
    for (int s : scales) menu.addItem(scaleIds + s, juce::String(s) + " %", true, juce::roundToInt(scale * 100.0f) == s);
    menu.addSeparator();
    menu.addItem(classicId, "Classic window");
    juce::Component::SafePointer<PluginWindow> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&button), [safe](int result)
    {
        if (safe == nullptr || result == 0) return;
        if (result == classicId) { safe->switchTo(false); return; }
        if (result > scaleIds) { safe->scale = (float)(result - scaleIds) / 100.0f; safe->applySize(safe->preferred.x, safe->preferred.y); }
        else safe->applySize(sizes[result - 1].width, sizes[result - 1].height);
        safe->saveSize();
    });
}
}
