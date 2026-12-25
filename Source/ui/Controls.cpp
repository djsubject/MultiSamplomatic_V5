#include "Controls.h"

namespace ui
{
namespace
{
    constexpr float iconSize = 16.0f;

    juce::Path arrowPath() // pointing down, on a 16 x 16 grid
    {
        juce::Path p; p.startNewSubPath(4, 6); p.lineTo(8, 10); p.lineTo(12, 6); return p;
    }
    juce::Path undoPath()
    {
        juce::Path p;
        p.startNewSubPath(6, 3); p.lineTo(3, 6); p.lineTo(6, 9);
        p.startNewSubPath(3, 6); p.lineTo(9, 6);
        p.addCentredArc(9, 10, 4, 4, 0, 0, juce::MathConstants<float>::pi);
        p.lineTo(7, 14);
        return p;
    }
    juce::Path plusPath(bool plus)
    {
        juce::Path p; p.startNewSubPath(4, 8); p.lineTo(12, 8);
        if (plus) { p.startNewSubPath(8, 4); p.lineTo(8, 12); }
        return p;
    }
    juce::Path closePath()
    {
        juce::Path p; p.startNewSubPath(5, 5); p.lineTo(11, 11); p.startNewSubPath(11, 5); p.lineTo(5, 11); return p;
    }
    juce::Path powerPath()
    {
        juce::Path p; p.startNewSubPath(8, 2); p.lineTo(8, 8);
        p.addCentredArc(8, 8.5f, 5, 5, 0, 0.75f, juce::MathConstants<float>::twoPi - 0.75f, true);
        return p;
    }
    juce::Path resizePath(bool larger) // two arrows, away from or towards the middle
    {
        juce::Path p;
        if (larger) { p.startNewSubPath(9, 3); p.lineTo(13, 3); p.lineTo(13, 7); p.startNewSubPath(7, 13); p.lineTo(3, 13); p.lineTo(3, 9); }
        else        { p.startNewSubPath(9, 3); p.lineTo(9, 7); p.lineTo(13, 7); p.startNewSubPath(7, 13); p.lineTo(7, 9); p.lineTo(3, 9); }
        p.startNewSubPath(13, 3); p.lineTo(9, 7);
        p.startNewSubPath(3, 13); p.lineTo(7, 9);
        return p;
    }
    juce::Path playPath()
    {
        juce::Path p; p.addTriangle(5.5f, 3.0f, 13.0f, 8.0f, 5.5f, 13.0f); return p;
    }
    void strokeIcon(juce::Graphics& g, juce::Path path, juce::Point<float> corner)
    {
        g.strokePath(path, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded),
                     juce::AffineTransform::translation(corner));
    }
}

FlatButton::FlatButton(const juce::String& name, Style s, Icon i) : juce::Button(name), style(s), icon(i)
{
    setButtonText(name);
    setMouseClickGrabsKeyboardFocus(false); // keys keep working in the map after a click here
}

juce::Font FlatButton::labelFont() const
{
    if (style == Style::title) return font(15.0f, true);
    return font(textSize, style == Style::solid || (style == Style::segment && getToggleState()));
}

int FlatButton::idealWidth() const
{
    if (icon != Icon::none) return 32;
    const int padding = compact ? (arrow ? 12 : 18) : style == Style::segment ? 28 : style == Style::solid ? 24 : 16;
    // A segment becomes semi-bold when chosen: always leave room for that.
    const auto widest = style == Style::segment ? font(textSize, true) : labelFont();
    return juce::GlyphArrangement::getStringWidthInt(widest, getButtonText()) + padding + 1 + (arrow ? 20 : 0) + (style == Style::title ? 13 : 0);
}

void FlatButton::paintButton(juce::Graphics& g, bool over, bool down)
{
    const auto area = getLocalBounds().toFloat();
    const bool on = getToggleState();
    const bool lamp = on && !onBack.isTransparent();
    if (lamp) { g.setColour(onBack); g.fillRoundedRectangle(area, 4.0f); }
    else if (style == Style::round) { g.setColour(down ? colours::accent : over ? juce::Colour(0xff3d444d) : colours::strong); g.fillEllipse(area); }
    else if (style == Style::solid) { g.setColour(over || down ? juce::Colour(0xff3d444d) : colours::strong); g.fillRoundedRectangle(area, 5.0f); }
    else if (style == Style::segment && on) { g.setColour(colours::strong); g.fillRoundedRectangle(area, 5.0f); }
    else if (over || down) { g.setColour(colours::raised); g.fillRoundedRectangle(area, 5.0f); }

    const bool bright = style == Style::solid || style == Style::title || style == Style::round || (style == Style::segment && on) || over;
    auto colour = style == Style::plain && on ? colours::accent : bright ? colours::text : textColour;
    if (lamp) colour = onText;
    if (style == Style::round && down) colour = colours::well;
    if (!isEnabled()) colour = colour.withMultipliedAlpha(0.35f);
    g.setColour(colour);

    if (icon != Icon::none)
    {
        const juce::Point<float> corner { (area.getWidth() - iconSize) / 2, (area.getHeight() - iconSize) / 2 };
        if (icon == Icon::play) { g.fillPath(playPath(), juce::AffineTransform::translation(corner)); return; }
        auto path = icon == Icon::foldDown || icon == Icon::foldUp ? arrowPath() : icon == Icon::minus || icon == Icon::plus ? plusPath(icon == Icon::plus) : icon == Icon::close ? closePath() : icon == Icon::power ? powerPath() : icon == Icon::enlarge || icon == Icon::reduce ? resizePath(icon == Icon::enlarge) : undoPath();
        if (icon == Icon::redo) path.applyTransform(juce::AffineTransform::scale(-1.0f, 1.0f).translated(iconSize, 0.0f));
        if (icon == Icon::foldUp) path.applyTransform(juce::AffineTransform::verticalFlip(iconSize));
        strokeIcon(g, path, corner);
    }
    else
    {
        auto textArea = getLocalBounds().reduced(compact ? 2 : style == Style::plain || style == Style::title ? 8 : 12, 0);
        if (arrow) textArea.removeFromRight(20);
        if (style == Style::title) textArea.removeFromRight(13);
        g.setFont(labelFont());
        g.drawText(getButtonText(), textArea, arrow ? juce::Justification::centredLeft : juce::Justification::centred, true);
        if (style == Style::title) textArea.setWidth(textArea.getWidth() + 13);
        if (dot)
        {
            const float after = juce::jmin((float)textArea.getRight() - 6.0f, (float)textArea.getX() + juce::GlyphArrangement::getStringWidth(labelFont(), getButtonText()) + 7.0f);
            g.fillEllipse(after, area.getCentreY() - 3.0f, 6.0f, 6.0f);
        }
        if (arrow) strokeIcon(g, arrowPath(), { (float)textArea.getRight() + 4.0f, (area.getHeight() - iconSize) / 2 });
    }
    if (hasKeyboardFocus(false)) { g.setColour(colours::accent); g.drawRoundedRectangle(area.reduced(1.0f), 5.0f, 2.0f); }
}

ValueSlider::ValueSlider(const juce::String& name, Style s, double low, double high, double interval, double reset)
    : juce::Slider(name), style(s), resetValue(reset)
{
    setSliderStyle(juce::Slider::LinearHorizontal);
    setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
    setRange(low, high, interval);
    setTitle(name);
    setMouseClickGrabsKeyboardFocus(false);
    setMouseCursor(style == Style::bar ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::UpDownResizeCursor);
}

void ValueSlider::show(double value)
{
    if (!held && !typing.isOpen()) setValue(value, juce::dontSendNotification);
}

void ValueSlider::setLarge(bool on)
{
    if (std::exchange(large, on) != on) repaint();
}

void ValueSlider::valueChanged()
{
    if (onEdit) onEdit(!held || !changed);
    changed = true;
}

void ValueSlider::paint(juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    if (style == Style::text)
    {
        if (isMouseOverOrDragging()) { g.setColour(colours::strong); g.fillRoundedRectangle(area, 4.0f); }
        g.setColour(colours::text); g.setFont(font(large ? 15.0f : 13.0f));
        g.drawText(getTextFromValue(getValue()), getLocalBounds(), juce::Justification::centred, false);
        return;
    }
    const auto track = area.withSizeKeepingCentre(area.getWidth(), large ? 8.0f : 4.0f);
    const float corner = track.getHeight() / 2.0f;
    g.setColour(colours::well); g.fillRoundedRectangle(track, corner);
    const auto proportion = (float)valueToProportionOfLength(getValue());
    g.setColour(large ? colours::accent : isMouseOverOrDragging() ? colours::text : colours::textDim);
    g.fillRoundedRectangle(track.withWidth(track.getWidth() * proportion), corner);
}

void ValueSlider::mouseDown(const juce::MouseEvent& e)
{
    if (!e.mods.isLeftButtonDown() || typing.isOpen()) return;
    held = true; changed = false; exact = getValue(); last = e.position;
    if (e.mods.isCtrlDown()) { exact = resetValue; setValue(exact, juce::sendNotificationSync); }
    repaint();
}

void ValueSlider::move(double amount)
{
    const auto range = getRange();
    exact = range.clipValue(exact + amount * range.getLength());
    setValue(exact, juce::sendNotificationSync);
}

void ValueSlider::mouseDrag(const juce::MouseEvent& e)
{
    if (!held) return;
    const auto moved = e.position - last;
    last = e.position;
    // A bar follows the pointer sideways; a number is usually dragged up and down, but both work.
    const float pixels = style == Style::bar ? moved.x : moved.x - moved.y;
    if (pixels != 0.0f) move(pixels / fullRangePixels * (e.mods.isShiftDown() ? 0.1 : 1.0));
}

void ValueSlider::mouseUp(const juce::MouseEvent&) { held = false; repaint(); }

void ValueSlider::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (held) move((wheel.deltaY > 0 ? 0.01 : wheel.deltaY < 0 ? -0.01 : 0.0) * (e.mods.isShiftDown() ? 0.1 : 1.0));
    else juce::Component::mouseWheelMove(e, wheel);
}

void ValueSlider::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (typing.isOpen() || !e.mods.isLeftButtonDown() || e.mods.isCtrlDown() || style != Style::text) return;
    held = false;
    typing.open(*this, getLocalBounds(), getTextFromValue(getValue()), false, [this](const juce::String& text)
    {
        if (text.containsAnyOf("0123456789")) setValue(getValueFromText(text), juce::sendNotificationSync);
        repaint();
    });
}

//==============================================================================
TypedText::~TypedText() { if (editor) editor->removeListener(this); }

void TypedText::open(juce::Component& parent, juce::Rectangle<int> area, const juce::String& text, bool alsoUnchanged,
                     std::function<void(const juce::String&)> onAccept)
{
    close(false, false);
    before = text;
    unchangedToo = alsoUnchanged;
    accepted = std::move(onAccept);
    editor = std::make_unique<juce::TextEditor>();
    editor->setFont(font(13.0f)); editor->setJustification(juce::Justification::centred);
    editor->setText(text, false);
    editor->addListener(this);
    parent.addAndMakeVisible(*editor); editor->setBounds(area);
    editor->grabKeyboardFocus(); editor->selectAll();
}

void TypedText::close(bool accept, bool byReturn)
{
    if (!editor) return;
    // The editor is on the call stack here, so it is deleted later; no second call may reach it.
    auto old = std::shared_ptr<juce::TextEditor>(std::move(editor));
    old->removeListener(this);
    const auto text = old->getText();
    old->setVisible(false);
    juce::MessageManager::callAsync([old] {});
    auto* parent = old->getParentComponent() != nullptr ? old->getParentComponent()->getParentComponent() : nullptr;
    const auto report = std::exchange(accepted, nullptr);
    if (accept && report && (text != before || (unchangedToo && byReturn))) report(text);
    giveKeysToWindow(parent);
}

void giveKeysToWindow(juce::Component* c)
{
    while (c != nullptr && !c->getWantsKeyboardFocus()) c = c->getParentComponent();
    if (c != nullptr) c->grabKeyboardFocus();
}
}
