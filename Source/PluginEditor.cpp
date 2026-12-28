#include "PluginEditor.h"
#include <vector>
#include <algorithm>
#include <cstdint>
#include <utility>
#include <cmath>
#include <cstring>
#include <limits>

namespace
{
    constexpr auto bg = 0xff151a22;
    constexpr auto panel = 0xff252e3b;
    constexpr auto accent = 0xff49b6a6;
    constexpr auto textMain = 0xffe5ebf2;
    constexpr auto textMuted = 0xffaab5c3;

    juce::String midiNoteToName(double midiValue)
    {
        static const char* noteNames[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        const int note = juce::jlimit(0, 127, (int)std::lround(midiValue));
        const int pitchClass = note % 12;
        const int octave = note / 12 - 1; // REAPER convention: MIDI 60 = C4
        return juce::String(noteNames[pitchClass]) + juce::String(octave);
    }

    double midiNumberFromText(const juce::String& text)
    {
        // Accept either a raw MIDI number (0-127) or a musical note name.
        // REAPER octave convention: MIDI 60 = C4, so C3 = MIDI 48.
        const auto input = text.trim().toUpperCase();
        if (input.isEmpty())
            return 0.0;

        const juce::juce_wchar first = input[0];
        const char* names = "CDEFGAB";
        static constexpr int naturalSemitones[] = { 0, 2, 4, 5, 7, 9, 11 };
        const char* found = std::strchr(names, (char)first);
        if (found != nullptr)
        {
            int pitchClass = naturalSemitones[(int)(found - names)];
            int suffixIndex = 1;
            if (input.length() > 1 && (input[1] == '#' || input[1] == 'B'))
            {
                if (input[1] == '#') pitchClass = (pitchClass + 1) % 12;
                else pitchClass = (pitchClass + 11) % 12;
                suffixIndex = 2;
            }
            const auto octaveText = input.substring(suffixIndex).trim();
            if (octaveText.isNotEmpty())
            {
                const int octave = octaveText.getIntValue();
                return (double)juce::jlimit(0, 127, (octave + 1) * 12 + pitchClass);
            }
        }

        // Preserve numeric MIDI entry for users who prefer exact numbers.
        return (double)juce::jlimit(0, 127, input.getIntValue());
    }

    void configureMidiNoteDisplay(juce::Slider& slider)
    {
        slider.textFromValueFunction = [](double value) { return midiNoteToName(value); };
        slider.valueFromTextFunction = [](const juce::String& text) { return midiNumberFromText(text); };
        // Redraw now: a value that is already 0 would otherwise keep showing "0".
        slider.updateText();
    }
}

MultiSamplomaticFineSlider::MultiSamplomaticFineSlider()
    : childWheelListener(*this)
{
    // JUCE's built-in Slider value editor is a private child component.
    // Listen recursively so wheel input over that editor reaches this slider.
    addMouseListener(&childWheelListener, true);
}

void MultiSamplomaticFineSlider::ChildWheelListener::mouseWheelMove(
    const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    // The slider itself handles its own wheel event. This listener forwards
    // only ROOT events originating from the embedded value editor/other children.
    // Other sliders already receive wheel input through JUCE forwarding.
    if (owner.musicalNoteWheelMode && e.eventComponent != &owner)
        owner.handleWheel(e, wheel);
}

void MultiSamplomaticFineSlider::ChildWheelListener::mouseExit(const juce::MouseEvent& e)
{
    owner.closeWheelGroupIfPointerOutside(e);
}

void MultiSamplomaticFineSlider::ChildWheelListener::mouseDown(const juce::MouseEvent& e)
{
    if (e.eventComponent == &owner) return;
    owner.resetMasterGesture();
    // The first click opens the value editor, which then takes the second click,
    // so the slider never sees a double-click of its own. Catch it here.
    if (e.getNumberOfClicks() == 2 && e.mods.isLeftButtonDown() && !e.mods.isPopupMenu()
        && !owner.musicalNoteWheelMode && owner.isDoubleClickReturnEnabled())
    {
        // Deferred: the editor must not be destroyed while it is handling this click.
        juce::Component::SafePointer<juce::Component> safe(&owner);
        auto* slider = &owner;
        juce::MessageManager::callAsync([safe, slider] { if (safe != nullptr) slider->resetToDefault(); });
    }
}

// Magnitude of the same biquads that the engine runs.
double MultiSamplomaticFilterGraph::decibels(const State& s, double frequency)
{
    const double nyquistLimit = s.sampleRate * 0.45;
    const double w0 = juce::MathConstants<double>::twoPi * juce::jlimit(20.0, nyquistLimit, s.cutoff) / s.sampleRate;
    const double cs = std::cos(w0), alpha = std::sin(w0) / (2.0 * juce::jlimit(0.1, 10.0, s.resonance));
    double b0, b1, b2;
    if (s.type == 1)      { b0 = (1.0 + cs) * 0.5; b1 = -(1.0 + cs); b2 = b0; }
    else if (s.type == 2) { b0 = alpha; b1 = 0.0; b2 = -alpha; }
    else if (s.type == 3) { b0 = 1.0; b1 = -2.0 * cs; b2 = 1.0; }
    else                  { b0 = (1.0 - cs) * 0.5; b1 = 1.0 - cs; b2 = b0; }
    const double a0 = 1.0 + alpha, a1 = -2.0 * cs, a2 = 1.0 - alpha;
    const double w = juce::MathConstants<double>::twoPi * juce::jmin(frequency, s.sampleRate * 0.4999) / s.sampleRate;
    const auto power = [w](double c0, double c1, double c2)
    {
        const double re = c0 + c1 * std::cos(w) + c2 * std::cos(2.0 * w);
        const double im = c1 * std::sin(w) + c2 * std::sin(2.0 * w);
        return re * re + im * im;
    };
    return 10.0 * std::log10(juce::jmax(1.0e-8, power(b0, b1, b2) / power(a0, a1, a2)));
}

void MultiSamplomaticFilterGraph::refreshIfChanged()
{
    if (!isVisible() || !getState) return;
    const auto now = getState();
    if (now.cutoff != painted.cutoff || now.resonance != painted.resonance || now.type != painted.type
        || now.on != painted.on || now.sampleRate != painted.sampleRate)
        repaint();
}

void MultiSamplomaticFilterGraph::paint(juce::Graphics& g)
{
    if (!getState) return;
    painted = getState();
    const auto area = getLocalBounds().toFloat();
    const float width = area.getWidth(), height = area.getHeight();
    g.setColour(juce::Colour(0xff151c25));
    g.fillRoundedRectangle(area, 5.0f);
    const auto xOf = [width](double f) { return (float)(std::log(f / 20.0) / std::log(1000.0)) * width; };
    const auto yOf = [height](double dB) { return height * (float)((24.0 - dB) / 60.0); };
    g.setFont(11.0f);
    for (const auto& [frequency, text] : { std::pair<double, const char*>(100.0, "100"), { 1000.0, "1k" }, { 10000.0, "10k" } })
    {
        g.setColour(juce::Colours::white.withAlpha(0.08f)); g.drawVerticalLine((int)xOf(frequency), 0.0f, height);
        g.setColour(juce::Colours::white.withAlpha(0.45f)); g.drawText(text, (int)xOf(frequency) + 4, (int)height - 18, 40, 14, juce::Justification::centredLeft);
    }
    g.setColour(juce::Colours::white.withAlpha(0.15f)); g.drawHorizontalLine((int)yOf(0.0), 0.0f, width);
    const auto colour = juce::Colour(painted.on ? 0xff36c7b2 : 0xff6b7785);
    juce::Path curve;
    for (float x = 0.0f; x <= width; x += 1.5f)
    {
        const float y = juce::jlimit(-2.0f, height + 2.0f, yOf(decibels(painted, 20.0 * std::pow(1000.0, (double)(x / width)))));
        if (x == 0.0f) curve.startNewSubPath(x, y); else curve.lineTo(x, y);
    }
    {
        const juce::Graphics::ScopedSaveState saved(g);
        g.reduceClipRegion(getLocalBounds());
        auto fill = curve;
        fill.lineTo(width, height); fill.lineTo(0.0f, height); fill.closeSubPath();
        g.setColour(colour.withAlpha(0.18f)); g.fillPath(fill);
        g.setColour(colour); g.strokePath(curve, juce::PathStrokeType(2.0f));
    }
    const float px = juce::jlimit(8.0f, width - 8.0f, xOf(cutoff.getValue()));
    // Low and high pass have a gain of Q at the cutoff, so there the point sits on the curve.
    const float py = juce::jlimit(8.0f, height - 8.0f, yOf(painted.type < 2 ? 20.0 * std::log10(painted.resonance) : 0.0));
    g.setColour(painted.on ? juce::Colours::white : juce::Colour(0xff9aa5b1));
    g.fillEllipse(px - 7.0f, py - 7.0f, 14.0f, 14.0f);
    const auto hz = painted.cutoff >= 1000.0 ? juce::String(painted.cutoff / 1000.0, 2) + " kHz" : juce::String(juce::roundToInt(painted.cutoff)) + " Hz";
    g.setColour(juce::Colours::white.withAlpha(0.75f));
    g.drawText(hz + "   Q " + juce::String(painted.resonance, 2) + (painted.on ? "" : "   (off: drag to turn on)"),
               getLocalBounds().reduced(8, 6), juce::Justification::topLeft);
}

// One undo step for each gesture, recorded only when something is about to change.
void MultiSamplomaticFilterGraph::beginEdit()
{
    if (editing) return;
    editing = true;
    if (onBeginEdit) onBeginEdit();
    if (getState && !getState().on && onTurnOn) onTurnOn();
}

void MultiSamplomaticFilterGraph::mouseDown(const juce::MouseEvent& e)
{
    editing = false;
    if (e.mods.isPopupMenu())
    {
        juce::PopupMenu menu;
        menu.addItem(1, "Cutoff MIDI controller...");
        menu.addItem(2, "Resonance MIDI controller...");
        juce::Component::SafePointer<MultiSamplomaticFilterGraph> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options(), [safe](int result) {
            if (safe != nullptr && result != 0 && safe->onControllerMenu) safe->onControllerMenu(result == 2);
        });
        return;
    }
    last = e.position;
    cutoffAt = std::log(cutoff.getValue() / 20.0) / std::log(1000.0);
    resonanceAt = resonance.valueToProportionOfLength(resonance.getValue());
}

// Values move from where they are, so a click alone changes nothing. Shift or Ctrl is finer.
void MultiSamplomaticFilterGraph::mouseDrag(const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu() || e.getDistanceFromDragStart() < 2) return;
    beginEdit();
    const double speed = e.mods.isShiftDown() || e.mods.isCtrlDown() ? 0.1 : 1.0;
    cutoffAt = juce::jlimit(0.0, 1.0, cutoffAt + speed * (e.position.x - last.x) / juce::jmax(1, getWidth()));
    resonanceAt = juce::jlimit(0.0, 1.0, resonanceAt - speed * (e.position.y - last.y) / juce::jmax(1, getHeight()));
    last = e.position;
    // Only the direction that moved is written, so a straight drag leaves the other value alone.
    if (e.getDistanceFromDragStartX() != 0) cutoff.setValue(20.0 * std::pow(1000.0, cutoffAt), juce::sendNotificationSync);
    if (e.getDistanceFromDragStartY() != 0) resonance.setValue(resonance.proportionOfLengthToValue(resonanceAt), juce::sendNotificationSync);
    repaint();
}

void MultiSamplomaticFilterGraph::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu()) return;
    editing = false;
    beginEdit();
    cutoff.setValue(12000.0, juce::sendNotificationSync);
    resonance.setValue(0.707, juce::sendNotificationSync);
    repaint();
}

// The wheel changes resonance.
void MultiSamplomaticFilterGraph::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (wheel.deltaY == 0.0f) return;
    beginEdit(); // one undo step until the pointer leaves the graph
    const double step = (e.mods.isShiftDown() || e.mods.isCtrlDown() ? 0.005 : 0.03) * (wheel.deltaY > 0.0f ? 1.0 : -1.0);
    resonance.setValue(resonance.proportionOfLengthToValue(
        juce::jlimit(0.0, 1.0, resonance.valueToProportionOfLength(resonance.getValue()) + step)), juce::sendNotificationSync);
    repaint();
}

void MultiSamplomaticFineSlider::resetToDefault()
{
    hideTextBox(true); // discard the editor's text so it cannot overwrite the reset
    const double target = getDoubleClickReturnValue();
    if (getValue() == target) return;
    resetMasterGesture();
    if (onBeginEdit) onBeginEdit();
    setValue(target, juce::sendNotificationSync);
}

void MultiSamplomaticFineSlider::valueChanged()
{
    if (onMasterValueEdit && !syncingMaster)
    {
        const bool grouped = masterDragging || wheelUndoGroupActive;
        onMasterValueEdit(!grouped || !masterRecorded);
        masterRecorded = grouped;
    }
}

void MultiSamplomaticFineSlider::closeWheelGroupIfPointerOutside(const juce::MouseEvent& e)
{
    const auto localPoint = e.getEventRelativeTo(this).getPosition();
    if (!getLocalBounds().contains(localPoint))
        resetMasterGesture();
}

void MultiSamplomaticFineSlider::mouseDown(const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu() && onCCMenu) { onCCMenu(); return; }
    // A mouse click/drag is a new gesture, separate from any earlier wheel gesture.
    resetMasterGesture();
    if (musicalNoteWheelMode) return; // No absolute-position ROOT clicks.
    masterDragging = true;
    if (onBeginEdit) onBeginEdit();
    fineDrag = e.mods.isCtrlDown() || e.mods.isShiftDown();
    if (fineDrag) { juce::Slider::mouseDown(e); dragStartValue = (float)getValue(); }
    else juce::Slider::mouseDown(e);
}
void MultiSamplomaticFineSlider::mouseDrag(const juce::MouseEvent& e)
{
    if (musicalNoteWheelMode) return;
    if (fineDrag) { const double range = getMaximum() - getMinimum(); const double delta = e.getDistanceFromDragStartX() * range / 2000.0; setValue(dragStartValue + delta, juce::sendNotificationSync); }
    else juce::Slider::mouseDrag(e);
}
void MultiSamplomaticFineSlider::mouseUp(const juce::MouseEvent& e)
{
    if (musicalNoteWheelMode) return;
    juce::Slider::mouseUp(e); fineDrag = false; masterDragging = false; masterRecorded = false;
}
void MultiSamplomaticFineSlider::mouseExit(const juce::MouseEvent& e)
{
    // Do not close the gesture when the pointer merely moves between the
    // slider and its embedded value editor. Close only when it leaves both.
    closeWheelGroupIfPointerOutside(e);
}
void MultiSamplomaticFineSlider::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    handleWheel(e, wheel);
}

void MultiSamplomaticFineSlider::handleWheel(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    // JUCE reports a fractional delta for an ordinary mouse-wheel notch on many
    // Windows mice (for example about 0.23). Treat each wheel event as one step
    // rather than multiplying the musical/control step by that fractional value.
    const double direction = wheel.deltaY > 0.0f ? 1.0 : (wheel.deltaY < 0.0f ? -1.0 : 0.0);
    if (direction == 0.0)
        return;
    if (!wheelUndoGroupActive)
    {
        masterRecorded = false;
        if (onBeginEdit) onBeginEdit();
        wheelUndoGroupActive = true;
    }

    const bool fine = e.mods.isCtrlDown() || e.mods.isShiftDown();

    if (pitchWheelMode)
    {
        // Musical pitch: exactly one semitone normally, 0.1 with Ctrl or Shift.
        const double step = fine ? 0.1 : 1.0;
        setValue(getValue() + direction * step, juce::sendNotificationSync);
        return;
    }

    if (musicalNoteWheelMode)
    {
        // ROOT KEY: one whole MIDI semitone per wheel notch. The shared
        // wheelUndoGroupActive state groups the complete wheel gesture.
        const juce::ScopedValueSetter<bool> wheelChange(wheelValueChange, true);
        setValue(juce::jlimit(getMinimum(), getMaximum(),
            std::round(getValue()) + direction), juce::sendNotificationSync);
        return;
    }

    // All other fine sliders use one tenth of their normal wheel step with
    // Ctrl/Shift. Their configured interval is one tenth of the normal step,
    // allowing the fine movement without JUCE snapping it back to a coarse value.
    const double interval = getInterval();
    const bool integerControl = interval >= 1.0;
    const double fineStep = interval > 0.0 ? interval : (getMaximum() - getMinimum()) / 1000.0;
    const double normalStep = integerControl ? interval : fineStep * 10.0;
    // Integer-only controls (MIDI note and output) stay at one whole unit;
    // all continuous controls get a genuine 10:1 coarse/fine wheel ratio.
    setValue(getValue() + direction * (fine ? fineStep : normalStep), juce::sendNotificationSync);
}

double MultiSamplomaticWaveformComponent::xToPercent(float x) const
{
    const auto area = getLocalBounds().toFloat().reduced(12.0f);
    const float local = juce::jlimit(0.0f, 1.0f, (x - area.getX()) / juce::jmax(1.0f, area.getWidth()));
    return viewStart + local * (viewEnd - viewStart);
}


void MultiSamplomaticWaveformComponent::paint(juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    g.setColour(juce::Colour(panel));
    g.fillRoundedRectangle(bounds, 8.0f);
    auto area = bounds.reduced(12.0f);
    g.setColour(juce::Colour(0xff1a222d));
    g.fillRoundedRectangle(area, 5.0f);

    const auto& slot = processor.getSlot(selectedSlot);
    const auto sample = std::atomic_load(&slot.sample);
    const float start = slot.start.load();
    const float end = slot.end.load();

    // Trimmed region shading and guides
    const double viewWidth = viewEnd - viewStart;
    const float xStart = area.getX() + ((start - viewStart) / viewWidth) * area.getWidth();
    const float xEnd = area.getX() + ((end - viewStart) / viewWidth) * area.getWidth();
    g.setColour(juce::Colour(0xff303b4b));
    const float clippedStart = juce::jlimit(area.getX(), area.getRight(), xStart);
    const float clippedEnd = juce::jlimit(area.getX(), area.getRight(), xEnd);
    if (start > viewStart) g.fillRect(area.withRight(clippedStart));
    if (end < viewEnd) g.fillRect(area.withLeft(clippedEnd));
    g.setColour(juce::Colour(0xff354456));
    for (int i = 1; i < 8; ++i)
    {
        const float x = area.getX() + area.getWidth() * i / 8.0f;
        g.drawVerticalLine((int)x, area.getY(), area.getBottom());
    }
    g.drawHorizontalLine((int)area.getCentreY(), area.getX(), area.getRight());

    if (sample != nullptr && sample->audio.getNumSamples() > 0)
    {
        const auto& audio = sample->audio;
        const int channels = audio.getNumChannels();
        const int samples = audio.getNumSamples();
        // One solid bar per physical screen pixel, covering everything the linear
        // signal does inside it. Neighbouring bars share their edge value, so the
        // trace stays joined at any window size or zoom.
        const float pixelScale = juce::jmax(1.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
        const int columns = juce::jmax(1, (int)std::ceil(area.getWidth() * pixelScale));
        const float columnWidth = area.getWidth() / (float)columns;
        const double firstFrame = (double)viewStart * samples;
        const double framesShown = (double)viewWidth * samples;
        const double framesPerColumn = framesShown / columns;
        const float mid = area.getCentreY();
        const float scale = area.getHeight() * 0.44f;
        const float thickness = 1.2f;

        // Zoomed out, the wave is filled from the centre line so it reads as a solid
        // shape. Zoom in and it changes to a trace of the actual signal, for trimming.
        // The switch comes on the tenth wheel click in from the full view. Long samples
        // stay filled until there are only a few frames per pixel, and the trace is
        // always used once individual sample points are showing.
        const bool filled = (viewWidth > 0.12 || framesPerColumn >= 8.0) && area.getWidth() / framesShown < 6.0;

        juce::Graphics::ScopedSaveState saved(g);
        g.reduceClipRegion(area.toNearestInt());
        const bool rebuild = waveSample.lock() != sample || waveArea != area || waveStart != viewStart
            || waveWidth != viewWidth || wavePixelScale != pixelScale || (int)waveBars.size() != channels;
        if (rebuild)
        {
            waveSample = sample; waveArea = area; waveStart = viewStart; waveWidth = viewWidth;
            wavePixelScale = pixelScale;
            waveBars.assign((size_t)channels, {});
        }
        for (int ch = 0; ch < channels; ++ch)
        {
            const float* data = audio.getReadPointer(ch);
            auto valueAt = [&](double frame)
            {
                const double f = juce::jlimit(0.0, (double)(samples - 1), frame);
                const int i = (int)f;
                const int j = juce::jmin(i + 1, samples - 1);
                return data[i] + (data[j] - data[i]) * (float)(f - i);
            };
            auto& bars = waveBars[(size_t)ch];
            for (int px = 0; rebuild && px < columns; ++px)
            {
                const double f0 = firstFrame + px * framesPerColumn;
                const double f1 = f0 + framesPerColumn;
                const float v0 = valueAt(f0), v1 = valueAt(f1);
                float minV = juce::jmin(v0, v1), maxV = juce::jmax(v0, v1);
                const int last = juce::jmin(samples - 1, (int)std::floor(f1));
                for (int i = juce::jmax(0, (int)std::ceil(f0)); i <= last; ++i)
                {
                    minV = juce::jmin(minV, data[i]);
                    maxV = juce::jmax(maxV, data[i]);
                }
                if (filled)
                {
                    minV = juce::jmin(minV, 0.0f);
                    maxV = juce::jmax(maxV, 0.0f);
                }
                const float top = mid - maxV * scale - thickness * 0.5f;
                bars.addWithoutMerging({ area.getX() + px * columnWidth, top, columnWidth, (maxV - minV) * scale + thickness });
            }
            g.setColour(juce::Colour(accent).withAlpha(ch == 0 ? 1.0f : 0.65f));
            g.fillRectList(bars);

            // Sample points when zoomed right in.
            if (area.getWidth() / framesShown >= 6.0)
            {
                const int first = juce::jmax(0, (int)std::floor(firstFrame));
                const int last = juce::jmin(samples - 1, (int)std::ceil(firstFrame + framesShown));
                // Dots grow as the samples spread out, without running into each other.
                const float dot = juce::jlimit(5.0f, 8.0f, (float)(area.getWidth() / framesShown) * 0.7f);
                for (int i = first; i <= last; ++i)
                {
                    const float x = area.getX() + (float)((i - firstFrame) / framesShown * area.getWidth());
                    g.fillEllipse(x - dot * 0.5f, mid - data[i] * scale - dot * 0.5f, dot, dot);
                }
            }
        }
    }
    else
    {
        g.setColour(juce::Colour(textMuted));
        g.setFont(15.0f);
        g.drawFittedText("Select a sample slot and load audio to view its waveform", area.toNearestInt(), juce::Justification::centred, 1);
    }

    if (slot.loop.load())
    {
        const float ls = juce::jlimit(start, end, slot.loopStart.load());
        const float le = juce::jlimit(ls, end, slot.loopEnd.load());
        const float lx = area.getX() + (ls - viewStart) / viewWidth * area.getWidth();
        const float rx = area.getX() + (le - viewStart) / viewWidth * area.getWidth();
        g.setColour(juce::Colour(0xffeab95b).withAlpha(0.12f));
        g.fillRect(area.withLeft(juce::jlimit(area.getX(), area.getRight(), lx)).withRight(juce::jlimit(area.getX(), area.getRight(), rx)));
        g.setColour(juce::Colour(0xffeab95b));
        for (float x : {lx, rx}) if (x >= area.getX() && x <= area.getRight())
        {
            g.drawVerticalLine((int)x, area.getY(), area.getBottom());
            g.fillRoundedRectangle(juce::Rectangle<float>(x - 5.0f, area.getBottom() - 34.0f, 10.0f, 17.0f), 3.0f);
        }
        g.setFont(11.0f);
        if (ls >= viewStart && ls <= viewEnd) g.drawText("LS", (int)lx - 15, (int)area.getBottom() - 48, 30, 14, juce::Justification::centred);
        if (le >= viewStart && le <= viewEnd) g.drawText("LE", (int)rx - 15, (int)area.getBottom() - 48, 30, 14, juce::Justification::centred);
    }
    // Start/end handles and trim-region emphasis
    g.setColour(juce::Colour(accent));
    if (start >= viewStart && start <= viewEnd)
    {
        g.drawVerticalLine((int)xStart, area.getY(), area.getBottom());
        g.fillRoundedRectangle(juce::Rectangle<float>(xStart - 5.0f, area.getY(), 10.0f, 17.0f), 3.0f);
    }
    if (end >= viewStart && end <= viewEnd)
    {
        g.drawVerticalLine((int)xEnd, area.getY(), area.getBottom());
        g.fillRoundedRectangle(juce::Rectangle<float>(xEnd - 5.0f, area.getY(), 10.0f, 17.0f), 3.0f);
    }
    g.setColour(juce::Colour(textMain));
    g.setFont(12.0f);
    int startTextX = juce::jmax((int)area.getX() + 2, (int)xStart - 22);
    int endTextX = juce::jmin((int)area.getRight() - 38, (int)xEnd - 18);
    // Handles close together: put the words either side so they don't collide.
    if (start >= viewStart && end <= viewEnd && endTextX < startTextX + 44)
    {
        startTextX = juce::jmax((int)area.getX() + 2, (int)xStart - 46);
        endTextX = juce::jmin((int)area.getRight() - 38, juce::jmax((int)xEnd + 2, startTextX + 44));
        startTextX = juce::jmin(startTextX, endTextX - 44);
    }
    if (start >= viewStart && start <= viewEnd) g.drawText("START", startTextX, (int)area.getBottom() - 17, 44, 14, juce::Justification::centred);
    if (end >= viewStart && end <= viewEnd) g.drawText("END", endTextX, (int)area.getBottom() - 17, 36, 14, juce::Justification::centred);
    if (playheadX >= 0.0f)
    {
        g.setColour(juce::Colours::white.withAlpha(0.9f));
        g.fillRect(playheadX - 0.75f, area.getY(), 1.5f, area.getHeight());
    }
}

void MultiSamplomaticWaveformComponent::timerCallback()
{
    processor.playheadSlot.store(selectedSlot, std::memory_order_relaxed);
    const float position = processor.playheadPosition.load(std::memory_order_relaxed);
    const auto area = getLocalBounds().toFloat().reduced(12.0f);
    float x = -1.0f;
    if (position >= 0.0f && position >= viewStart && position <= viewEnd && viewEnd > viewStart)
        x = area.getX() + (float)((position - viewStart) / (viewEnd - viewStart)) * area.getWidth();
    if (x == playheadX) return;
    // Repaint just the two thin strips the line left and arrived at.
    for (float edge : { playheadX, x })
        if (edge >= 0.0f) repaint((int)edge - 2, 0, 5, getHeight());
    playheadX = x;
}


void MultiSamplomaticWaveformComponent::mouseDown(const juce::MouseEvent& e)
{
    const auto& slot = processor.getSlot(selectedSlot);
    const auto area = getLocalBounds().toFloat().reduced(12.0f);
    const double width = viewEnd - viewStart;
    const float sx = area.getX() + ((slot.start.load() - viewStart) / width) * area.getWidth();
    const float ex = area.getX() + ((slot.end.load() - viewStart) / width) * area.getWidth();
    const float ls = juce::jlimit(slot.start.load(), slot.end.load(), slot.loopStart.load());
    const float le = juce::jlimit(ls, slot.end.load(), slot.loopEnd.load());
    const float lx = area.getX() + (ls - viewStart) / width * area.getWidth();
    const float rx = area.getX() + (le - viewStart) / width * area.getWidth();
    if (slot.loop.load() && e.position.y >= area.getBottom() - 50.0f && e.position.y <= area.getBottom() - 17.0f && ls >= viewStart && ls <= viewEnd && std::abs(e.position.x - lx) <= 12.0f && std::abs(e.position.x - lx) <= std::abs(e.position.x - rx)) dragMode = loopStartHandle;
    else if (slot.loop.load() && e.position.y >= area.getBottom() - 50.0f && e.position.y <= area.getBottom() - 17.0f && le >= viewStart && le <= viewEnd && std::abs(e.position.x - rx) <= 12.0f) dragMode = loopEndHandle;
    else if (slot.start.load() >= viewStart && slot.start.load() <= viewEnd && std::abs(e.position.x - sx) <= 12.0f) dragMode = startHandle;
    else if (slot.end.load() >= viewStart && slot.end.load() <= viewEnd && std::abs(e.position.x - ex) <= 12.0f) dragMode = endHandle;
    else { dragMode = panView; panDragStart = viewStart; panMouseStart = e.position.x; }
    if (dragMode != panView && onBeginEdit) onBeginEdit();
}


void MultiSamplomaticWaveformComponent::mouseDrag(const juce::MouseEvent& e)
{
    if (dragMode == panView)
    {
        const auto area = getLocalBounds().toFloat().reduced(12.0f);
        const double width = viewEnd - viewStart;
        const double delta = (panMouseStart - e.position.x) / juce::jmax(1.0f, area.getWidth()) * width;
        setView(panDragStart + delta, width);
    }
    else setTrimFromMouse(e.position.x);
}

void MultiSamplomaticWaveformComponent::setTrimFromMouse(float x)
{
    if (dragMode == none) return;
    auto& slot = processor.getSlot(selectedSlot);
    float lo = dragMode == startHandle ? 0.0f : juce::jmin(1.0f, slot.start.load() + 0.0001f);
    float hi = dragMode == startHandle ? juce::jmax(0.0f, slot.end.load() - 0.0001f) : 1.0f;
    if (dragMode == loopStartHandle || dragMode == loopEndHandle)
    {
        const float start = slot.start.load(), end = slot.end.load();
        const float gap = std::min(0.0001f, end - start);
        if (dragMode == loopStartHandle) { lo = start; hi = juce::jmax(start, juce::jlimit(start, end, slot.loopEnd.load()) - gap); }
        else { lo = juce::jmin(end, juce::jlimit(start, end, slot.loopStart.load()) + gap); hi = end; }
    }
    if (hi < lo) return;
    const double requested = juce::jlimit((double)lo, (double)hi, xToPercent(x));
    float p = (float)requested;
    if (processor.waveformSnapZero.load())
    {
        const auto sample = std::atomic_load(&slot.sample);
        if (!sample) return;
        const auto& audio = sample->audio;
        const int n = audio.getNumSamples(), channels = audio.getNumChannels();
        if (n < 1 || channels < 1) return;
        const double target = requested * n;
        const double radius = std::min(sample->sourceRate * 0.005,
            6.0 * (viewEnd - viewStart) * n / juce::jmax(1.0f, getWidth() - 24.0f));
        const int first = juce::jmax(0, (int)std::floor(target - radius));
        const int last = juce::jmin(n - 1, (int)std::ceil(target + radius));
        double best = std::numeric_limits<double>::infinity();
        auto consider = [&](double position)
        {
            const float candidate = (float)(position / n);
            const double distance = std::abs(position - target);
            if (candidate >= lo && candidate <= hi && distance <= radius && distance < best)
            { best = distance; p = candidate; }
        };
        for (int i = first; i <= last; ++i)
        {
            // Intersect the zero sets of all channels on this linear segment.
            // A silent channel imposes no restriction; different crossing times do.
            double root = -1.0;
            bool valid = true;
            for (int ch = 0; ch < channels; ++ch)
            {
                const double a = audio.getSample(ch, i);
                const double b = audio.getSample(ch, juce::jmin(i + 1, n - 1));
                if (a == 0.0 && b == 0.0) continue;
                if (a == b || (a > 0.0 && b > 0.0) || (a < 0.0 && b < 0.0))
                { valid = false; break; }
                const double t = a / (a - b);
                if (root >= 0.0 && std::abs(t - root) > 1.0e-12)
                { valid = false; break; }
                root = t;
            }
            if (!valid) continue;
            if (root >= 0.0) consider(i + root);
            else
            {
                const double lower = std::max((double)i, (double)lo * n);
                const double upper = std::min((double)juce::jmin(i + 1, n - 1), (double)hi * n);
                if (lower <= upper) consider(juce::jlimit(lower, upper, target));
            }
        }
        if (!std::isfinite(best)) return; // Strict mode: retain the last marker position.
    }
    auto& marker = dragMode == loopStartHandle ? slot.loopStart : dragMode == loopEndHandle ? slot.loopEnd : dragMode == startHandle ? slot.start : slot.end;
    if (marker.load() == p) return;
    marker.store(p);
    repaint();
    if (onTrimChanged) onTrimChanged(selectedSlot, slot.start.load(), slot.end.load());
}


double MultiSamplomaticWaveformComponent::minimumViewWidth() const
{
    const auto sample = std::atomic_load(&processor.getSlot(selectedSlot).sample);
    return sample ? std::min(1.0, 32.0 / juce::jmax(1, sample->audio.getNumSamples())) : 1.0;
}

void MultiSamplomaticWaveformComponent::setView(double start, double width, bool notify, bool remember)
{
    width = juce::jlimit(minimumViewWidth(), 1.0, width);
    start = juce::jlimit(0.0, 1.0 - width, start);
    viewStart = start; viewEnd = start + width;
    repaint();
    if (notify && onViewChanged) onViewChanged(viewStart);
    if (remember && !processor.waveformAutoZoom.load())
        processor.rememberWaveformView(processor.getSamplePath(selectedSlot), start, width);
}


void MultiSamplomaticWaveformComponent::updateAutoZoom()
{
    const bool enabled = processor.waveformAutoZoom.load();
    const auto path = processor.getSamplePath(selectedSlot);
    const auto revision = processor.waveformViewRevision.load();
    const bool changed = path != viewPath || revision != viewRevision;
    if (!enabled)
    {
        if (changed || lastAutoEnabled)
        {
            const auto view = processor.getWaveformView(path);
            setView(view.start, view.width, true, false);
        }
        viewPath = path; viewRevision = revision;
        lastAutoEnabled = false;
        return;
    }
    // Never change the coordinate system during a mouse edit, including numeric trim drags.
    if (juce::ModifierKeys::getCurrentModifiersRealtime().isAnyMouseButtonDown()) return;
    const auto& slot = processor.getSlot(selectedSlot);
    const auto sample = std::atomic_load(&slot.sample);
    const float start = slot.start.load(), end = slot.end.load();
    if (!changed && lastAutoEnabled && lastAutoSlot == selectedSlot && lastAutoSample.lock() == sample
        && lastAutoStart == start && lastAutoEnd == end) return;
    viewPath = path; viewRevision = revision;
    lastAutoEnabled = true; lastAutoSlot = selectedSlot; lastAutoSample = sample;
    lastAutoStart = start; lastAutoEnd = end;
    if (!sample) { setView(0.0f, 1.0f, true, false); return; }
    const double width = juce::jlimit(minimumViewWidth(), 1.0, ((double)end - start) * 1.25);
    setView((start + end - width) * 0.5f, width, true, false);
}

void MultiSamplomaticWaveformComponent::zoomAt(float anchorPercent, float factor)
{
    const double oldWidth = viewEnd - viewStart;
    const double newWidth = juce::jlimit(minimumViewWidth(), 1.0, oldWidth * factor);
    const double anchor = viewStart + oldWidth * juce::jlimit(0.0f, 1.0f, anchorPercent);
    const double newStart = anchor - newWidth * juce::jlimit(0.0f, 1.0f, anchorPercent);
    setView(newStart, newWidth);
}
void MultiSamplomaticWaveformComponent::zoomIn() { zoomAt(0.5f, 0.5f); }
void MultiSamplomaticWaveformComponent::zoomOut() { zoomAt(0.5f, 2.0f); }
void MultiSamplomaticWaveformComponent::fitView() { setView(0.0f, 1.0f); }
void MultiSamplomaticWaveformComponent::setViewStartFromSlider(double value) { setView(value, viewEnd - viewStart); }
void MultiSamplomaticWaveformComponent::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    // Shift + wheel (or a sideways swipe) scrolls, as in the mapping editor.
    if (e.mods.isShiftDown() || std::abs(wheel.deltaX) > std::abs(wheel.deltaY))
    {
        const double delta = wheel.deltaX != 0.0f ? wheel.deltaX : wheel.deltaY;
        const double width = viewEnd - viewStart;
        setView(viewStart - delta * width * 0.5, width);
        return;
    }
    if (wheel.deltaY == 0.0f) return;
    const float anchor = juce::jlimit(0.0f, 1.0f, (e.position.x - 12.0f) / juce::jmax(1.0f, (float)getWidth() - 24.0f));
    zoomAt(anchor, wheel.deltaY > 0.0f ? 0.8f : 1.25f);
}


MultiSamplomaticADSRComponent::MultiSamplomaticADSRComponent(MultiSamplomaticAudioProcessor& p) : processor(p)
{
    for (auto* b : { &volumeButton, &filterButton })
    {
        addAndMakeVisible(*b);
        b->setColour(juce::TextButton::buttonColourId, juce::Colour(0xff263240));
    }
    volumeButton.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff1f7a6d));
    filterButton.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff8a6420));
    volumeButton.setTooltip("Show and edit the volume envelope");
    filterButton.setTooltip("Show and edit the filter envelope");
    volumeButton.onClick = [this] { setFilterMode(false); };
    filterButton.onClick = [this] { setFilterMode(true); };
    volumeButton.setToggleState(true, juce::dontSendNotification);
}

void MultiSamplomaticADSRComponent::resized()
{
    const auto plot = graphArea().toNearestInt();
    volumeButton.setBounds(plot.getX() + 4, plot.getY() + 2, 70, 18);
    filterButton.setBounds(plot.getX() + 76, plot.getY() + 2, 70, 18);
}

void MultiSamplomaticADSRComponent::setFilterMode(bool shouldShowFilter)
{
    const bool changed = filterMode != shouldShowFilter;
    filterMode = shouldShowFilter;
    if (changed && onModeChanged) onModeChanged();
    volumeButton.setToggleState(!filterMode, juce::dontSendNotification);
    filterButton.setToggleState(filterMode, juce::dontSendNotification);
    repaint();
}

MultiSamplomaticADSRComponent::Times MultiSamplomaticADSRComponent::shownEnvelope() const
{
    auto& slot = processor.getSlot(selectedSlot);
    if (filterMode) return { slot.filterAttack, slot.filterDecay, slot.filterSustain, slot.filterRelease };
    return { slot.attack, slot.decay, slot.sustain, slot.release };
}

juce::Rectangle<float> MultiSamplomaticADSRComponent::graphArea() const
{
    return getLocalBounds().toFloat().reduced(8.0f, 6.0f);
}

// How fast the sample is consumed at the root note. With KEEP LENGTH and a pitch
// shifter in use, PITCH no longer changes the timing.
double MultiSamplomaticADSRComponent::playbackSpeed() const
{
    auto& slot = processor.getSlot(selectedSlot);
    const double speed = slot.speed.load();
    if (processor.getActivePitchMode() != MultiSamplomaticAudioProcessor::classicPitchMode
        && (slot.keepLength.load() || std::abs(speed - 1.0) > 1.0e-6))
        return speed;
    return std::pow(2.0, slot.pitch.load() / 12.0) * speed;
}

// Seconds START-END lasts when played at the root note.
double MultiSamplomaticADSRComponent::sampleSeconds() const
{
    auto& slot = processor.getSlot(selectedSlot);
    const auto sample = std::atomic_load(&slot.sample);
    if (!sample || sample->audio.getNumSamples() == 0 || sample->sourceRate <= 0.0) return 1.0;
    const double region = juce::jmax(0.0001, (double)slot.end.load() - (double)slot.start.load());
    const double speed = playbackSpeed();
    return juce::jmax(0.001, region * sample->audio.getNumSamples() / sample->sourceRate / speed);
}

// The note-off shown is only for the picture. Until it is dragged, it is placed
// so that the release finishes as the sample ends.
float MultiSamplomaticADSRComponent::noteOffSeconds() const
{
    if (manualNoteOff >= 0.0f) return manualNoteOff;
    auto& slot = processor.getSlot(selectedSlot);
    const float length = (float)sampleSeconds();
    if (slot.loop.load() && !slot.oneShot.load()) return length;
    return juce::jmax(juce::jmin(length, slot.attack.load() + slot.decay.load()), length - slot.release.load());
}

double MultiSamplomaticADSRComponent::visibleSeconds() const
{
    if (dragPoint != 0 && dragSpan > 0.0) return dragSpan; // hold still while dragging
    auto& slot = processor.getSlot(selectedSlot);
    double span = sampleSeconds();
    if (!slot.oneShot.load() && (manualNoteOff >= 0.0f || (slot.loop.load())))
        span = juce::jmax(span, (double)noteOffSeconds() + juce::jmax(slot.release.load(), shownEnvelope().release.load()));
    return juce::jmax(0.005, span * 1.04 / zoom);
}

// Handle positions: 0 = attack, 1 = decay/sustain, 2 = release end, 3 = note-off.
std::array<juce::Point<float>, 4> MultiSamplomaticADSRComponent::handlePoints() const
{
    const auto envelope = shownEnvelope();
    const auto plot = graphArea();
    const float base = plot.getBottom() - 14.0f, peak = plot.getY() + 26.0f;
    const float pps = plot.getWidth() / (float)visibleSeconds();
    const float a = envelope.attack.load(), d = envelope.decay.load(), s = envelope.sustain.load();
    const float off = noteOffSeconds();
    return { juce::Point<float>(plot.getX() + a * pps, peak),
             juce::Point<float>(plot.getX() + (a + d) * pps, base - s * (base - peak)),
             juce::Point<float>(plot.getX() + (off + envelope.release.load()) * pps, base),
             juce::Point<float>(plot.getX() + off * pps, plot.getBottom() - 6.0f) };
}

std::atomic<float>& MultiSamplomaticADSRComponent::shownCurve(int line) const
{
    auto& slot = processor.getSlot(selectedSlot);
    if (filterMode) return line == 0 ? slot.filterAttackCurve : line == 1 ? slot.filterDecayCurve : slot.filterReleaseCurve;
    return line == 0 ? slot.attackCurve : line == 1 ? slot.decayCurve : slot.releaseCurve;
}

float MultiSamplomaticADSRComponent::shownLevelAt(float seconds) const
{
    const auto shown = shownEnvelope();
    const float attack = juce::jmax(0.001f, shown.attack.load());
    const float decay = juce::jmax(filterMode ? 0.020f : 0.001f, shown.decay.load());
    const float sustain = shown.sustain.load();
    const float release = juce::jmax(filterMode ? 0.020f : 0.003f, shown.release.load());
    auto held = [&](float t)
    {
        if (t < attack) return EnvCurve::attack(t / attack, shownCurve(0).load());
        if (t < attack + decay) return EnvCurve::decay((t - attack) / decay, sustain, shownCurve(1).load());
        return sustain;
    };
    const float off = noteOffSeconds();
    if (processor.getSlot(selectedSlot).oneShot.load() || seconds < off) return held(seconds);
    return held(off) * EnvCurve::release(1.0f - (seconds - off) / release, shownCurve(2).load());
}

void MultiSamplomaticADSRComponent::refreshIfChanged()
{
    auto& slot = processor.getSlot(selectedSlot);
    const auto sample = std::atomic_load(&slot.sample);
    const std::array<double, 27> now {
        playbackSpeed(),
        (double)selectedSlot, (double)(size_t)sample.get(), slot.start.load(), slot.end.load(), slot.pitch.load(),
        slot.attack.load(), slot.decay.load(), slot.sustain.load(), slot.release.load(),
        slot.reverse.load() ? 1.0 : 0.0, slot.oneShot.load() ? 1.0 : 0.0,
        slot.loop.load() ? (slot.sustainLoop.load() ? 2.0 : 1.0) : 0.0,
        (double)slot.loopStart.load() + 2.0 * slot.loopEnd.load() + 8.0 * slot.loopCrossfadeMs.load(),
        slot.filterAttack.load(), slot.filterDecay.load(), slot.filterSustain.load(), slot.filterRelease.load(),
        slot.filterEnvAmount.load(), slot.filterEnabled.load() ? 1.0 : 0.0,
        slot.attackCurve.load(), slot.decayCurve.load(), slot.releaseCurve.load(), slot.filterAttackCurve.load(), slot.filterDecayCurve.load(), slot.filterReleaseCurve.load(),
        (processor.globalFilterMode.load() ? 2.0 : 0.0) + (processor.globalFilterEnabled.load() ? 1.0 : 0.0) };
    if (now != lastDrawn) { lastDrawn = now; repaint(); }
}

void MultiSamplomaticADSRComponent::paint(juce::Graphics& g)
{
    g.setColour(juce::Colour(panel));
    g.fillRoundedRectangle(getLocalBounds().toFloat(), 8.0f);
    const auto plot = graphArea();
    g.setColour(juce::Colour(0xff1a222d));
    g.fillRoundedRectangle(plot, 5.0f);

    auto& slot = processor.getSlot(selectedSlot);
    const float attack = juce::jmax(0.001f, slot.attack.load());
    const float decay = juce::jmax(0.001f, slot.decay.load());
    const float sustain = slot.sustain.load();
    const float release = juce::jmax(0.003f, slot.release.load());
    const bool oneShot = slot.oneShot.load();
    const bool looping = slot.loop.load() && !oneShot;
    const float off = noteOffSeconds();
    const double span = visibleSeconds();
    const float base = plot.getBottom() - 14.0f, peak = plot.getY() + 26.0f;
    const float height = juce::jmax(1.0f, base - peak);
    const float pps = plot.getWidth() / (float)span;

    auto held = [&](float t)
    {
        if (t < attack) return EnvCurve::attack(t / attack, slot.attackCurve.load());
        if (t < attack + decay) return EnvCurve::decay((t - attack) / decay, sustain, slot.decayCurve.load());
        return sustain;
    };
    auto level = [&](float t)
    {
        if (oneShot || t < off) return held(t);
        return held(off) * EnvCurve::release(1.0f - (t - off) / release, slot.releaseCurve.load());
    };

    g.setFont(10.0f);
    for (int i = 0; i < 4; ++i)
    {
        const float x = plot.getX() + plot.getWidth() * i / 4.0f;
        g.setColour(juce::Colour(0xff354456));
        g.drawVerticalLine((int)x, plot.getY(), plot.getBottom());
        const double t = span * i / 4.0;
        g.setColour(juce::Colour(textMuted));
        g.drawText(t < 1.0 ? juce::String(juce::roundToInt(t * 1000.0)) + " ms" : juce::String(t, 2) + " s",
                   (int)x + 3, (int)plot.getBottom() - 13, 70, 12, juce::Justification::centredLeft);
    }

    const auto sample = std::atomic_load(&slot.sample);
    if (sample && sample->audio.getNumSamples() > 0)
    {
        const auto& audio = sample->audio;
        const int total = audio.getNumSamples();
        const int first = juce::jlimit(0, total - 1, (int)(slot.start.load() * total));
        const int last = juce::jlimit(first + 1, total, (int)(slot.end.load() * total));
        const int length = last - first;
        const bool reverse = slot.reverse.load();
        const double framesPerSecond = sample->sourceRate * playbackSpeed();

        // Loop points as offsets in playback order.
        const int lo = juce::jlimit(first, last - 1, (int)(total * slot.loopStart.load()));
        const int hi = juce::jlimit(lo + 1, last, (int)(total * slot.loopEnd.load()));
        const int loopBegin = reverse ? last - hi : lo - first;
        const int loopLength = hi - lo;
        const double fade = juce::jmin(loopLength * 0.5, sample->sourceRate * 0.001 * slot.loopCrossfadeMs.load());
        const double skip = fade >= 1.0 && loopLength >= 4 ? fade : 0.0;
        auto wrapped = [&](double f)
        {
            if (!looping || f < loopBegin + loopLength) return f;
            return loopBegin + skip + std::fmod(f - loopBegin - loopLength, loopLength - skip);
        };
        auto playFrame = [&](double t)
        {
            // Sustain loops carry on to the end after note-off.
            if (looping && slot.sustainLoop.load() && t > off)
                return wrapped(off * framesPerSecond) + (t - off) * framesPerSecond;
            return wrapped(t * framesPerSecond);
        };

        const float centre = (base + peak) * 0.5f;
        const float scale = height * 0.5f;
        const double secondsPerPixel = span / plot.getWidth();
        const int columns = (int)plot.getWidth();
        const int frames = juce::jmax(1, (int)(secondsPerPixel * framesPerSecond));
        const int step = juce::jmax(1, frames / 128);
        for (int px = 0; px < columns; ++px)
        {
            const double t = px * secondsPerPixel;
            const double begin = playFrame(t);
            if (begin >= length) continue; // the audio has run out
            float low = 0.0f, high = 0.0f;
            for (int j = 0; j < frames; j += step)
            {
                const int f = (int)begin + j;
                if (f >= length) break;
                const int index = reverse ? last - 1 - f : first + f;
                for (int ch = 0; ch < audio.getNumChannels(); ++ch)
                {
                    const float v = audio.getSample(ch, index);
                    low = juce::jmin(low, v); high = juce::jmax(high, v);
                }
            }
            low = juce::jlimit(-1.0f, 1.0f, low); high = juce::jlimit(-1.0f, 1.0f, high);
            const float x = plot.getX() + (float)px + 0.5f;
            const float amount = level((float)t);
            g.setColour(juce::Colour(0xff52616e));
            g.drawVerticalLine((int)x, centre - high * scale, centre - low * scale + 1.0f);
            g.setColour(juce::Colour(accent).withAlpha(0.85f));
            g.drawVerticalLine((int)x, centre - high * scale * amount, centre - low * scale * amount + 1.0f);
        }
    }

    // The waveform always shows volume; the line shows whichever envelope is selected.
    const auto shown = shownEnvelope();
    const float shownSustain = shown.sustain.load();
    const auto lineColour = juce::Colour(filterMode ? 0xffe0a84b : accent);

    juce::Path envelope;
    envelope.startNewSubPath(plot.getX(), base);
    const int points = juce::jmax(2, (int)plot.getWidth());
    for (int i = 0; i <= points; ++i)
    {
        const float x = plot.getX() + plot.getWidth() * i / points;
        envelope.lineTo(x, base - shownLevelAt((x - plot.getX()) / pps) * height);
    }
    {
        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(plot.toNearestInt());
        g.setColour(lineColour);
        g.strokePath(envelope, juce::PathStrokeType(2.5f));
    }

    const auto handles = handlePoints();
    if (!oneShot && handles[3].x <= plot.getRight())
    {
        const float dashes[] { 4.0f, 3.0f };
        g.setColour(juce::Colour(0xffe5f5f2));
        g.drawDashedLine({ handles[3].x, peak, handles[3].x, plot.getBottom() }, dashes, 2);
        g.fillRect(handles[3].x - 5.0f, handles[3].y - 5.0f, 10.0f, 10.0f);
        g.drawText("OFF", (int)handles[3].x + 7, (int)plot.getBottom() - 26, 30, 12, juce::Justification::centredLeft);
    }
    const char* names[] { "A", "D/S", "R" };
    for (int i = 0; i < (oneShot ? 2 : 3); ++i)
    {
        const auto point = handles[(size_t)i];
        if (point.x > plot.getRight() + 6.0f) continue;
        g.setColour(lineColour);
        g.fillEllipse(point.x - 5.5f, point.y - 5.5f, 11.0f, 11.0f);
        g.setColour(juce::Colour(0xffe5f5f2));
        g.drawEllipse(point.x - 5.5f, point.y - 5.5f, 11.0f, 11.0f, 1.2f);
        g.drawText(names[i], (int)point.x + 7, (int)(i == 2 ? point.y - 14.0f : point.y - 6.0f), 26, 12, juce::Justification::centredLeft);
    }

    auto time = [](float t) { return t < 1.0f ? juce::String(juce::roundToInt(t * 1000.0f)) + " ms" : juce::String(t, 2) + " s"; };
    const bool brief = !filterButton.isVisible();
    juce::String text = juce::String(brief ? "" : filterMode ? "FILTER ENVELOPE    " : "VOLUME ENVELOPE    ") + "A " + time(shown.attack.load())
        + "   D " + time(shown.decay.load()) + "   S " + juce::String(juce::roundToInt(shownSustain * 100.0f))
        + "%   R " + time(shown.release.load());
    if (filterMode)
    {
        const bool on = processor.globalFilterMode.load() ? processor.globalFilterEnabled.load() : slot.filterEnabled.load();
        if (!on) text = "FILTER IS OFF    " + text;
        else if (slot.filterEnvAmount.load() == 0.0f) text = "FILTER ENV IS 0    " + text;
    }
    if (zoom > 1.01f) text << "   zoom x" << juce::String(zoom, 1);
    g.setColour(juce::Colour(0xffd4e5e9));
    g.setFont(juce::Font(11.0f, juce::Font::bold));
    g.drawText(text, plot.toNearestInt().reduced(6, 2).removeFromTop(18), juce::Justification::centredRight);
}

int MultiSamplomaticADSRComponent::pointAt(juce::Point<float> position) const
{
    const bool oneShot = processor.getSlot(selectedSlot).oneShot.load();
    const auto handles = handlePoints();
    int found = 0;
    float best = 16.0f;
    for (int i = 0; i < (oneShot ? 2 : 4); ++i)
    {
        const float d = handles[(size_t)i].getDistanceFrom(position);
        if (d < best) { best = d; found = i + 1; }
    }
    if (found != 0) return found;
    // The sustain line runs from the decay point to note-off (or to the edge for one-shots).
    const auto plot = graphArea();
    const float right = oneShot ? plot.getRight() : juce::jmin(plot.getRight(), handles[3].x);
    if (position.x > handles[1].x && position.x < right && std::abs(position.y - handles[1].y) <= 7.0f) return 5;

    // The sloping lines, measured against the curve as drawn.
    const float base = plot.getBottom() - 14.0f, height = juce::jmax(1.0f, base - (plot.getY() + 26.0f));
    const float pps = plot.getWidth() / (float)visibleSeconds();
    const float from[] { plot.getX(), handles[0].x, handles[3].x };
    const float to[] { handles[0].x, handles[1].x, handles[2].x };
    float nearest = 7.0f;
    for (int line = 0; line < (oneShot ? 2 : 3); ++line)
    {
        juce::Point<float> last;
        for (int i = 0; i <= 48; ++i)
        {
            const float x = from[line] + (to[line] - from[line]) * i / 48.0f;
            // Sample just inside the ends, so each line keeps to its own stage.
            const float inside = juce::jlimit(from[line] + 0.01f, juce::jmax(from[line] + 0.01f, to[line] - 0.01f), x);
            const juce::Point<float> point(x, base - shownLevelAt((inside - plot.getX()) / pps) * height);
            if (i > 0)
            {
                juce::Point<float> onLine;
                const float d = juce::Line<float>(last, point).getDistanceFromPoint(position, onLine);
                if (d < nearest && position.x < plot.getRight()) { nearest = d; found = 6 + line; }
            }
            last = point;
        }
    }
    return found;
}

void MultiSamplomaticADSRComponent::mouseMove(const juce::MouseEvent& e)
{
    const int point = pointAt(e.position);
    setMouseCursor(point == 2 ? juce::MouseCursor::UpDownLeftRightResizeCursor
                 : point >= 5 ? juce::MouseCursor::UpDownResizeCursor
                 : point != 0 ? juce::MouseCursor::LeftRightResizeCursor
                              : juce::MouseCursor::NormalCursor);
}

void MultiSamplomaticADSRComponent::mouseDown(const juce::MouseEvent& e)
{
    const double span = visibleSeconds();
    const int found = pointAt(e.position);
    dragSpan = span;
    dragPoint = found;
    editRecorded = false;
    lastDrag = e.position;
    const auto envelope = shownEnvelope();
    dragAttack = envelope.attack.load(); dragDecay = envelope.decay.load();
    dragSustain = envelope.sustain.load(); dragRelease = envelope.release.load();
    dragNoteOff = noteOffSeconds();
    if (dragPoint >= 6) dragCurve = shownCurve(dragPoint - 6).load();
    // Keep the marker still while the release length is being dragged.
    if (dragPoint == 3) manualNoteOff = dragNoteOff;
}

void MultiSamplomaticADSRComponent::mouseDrag(const juce::MouseEvent& e)
{
    if (dragPoint == 0 || !e.mouseWasDraggedSinceMouseDown()) return;
    const auto plot = graphArea();
    const float fine = e.mods.isShiftDown() ? 0.1f : 1.0f;
    const float seconds = (e.position.x - lastDrag.x) * fine * (float)(dragSpan / plot.getWidth());
    const float amount = (lastDrag.y - e.position.y) * fine / juce::jmax(1.0f, plot.getHeight() - 40.0f);
    lastDrag = e.position;
    if (dragPoint == 4)
    {
        dragNoteOff = juce::jlimit(0.0f, 60.0f, dragNoteOff + seconds);
        manualNoteOff = dragNoteOff;
        repaint();
        return;
    }
    if (dragPoint >= 6)
    {
        const int line = dragPoint - 6;
        dragCurve = juce::jlimit(-1.0f, 1.0f, dragCurve + amount * 2.0f);
        if (dragCurve == shownCurve(line).load()) return;
        if (!editRecorded) { if (onBeginEdit) onBeginEdit(); editRecorded = true; }
        shownCurve(line).store(dragCurve);
        if (onCurveChanged) onCurveChanged(selectedSlot, line, dragCurve);
        processor.notifyStateChanged();
        repaint();
        return;
    }
    const auto envelope = shownEnvelope();
    float attack = envelope.attack.load(), decay = envelope.decay.load(), sustain = envelope.sustain.load(), release = envelope.release.load();
    if (dragPoint == 1) attack = dragAttack = juce::jlimit(0.001f, 5.0f, dragAttack + seconds);
    else if (dragPoint == 2)
    {
        decay = dragDecay = juce::jlimit(filterMode ? 0.020f : 0.001f, 5.0f, dragDecay + seconds);
        sustain = dragSustain = juce::jlimit(0.0f, 1.0f, dragSustain + amount);
    }
    else if (dragPoint == 5) sustain = dragSustain = juce::jlimit(0.0f, 1.0f, dragSustain + amount);
    else if (dragPoint == 3) release = dragRelease = juce::jlimit(filterMode ? 0.020f : 0.001f, 10.0f, dragRelease + seconds);
    const int changed = (attack != envelope.attack.load() ? 1 : 0) | (decay != envelope.decay.load() ? 2 : 0)
        | (sustain != envelope.sustain.load() ? 4 : 0) | (release != envelope.release.load() ? 8 : 0);
    if (changed == 0) return;
    if (!editRecorded) { if (onBeginEdit) onBeginEdit(); editRecorded = true; }
    envelope.attack.store(attack); envelope.decay.store(decay); envelope.sustain.store(sustain); envelope.release.store(release);
    if (filterMode)
    {
        if (onFilterEnvelopeChanged)
            onFilterEnvelopeChanged(selectedSlot, attack, decay, sustain, release, changed);
    }
    else if (onEnvelopeChanged)
        onEnvelopeChanged(selectedSlot, attack, decay, sustain, release);
    processor.notifyStateChanged();
    repaint();
}

void MultiSamplomaticADSRComponent::mouseUp(const juce::MouseEvent&)
{
    dragPoint = 0; editRecorded = false; dragSpan = 0.0;
    repaint();
}

void MultiSamplomaticADSRComponent::mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel)
{
    if (wheel.deltaY == 0.0f) return;
    zoom = juce::jlimit(1.0f, 200.0f, zoom * (wheel.deltaY > 0.0f ? 1.25f : 0.8f));
    repaint();
}

void MultiSamplomaticADSRComponent::mouseDoubleClick(const juce::MouseEvent& e)
{
    // On a bent line: straighten it. Anywhere else: reset the view.
    const int point = pointAt(e.position);
    if (point >= 6 && shownCurve(point - 6).load() != 0.0f)
    {
        if (onBeginEdit) onBeginEdit();
        shownCurve(point - 6).store(0.0f);
        if (onCurveChanged) onCurveChanged(selectedSlot, point - 6, 0.0f);
        processor.notifyStateChanged();
    }
    else { zoom = 1.0f; manualNoteOff = -1.0f; }
    repaint();
}

namespace {
juce::PropertiesFile::Options layoutOptions()
{
    juce::PropertiesFile::Options o;
    o.applicationName = "MultiSamplomatic V5";
    o.filenameSuffix = "settings";
    o.folderName = "Open Audio Tools";
    return o;
}
}

juce::Point<int> MultiSamplomaticAudioProcessorEditor::availableEditorSize() const
{
    const auto& displays = juce::Desktop::getInstance().getDisplays();
    auto* display = isShowing() ? displays.getDisplayForRect(getScreenBounds())
                                : displays.getDisplayForPoint(juce::Desktop::getMousePosition());
    const auto area = display != nullptr ? display->userArea : juce::Rectangle<int>(0, 0, 1920, 1080);
    // The host can apply a separate transform to the editor after construction.
    // Use the larger scale as a conservative bound, not their product.
    const float hostScale = juce::Component::getApproximateScaleFactorForComponent(this);
    const float dpi = juce::jmax(1.0f, juce::jmax(hostScale, display != nullptr ? (float)display->scale : 1.0f));
    // userArea is already in logical pixels, so Studio does not divide by the
    // Windows scaling a second time (that would shrink it on a 150% laptop).
    if (studioLayout)
        return { juce::jmax(1, area.getWidth() - 32), juce::jmax(1, area.getHeight() - 110) };
    return { juce::jmax(1, (int)std::floor((area.getWidth() - 32) / dpi)),
             juce::jmax(1, (int)std::floor((area.getHeight() - 100) / dpi)) };
}

void MultiSamplomaticAudioProcessorEditor::applyLayoutSize()
{
    juce::PropertiesFile prefs(layoutOptions());
    const juce::String prefix = studioLayout ? "studio" : compactLayout ? "compact" : "classic";
    const int minW = studioLayout ? 1200 : 1260;
    const int minH = studioLayout ? 580 : compactLayout ? 660 : 740;
    lastAvailableEditorSize = availableEditorSize();
    const int availableW = lastAvailableEditorSize.x;
    const int availableH = lastAvailableEditorSize.y;
    int preferredW = juce::jmax(minW, prefs.getIntValue(prefix + "Width", studioLayout ? 1280 : 1260));
    int preferredH = juce::jmax(minH, prefs.getIntValue(prefix + "Height", studioLayout ? 660 : compactLayout ? 850 : 1080));
    if (studioLayout)
    {
        // Studio reflows to the space available, and only scales below its minimum size.
        preferredW = juce::jlimit(minW, juce::jmax(minW, availableW), preferredW);
        preferredH = juce::jlimit(minH, juce::jmax(minH, availableH), preferredH);
    }
    // Fit the preferred layout, not just its minimum height.
    fitScale = juce::jmin(1.0f, juce::jmin((float)availableW / preferredW, (float)availableH / preferredH));
    layoutContent.setTransform(juce::AffineTransform::scale(fitScale));
    setResizable(true, true);
    setResizeLimits(juce::jmax(1, juce::roundToInt(minW * fitScale)), juce::jmax(1, juce::roundToInt(minH * fitScale)), availableW, availableH);
    setSize(juce::jmax(1, juce::roundToInt(preferredW * fitScale)), juce::jmax(1, juce::roundToInt(preferredH * fitScale)));
    initialLayoutSize = {getWidth(), getHeight()};
    resized();
}

void MultiSamplomaticAudioProcessorEditor::saveLayoutPreference()
{
    if (!layoutReady) return;
    juce::PropertiesFile prefs(layoutOptions());
    const juce::String prefix = studioLayout ? "studio" : compactLayout ? "compact" : "classic";
    if (initialLayoutSize != juce::Point<int>(getWidth(), getHeight())) {
        prefs.setValue(prefix + "Width", juce::roundToInt(getWidth() / fitScale));
        prefs.setValue(prefix + "Height", juce::roundToInt(getHeight() / fitScale));
    }
    prefs.saveIfNeeded();
}

MultiSamplomaticAudioProcessorEditor::~MultiSamplomaticAudioProcessorEditor()
{
    stopTimer();
    processor.releaseAudition();
    saveLayoutPreference();
}

void MultiSamplomaticAudioProcessorEditor::showLayoutMenu()
{
    juce::PopupMenu menu;
    menu.addItem(1, "Compact layout", true, !studioLayout && compactLayout);
    menu.addItem(2, "Classic layout", true, !studioLayout && !compactLayout);
    menu.addItem(3, "Studio layout (new)", true, studioLayout);
    juce::Component::SafePointer<MultiSamplomaticAudioProcessorEditor> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&title), [safe](int result) {
        if (safe == nullptr || result == 0) return;
        safe->saveLayoutPreference();
        safe->studioLayout = result == 3;
        if (result != 3) safe->compactLayout = result == 1;
        {
            juce::PropertiesFile prefs(layoutOptions());
            prefs.setValue("studio", safe->studioLayout);
            prefs.setValue("compact", safe->compactLayout);
            prefs.saveIfNeeded();
        }
        safe->applyLayoutSize();
    });
}

void MultiSamplomaticAudioProcessorEditor::showPitchModeMenu()
{
    // Menu IDs are the pitch mode + 3, because 0 means that the menu was dismissed.
    constexpr int idOffset = 3;
    // Some engines encode every combination of their settings as a separate submode
    // (thousands of entries). Those are offered with their default settings only.
    constexpr int maxListedSubModes = 100;
    const auto& reaper = processor.getReaperPitchShift();
    const int current = processor.getPitchMode();
    juce::PopupMenu menu;
    juce::String name;
    menu.addItem(MultiSamplomaticAudioProcessor::classicPitchMode + idOffset, "Classic (pitch changes length)",
                 true, current == MultiSamplomaticAudioProcessor::classicPitchMode);
    if (reaper.isSupported(reaper.getProjectMode()))
    {
        reaper.getMode(reaper.getProjectMode() >> 16, name);
        menu.addItem(MultiSamplomaticAudioProcessor::projectPitchMode + idOffset, "Same as REAPER project (" + name + ")",
                     true, current == MultiSamplomaticAudioProcessor::projectPitchMode);
    }
    menu.addSeparator();
    if (!reaper.isAvailable())
        menu.addItem("Length-preserving modes require REAPER", false, false, nullptr);
    for (int mode = 0; reaper.getMode(mode, name); ++mode)
    {
        if (name.isEmpty()) continue;
        const int quality = mode << 16;
        const bool ticked = current >= 0 && (current >> 16) == mode;
        const auto subModes = reaper.getSubModes(mode);
        if (subModes.size() <= 1 || subModes.size() > maxListedSubModes)
        {
            menu.addItem(quality + idOffset, name, true, ticked);
            continue;
        }
        juce::PopupMenu subMenu;
        for (int i = 0; i < subModes.size(); ++i)
            if (!subModes[i].containsIgnoreCase("multi-")) // variants for multichannel tracks; voices are stereo
                subMenu.addItem(quality + i + idOffset, subModes[i], true, current == quality + i);
        menu.addSubMenu(name, subMenu, true, nullptr, ticked);
    }
    constexpr int lowCpuStartId = 0x7fffffff; // cannot collide with a pitch mode
    menu.addSeparator();
    menu.addItem(lowCpuStartId, "Low CPU note start (start of note is resampled)", true, processor.lowCpuStart.load());
    juce::Component::SafePointer<MultiSamplomaticAudioProcessorEditor> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&pitchModeButton), [safe](int result) {
        if (safe != nullptr && result == lowCpuStartId)
        {
            safe->processor.lowCpuStart.store(!safe->processor.lowCpuStart.load());
            safe->processor.notifyStateChanged();
            return;
        }
        if (safe == nullptr || result == 0 || result - idOffset == safe->processor.getPitchMode()) return;
        safe->processor.recordUndoState(); safe->refreshUndoButtons();
        safe->processor.setPitchMode(result - idOffset);
        safe->refreshPitchModeButton();
        safe->processor.notifyStateChanged();
    });
}

void MultiSamplomaticAudioProcessorEditor::refreshPitchModeButton()
{
    const auto& reaper = processor.getReaperPitchShift();
    const int mode = processor.getActivePitchMode();
    shownPitchMode = processor.getPitchMode();
    shownActivePitchMode = mode;
    juce::String text = "Classic", details = "Notes are resampled: transposing also changes the length.";
    if (shownPitchMode != MultiSamplomaticAudioProcessor::classicPitchMode)
    {
        if (mode != MultiSamplomaticAudioProcessor::classicPitchMode)
        {
            reaper.getMode(mode >> 16, text);
            const auto subMode = reaper.getSubModes(mode >> 16)[mode & 0xffff];
            details = text + ": " + subMode + "\nTransposing keeps the original length.";
            if ((mode & 0xffff) != 0) text << ": " << subMode;
            if (shownPitchMode == MultiSamplomaticAudioProcessor::projectPitchMode)
            {
                text = "Project: " + text;
                details = "Follows the REAPER project's default pitch shift mode.\n" + details;
            }
        }
        else
        {
            text = "Classic (mode unavailable)";
            details = "The saved mode is not available in this host, so notes play in Classic mode. The choice is kept.";
        }
    }
    pitchModeButton.setButtonText(text);
    pitchModeButton.setTooltip("Pitch shifter for samples with KEEP LENGTH on\n" + details);
}

MultiSamplomaticAudioProcessorEditor::MultiSamplomaticAudioProcessorEditor(MultiSamplomaticAudioProcessor& p)
     : AudioProcessorEditor(&p), processor(p), waveform(p), adsr(p)
{
    addAndMakeVisible(layoutContent);
    layoutContent.setInterceptsMouseClicks(false, true);
    setWantsKeyboardFocus(true);
    mapping.setWantsKeyboardFocus(true);
    layoutContent.addChildComponent(velocityLayers);
    layoutContent.addChildComponent(velocityOrder);
    velocityOrder.addItem("Filename", 1); velocityOrder.addItem("RMS loudness", 2); velocityOrder.addItem("Peak level", 3);
    velocityOrder.setSelectedId(1, juce::dontSendNotification);
    velocityLayers.setTooltip("Stack imported samples into velocity layers sharing one key zone");
    layoutContent.addAndMakeVisible(mappingToggle);
    layoutContent.addChildComponent(mapping);
    layoutContent.addChildComponent(mappingLarger);
    layoutContent.addChildComponent(mappingSmaller);
    layoutContent.addChildComponent(mappingZoomIn); layoutContent.addChildComponent(mappingZoomOut);
    layoutContent.addChildComponent(mappingFit); layoutContent.addChildComponent(mappingAutoFollow); layoutContent.addChildComponent(mappingScroll);
    mappingZoomIn.onClick = [this] { mapping.zoom(0.75f, 0.5f); };
    mappingZoomOut.onClick = [this] { mapping.zoom(1.0f / 0.75f, 0.5f); };
    mappingFit.onClick = [this] { mapping.fit(); };
    mappingAutoFollow.onClick = [this] { processor.mappingFollow.store(mappingAutoFollow.getToggleState()); if (processor.mappingFollow.load()) mapping.follow(); processor.notifyStateChanged(); };
    mappingScroll.setSliderStyle(juce::Slider::LinearHorizontal);
    mappingScroll.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    mappingScroll.setRange(0.0, 1.0, 0.0);
    mappingScroll.onValueChange = [this] { mapping.setView((float)mappingScroll.getValue() * (128.0f - processor.mappingSpan.load()), processor.mappingSpan.load()); };
    mappingToggle.onClick = [this]
    {
        if (studioLayout) { studioMappingExpanded = !studioMappingExpanded; resized(); return; }
        processor.mappingOpen.store(!processor.mappingOpen.load()); updateMappingLayout(); processor.notifyStateChanged();
    };
    mappingLarger.onClick = [this] { processor.mappingHeight.store(juce::jmin(420, processor.mappingHeight.load() + 40)); updateMappingLayout(); processor.notifyStateChanged(); };
    mappingSmaller.onClick = [this] { processor.mappingHeight.store(juce::jmax(160, processor.mappingHeight.load() - 40)); updateMappingLayout(); processor.notifyStateChanged(); };
    masterVolumeLabel.setText("MASTER VOL (CC7)", juce::dontSendNotification);
    masterPanLabel.setText("MASTER PAN (CC10)", juce::dontSendNotification);
    masterVolumeLabel.setFont(juce::Font(12.0f));
    masterPanLabel.setFont(juce::Font(12.0f));
    layoutContent.addAndMakeVisible(masterVolumeLabel); layoutContent.addAndMakeVisible(masterPanLabel);
    for (auto* s : { &masterVolumeSlider, &masterPanSlider }) {
        s->setSliderStyle(juce::Slider::LinearHorizontal);
        s->setTextBoxStyle(juce::Slider::TextBoxRight, false, 65, 20);
        s->setTextValueSuffix("%"); layoutContent.addAndMakeVisible(*s);
    }
    masterVolumeSlider.setRange(0,100,0.1); masterPanSlider.setRange(-100,100,0.1);
    masterVolumeSlider.setDoubleClickReturnValue(true,100); masterPanSlider.setDoubleClickReturnValue(true,0);
    masterVolumeSlider.setValue(100 * processor.masterVolume.load(), juce::dontSendNotification);
    masterPanSlider.setValue(100 * processor.masterPan.load(), juce::dontSendNotification);
    masterVolumeSlider.onMasterValueEdit = [this](bool record) { const float v = (float)masterVolumeSlider.getValue()/100; if (v == processor.masterVolume.load()) return; if (record) processor.recordMasterUndoState(1); processor.editMasterFromUI(1, v); refreshUndoButtons(); };
    masterPanSlider.onMasterValueEdit = [this](bool record) { const float v = (float)masterPanSlider.getValue()/100; if (v == processor.masterPan.load()) return; if (record) processor.recordMasterUndoState(2); processor.editMasterFromUI(2, v); refreshUndoButtons(); };
    {
        juce::PropertiesFile prefs(layoutOptions());
        compactLayout = prefs.getBoolValue("compact", true);
        studioLayout = prefs.getBoolValue("studio", true);
    }
    for (auto* tab : { &studioSampleTab, &studioEnvelopeTab, &studioFilterTab })
    {
        layoutContent.addChildComponent(*tab);
        tab->setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff087c70));
    }
    studioSampleTab.onClick = [this] { setStudioTab(0); };
    studioEnvelopeTab.onClick = [this] { setStudioTab(1); };
    studioFilterTab.onClick = [this] { setStudioTab(2); };
    for (int n = 0; n < 4; ++n)
    {
        auto& s = studioFilterAdsr[(size_t)n];
        s.setSliderStyle(juce::Slider::LinearBar);
        s.setTextBoxStyle(juce::Slider::TextBoxRight, false, 42, 20);
        s.setScrollWheelEnabled(true);
        s.setColour(juce::Slider::trackColourId, juce::Colour(0xff7a5a24));
        if (n == 2) s.setRange(0.0, 1.0, 0.001);
        // Filter decay and release stop at 20 ms: any faster and they click.
        else if (n == 3) s.setRange(0.020, 10.0, 0.0001);
        else if (n == 1) s.setRange(0.020, 5.0, 0.0001);
        else s.setRange(0.001, 5.0, 0.0001);
        s.onBeginEdit = [this] { processor.recordUndoState(); refreshUndoButtons(); };
        s.onValueChange = [this, n]
        {
            const float v = (float)studioFilterAdsr[(size_t)n].getValue();
            applyToSelectedSlots([n, v](auto& slot)
            {
                auto& target = n == 0 ? slot.filterAttack : n == 1 ? slot.filterDecay : n == 2 ? slot.filterSustain : slot.filterRelease;
                target.store(v);
            });
            processor.notifyStateChanged();
            adsr.repaint();
        };
        layoutContent.addChildComponent(s);
    }
    studioCutoffLabel.setText("CUTOFF", juce::dontSendNotification);
    studioResonanceLabel.setText("RESONANCE", juce::dontSendNotification);
    for (auto* label : { &studioCutoffLabel, &studioResonanceLabel })
    {
        label->setColour(juce::Label::textColourId, juce::Colour(0xffd4e5e9));
        label->setFont(juce::Font(12.0f, juce::Font::bold));
        layoutContent.addChildComponent(*label);
    }
    adsr.onModeChanged = [this] { if (studioLayout && layoutReady) resized(); };
    applyLayoutSize();
    lastMappingFocus = selectedSlot;
    updateMappingLayout();
    title.setText("MultiSamplomatic V5", juce::dontSendNotification);
    title.setFont(juce::Font(25.0f, juce::Font::bold));
    title.setColour(juce::Label::textColourId, juce::Colour(0xfff1f4f8));
    layoutContent.addAndMakeVisible(title);
    title.addMouseListener(this, false);
    title.setTooltip("Right-click to choose Compact, Classic or Studio layout");
    layoutContent.addAndMakeVisible(undoButton);
    layoutContent.addAndMakeVisible(redoButton);
    undoButton.setTooltip("Undo the last sampler edit (Ctrl+Z; 20-step history)");
    redoButton.setTooltip("Redo the last undone sampler edit (Ctrl+Shift+Z)");
    undoButton.onClick = [this] { volumeVelocitySlider.resetMasterGesture(); filterEnvAmountSlider.resetMasterGesture(); filterEnvVelocitySlider.resetMasterGesture(); startVelocitySlider.resetMasterGesture(); masterVolumeSlider.resetMasterGesture(); masterPanSlider.resetMasterGesture(); if (processor.undo()) { refreshControlsFromProcessor(); updateVisibleLaneCount(); waveform.setSelectedSlot(selectedSlot); adsr.setSelectedSlot(selectedSlot); } refreshUndoButtons(); };
    redoButton.onClick = [this] { volumeVelocitySlider.resetMasterGesture(); filterEnvAmountSlider.resetMasterGesture(); filterEnvVelocitySlider.resetMasterGesture(); startVelocitySlider.resetMasterGesture(); masterVolumeSlider.resetMasterGesture(); masterPanSlider.resetMasterGesture(); if (processor.redo()) { refreshControlsFromProcessor(); updateVisibleLaneCount(); waveform.setSelectedSlot(selectedSlot); adsr.setSelectedSlot(selectedSlot); } refreshUndoButtons(); };

    subtitle.setText("128 sample slots  |  16 stereo outputs  |  MIDI key zones", juce::dontSendNotification);
    subtitle.setColour(juce::Label::textColourId, juce::Colour(textMuted));
    layoutContent.addAndMakeVisible(subtitle);
    selectedSlotLabel.setText("WAVEFORM - SLOT 01", juce::dontSendNotification);
    selectedSlotLabel.setColour(juce::Label::textColourId, juce::Colour(0xffd4e5e9));
    selectedSlotLabel.setFont(juce::Font(14.0f, juce::Font::bold));
    layoutContent.addAndMakeVisible(selectedSlotLabel);
    layoutContent.addAndMakeVisible(waveform);
    adsrLabel.setText("ADSR ENVELOPE - WAVEFORM PREVIEW", juce::dontSendNotification);
    adsrLabel.setColour(juce::Label::textColourId, juce::Colour(0xffd4e5e9));
    adsrLabel.setFont(juce::Font(12.0f, juce::Font::bold));
    layoutContent.addAndMakeVisible(adsr);
    volumeVelocityLabel.setText("VOL VELOCITY", juce::dontSendNotification);
    volumeVelocityLabel.setFont(juce::Font(12.0f, juce::Font::bold));
    layoutContent.addAndMakeVisible(volumeVelocityLabel);
    volumeVelocitySlider.setSliderStyle(juce::Slider::LinearHorizontal);
    volumeVelocitySlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 65, 20);
    volumeVelocitySlider.setRange(0.0, 100.0, 0.1);
    volumeVelocitySlider.setTextValueSuffix("%");
    volumeVelocitySlider.setDoubleClickReturnValue(true, 100.0);
    layoutContent.addAndMakeVisible(volumeVelocitySlider);
    layoutContent.addAndMakeVisible(invertVolumeVelocityToggle);
    volumeVelocitySlider.onMasterValueEdit = [this](bool record)
    {
        const float v = (float)volumeVelocitySlider.getValue() / 100.0f;
        if (v == processor.getSlot(selectedSlot).volumeVelocitySensitivity.load()) return;
        if (record) processor.recordUndoState();
        applyToSelectedSlots([v](auto& slot) { slot.volumeVelocitySensitivity.store(v); });
        processor.notifyStateChanged(); refreshUndoButtons();
    };
    invertVolumeVelocityToggle.onClick = [this]
    {
        volumeVelocitySlider.resetMasterGesture();
        processor.recordUndoState();
        const bool v = invertVolumeVelocityToggle.getToggleState();
        applyToSelectedSlots([v](auto& slot) { slot.invertVolumeVelocity.store(v); });
        processor.notifyStateChanged(); refreshUndoButtons();
    };
    startVelocityLabel.setText("START VELOCITY", juce::dontSendNotification);
    startVelocityLabel.setFont(juce::Font(12.0f, juce::Font::bold));
    layoutContent.addAndMakeVisible(startVelocityLabel);
    startVelocitySlider.setSliderStyle(juce::Slider::LinearHorizontal);
    startVelocitySlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 65, 20);
    startVelocitySlider.setRange(0.0, 100.0, 0.1);
    startVelocitySlider.setTextValueSuffix("%");
    startVelocitySlider.setDoubleClickReturnValue(true, 0.0);
    startVelocitySlider.setTooltip("How far into START-END velocity can move the start point. Softer hits skip further; Invert reverses this.");
    layoutContent.addAndMakeVisible(startVelocitySlider);
    startVelocitySlider.onMasterValueEdit = [this](bool record)
    {
        const float v = (float)startVelocitySlider.getValue() / 100.0f;
        if (v == processor.getSlot(selectedSlot).startVelocity.load()) return;
        if (record) processor.recordUndoState();
        applyToSelectedSlots([v](auto& slot)
        {
            // Turning it on removes volume sensitivity, so only the start changes.
            if (v > 0.0f && slot.startVelocity.load() == 0.0f) slot.volumeVelocitySensitivity.store(0.0f);
            slot.startVelocity.store(v);
        });
        volumeVelocitySlider.syncingMaster = true;
        volumeVelocitySlider.setValue(100.0 * processor.getSlot(selectedSlot).volumeVelocitySensitivity.load(), juce::dontSendNotification);
        volumeVelocitySlider.syncingMaster = false;
        processor.notifyStateChanged(); refreshUndoButtons();
    };
    velocityCurveLabel.setText("CURVE", juce::dontSendNotification);
    velocityCurveLabel.setFont(juce::Font(12.0f, juce::Font::bold));
    layoutContent.addAndMakeVisible(velocityCurveLabel);
    velocityCurveBox.addItem("Linear", 1);
    velocityCurveBox.addItem("Soft", 2);
    velocityCurveBox.addItem("Hard", 3);
    velocityCurveBox.setSelectedId(1, juce::dontSendNotification);
    velocityCurveBox.setTooltip("Velocity response for volume and sample start. Soft needs less force, Hard needs more.");
    layoutContent.addAndMakeVisible(velocityCurveBox);
    velocityCurveBox.onChange = [this]
    {
        const int curve = velocityCurveBox.getSelectedId() - 1;
        if (curve < 0 || curve == processor.getSlot(selectedSlot).velocityCurve.load()) return;
        volumeVelocitySlider.resetMasterGesture();
        startVelocitySlider.resetMasterGesture();
        processor.recordUndoState();
        applyToSelectedSlots([curve](auto& slot) { slot.velocityCurve.store(curve); });
        processor.notifyStateChanged(); refreshUndoButtons();
    };
    filterEnvAmountLabel.setText("FILTER ENV", juce::dontSendNotification);
    filterEnvVelocityLabel.setText("ENV VELOCITY", juce::dontSendNotification);
    for (auto* label : { &filterEnvAmountLabel, &filterEnvVelocityLabel })
    {
        label->setFont(juce::Font(12.0f, juce::Font::bold));
        layoutContent.addAndMakeVisible(*label);
    }
    for (auto* slider : { &filterEnvAmountSlider, &filterEnvVelocitySlider })
    {
        slider->setSliderStyle(juce::Slider::LinearHorizontal);
        slider->setTextBoxStyle(juce::Slider::TextBoxRight, false, 65, 20);
        slider->setDoubleClickReturnValue(true, 0.0);
        layoutContent.addAndMakeVisible(*slider);
    }
    filterEnvAmountSlider.setRange(-8.0, 8.0, 0.1);
    filterEnvAmountSlider.setTextValueSuffix(" oct");
    filterEnvAmountSlider.setTooltip("How far the filter envelope moves the cutoff, in octaves. Negative moves it down.");
    filterEnvVelocitySlider.setRange(0.0, 100.0, 0.1);
    filterEnvVelocitySlider.setTextValueSuffix("%");
    filterEnvVelocitySlider.setTooltip("How much velocity scales the filter envelope. Follows CURVE and INVERT VELOCITY.");
    filterEnvAmountSlider.onMasterValueEdit = [this](bool record)
    {
        const float v = (float)filterEnvAmountSlider.getValue();
        if (v == processor.getSlot(selectedSlot).filterEnvAmount.load()) return;
        if (record) processor.recordUndoState();
        const bool global = processor.globalFilterMode.load();
        applyToSelectedSlots([this, v, global](auto& slot)
        {
            // Bringing the envelope in switches the filter on, so it can be heard.
            if (v != 0.0f && slot.filterEnvAmount.load() == 0.0f)
            {
                if (global) processor.globalFilterEnabled.store(true);
                else slot.filterEnabled.store(true);
            }
            slot.filterEnvAmount.store(v);
        });
        if (v != 0.0f) adsr.setFilterMode(true);
        refreshFilterControls(); adsr.repaint();
        processor.notifyStateChanged(); refreshUndoButtons();
    };
    filterEnvVelocitySlider.onMasterValueEdit = [this](bool record)
    {
        const float v = (float)filterEnvVelocitySlider.getValue() / 100.0f;
        if (v == processor.getSlot(selectedSlot).filterEnvVelocity.load()) return;
        if (record) processor.recordUndoState();
        applyToSelectedSlots([v](auto& slot) { slot.filterEnvVelocity.store(v); });
        processor.notifyStateChanged(); refreshUndoButtons();
    };
    filterLabel.setText("FILTER", juce::dontSendNotification);
    filterLabel.setColour(juce::Label::textColourId, juce::Colour(0xffd4e5e9));
    filterLabel.setFont(juce::Font(12.0f, juce::Font::bold));
    layoutContent.addAndMakeVisible(filterLabel);
    bendLabel.setText("BEND RANGE", juce::dontSendNotification);
    bendLabel.setColour(juce::Label::textColourId, juce::Colour(textMuted));
    layoutContent.addAndMakeVisible(bendLabel);
    pitchBendRangeSlider.setSliderStyle(juce::Slider::LinearBar);
    pitchBendRangeSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 52, 20);
    pitchBendRangeSlider.setRange(0.0, 24.0, 0.1);
    pitchBendRangeSlider.setScrollWheelEnabled(true);
    pitchBendRangeSlider.setValue(processor.getSlot(selectedSlot).bendRange.load(), juce::dontSendNotification);
    pitchBendRangeSlider.setTextValueSuffix(" st");
    pitchBendRangeSlider.setTooltip("Pitch bend range for the selected sample(s): 0 to ±24 semitones");
    pitchBendRangeSlider.onValueChange = [this]
    {
        const float value = (float)juce::jlimit(0.0, 24.0, pitchBendRangeSlider.getValue());
        applyToSelectedSlots([value](auto& slot) { slot.bendRange.store(value); });
        syncSelectedRowControls();
        processor.notifyStateChanged();
    };
    layoutContent.addAndMakeVisible(pitchBendRangeSlider);

    keyZoneLabel.setText("KEY ZONE  (LOW / ROOT / HIGH)", juce::dontSendNotification);
    keyZoneLabel.setColour(juce::Label::textColourId, juce::Colour(0xffd4e5e9));
    keyZoneLabel.setFont(juce::Font(12.0f, juce::Font::bold));
    layoutContent.addAndMakeVisible(keyZoneLabel);
    lowKeyLabel.setText("LOW", juce::dontSendNotification);
    highKeyLabel.setText("HIGH", juce::dontSendNotification);
    for (auto* keyLabel : { &lowKeyLabel, &highKeyLabel })
    {
        keyLabel->setColour(juce::Label::textColourId, juce::Colour(textMuted));
        keyLabel->setJustificationType(juce::Justification::centred);
        layoutContent.addAndMakeVisible(*keyLabel);
    }
    for (auto* keySlider : { &lowKeySlider, &highKeySlider })
    {
        keySlider->setSliderStyle(juce::Slider::LinearBar);
        keySlider->setTextBoxStyle(juce::Slider::TextBoxRight, false, 42, 20);
        keySlider->setRange(0.0, 127.0, 1.0);
        keySlider->setScrollWheelEnabled(true);
        configureMidiNoteDisplay(*keySlider);
        layoutContent.addAndMakeVisible(*keySlider);
    }
    lowKeySlider.setTooltip("Lowest MIDI note that triggers the selected sample(s)");
    highKeySlider.setTooltip("Highest MIDI note that triggers the selected sample(s)");
    lowKeySlider.onValueChange = [this]
    {
        const int value = (int)lowKeySlider.getValue();
        applyToSelectedSlots([value](auto& slot) { const int root = slot.midiNote.load(); slot.lowKey.store(juce::jmin(value, root)); });
        syncSelectedRowControls(); processor.notifyStateChanged();
    };
    highKeySlider.onValueChange = [this]
    {
        const int value = (int)highKeySlider.getValue();
        applyToSelectedSlots([value](auto& slot) { const int root = slot.midiNote.load(); slot.highKey.store(juce::jmax(value, root)); });
        syncSelectedRowControls(); processor.notifyStateChanged();
    };

    lowVelocityLabel.setText("LOW VEL", juce::dontSendNotification);
    highVelocityLabel.setText("HIGH VEL", juce::dontSendNotification);
    for (auto* label : { &lowVelocityLabel, &highVelocityLabel })
    {
        label->setColour(juce::Label::textColourId, juce::Colour(textMuted));
        label->setJustificationType(juce::Justification::centred);
        layoutContent.addAndMakeVisible(*label);
    }
    for (auto* slider : { &lowVelocitySlider, &highVelocitySlider })
    {
        slider->setSliderStyle(juce::Slider::LinearBar);
        slider->setTextBoxStyle(juce::Slider::TextBoxRight, false, 42, 20);
        slider->setRange(1.0, 127.0, 1.0);
        slider->setScrollWheelEnabled(true);
        layoutContent.addAndMakeVisible(*slider);
    }
    lowVelocitySlider.setTooltip("Minimum MIDI note-on velocity (inclusive)");
    highVelocitySlider.setTooltip("Maximum MIDI note-on velocity (inclusive)");
    lowVelocitySlider.onValueChange = [this]
    {
        const int value = (int)lowVelocitySlider.getValue();
        applyToSelectedSlots([value](auto& slot) { slot.lowVelocity.store(juce::jmin(value, slot.highVelocity.load())); });
        syncSelectedRowControls(); processor.notifyStateChanged();
    };
    highVelocitySlider.onValueChange = [this]
    {
        const int value = (int)highVelocitySlider.getValue();
        applyToSelectedSlots([value](auto& slot) { slot.highVelocity.store(juce::jmax(value, slot.lowVelocity.load())); });
        syncSelectedRowControls(); processor.notifyStateChanged();
    };
    keepLengthToggle.setTooltip("Transposing the selected samples keeps their length, using the PITCH MODE shifter. Off: pitch changes length. Needs REAPER.");
    keepLengthToggle.onClick = [this]
    {
        processor.recordUndoState(); refreshUndoButtons();
        const bool keep = keepLengthToggle.getToggleState();
        applyToSelectedSlots([keep](auto& slot) { slot.keepLength.store(keep); });
        // Choose a shifter if none has been picked yet, so the switch does something.
        if (keep && processor.getPitchMode() == MultiSamplomaticAudioProcessor::classicPitchMode
            && processor.getReaperPitchShift().isSupported(processor.getReaperPitchShift().getProjectMode()))
            processor.setPitchMode(MultiSamplomaticAudioProcessor::projectPitchMode);
        refreshPitchModeButton(); adsr.repaint();
        processor.notifyStateChanged();
    };
    layoutContent.addAndMakeVisible(keepLengthToggle);
    polyphonyLabel.setText("SLOT POLY", juce::dontSendNotification);
    polyphonyLabel.setColour(juce::Label::textColourId, juce::Colour(textMuted));
    layoutContent.addChildComponent(polyphonyLabel); // the play mode box takes its place
    pitchModeLabel.setText("PITCH MODE", juce::dontSendNotification);
    pitchModeLabel.setColour(juce::Label::textColourId, juce::Colour(textMuted));
    layoutContent.addAndMakeVisible(pitchModeLabel);
    pitchModeButton.onClick = [this] { showPitchModeMenu(); };
    layoutContent.addAndMakeVisible(pitchModeButton);
    polyphonySlider.setSliderStyle(juce::Slider::LinearBar);
    polyphonySlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 34, 20);
    polyphonySlider.setRange(1.0, 64.0, 1.0);
    polyphonySlider.setTooltip("Maximum simultaneous voices for the selected sample slot (1 = monophonic)");
    polyphonySlider.onValueChange = [this]
    {
        const int value = juce::jlimit(1, 64, (int)std::round(polyphonySlider.getValue()));
        applyToSelectedSlots([value](auto& slot) { slot.polyphony.store(value); });
        syncSelectedRowControls();
        processor.notifyStateChanged();
    };
    layoutContent.addAndMakeVisible(polyphonySlider);
    playModeBox.addItem("Poly", 1);
    playModeBox.addItem("Mono", 2);
    playModeBox.addItem("Legato", 3);
    playModeBox.addSeparator();
    playModeBox.addItem("Glide every note: OFF", 4); // a switch, not a mode; its text shows the state
    playModeBox.setTooltip("Selected slots. Poly: notes overlap (the box beside is the voice limit). Mono: one note, restarts each time. Legato: one note, overlapping keys change pitch without restarting (the box beside is the glide time). Glide every note: also slide after the last key was lifted");
    playModeBox.onChange = [this]
    {
        processor.recordUndoState(); refreshUndoButtons();
        if (playModeBox.getSelectedId() == 4)
        {
            const bool always = !processor.getSlot(selectedSlot).glideAlways.load();
            applyToSelectedSlots([always](auto& slot) { slot.glideAlways.store(always); });
        }
        else
        {
            const int mode = juce::jlimit(0, 2, playModeBox.getSelectedId() - 1);
            applyToSelectedSlots([mode](auto& slot) { slot.playMode.store(mode); });
        }
        refreshPlayModeControls();
        processor.notifyStateChanged();
    };
    layoutContent.addAndMakeVisible(playModeBox);
    glideSlider.setSliderStyle(juce::Slider::LinearBar);
    glideSlider.setRange(0.0, 1000.0, 5.0);
    glideSlider.setSkewFactorFromMidPoint(200.0);
    glideSlider.setTextValueSuffix(" ms");
    glideSlider.setDoubleClickReturnValue(true, 0.0);
    glideSlider.setScrollWheelEnabled(true);
    glideSlider.setTooltip("Glide time: slide between overlapping notes (0 = off)");
    glideSlider.onBeginEdit = [this] { processor.recordUndoState(); refreshUndoButtons(); };
    glideSlider.onValueChange = [this]
    {
        const float value = (float)glideSlider.getValue();
        applyToSelectedSlots([value](auto& slot) { slot.glideMs.store(value); });
        processor.notifyStateChanged();
    };
    layoutContent.addChildComponent(glideSlider);
    speedSlider.setSliderStyle(juce::Slider::LinearBar);
    speedSlider.setRange(25.0, 400.0, 0.1);
    speedSlider.setSkewFactorFromMidPoint(100.0);
    speedSlider.textFromValueFunction = [](double v) { return "SPEED " + juce::String(v, 1) + " %"; };
    speedSlider.valueFromTextFunction = [](const juce::String& text) { return text.retainCharacters("0123456789.").getDoubleValue(); };
    speedSlider.setDoubleClickReturnValue(true, 100.0);
    speedSlider.setScrollWheelEnabled(true);
    speedSlider.setTooltip("Time stretch for the selected slots. Keeps the pitch with any PITCH MODE except Classic, which changes pitch like tape");
    speedSlider.onBeginEdit = [this] { processor.recordUndoState(); refreshUndoButtons(); };
    speedSlider.onValueChange = [this]
    {
        const float value = (float)(speedSlider.getValue() / 100.0);
        applyToSelectedSlots([value](auto& slot) { slot.speed.store(value); });
        adsr.repaint();
        processor.notifyStateChanged();
    };
    speedSlider.updateText();
    layoutContent.addAndMakeVisible(speedSlider);
    normaliseToggle.setTooltip("Play the selected samples at full level (up to +24 dB). Your audio files are not changed");
    normaliseToggle.onClick = [this]
    {
        processor.recordUndoState(); refreshUndoButtons();
        const bool enabled = normaliseToggle.getToggleState();
        applyToSelectedSlots([enabled](auto& slot) { slot.normalise.store(enabled); });
        processor.notifyStateChanged();
    };
    layoutContent.addChildComponent(normaliseToggle);
    spreadKeysButton.setTooltip("Stretch the key zones of the selected samples to meet each other, around their ROOT keys");
    spreadKeysButton.onClick = [this] { spreadKeys(); };
    layoutContent.addChildComponent(spreadKeysButton);
    oneShotToggle.setTooltip("Ignore MIDI note-off for selected samples; playback ends at the trim boundary");
    oneShotToggle.onClick = [this]
    {
        processor.recordUndoState(); refreshUndoButtons();
        const bool enabled = oneShotToggle.getToggleState();
        applyToSelectedSlots([enabled](auto& slot) { if (enabled) slot.loop.store(false); slot.oneShot.store(enabled); });
        syncSelectedRowControls();
        processor.notifyStateChanged();
    };
    layoutContent.addAndMakeVisible(oneShotToggle);
    loopToggle.addItem("LOOP OFF", 1);
    loopToggle.addItem("CONT", 2);
    loopToggle.addItem("SUSTAIN", 3);
    loopToggle.setTooltip("Loop mode: OFF, Continuous (loops during release), Sustain (plays tail on release)");
    loopToggle.onChange = [this]
    {
        processor.recordUndoState(); refreshUndoButtons();
        const int mode = loopToggle.getSelectedId();
        applyToSelectedSlots([mode](auto& slot) { if (mode > 1) slot.oneShot.store(false); slot.sustainLoop.store(mode == 3); slot.loop.store(mode > 1); });
        syncSelectedRowControls(); waveform.repaint(); processor.notifyStateChanged();
    };
    layoutContent.addAndMakeVisible(loopToggle);
    chokeGroupLabel.setText("CHOKE", juce::dontSendNotification);
    chokeGroupLabel.setColour(juce::Label::textColourId, juce::Colour(textMuted));
    layoutContent.addAndMakeVisible(chokeGroupLabel);
    chokeGroupBox.addItem("OFF", 1);
    for (int group = 1; group <= 16; ++group) chokeGroupBox.addItem(juce::String(group), group + 1);
    chokeGroupBox.setTooltip("Choke group for selected slots; new notes fade older voices in the same group");
    chokeGroupBox.onChange = [this]
    {
        const int group = juce::jlimit(0, 16, chokeGroupBox.getSelectedId() - 1);
        processor.recordUndoState(); refreshUndoButtons();
        applyToSelectedSlots([group](auto& slot) { slot.chokeGroup.store(group); });
        syncSelectedRowControls(); processor.notifyStateChanged();
    };
    layoutContent.addAndMakeVisible(chokeGroupBox);
    rrGroupLabel.setText("RR", juce::dontSendNotification);
    rrGroupLabel.setColour(juce::Label::textColourId, juce::Colour(textMuted));
    rrGroupLabel.setInterceptsMouseClicks(true, false);
    rrGroupLabel.setTooltip("Click or right-click RR to choose playback mode for the assigned group");
    layoutContent.addAndMakeVisible(rrGroupLabel);
    rrGroupBox.addItem("OFF", 1);
    for (int group = 1; group <= 16; ++group) rrGroupBox.addItem(juce::String(group), group + 1);
    rrGroupBox.setTooltip("Round-robin group; right-click to choose group playback mode");
    rrGroupBox.onModeMenu = [this]
    {
        const int group = rrGroupBox.getSelectedId() - 1;
        if (group < 1 || group > 16) return;
        juce::PopupMenu menu;
        const char* names[] = { "Sequential", "Random", "Random - No Repeat", "Shuffle" };
        menu.addSectionHeader("RR Group " + juce::String(group));
        for (int i = 0; i < 4; ++i) menu.addItem(i + 1, names[i], true, processor.rrMode[group].load() == i);
        auto safe = juce::Component::SafePointer<MultiSamplomaticAudioProcessorEditor>(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&rrGroupBox), [safe, group](int result)
        {
            if (safe == nullptr || result < 1 || result > 4 || safe->processor.rrMode[group].load() == result - 1) return;
            safe->processor.recordUndoState();
            safe->processor.rrMode[group].store(result - 1);
            safe->refreshUndoButtons(); safe->processor.notifyStateChanged();
        });
    };
    rrGroupLabel.onModeMenu = [this] { if (rrGroupBox.onModeMenu) rrGroupBox.onModeMenu(); };
    rrGroupBox.onChange = [this]
    {
        const int group = juce::jlimit(0, 16, rrGroupBox.getSelectedId() - 1);
        processor.recordUndoState(); refreshUndoButtons();
        applyToSelectedSlots([group](auto& slot) { slot.rrGroup.store(group); });
        syncSelectedRowControls(); processor.notifyStateChanged();
    };
    layoutContent.addAndMakeVisible(rrGroupBox);
    loopCrossfadeLabel.setText("XFADE", juce::dontSendNotification);
    loopCrossfadeLabel.setColour(juce::Label::textColourId, juce::Colour(textMuted));
    layoutContent.addAndMakeVisible(loopCrossfadeLabel);
    loopCrossfadeSlider.setSliderStyle(juce::Slider::LinearBar);
    loopCrossfadeSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 62, 20);
    loopCrossfadeSlider.setRange(0.0, 100.0, 0.01);
    loopCrossfadeSlider.setTextValueSuffix(" ms");
    loopCrossfadeSlider.setScrollWheelEnabled(true);
    loopCrossfadeSlider.setTooltip("Loop crossfade in source milliseconds; limited to half the loop length");
    loopCrossfadeSlider.onBeginEdit = [this] { processor.recordUndoState(); refreshUndoButtons(); };
    loopCrossfadeSlider.onValueChange = [this] {
        const float value = (float)loopCrossfadeSlider.getValue();
        applyToSelectedSlots([value](auto& slot) { slot.loopCrossfadeMs.store(value); });
        processor.notifyStateChanged();
    };
    layoutContent.addAndMakeVisible(loopCrossfadeSlider);
    layoutContent.addAndMakeVisible(filterEnable);
    midiFollowToggle.setToggleState(processor.midiFollowSelection.load(), juce::dontSendNotification);
    midiFollowToggle.setTooltip("When enabled, playing a MIDI note selects its sample lane in the GUI");
    midiFollowToggle.onClick = [this]
    {
        processor.recordUndoState(); refreshUndoButtons();
        processor.midiFollowSelection.store(midiFollowToggle.getToggleState());
        processor.notifyStateChanged();
    };
    layoutContent.addAndMakeVisible(midiFollowToggle);
    stopAllButton.setTooltip("Stop every sounding note, including one-shots and loops");
    stopAllButton.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff5a2b30));
    stopAllButton.onClick = [this] { processor.stopAllNotes(); };
    layoutContent.addAndMakeVisible(stopAllButton);
    searchBox.setTextToShowWhenEmpty("Find a sample...", juce::Colour(0xff8fa0b3));
    searchBox.setTooltip("Type part of a sample name. Enter = next match, Shift+Enter = previous, Esc = clear.");
    searchBox.setColour(juce::TextEditor::backgroundColourId, juce::Colour(0xff151c25));
    searchBox.setColour(juce::TextEditor::textColourId, juce::Colours::white);
    searchBox.setSelectAllWhenFocused(true);
    searchBox.onTextChange = [this] { findSample(0); };
    searchBox.onReturnKey = [this] { findSample(juce::ModifierKeys::getCurrentModifiers().isShiftDown() ? -1 : 1); };
    searchBox.onEscapeKey = [this] { searchBox.setText({}, true); searchBox.giveAwayKeyboardFocus(); };
    searchCount.setColour(juce::Label::textColourId, juce::Colour(0xff8fa0b3));
    searchCount.setInterceptsMouseClicks(false, false);
    filterModeBox.addItem("Per Sample", 1);
    filterModeBox.addItem("All Samples", 2);
    filterTypeBox.addItem("Low-pass", 1);
    filterTypeBox.addItem("High-pass", 2);
    filterTypeBox.addItem("Band-pass", 3);
    filterTypeBox.addItem("Notch", 4);
    layoutContent.addAndMakeVisible(filterModeBox);
    layoutContent.addAndMakeVisible(filterTypeBox);
    filterModeBox.onChange = [this]
    {
        processor.recordUndoState(); refreshUndoButtons();
        processor.globalFilterMode.store(filterModeBox.getSelectedId() == 2);
        refreshFilterControls(); processor.notifyStateChanged();
    };
    filterTypeBox.onChange = [this]
    {
        processor.recordUndoState(); refreshUndoButtons();
        if (processor.globalFilterMode.load()) processor.globalFilterType.store(juce::jlimit(0, 3, filterTypeBox.getSelectedId() - 1));
        else
        {
            const int value = juce::jlimit(0, 3, filterTypeBox.getSelectedId() - 1);
            applyToSelectedSlots([value](auto& slot) { slot.filterType.store(value); });
        }
        processor.notifyStateChanged();
    };
    for (auto* fs : { &filterCutoffSlider, &filterResonanceSlider })
    {
        fs->setSliderStyle(juce::Slider::LinearBar);
        fs->setTextBoxStyle(juce::Slider::TextBoxRight, false, 64, 20);
        fs->setScrollWheelEnabled(true);
        layoutContent.addAndMakeVisible(*fs);
    }
    filterCutoffSlider.onCCMenu = [this] { filterCCMenu(false); };
    filterGraph.getState = [this]
    {
        const bool global = processor.globalFilterMode.load();
        const auto& slot = processor.getSlot(selectedSlot);
        const double rate = processor.getSampleRate();
        return MultiSamplomaticFilterGraph::State { filterCutoffSlider.getValue(), filterResonanceSlider.getValue(),
            rate > 0.0 ? rate : 48000.0, global ? processor.globalFilterType.load() : slot.filterType.load(),
            global ? processor.globalFilterEnabled.load() : slot.filterEnabled.load() };
    };
    filterGraph.onBeginEdit = [this] { processor.recordUndoState(); refreshUndoButtons(); };
    filterGraph.onTurnOn = [this]
    {
        if (processor.globalFilterMode.load()) processor.globalFilterEnabled.store(true);
        else
        {
            bool any = false;
            for (auto selected : selectedSlots) any = any || selected;
            if (any) applyToSelectedSlots([](auto& slot) { slot.filterEnabled.store(true); });
            else processor.getSlot(selectedSlot).filterEnabled.store(true);
        }
        filterEnable.setToggleState(true, juce::dontSendNotification);
        processor.notifyStateChanged();
    };
    filterGraph.onControllerMenu = [this](bool isResonance) { filterCCMenu(isResonance); };
    layoutContent.addChildComponent(filterGraph);
    filterResonanceSlider.onCCMenu = [this] { filterCCMenu(true); };
    filterCutoffSlider.setRange(20.0, 20000.0, 0.1);
    filterCutoffSlider.setSkewFactorFromMidPoint(1000.0);
    filterCutoffSlider.setTextValueSuffix(" Hz");
    filterResonanceSlider.setRange(0.1, 10.0, 0.001);
    filterResonanceSlider.setTextValueSuffix(" Q");
    filterEnable.onClick = [this]
    {
        processor.recordUndoState(); refreshUndoButtons();
        if (processor.globalFilterMode.load()) processor.globalFilterEnabled.store(filterEnable.getToggleState());
        else
        {
            const bool value = filterEnable.getToggleState();
            applyToSelectedSlots([value](auto& slot) { slot.filterEnabled.store(value); });
        }
        processor.notifyStateChanged();
    };
    filterCutoffSlider.onValueChange = [this]
    {
        if (processor.globalFilterMode.load()) processor.editGlobalFilterFromUI(false, (float)filterCutoffSlider.getValue());
        else
        {
            const float value = (float)filterCutoffSlider.getValue();
            bool any = false;
            for (int i = 0; i < (int)selectedSlots.size(); ++i)
                if (selectedSlots[(size_t)i]) { processor.editSlotFilterFromUI(i, false, value); any = true; }
            if (!any) processor.editSlotFilterFromUI(selectedSlot, false, value);
        }
        processor.notifyStateChanged();
    };
    filterResonanceSlider.onValueChange = [this]
    {
        if (processor.globalFilterMode.load()) processor.editGlobalFilterFromUI(true, (float)filterResonanceSlider.getValue());
        else
        {
            const float value = (float)filterResonanceSlider.getValue();
            bool any = false;
            for (int i = 0; i < (int)selectedSlots.size(); ++i)
                if (selectedSlots[(size_t)i]) { processor.editSlotFilterFromUI(i, true, value); any = true; }
            if (!any) processor.editSlotFilterFromUI(selectedSlot, true, value);
        }
        processor.notifyStateChanged();
    };
    for (auto* b : { &zoomInButton, &zoomOutButton, &fitButton, &saveKitButton, &loadKitButton, &importFromReaperButton, &importMultipleFromReaperButton }) { layoutContent.addAndMakeVisible(*b); }
    importFromReaperButton.onClick = [this]
    {
        const auto folder = getReaperBridgeFolder();
        const auto readyFile = folder.getChildFile("listener_ready.txt");
        const auto heartbeatFile = folder.getChildFile("listener_heartbeat.txt");
        const auto heartbeat = heartbeatFile.loadFileAsString().trim().getLargeIntValue();
        const auto nowSeconds = juce::Time::getCurrentTime().toMilliseconds() / 1000;
        if (!readyFile.existsAsFile() || heartbeat <= 0 || nowSeconds - heartbeat > 5)
        {
            juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon,
                "REAPER bridge not running",
                "First start the included MultiSamplOmatic REAPER Bridge Listener from REAPER's Action List.\n\nOnce it is running, this button will import the selected Arrange item into the currently selected slot.");
            return;
        }
        folder.createDirectory();
        const auto request = folder.getChildFile("reaper_import_request.txt");
        if (!request.replaceWithText("MSOM_REQUEST_V1\n"))
        {
            juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                "Could not contact REAPER", "The import request could not be written.");
            return;
        }
        subtitle.setText("REAPER import requested - waiting for selected item...", juce::dontSendNotification);
    };
    importMultipleFromReaperButton.onClick = [this]
    {
        const auto folder = getReaperBridgeFolder();
        const auto readyFile = folder.getChildFile("listener_ready.txt");
        const auto heartbeatFile = folder.getChildFile("listener_heartbeat.txt");
        const auto heartbeat = heartbeatFile.loadFileAsString().trim().getLargeIntValue();
        const auto nowSeconds = juce::Time::getCurrentTime().toMilliseconds() / 1000;
        if (!readyFile.existsAsFile() || heartbeat <= 0 || nowSeconds - heartbeat > 5)
        {
            juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon, "REAPER bridge not running",
                "Start the MultiSamplOmatic REAPER Bridge Listener first. Select multiple Arrange items, then click this button to fill consecutive slots from the selected slot.");
            return;
        }
        folder.createDirectory();
        if (!folder.getChildFile("reaper_import_request.txt").replaceWithText("MSOM_REQUEST_MULTI_V1\n"))
        {
            juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Could not contact REAPER", "The multi-import request could not be written.");
            return;
        }
        subtitle.setText("Multi-import requested - waiting for selected items...", juce::dontSendNotification);
    };
    saveKitButton.onClick = [this]
    {
        juce::PopupMenu menu;
        menu.addItem(1, "Save Kit (references only)...");
        menu.addItem(2, "Save Kit with Samples...");
        auto safe = juce::Component::SafePointer<MultiSamplomaticAudioProcessorEditor>(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&saveKitButton), [safe](int choice)
        {
            if (safe == nullptr) return;
            if (choice == 1)
            {
                safe->kitChooser.launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
                    [safe](const juce::FileChooser& fc)
                    {
                        if (safe == nullptr) return;
                        auto file = fc.getResult();
                        if (file == juce::File{}) return;
                        if (file.getFileExtension().isEmpty()) file = file.withFileExtension(".mskit");
                        if (!safe->processor.saveKitToFile(file))
                            juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Kit not saved", "The kit file could not be written.");
                    });
            }
            else if (choice == 2)
            {
                safe->portableKitChooser = std::make_unique<juce::FileChooser>("Choose parent folder for portable kit", juce::File::getSpecialLocation(juce::File::userDocumentsDirectory));
                safe->portableKitChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                    [safe](const juce::FileChooser& fc)
                    {
                        if (safe == nullptr || fc.getResult() == juce::File{}) return;
                        juce::File saved;
                        int missing = 0;
                        const auto result = safe->processor.savePortableKit(fc.getResult(), saved, missing);
                        if (result.failed())
                            juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Kit not saved", result.getErrorMessage());
                        else
                            juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon, "Portable kit saved", saved.getFullPathName() + (missing > 0 ? "\nWarning: " + juce::String(missing) + " slot(s) could not be copied. Original references retained." : "\nAll referenced samples copied."));
                    });
            }
        });
    };
    loadKitButton.onClick = [this]
    {
        kitChooser.launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [this](const juce::FileChooser& fc)
            {
                const auto file = fc.getResult();
                if (file == juce::File{}) return;
                processor.recordUndoState(); refreshUndoButtons();
                const int missing = processor.loadKitFromFile(file);
                if (missing < 0)
                    juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Kit not loaded", "This does not appear to be a valid MultiSamplOmatic kit.");
                else
                {
                    processor.notifyStateChanged();
                    refreshControlsFromProcessor();
                    if (missing > 0)
                        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon, "Kit loaded with missing samples",
                            juce::String(missing) + " sample file(s) could not be found. Their settings and original paths are retained. Use Locate or right-click a missing filename and choose Locate All Missing Samples.");
                }
            });
    };
    layoutContent.addAndMakeVisible(waveformAutoZoom);
    layoutContent.addAndMakeVisible(waveformSnapZero);
    waveformSnapZero.setTooltip("Strict graphical START/END snap: all channels must share a zero crossing. No crossing means no movement. Slot controls remain free.");
    waveformSnapZero.onClick = [this] { processor.waveformSnapZero.store(waveformSnapZero.getToggleState()); processor.notifyStateChanged(); };
    if (processor.globalFilterMode.load())
    {
        if (!filterCutoffSlider.isMouseButtonDown() && !(filterCutoffSlider.hasKeyboardFocus(true) && dynamic_cast<juce::TextEditor*>(juce::Component::getCurrentlyFocusedComponent()) != nullptr))
            filterCutoffSlider.setValue(processor.globalFilterCutoff.load(), juce::dontSendNotification);
        if (!filterResonanceSlider.isMouseButtonDown() && !(filterResonanceSlider.hasKeyboardFocus(true) && dynamic_cast<juce::TextEditor*>(juce::Component::getCurrentlyFocusedComponent()) != nullptr))
            filterResonanceSlider.setValue(processor.globalFilterResonance.load(), juce::dontSendNotification);
    }
    waveformAutoZoom.setToggleState(processor.waveformAutoZoom.load(), juce::dontSendNotification);
    waveformSnapZero.setToggleState(processor.waveformSnapZero.load(), juce::dontSendNotification);
    waveformAutoZoom.onClick = [this] { processor.waveformAutoZoom.store(waveformAutoZoom.getToggleState()); waveform.updateAutoZoom(); processor.notifyStateChanged(); };
    zoomInButton.onClick = [this] { waveform.zoomIn(); };
    zoomOutButton.onClick = [this] { waveform.zoomOut(); };
    fitButton.onClick = [this] { waveform.fitView(); viewSlider.setRange(0.0, 0.0, 0.001); viewSlider.setValue(0.0, juce::dontSendNotification); };
    viewSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    viewSlider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    viewSlider.setRange(0.0, 1.0, 0.001);
    viewSlider.setValue(0.0, juce::dontSendNotification);
    viewLabel.setText("VIEW", juce::dontSendNotification);
    viewLabel.setColour(juce::Label::textColourId, juce::Colour(0xff8fa0b3));
    viewLabel.setJustificationType(juce::Justification::centred);
    layoutContent.addAndMakeVisible(viewLabel);
    layoutContent.addAndMakeVisible(viewSlider);
    viewSlider.onValueChange = [this] { waveform.setViewStartFromSlider(viewSlider.getValue()); };
    waveform.onViewChanged = [this](double start)
    {
        const auto callback = viewSlider.onValueChange;
        viewSlider.onValueChange = nullptr;
        viewSlider.setRange(0.0, juce::jmax(0.0, 1.0 - waveform.getViewWidth()), 0.0);
        viewSlider.setValue(start, juce::dontSendNotification);
        viewSlider.onValueChange = callback;
    };
    waveform.onBeginEdit = [this] { processor.recordUndoState(); refreshUndoButtons(); };
    waveform.onTrimChanged = [this](int slot, float start, float end)
    {
        if (slot == selectedSlot)
        {
            // The waveform has already edited the current slot only.
            rows[(size_t)slot].start.setValue(start, juce::dontSendNotification);
            rows[(size_t)slot].end.setValue(end, juce::dontSendNotification);
            syncSelectedRowControls();
            adsr.repaint();
            processor.notifyStateChanged();
        }
    };

    rowsViewport.setViewedComponent(&rowsContent, false);
    rowsViewport.setScrollBarsShown(true, false);
    // The slot list should scroll with the mouse wheel/scrollbar only.
    // JUCE's drag-to-scroll mode also captures vertical and horizontal drags
    // that begin on child sliders, making value edits move the entire list.
    rowsViewport.setScrollOnDragEnabled(false);
    rowsContent.setOpaque(false);
    layoutContent.addAndMakeVisible(rowsViewport);

    headers.setText("SLOT   SELECT   SAMPLE", juce::dontSendNotification);
    headers.setColour(juce::Label::textColourId, juce::Colour(0xff8fa0b3));
    headers.setJustificationType(juce::Justification::centredLeft);
    layoutContent.addAndMakeVisible(headers);
    headerSelect.setText("SELECT", juce::dontSendNotification);
    headerSample.setText("SAMPLE", juce::dontSendNotification);
    for (auto* l : { &headerSelect, &headerSample })
    {
        l->setColour(juce::Label::textColourId, juce::Colour(0xff8fa0b3));
        l->setJustificationType(juce::Justification::centredLeft);
        layoutContent.addAndMakeVisible(*l);
    }
    for (auto* l : { &headers, &headerSelect })
    {
        l->setBorderSize(juce::BorderSize<int>(0));
        l->setMinimumHorizontalScale(0.75f);
    }
    layoutContent.addAndMakeVisible(selectAllButton);
    layoutContent.addAndMakeVisible(invertSelectionButton);
    layoutContent.addAndMakeVisible(clearSelectionButton);
    layoutContent.addAndMakeVisible(deleteSlotsButton);
    deleteSlotsButton.setTooltip("Delete selected lanes and close gaps; original audio files are kept");
    deleteSlotsButton.onClick = [this] { deleteSelectedSlots(); };
    selectAllButton.setTooltip("Select every loaded sample");
    invertSelectionButton.setTooltip("Invert selection of loaded samples");
    clearSelectionButton.setTooltip("Clear bulk selection; retain focused slot for individual editing");
    selectAllButton.onClick = [this] { updateBulkSelection(0); };
    invertSelectionButton.onClick = [this] { updateBulkSelection(1); };
    clearSelectionButton.onClick = [this] { updateBulkSelection(2); };
    const std::array<juce::String, 13> controlHeaderText { "REV", "ROOT", "PITCH", "OUT", "GAIN", "PAN", "START", "END", "A", "D", "S", "R", "AUDITION" };
    for (int h = 0; h < (int)controlHeaders.size(); ++h)
    {
        auto& label = controlHeaders[(size_t)h];
        label.setText(controlHeaderText[(size_t)h], juce::dontSendNotification);
        label.setColour(juce::Label::textColourId, juce::Colour(0xff8fa0b3));
        label.setJustificationType(juce::Justification::centred);
        layoutContent.addAndMakeVisible(label);
    }

    for (int i = 0; i < (int)rows.size(); ++i)
    {
        auto& r = rows[(size_t)i];
        r.highlight.setColour(juce::Label::backgroundColourId, juce::Colours::transparentBlack);
        r.highlight.setColour(juce::Label::outlineColourId, juce::Colours::transparentBlack);
        r.highlight.setBorderSize(juce::BorderSize<int>(0));
        r.highlight.setInterceptsMouseClicks(false, false);
        r.highlight.setOpaque(false);
        rowsContent.addAndMakeVisible(r.highlight);
        r.number.setText(juce::String(i + 1).paddedLeft('0', 2), juce::dontSendNotification);
        r.number.setColour(juce::Label::textColourId, juce::Colour(0xffd5deea));
        r.name.setText(processor.getSampleName(i), juce::dontSendNotification);
        r.name.setColour(juce::Label::textColourId, processor.isSampleMissing(i) ? juce::Colours::salmon : juce::Colour(textMain));
        r.name.setTooltip(processor.getSamplePath(i));
        r.load.setButtonText(processor.isSampleMissing(i) ? "Locate" : "Load");
        r.load.setTooltip(processor.isSampleMissing(i) ? "Locate missing sample: " + processor.getSamplePath(i) : juce::String("Load audio sample"));
        r.name.setInterceptsMouseClicks(true, false);
        r.name.addMouseListener(this, false);
        r.number.addMouseListener(this, false);

        rowsContent.addAndMakeVisible(r.number); rowsContent.addAndMakeVisible(r.name);
        rowsContent.addAndMakeVisible(r.select); rowsContent.addAndMakeVisible(r.load); rowsContent.addAndMakeVisible(r.clear); rowsContent.addAndMakeVisible(r.audition); rowsContent.addAndMakeVisible(r.reverse);
        for (auto* s : { &r.note, &r.output, &r.gain, &r.pan, &r.start, &r.end, &r.attack, &r.decay, &r.sustain, &r.release, &r.pitch })
        {
            s->setSliderStyle(juce::Slider::LinearHorizontal);
            s->setTextBoxStyle(juce::Slider::TextBoxRight, false, 42, 20);
            s->setScrollWheelEnabled(true);
            rowsContent.addAndMakeVisible(*s);
        }
        // Performance controls use a filled bar: the whole bar is an easy mouse target,
        // while the numeric text box remains available for exact value entry.
        for (auto* s : { &r.output, &r.gain, &r.pan, &r.start, &r.end, &r.attack, &r.decay, &r.sustain, &r.release })
            s->setSliderStyle(juce::Slider::LinearBar);
        // ROOT is a text-and-wheel control, not an absolute-position slider.
        r.note.setTextBoxStyle(juce::Slider::TextBoxRight, false, 60, 20);
        r.note.setColour(juce::Slider::thumbColourId, juce::Colours::transparentBlack);
        r.note.setColour(juce::Slider::trackColourId, juce::Colours::transparentBlack);
        r.note.setColour(juce::Slider::backgroundColourId, juce::Colours::transparentBlack);
        r.note.setRange(0, 127, 1);
        configureMidiNoteDisplay(r.note);
        r.note.setTextBoxIsEditable(true);
        r.note.setScrollWheelEnabled(true);
        // Recursive child-wheel listener in MultiSamplomaticFineSlider also
        // forwards wheel input from the embedded note-name value editor.
        r.note.setMusicalNoteWheelMode(true);
        r.note.setValue(processor.getSlot(i).midiNote.load(), juce::dontSendNotification);
        r.pitch.setSliderStyle(juce::Slider::LinearBar); r.pitch.setRange(-24.0, 24.0, 0.001); r.pitch.setValue(processor.getSlot(i).pitch.load()); r.pitch.setTextBoxStyle(juce::Slider::TextBoxRight, false, 38, 20); r.pitch.setScrollWheelEnabled(true); r.pitch.setTextValueSuffix(" st"); r.pitch.setPitchWheelMode(true);
        r.output.setRange(1, 16, 1); r.output.setValue(processor.getSlot(i).output.load() + 1);
        r.output.setTextBoxStyle(juce::Slider::TextBoxRight, false, 28, 20);
        r.output.setScrollWheelEnabled(true);
        r.gain.setRange(0.0, 2.0, 0.001); r.gain.setValue(processor.getSlot(i).gain.load());
        r.pan.setRange(-1.0, 1.0, 0.001); r.pan.setValue(processor.getSlot(i).pan.load());
        r.start.setRange(0.0, 0.9999, 0.00001); r.start.setValue(processor.getSlot(i).start.load());
        r.end.setRange(0.0001, 1.0, 0.00001); r.end.setValue(processor.getSlot(i).end.load());
        r.attack.setRange(0.001, 5.0, 0.0001); r.attack.setValue(processor.getSlot(i).attack.load());
        r.decay.setRange(0.001, 5.0, 0.0001); r.decay.setValue(processor.getSlot(i).decay.load());
        r.sustain.setRange(0.0, 1.0, 0.001); r.sustain.setValue(processor.getSlot(i).sustain.load());
        r.release.setRange(0.001, 10.0, 0.0001); r.release.setValue(processor.getSlot(i).release.load());
        r.reverse.setToggleState(processor.getSlot(i).reverse.load(), juce::dontSendNotification);

        for (auto* b : { &r.mute, &r.solo })
        {
            rowsContent.addAndMakeVisible(*b);
            b->setClickingTogglesState(false);
        }
        r.mute.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xffa44b48));
        r.solo.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xffad8835));
        r.mute.setTooltip("Mute slot; Shift-click clears all mutes");
        r.solo.setTooltip("Solo slot; Shift-click clears all solos");
        r.mute.onClick = [this, i] { editMuteSolo(i, false); };
        r.solo.onClick = [this, i] { editMuteSolo(i, true); };
        r.select.onClick = [this, i] { selectSlotWithModifiers(i, juce::ModifierKeys::getCurrentModifiers()); };
        r.load.onClick = [this, i]
        {
            const auto original = processor.isSampleMissing(i) ? processor.getSamplePath(i) : juce::String{};
            chooser = std::make_unique<juce::FileChooser>(original.isNotEmpty() ? "Locate " + juce::File(original).getFileName() : juce::String("Choose an audio sample"),
                original.isNotEmpty() ? juce::File(original) : juce::File{}, processor.audioFileWildcard());
            auto safe = juce::Component::SafePointer<MultiSamplomaticAudioProcessorEditor>(this);
            chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                [safe, i, original](const juce::FileChooser& fc)
                {
                    if (safe == nullptr) return;
                    const auto f = fc.getResult();
                    if (!f.existsAsFile()) return;
                    if (original.isNotEmpty()) safe->locateSampleFile(i, original, f);
                    else
                    {
                        safe->processor.recordUndoState(); safe->refreshUndoButtons();
                        if (safe->loadUserSampleAtSlot(i, f)) safe->refreshControlsFromProcessor();
                    }
                });
        };
        r.clear.onClick = [this, i]
        {
            const auto original = processor.isSampleMissing(i) ? processor.getSamplePath(i) : juce::String{};
            auto perform = [safe = juce::Component::SafePointer<MultiSamplomaticAudioProcessorEditor>(this), i, original](int result)
            {
                if (safe == nullptr || result == 0) return;
                if (original.isNotEmpty() && (!safe->processor.isSampleMissing(i) || safe->processor.getSamplePath(i) != original)) return;
                safe->processor.recordUndoState(); safe->refreshUndoButtons();
                safe->processor.clearSample(i);
                safe->processor.notifyStateChanged();
                safe->refreshControlsFromProcessor();
                safe->selectSlot(i);
            };
            if (original.isEmpty()) perform(1);
            else juce::AlertWindow::showOkCancelBox(juce::MessageBoxIconType::WarningIcon,
                "Discard missing sample?", "This clears the original reference and sample settings for:\n" + original,
                "Clear", "Cancel", this, juce::ModalCallbackFunction::create(perform));
        };
        r.audition.onStateChange = [this, i]
        {
            auto& button = rows[(size_t)i].audition;
            if (button.isDown() && heldAuditionRow != i)
            {
                if (heldAuditionRow >= 0) processor.releaseAudition();
                heldAuditionRow = processor.requestAudition(i) ? i : -1;
            }
            else if (!button.isDown() && heldAuditionRow == i)
            {
                processor.releaseAudition();
                heldAuditionRow = -1;
            }
        };
        r.audition.setTooltip("Hold to audition; release for ADSR release. One Shot plays to the end.");
        r.reverse.onClick = [this, i] { processor.recordUndoState(); refreshUndoButtons(); const bool v = rows[(size_t)i].reverse.getToggleState(); applyToRowOrSelection(i, [v](auto& slot) { slot.reverse.store(v); }); syncSelectedRowControls(); processor.notifyStateChanged(); adsr.repaint(); };
        r.pitch.onValueChange = [this, i] { const float v = (float)rows[(size_t)i].pitch.getValue(); applyToRowOrSelection(i, [v](auto& slot) { slot.pitch.store(v); }); syncSelectedRowControls(); processor.notifyStateChanged(); };
        r.note.onValueChange = [this, i]
        {
            const int v = (int)rows[(size_t)i].note.getValue();
            // Text commits bypass mouseDown; snapshot before changing slot data.
            // Wheel gestures already recorded their grouped snapshot.
            if (!rows[(size_t)i].note.isWheelValueChange())
            {
                rows[(size_t)i].note.resetMasterGesture();
                processor.recordUndoState();
                refreshUndoButtons();
            }
            // Preserve each zone's width and root offset, including at MIDI limits.
            applyToRowOrSelection(i, [v](auto& slot)
            {
                const int root = slot.midiNote.load();
                const int low = slot.lowKey.load();
                const int high = slot.highKey.load();
                // The zone moves with the root as far as the keyboard allows. Past that
                // (always the case for a 128-key zone) the root moves inside the zone.
                const int delta = juce::jlimit(-low, 127 - high, v - root);
                slot.lowKey.store(low + delta);
                slot.highKey.store(high + delta);
                slot.midiNote.store(juce::jlimit(low + delta, high + delta, v));
            });
            rows[(size_t)i].note.setValue(processor.getSlot(i).midiNote.load(), juce::dontSendNotification);
            syncSelectedRowControls();
            mapping.repaint();
            processor.notifyStateChanged();
        };
        r.output.onValueChange = [this, i] { const int v = (int)rows[(size_t)i].output.getValue() - 1; applyToRowOrSelection(i, [v](auto& slot) { slot.output.store(v); }); syncSelectedRowControls(); processor.notifyStateChanged(); };
        r.gain.onValueChange = [this, i] { const float v = (float)rows[(size_t)i].gain.getValue(); for (int j = 0; j < (int)rows.size(); ++j) if (j == i || (selectedSlots[(size_t)i] && selectedSlots[(size_t)j])) processor.editSlotMixFromUI(j, false, v); syncSelectedRowControls(); processor.notifyStateChanged(); };
        r.pan.onValueChange = [this, i] { const float v = (float)rows[(size_t)i].pan.getValue(); for (int j = 0; j < (int)rows.size(); ++j) if (j == i || (selectedSlots[(size_t)i] && selectedSlots[(size_t)j])) processor.editSlotMixFromUI(j, true, v); syncSelectedRowControls(); processor.notifyStateChanged(); };
        r.start.onValueChange = [this, i] { const float v = (float)rows[(size_t)i].start.getValue(); applyToRowOrSelection(i, [v](auto& slot) { slot.start.store(v); }); syncSelectedRowControls(); processor.notifyStateChanged(); waveform.repaint(); adsr.repaint(); };
        r.end.onValueChange = [this, i] { const float v = (float)rows[(size_t)i].end.getValue(); applyToRowOrSelection(i, [v](auto& slot) { slot.end.store(v); }); syncSelectedRowControls(); processor.notifyStateChanged(); waveform.repaint(); adsr.repaint(); };
        r.attack.onValueChange = [this, i] { const float v = (float)rows[(size_t)i].attack.getValue(); applyToRowOrSelection(i, [v](auto& slot) { slot.attack.store(v); }); syncSelectedRowControls(); processor.notifyStateChanged(); adsr.repaint(); };
        r.decay.onValueChange = [this, i] { const float v = (float)rows[(size_t)i].decay.getValue(); applyToRowOrSelection(i, [v](auto& slot) { slot.decay.store(v); }); syncSelectedRowControls(); processor.notifyStateChanged(); adsr.repaint(); };
        r.sustain.onValueChange = [this, i] { const float v = (float)rows[(size_t)i].sustain.getValue(); applyToRowOrSelection(i, [v](auto& slot) { slot.sustain.store(v); }); syncSelectedRowControls(); processor.notifyStateChanged(); adsr.repaint(); };
        r.release.onValueChange = [this, i] { const float v = (float)rows[(size_t)i].release.getValue(); applyToRowOrSelection(i, [v](auto& slot) { slot.release.store(v); }); syncSelectedRowControls(); processor.notifyStateChanged(); adsr.repaint(); };
    }
    for (auto& row : rows)
        for (auto* slider : { &row.note, &row.output, &row.gain, &row.pan, &row.start, &row.end, &row.attack, &row.decay, &row.sustain, &row.release, &row.pitch })
            slider->onBeginEdit = [this] { processor.recordUndoState(); refreshUndoButtons(); };
    for (auto* slider : { &pitchBendRangeSlider, &lowKeySlider, &highKeySlider, &lowVelocitySlider, &highVelocitySlider, &filterCutoffSlider, &filterResonanceSlider })
        slider->onBeginEdit = [this] { processor.recordUndoState(); refreshUndoButtons(); };
    polyphonySlider.setScrollWheelEnabled(true);
    polyphonySlider.onBeginEdit = [this] { processor.recordUndoState(); refreshUndoButtons(); };

    adsr.onBeginEdit = [this] { processor.recordUndoState(); refreshUndoButtons(); };
    adsr.onEnvelopeChanged = [this](int sourceSlot, float attack, float decay, float sustain, float release)
    {
        // The graph reports the complete envelope, but only one or two points
        // move in a gesture. Propagate only the values that actually changed.
        const auto& sourceRow = rows[(size_t)sourceSlot];
        const bool attackChanged = std::abs(attack - (float)sourceRow.attack.getValue()) > 0.0000001f;
        const bool decayChanged = std::abs(decay - (float)sourceRow.decay.getValue()) > 0.0000001f;
        const bool sustainChanged = std::abs(sustain - (float)sourceRow.sustain.getValue()) > 0.0000001f;
        const bool releaseChanged = std::abs(release - (float)sourceRow.release.getValue()) > 0.0000001f;
        applyToSelectedSlots([=](auto& slot)
        {
            if (attackChanged) slot.attack.store(attack);
            if (decayChanged) slot.decay.store(decay);
            if (sustainChanged) slot.sustain.store(sustain);
            if (releaseChanged) slot.release.store(release);
        });
        syncSelectedRowControls();
    };
    adsr.onCurveChanged = [this](int sourceSlot, int line, float curve)
    {
        const bool filterEnvelope = adsr.isFilterMode();
        applyToRowOrSelection(sourceSlot, [=](auto& slot)
        {
            auto& target = filterEnvelope ? (line == 0 ? slot.filterAttackCurve : line == 1 ? slot.filterDecayCurve : slot.filterReleaseCurve)
                                          : (line == 0 ? slot.attackCurve : line == 1 ? slot.decayCurve : slot.releaseCurve);
            target.store(curve);
        });
        waveform.repaint();
    };
    adsr.onFilterEnvelopeChanged = [this](int, float attack, float decay, float sustain, float release, int changed)
    {
        applyToSelectedSlots([=](auto& slot)
        {
            if (changed & 1) slot.filterAttack.store(attack);
            if (changed & 2) slot.filterDecay.store(decay);
            if (changed & 4) slot.filterSustain.store(sustain);
            if (changed & 8) slot.filterRelease.store(release);
        });
        refreshFilterControls();
    };
    selectSlot(0);
    syncMuteSolo();
    updateVisibleLaneCount();
    refreshUndoButtons();
    layoutReady = true;
    startTimer(33); // Smooth drag-edge scrolling and responsive drop previews.
}


juce::File MultiSamplomaticAudioProcessorEditor::getReaperBridgeFolder() const
{
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("MultiSamplOmaticV4");
}

void MultiSamplomaticAudioProcessorEditor::publishSelectedSlot()
{
    auto folder = getReaperBridgeFolder();
    folder.createDirectory();
    folder.getChildFile("active_slot.txt").replaceWithText(juce::String(selectedSlot));
}

void MultiSamplomaticAudioProcessorEditor::timerCallback()
{
    adsr.refreshIfChanged();
    filterGraph.refreshIfChanged();
    if (heldAuditionRow >= 0 && (!isShowing()
        || !rows[(size_t)heldAuditionRow].audition.isDown()
        || !juce::ModifierKeys::getCurrentModifiersRealtime().isAnyMouseButtonDown()))
    {
        processor.releaseAudition();
        heldAuditionRow = -1;
    }
    if (layoutReady && isShowing() && !juce::ModifierKeys::getCurrentModifiersRealtime().isAnyMouseButtonDown()
        && availableEditorSize() != lastAvailableEditorSize) {
        saveLayoutPreference();
        applyLayoutSize();
    }
    masterVolumeSlider.syncingMaster = true;
    if (!masterVolumeSlider.isMouseButtonDown()) masterVolumeSlider.setValue(100 * processor.masterVolume.load(), juce::dontSendNotification);
    masterVolumeSlider.syncingMaster = false;
    masterPanSlider.syncingMaster = true;
    if (!masterPanSlider.isMouseButtonDown()) masterPanSlider.setValue(100 * processor.masterPan.load(), juce::dontSendNotification);
    masterPanSlider.syncingMaster = false;
    if (ccLearning && processor.filterCCSerial.load() != ccLearnSerial) {
        ccLearning = false; assignFilterCC(processor.lastFilterCC.load());
    }
    if (processor.getPitchMode() != shownPitchMode || processor.getActivePitchMode() != shownActivePitchMode)
        refreshPitchModeButton();
    if (processor.filterChangeSerial.load() != ccChangeSeen) {
        ccChangeSeen = processor.filterChangeSerial.load();
        if (!filterCutoffSlider.isMouseButtonDown() && !filterResonanceSlider.isMouseButtonDown()) refreshFilterControls();
        processor.notifyStateChanged();
    }
    {
        const bool global = processor.globalFilterMode.load();
        const auto& slot = processor.getSlot(selectedSlot);
        if (!filterCutoffSlider.isMouseButtonDown() && !(filterCutoffSlider.hasKeyboardFocus(true) && dynamic_cast<juce::TextEditor*>(juce::Component::getCurrentlyFocusedComponent()) != nullptr))
            filterCutoffSlider.setValue((global ? processor.globalFilterCutoff.load() : slot.filterCutoff.load()), juce::dontSendNotification);
        if (!filterResonanceSlider.isMouseButtonDown() && !(filterResonanceSlider.hasKeyboardFocus(true) && dynamic_cast<juce::TextEditor*>(juce::Component::getCurrentlyFocusedComponent()) != nullptr))
            filterResonanceSlider.setValue((global ? processor.globalFilterResonance.load() : slot.filterResonance.load()), juce::dontSendNotification);
    }
    for (int i = 0; i < processor.laneCount.load() && i < (int)rows.size(); ++i)
    {
        auto& row = rows[(size_t)i];
        const auto& slot = processor.getSlot(i);
        auto sync = [](juce::Slider& slider, float value)
        {
            if (!slider.isMouseButtonDown() && !(slider.hasKeyboardFocus(true) && dynamic_cast<juce::TextEditor*>(juce::Component::getCurrentlyFocusedComponent()) != nullptr))
                slider.setValue(value, juce::dontSendNotification);
        };
        sync(row.gain, slot.gain.load());
        sync(row.pan, slot.pan.load());
    }
    waveformAutoZoom.setToggleState(processor.waveformAutoZoom.load(), juce::dontSendNotification);
    waveformSnapZero.setToggleState(processor.waveformSnapZero.load(), juce::dontSendNotification);
    waveform.updateAutoZoom();
    if (displayedMappingOpen != processor.mappingOpen.load() || displayedMappingHeight != processor.mappingHeight.load()) updateMappingLayout();
    if (displayedMappingOpen || studioLayout) {
        if (lastMappingFocus != selectedSlot) {
            lastMappingFocus = selectedSlot;
            if (processor.mappingFollow.load() && !mapping.dragging()) mapping.follow();
        }
        mapping.scrollEdit();
        mapping.syncNavigation(); mapping.repaintIfChanged();
    }
    if ((fileDragActive || laneDragActive) && mappingDropNote >= 0)
    {
        mapping.scrollDrop(mapping.getLocalPoint(&layoutContent, juce::Point<int>(dragMouseX, dragMouseY)).toFloat());
        updateMappingDrop(dragMouseX, dragMouseY);
    }
    // While an external file drag is active, scroll the sample list when the
    // pointer is held near either vertical edge of the viewport. Recalculate
    // the target after scrolling so the preview always follows the visible rows.
    if (fileDragActive && rowsViewport.getBounds().contains(dragMouseX, dragMouseY))
    {
        constexpr int edgeZone = 42;
        constexpr int scrollStep = 5;
        const int localY = dragMouseY - rowsViewport.getY();
        const int viewportHeight = rowsViewport.getHeight();
        const int maxScroll = juce::jmax(0, rowsContent.getHeight() - viewportHeight);
        int nextY = rowsViewport.getViewPositionY();
        if (localY < edgeZone)
            nextY -= scrollStep;
        else if (localY > viewportHeight - edgeZone)
            nextY += scrollStep;
        nextY = juce::jlimit(0, maxScroll, nextY);
        if (nextY != rowsViewport.getViewPositionY())
        {
            rowsViewport.setViewPosition(rowsViewport.getViewPositionX(), nextY);
            dragTargetSlot = getDropTargetSlot(dragMouseX, dragMouseY);
            dragPreviewInvalid = dragTargetSlot >= 0
                && dragFileCount > MultiSamplomaticAudioProcessor::numSlots - dragTargetSlot;
        }
    }

    // Also refresh per-lane ROOT visibility after loading a kit/project whose
    // lane count happens to match the currently displayed count.
    syncMuteSolo();
    updateVisibleLaneCount();

    const unsigned int triggerSerial = processor.midiTriggerSerial.load();
    if (triggerSerial != lastSeenMidiTriggerSerial)
    {
        lastSeenMidiTriggerSerial = triggerSerial;
        const int selectedCount = (int)std::count(selectedSlots.begin(), selectedSlots.end(), true);
        if (processor.midiFollowSelection.load() && selectedCount <= 1)
        {
            const int triggeredSlot = processor.lastMidiTriggeredSlot.load();
            if (triggeredSlot >= 0 && triggeredSlot < MultiSamplomaticAudioProcessor::numSlots
                && !juce::ModifierKeys::getCurrentModifiersRealtime().isAnyMouseButtonDown() && !mapping.dragging())
            {
                // Selecting repaints the whole editor and writes a file: do it only for a new slot.
                if (triggeredSlot != selectedSlot || selectedCount != 1) selectSlot(triggeredSlot);
                const int top = triggeredSlot * rowHeight(), y = rowsViewport.getViewPositionY();
                const int height = rowsViewport.getViewArea().getHeight();
                if (top < y || top + rowHeight() > y + height)
                    rowsViewport.setViewPosition(rowsViewport.getViewPositionX(), juce::jmax(0, top - height / 2));
            }
        }
    }

    const int mostRecentSlot = processor.lastMidiTriggeredSlot.load();
    for (int i = 0; i < MultiSamplomaticAudioProcessor::numSlots; ++i)
    {
        const bool active = processor.activeSlotVoices[(size_t)i].load(std::memory_order_relaxed);
        auto& highlight = rows[(size_t)i].highlight;

        // Keep the manually/follow-selected lane visually distinct from playback.
        // Active lanes use teal shades; the newest active lane is the brightest teal.
        // Selection takes priority so it remains unmistakable even while playing.
        const bool inDropPreview = fileDragActive && dragTargetSlot >= 0
            && i >= dragTargetSlot
            && i < juce::jmin(MultiSamplomaticAudioProcessor::numSlots, dragTargetSlot + dragFileCount);
        if (inDropPreview && dragPreviewInvalid)
        {
            highlight.setColour(juce::Label::backgroundColourId, juce::Colour(0xff702d35));
            highlight.setColour(juce::Label::outlineColourId, juce::Colour(0xffff6675));
            highlight.setBorderSize(juce::BorderSize<int>(2));
        }
        else if (inDropPreview)
        {
            highlight.setColour(juce::Label::backgroundColourId, juce::Colour(0xff087c70));
            highlight.setColour(juce::Label::outlineColourId, juce::Colour(0xff45d9c4));
            highlight.setBorderSize(juce::BorderSize<int>(2));
        }
        else if (i == selectedSlot && selectedSlots[(size_t)i])
        {
            highlight.setColour(juce::Label::backgroundColourId, juce::Colour(0xff075f91));
            highlight.setColour(juce::Label::outlineColourId, juce::Colour(0xff45d9f3));
            highlight.setBorderSize(juce::BorderSize<int>(2));
        }
        else if (selectedSlots[(size_t)i])
        {
            highlight.setColour(juce::Label::backgroundColourId, juce::Colour(0xff124d70));
            highlight.setColour(juce::Label::outlineColourId, juce::Colour(0xff268fbd));
            highlight.setBorderSize(juce::BorderSize<int>(2));
        }
        else if (active && i == mostRecentSlot)
        {
            highlight.setColour(juce::Label::backgroundColourId, juce::Colour(0xff087c70));
            highlight.setColour(juce::Label::outlineColourId, juce::Colour(0xff39e0c2));
            highlight.setBorderSize(juce::BorderSize<int>(2));
        }
        else if (active)
        {
            highlight.setColour(juce::Label::backgroundColourId, juce::Colour(0xff244f58));
            highlight.setColour(juce::Label::outlineColourId, juce::Colour(0xff397f89));
            highlight.setBorderSize(juce::BorderSize<int>(1));
        }
        else
        {
            highlight.setColour(juce::Label::backgroundColourId, juce::Colours::transparentBlack);
            highlight.setColour(juce::Label::outlineColourId, juce::Colours::transparentBlack);
            highlight.setBorderSize(juce::BorderSize<int>(0));
        }
    }

    // The REAPER bridge only needs a modest polling rate; keep it independent
    // of the faster UI timer used for drag-edge scrolling.
    if (++bridgePollCounter < 6)
        return;
    bridgePollCounter = 0;

    const auto importFile = getReaperBridgeFolder().getChildFile("reaper_import.txt");
    if (!importFile.existsAsFile()) return;
    const auto content = importFile.loadFileAsString();
    juce::StringArray lines;
    lines.addLines(content);
    importFile.deleteFile();

    if (lines.size() < 5 || lines[0].trim() != "MSOM_IMPORT_V1")
    {
        const bool withSettings = lines.size() >= 2 && lines[0].trim() == "MSOM_IMPORT_MULTI_V2";
        if (withSettings || (lines.size() >= 2 && lines[0].trim() == "MSOM_IMPORT_MULTI_V1"))
        {
            const int stride = withSettings ? 7 : 4;
            const int count = lines[1].getIntValue();
            if (count < 1 || count > MultiSamplomaticAudioProcessor::numSlots || lines.size() < 2 + count * stride)
            {
                subtitle.setText("Multi-import data was incomplete or invalid", juce::dontSendNotification);
                return;
            }
            struct PendingImport
            {
                int slot = -1;
                double start = 0.0;
                double end = 0.0;
                juce::File file;
                double rate = 1.0, pitch = 0.0;
                int preserve = -1; // -1: leave the slot's pitch settings alone
            };
            std::vector<PendingImport> pending;
            pending.reserve((size_t)count);
            int expectedSlot = -1;
            for (int n = 0; n < count; ++n)
            {
                const int base = 2 + n * stride;
                PendingImport entry;
                entry.slot = lines[base].trim().getIntValue();
                entry.start = lines[base + 1].trim().getDoubleValue();
                entry.end = lines[base + 2].trim().getDoubleValue();
                entry.file = juce::File(lines[base + 3].trim());
                if (withSettings)
                {
                    entry.rate = lines[base + 4].trim().getDoubleValue();
                    entry.pitch = lines[base + 5].trim().getDoubleValue();
                    entry.preserve = lines[base + 6].trim().getIntValue();
                }
                if (entry.slot < 0 || entry.slot >= MultiSamplomaticAudioProcessor::numSlots
                    || (n > 0 && entry.slot != expectedSlot)
                    || entry.start < 0.0 || entry.end <= entry.start
                    || !entry.file.existsAsFile())
                {
                    subtitle.setText("Multi-import rejected: invalid slot, trim or source file", juce::dontSendNotification);
                    return;
                }
                if (n == 0) expectedSlot = entry.slot;
                ++expectedSlot;
                pending.push_back(std::move(entry));
            }

            if (protectMissingSlots(pending.front().slot, count)) return;
            processor.recordUndoState(); refreshUndoButtons();
            int imported = 0;
            int firstSlot = pending.front().slot;
            for (const auto& entry : pending)
                if (processor.importSampleWithTrim(entry.slot, entry.file, entry.start, entry.end))
                {
                    if (entry.preserve >= 0)
                        processor.applyReaperSettings(entry.slot, entry.rate, entry.pitch, entry.preserve != 0);
                    ++imported;
                }
            if (imported > 0)
            {
                refreshControlsFromProcessor();
                selectSlot(firstSlot);
                subtitle.setText("Multi-import: " + juce::String(imported) + "/" + juce::String(count) + " loaded (timeline order)", juce::dontSendNotification);
                if (imported != count)
                    juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Multi-import partially completed", juce::String(imported) + " of " + juce::String(count) + " selected items loaded. Check the missing source files and try again if needed.");
            }
            else
            {
                juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Multi-import failed", "None of the selected files could be loaded.");
            }
            return;
        }
        importFile.deleteFile();
        return;
    }

    const int slot = lines[1].getIntValue();
    const double startSeconds = lines[2].getDoubleValue();
    const double endSeconds = lines[3].getDoubleValue();
    const juce::File sourceFile(lines[4].trim());
    if (protectMissingSlots(slot, 1)) return;
    processor.recordUndoState(); refreshUndoButtons();
    if (processor.importSampleWithTrim(slot, sourceFile, startSeconds, endSeconds))
    {
        refreshControlsFromProcessor();
        selectSlot(slot);
        subtitle.setText("Imported original audio from REAPER - trim points matched", juce::dontSendNotification);
    }
    else
    {
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
            "REAPER import failed", "The selected audio file could not be loaded or its trim positions were invalid.");
    }
}


void MultiSamplomaticAudioProcessorEditor::spreadKeys()
{
    std::vector<int> chosen, roots;
    for (int i = 0; i < MultiSamplomaticAudioProcessor::numSlots; ++i)
        if (selectedSlots[(size_t)i] && std::atomic_load(&processor.getSlot(i).sample) != nullptr)
        {
            chosen.push_back(i);
            roots.push_back(processor.getSlot(i).midiNote.load());
        }
    std::sort(roots.begin(), roots.end());
    roots.erase(std::unique(roots.begin(), roots.end()), roots.end());
    if (roots.size() < 2)
    {
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon, "Spread keys",
            "Select at least two samples with different ROOT keys first.");
        return;
    }
    processor.recordUndoState(); refreshUndoButtons();
    for (const int i : chosen)
    {
        auto& slot = processor.getSlot(i);
        const auto k = (size_t)(std::lower_bound(roots.begin(), roots.end(), slot.midiNote.load()) - roots.begin());
        // Neighbours meet halfway; the outer two reach the ends of the keyboard.
        slot.lowKey.store(k == 0 ? 0 : (roots[k - 1] + roots[k]) / 2 + 1);
        slot.highKey.store(k + 1 == roots.size() ? 127 : (roots[k] + roots[k + 1]) / 2);
    }
    processor.notifyStateChanged();
    refreshControlsFromProcessor();
    lowKeySlider.setValue(processor.getSlot(selectedSlot).lowKey.load(), juce::dontSendNotification);
    highKeySlider.setValue(processor.getSlot(selectedSlot).highKey.load(), juce::dontSendNotification);
    repaint();
}

void MultiSamplomaticAudioProcessorEditor::placeSearchBox()
{
    // Added here so it always sits above the wide title, in every layout.
    layoutContent.addAndMakeVisible(searchBox);
    layoutContent.addAndMakeVisible(searchCount);
    searchBox.toFront(false); searchCount.toFront(false);
    searchBox.setBounds(300, 16, 170, 22);
    searchCount.setBounds(474, 16, 74, 22);
}

void MultiSamplomaticAudioProcessorEditor::findSample(int direction)
{
    const auto wanted = searchBox.getText().trim();
    if (wanted.isEmpty()) { searchCount.setText({}, juce::dontSendNotification); return; }
    juce::Array<int> matches;
    for (int i = 0; i < MultiSamplomaticAudioProcessor::numSlots; ++i)
        if (processor.hasSlotBeenAssigned(i) && processor.getSampleName(i).containsIgnoreCase(wanted))
            matches.add(i);
    if (matches.isEmpty()) { searchCount.setText("no match", juce::dontSendNotification); return; }

    int found = 0;
    if (direction > 0)
        while (found < matches.size() && matches[found] <= selectedSlot) ++found;
    else if (direction < 0)
    {
        found = matches.size() - 1;
        while (found >= 0 && matches[found] >= selectedSlot) --found;
    }
    found = (found + matches.size()) % matches.size();
    const int slot = matches[found];
    searchCount.setText(juce::String(found + 1) + " of " + juce::String(matches.size()), juce::dontSendNotification);
    selectSlot(slot);
    const int height = rowsViewport.getViewArea().getHeight();
    rowsViewport.setViewPosition(rowsViewport.getViewPositionX(), juce::jmax(0, slot * rowHeight() - height / 2));
}

void MultiSamplomaticAudioProcessorEditor::selectSlot(int slot)
{
    selectedSlot = juce::jlimit(0, MultiSamplomaticAudioProcessor::numSlots - 1, slot);
    selectedSlots.fill(false);
    selectedSlots[(size_t)selectedSlot] = true;
    selectionAnchor = selectedSlot;
    for (int i = 0; i < (int)rows.size(); ++i)
        rows[(size_t)i].select.setButtonText(selectedSlots[(size_t)i] ? "ON" : "SEL");
    publishSelectedSlot();
    waveform.setSelectedSlot(selectedSlot);
    adsr.setSelectedSlot(selectedSlot);
    selectedSlotLabel.setText("WAVEFORM - SLOT " + juce::String(selectedSlot + 1).paddedLeft('0', 2) + "  |  " + processor.getSampleName(selectedSlot), juce::dontSendNotification);
    auto& selected = processor.getSlot(selectedSlot);
    rows[(size_t)selectedSlot].start.setValue(selected.start.load(), juce::dontSendNotification);
    rows[(size_t)selectedSlot].end.setValue(selected.end.load(), juce::dontSendNotification);
    lowKeySlider.setValue(selected.lowKey.load(), juce::dontSendNotification);
    highKeySlider.setValue(selected.highKey.load(), juce::dontSendNotification);
    refreshFilterControls();
    if (studioLayout && layoutReady) resized(); // move the slot's controls into the editor panel
    adsr.repaint();
    repaint();
}

void MultiSamplomaticAudioProcessorEditor::selectSlotWithModifiers(int slot, juce::ModifierKeys mods)
{
    slot = juce::jlimit(0, MultiSamplomaticAudioProcessor::numSlots - 1, slot);
    if (mods.isShiftDown())
    {
        if (!mods.isCtrlDown()) selectedSlots.fill(false);
        const int first = juce::jmin(selectionAnchor, slot), last = juce::jmax(selectionAnchor, slot);
        for (int i = first; i <= last; ++i) selectedSlots[(size_t)i] = true;
    }
    else if (mods.isCtrlDown())
    {
        selectedSlots[(size_t)slot] = !selectedSlots[(size_t)slot];
        if (std::none_of(selectedSlots.begin(), selectedSlots.end(), [](bool v) { return v; }))
            selectedSlots[(size_t)slot] = true;
        selectionAnchor = slot;
    }
    else
    {
        selectedSlots.fill(false);
        selectedSlots[(size_t)slot] = true;
        selectionAnchor = slot;
    }

    selectedSlot = slot;
    if (!selectedSlots[(size_t)selectedSlot])
        for (int i = 0; i < (int)selectedSlots.size(); ++i) if (selectedSlots[(size_t)i]) { selectedSlot = i; break; }
    for (int i = 0; i < (int)rows.size(); ++i)
        rows[(size_t)i].select.setButtonText(selectedSlots[(size_t)i] ? "ON" : "SEL");
    publishSelectedSlot();
    waveform.setSelectedSlot(selectedSlot);
    adsr.setSelectedSlot(selectedSlot);
    selectedSlotLabel.setText("WAVEFORM - SLOT " + juce::String(selectedSlot + 1).paddedLeft('0', 2) + "  |  " + processor.getSampleName(selectedSlot), juce::dontSendNotification);
    lowKeySlider.setValue(processor.getSlot(selectedSlot).lowKey.load(), juce::dontSendNotification);
    highKeySlider.setValue(processor.getSlot(selectedSlot).highKey.load(), juce::dontSendNotification);
    refreshFilterControls();
    if (studioLayout && layoutReady) resized();
    adsr.repaint();
    repaint();
}

void MultiSamplomaticAudioProcessorEditor::deleteSelectedSlots()
{
    auto remove = selectedSlots;
    const int count = juce::jlimit(1, MultiSamplomaticAudioProcessor::numSlots, processor.laneCount.load());
    int first = count, loaded = 0;
    for (int i = 0; i < (int)remove.size(); ++i)
    {
        if (i >= count) remove[(size_t)i] = false;
        if (remove[(size_t)i])
        {
            first = juce::jmin(first, i);
            if (std::atomic_load(&processor.getSlot(i).sample)) ++loaded;
        }
    }
    if (first == count) return;
    auto perform = [safe = juce::Component::SafePointer<MultiSamplomaticAudioProcessorEditor>(this), remove, first](int result)
    {
        if (result == 0 || safe == nullptr) return;
        if (!safe->processor.deleteSlots(remove)) return;
        safe->selectedSlot = juce::jmin(first, safe->processor.laneCount.load() - 1);
        safe->refreshControlsFromProcessor();
        safe->updateVisibleLaneCount();
        safe->rowsViewport.setViewPosition(0, juce::jmax(0, safe->selectedSlot * 37 - safe->rowsViewport.getViewArea().getHeight() / 2));
        safe->mapping.repaint();
    };
    juce::AlertWindow::showOkCancelBox(juce::MessageBoxIconType::WarningIcon,
            "Delete selected slots?", "Remove selected slots (" + juce::String(loaded) + " loaded samples)? Missing sample references and their settings will also be discarded. Original files are kept. Host automation stays assigned to the original slot numbers, even when samples move. You can undo this action.",
            "Delete", "Cancel", this, juce::ModalCallbackFunction::create(perform));
}

void MultiSamplomaticAudioProcessorEditor::updateBulkSelection(int mode)
{
    for (int i = 0; i < (int)selectedSlots.size(); ++i)
    {
        const bool loaded = (bool)std::atomic_load(&processor.getSlot(i).sample);
        selectedSlots[(size_t)i] = loaded && (mode == 0 || (mode == 1 && !selectedSlots[(size_t)i]));
    }
    if (!selectedSlots[(size_t)selectedSlot])
    {
        for (int i = 0; i < (int)selectedSlots.size(); ++i)
            if (selectedSlots[(size_t)i]) { selectedSlot = i; break; }
    }
    selectionAnchor = selectedSlot;
    for (int i = 0; i < (int)rows.size(); ++i)
        rows[(size_t)i].select.setButtonText(selectedSlots[(size_t)i] ? "ON" : "SEL");
    publishSelectedSlot();
    waveform.setSelectedSlot(selectedSlot);
    adsr.setSelectedSlot(selectedSlot);
    selectedSlotLabel.setText("WAVEFORM - SLOT " + juce::String(selectedSlot + 1).paddedLeft('0', 2) + "  |  " + processor.getSampleName(selectedSlot), juce::dontSendNotification);
    lowKeySlider.setValue(processor.getSlot(selectedSlot).lowKey.load(), juce::dontSendNotification);
    highKeySlider.setValue(processor.getSlot(selectedSlot).highKey.load(), juce::dontSendNotification);
    syncSelectedRowControls();
    refreshFilterControls();
    repaint();
}

// The box beside the play mode is the voice limit in Poly and the glide time otherwise.
void MultiSamplomaticAudioProcessorEditor::refreshPlayModeControls()
{
    const auto& slot = processor.getSlot(selectedSlot);
    const int mode = slot.playMode.load();
    playModeBox.changeItemText(4, slot.glideAlways.load() ? "Glide every note: ON" : "Glide every note: OFF");
    playModeBox.setItemEnabled(4, mode != 0);
    playModeBox.setSelectedId(mode + 1, juce::dontSendNotification);
    polyphonySlider.setVisible(mode == 0);
    glideSlider.setVisible(mode != 0);
    if (!glideSlider.isMouseButtonDown() && !(glideSlider.hasKeyboardFocus(true) && dynamic_cast<juce::TextEditor*>(juce::Component::getCurrentlyFocusedComponent()) != nullptr))
        glideSlider.setValue(slot.glideMs.load(), juce::dontSendNotification);
}

namespace
{
// A slot's sound, without its sample, trim or place on the keyboard. Shared by every
// open instance, so settings can be copied from one sampler to another.
struct SlotSound
{
    bool filled = false;
    float gain, pan, pitch, speed, bendRange, attack, decay, sustain, release;
    float filterCutoff, filterResonance, envAmount, envVelocity, filterAttack, filterDecay, filterSustain, filterRelease;
    float volumeVelocity, startVelocity, crossfade, glide;
    int filterType, velocityCurve, polyphony, playMode, choke;
    bool keepLength, filterOn, invertVelocity, oneShot, loop, sustainLoop, glideAlways, reverse;
    float curves[6]; // filled after the rest
    bool normalise;
};
SlotSound copiedSound; // message thread only

void captureSlotSound(const MultiSamplomaticAudioProcessor::Slot& s)
{
    copiedSound = { true,
        s.gain.load(), s.pan.load(), s.pitch.load(), s.speed.load(), s.bendRange.load(), s.attack.load(), s.decay.load(), s.sustain.load(), s.release.load(),
        s.filterCutoff.load(), s.filterResonance.load(), s.filterEnvAmount.load(), s.filterEnvVelocity.load(),
        s.filterAttack.load(), s.filterDecay.load(), s.filterSustain.load(), s.filterRelease.load(),
        s.volumeVelocitySensitivity.load(), s.startVelocity.load(), s.loopCrossfadeMs.load(), s.glideMs.load(),
        s.filterType.load(), s.velocityCurve.load(), s.polyphony.load(), s.playMode.load(), s.chokeGroup.load(),
        s.keepLength.load(), s.filterEnabled.load(), s.invertVolumeVelocity.load(), s.oneShot.load(), s.loop.load(), s.sustainLoop.load(),
        s.glideAlways.load(), s.reverse.load() };
    int i = 0;
    for (auto* c : { &s.attackCurve, &s.decayCurve, &s.releaseCurve, &s.filterAttackCurve, &s.filterDecayCurve, &s.filterReleaseCurve })
        copiedSound.curves[i++] = c->load();
    copiedSound.normalise = s.normalise.load();
}
}

void MultiSamplomaticAudioProcessorEditor::showSlotSettingsMenu(int row)
{
    const auto number = juce::String(row + 1).paddedLeft('0', 2);
    const bool several = selectedSlots[(size_t)row] && std::count(selectedSlots.begin(), selectedSlots.end(), true) > 1;
    juce::PopupMenu menu;
    menu.addItem(1, "Copy settings from slot " + number);
    menu.addItem(2, several ? juce::String("Paste settings to selected slots") : "Paste settings to slot " + number, copiedSound.filled);
    auto safe = juce::Component::SafePointer<MultiSamplomaticAudioProcessorEditor>(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&rows[(size_t)row].name), [safe, row](int result)
    {
        if (safe == nullptr) return;
        if (result == 1) captureSlotSound(safe->processor.getSlot(row));
        if (result == 2) safe->pasteSlotSettings(row);
    });
}

// Goes to the whole selection when the clicked row is part of it, otherwise to that row only.
void MultiSamplomaticAudioProcessorEditor::pasteSlotSettings(int row)
{
    if (!copiedSound.filled) return;
    const auto& from = copiedSound;
    processor.recordUndoState(); refreshUndoButtons();
    const bool toSelection = selectedSlots[(size_t)row];
    for (int i = 0; i < MultiSamplomaticAudioProcessor::numSlots; ++i)
    {
        if (toSelection ? !selectedSlots[(size_t)i] : i != row) continue;
        auto& s = processor.getSlot(i);
        processor.editSlotMixFromUI(i, false, from.gain);
        processor.editSlotMixFromUI(i, true, from.pan);
        processor.editSlotFilterFromUI(i, false, from.filterCutoff);
        processor.editSlotFilterFromUI(i, true, from.filterResonance);
        s.pitch.store(from.pitch); s.speed.store(from.speed); s.bendRange.store(from.bendRange);
        s.attack.store(from.attack); s.decay.store(from.decay); s.sustain.store(from.sustain); s.release.store(from.release);
        s.filterEnvAmount.store(from.envAmount); s.filterEnvVelocity.store(from.envVelocity);
        s.filterAttack.store(from.filterAttack); s.filterDecay.store(from.filterDecay);
        s.filterSustain.store(from.filterSustain); s.filterRelease.store(from.filterRelease);
        s.volumeVelocitySensitivity.store(from.volumeVelocity); s.startVelocity.store(from.startVelocity);
        s.loopCrossfadeMs.store(from.crossfade); s.glideMs.store(from.glide);
        s.filterType.store(from.filterType); s.velocityCurve.store(from.velocityCurve);
        s.polyphony.store(from.polyphony); s.playMode.store(from.playMode); s.chokeGroup.store(from.choke);
        s.keepLength.store(from.keepLength); s.filterEnabled.store(from.filterOn); s.invertVolumeVelocity.store(from.invertVelocity);
        s.oneShot.store(from.oneShot); s.loop.store(from.loop); s.sustainLoop.store(from.sustainLoop);
        s.glideAlways.store(from.glideAlways); s.reverse.store(from.reverse);
        int curve = 0;
        for (auto* c : { &s.attackCurve, &s.decayCurve, &s.releaseCurve, &s.filterAttackCurve, &s.filterDecayCurve, &s.filterReleaseCurve })
            c->store(from.curves[curve++]);
        s.normalise.store(from.normalise);
    }
    refreshControlsFromProcessor();
    adsr.repaint(); waveform.repaint();
    processor.notifyStateChanged();
}

void MultiSamplomaticAudioProcessorEditor::updateWaveformDropHint(int x, int y, int fileCount)
{
    // The sample view, the envelope (either kind) or the filter graph, whichever is under the file.
    juce::Component* over = nullptr;
    for (juce::Component* c : { (juce::Component*)&waveform, (juce::Component*)&adsr, (juce::Component*)&filterGraph })
        if (c->isVisible() && c->getBounds().contains(x, y)) over = c;
    if (over == nullptr || (mapping.isVisible() && mapping.getBounds().contains(x, y))) { dropHint.setVisible(false); return; }
    if (dropHint.getParentComponent() == nullptr) layoutContent.addChildComponent(dropHint);
    const auto slot = juce::String(selectedSlot + 1).paddedLeft('0', 2);
    dropHint.show(over->getBounds(), fileCount == 1 ? "Drop to load into slot " + slot
                  : "Drop to load " + juce::String(fileCount) + " files from slot " + slot);
}

void MultiSamplomaticAudioProcessorEditor::applyToSelectedSlots(const std::function<void(MultiSamplomaticAudioProcessor::Slot&)>& fn)
{
    bool any = false;
    for (int i = 0; i < (int)selectedSlots.size(); ++i)
        if (selectedSlots[(size_t)i]) { fn(processor.getSlot(i)); any = true; }
    if (!any) fn(processor.getSlot(selectedSlot));
}

void MultiSamplomaticAudioProcessorEditor::applyToRowOrSelection(
    int row, const std::function<void(MultiSamplomaticAudioProcessor::Slot&)>& fn)
{
    // A row control is an explicit edit target. Bulk-edit only when that row
    // belongs to the current multi-selection; otherwise isolate the edit to
    // the row the user actually touched.
    if (row < 0 || row >= MultiSamplomaticAudioProcessor::numSlots)
        return;

    if (selectedSlots[(size_t)row])
        applyToSelectedSlots(fn);
    else
        fn(processor.getSlot(row));
}

void MultiSamplomaticAudioProcessorEditor::syncMuteSolo()
{
    for (int i = 0; i < (int)rows.size(); ++i)
    {
        auto& s = processor.getSlot(i);
        rows[i].mute.setToggleState(s.muted.load(), juce::dontSendNotification);
        rows[i].solo.setToggleState(s.soloed.load(), juce::dontSendNotification);
        rows[i].mute.setEnabled(processor.hasSlotBeenAssigned(i));
        rows[i].solo.setEnabled(processor.hasSlotBeenAssigned(i));
    }
}

void MultiSamplomaticAudioProcessorEditor::editMuteSolo(int row, bool solo)
{
    const bool clear = juce::ModifierKeys::getCurrentModifiers().isShiftDown();
    auto& s = processor.getSlot(row);
    const bool value = ! (solo ? s.soloed.load() : s.muted.load());
    processor.recordUndoState();
    {
    const juce::ScopedLock lock(processor.getCallbackLock());
    if (clear)
    {
        for (int i = 0; i < (int)rows.size(); ++i)
        {
            auto& slot = processor.getSlot(i);
            (solo ? slot.soloed : slot.muted).store(false);
        }
    }
    else
    {
        for (int i = 0; i < (int)rows.size(); ++i)
            if ((i == row || (selectedSlots[row] && selectedSlots[i])) && processor.hasSlotBeenAssigned(i))
            {
                auto& slot = processor.getSlot(i);
                (solo ? slot.soloed : slot.muted).store(value);
            }
    }
    }
    syncMuteSolo(); refreshUndoButtons(); processor.notifyStateChanged();
}

void MultiSamplomaticAudioProcessorEditor::syncSelectedRowControls()
{
    for (int i = 0; i < (int)selectedSlots.size(); ++i)
    {
        if (!selectedSlots[(size_t)i]) continue;
        auto& r = rows[(size_t)i]; const auto& slot = processor.getSlot(i);
        r.reverse.setToggleState(slot.reverse.load(), juce::dontSendNotification);
        r.note.setValue(slot.midiNote.load(), juce::dontSendNotification);
        r.pitch.setValue(slot.pitch.load(), juce::dontSendNotification);
        r.output.setValue(slot.output.load() + 1, juce::dontSendNotification);
        r.gain.setValue(slot.gain.load(), juce::dontSendNotification);
        r.pan.setValue(slot.pan.load(), juce::dontSendNotification);
        r.start.setValue(slot.start.load(), juce::dontSendNotification);
        r.end.setValue(slot.end.load(), juce::dontSendNotification);
        r.attack.setValue(slot.attack.load(), juce::dontSendNotification);
        r.decay.setValue(slot.decay.load(), juce::dontSendNotification);
        r.sustain.setValue(slot.sustain.load(), juce::dontSendNotification);
        r.release.setValue(slot.release.load(), juce::dontSendNotification);
    }
    lowKeySlider.setValue(processor.getSlot(selectedSlot).lowKey.load(), juce::dontSendNotification);
    highKeySlider.setValue(processor.getSlot(selectedSlot).highKey.load(), juce::dontSendNotification);
    refreshFilterControls();
    waveform.repaint(); adsr.repaint();
}

void MultiSamplomaticAudioProcessorEditor::refreshFilterControls()
{
    volumeVelocitySlider.syncingMaster = true;
    if (!volumeVelocitySlider.isMouseButtonDown() && !(volumeVelocitySlider.hasKeyboardFocus(true) && dynamic_cast<juce::TextEditor*>(juce::Component::getCurrentlyFocusedComponent()) != nullptr))
        volumeVelocitySlider.setValue(100.0 * processor.getSlot(selectedSlot).volumeVelocitySensitivity.load(), juce::dontSendNotification);
    volumeVelocitySlider.syncingMaster = false;
    startVelocitySlider.syncingMaster = true;
    if (!startVelocitySlider.isMouseButtonDown() && !(startVelocitySlider.hasKeyboardFocus(true) && dynamic_cast<juce::TextEditor*>(juce::Component::getCurrentlyFocusedComponent()) != nullptr))
        startVelocitySlider.setValue(100.0 * processor.getSlot(selectedSlot).startVelocity.load(), juce::dontSendNotification);
    startVelocitySlider.syncingMaster = false;
    velocityCurveBox.setSelectedId(processor.getSlot(selectedSlot).velocityCurve.load() + 1, juce::dontSendNotification);
    auto showValue = [](MultiSamplomaticFineSlider& slider, double value)
    {
        slider.syncingMaster = true;
        if (!slider.isMouseButtonDown() && !(slider.hasKeyboardFocus(true) && dynamic_cast<juce::TextEditor*>(juce::Component::getCurrentlyFocusedComponent()) != nullptr))
            slider.setValue(value, juce::dontSendNotification);
        slider.syncingMaster = false;
    };
    showValue(filterEnvAmountSlider, processor.getSlot(selectedSlot).filterEnvAmount.load());
    showValue(filterEnvVelocitySlider, 100.0 * processor.getSlot(selectedSlot).filterEnvVelocity.load());
    {
        const auto& slot = processor.getSlot(selectedSlot);
        const std::array<float, 4> values { slot.filterAttack.load(), slot.filterDecay.load(), slot.filterSustain.load(), slot.filterRelease.load() };
        for (size_t n = 0; n < values.size(); ++n)
            showValue(studioFilterAdsr[n], values[n]);
    }
    invertVolumeVelocityToggle.setToggleState(processor.getSlot(selectedSlot).invertVolumeVelocity.load(), juce::dontSendNotification);
    const bool global = processor.globalFilterMode.load();
    lowVelocitySlider.setValue(processor.getSlot(selectedSlot).lowVelocity.load(), juce::dontSendNotification);
    highVelocitySlider.setValue(processor.getSlot(selectedSlot).highVelocity.load(), juce::dontSendNotification);
    chokeGroupBox.setSelectedId(processor.getSlot(selectedSlot).chokeGroup.load() + 1, juce::dontSendNotification);
    rrGroupBox.setSelectedId(processor.getSlot(selectedSlot).rrGroup.load() + 1, juce::dontSendNotification);
    oneShotToggle.setToggleState(processor.getSlot(selectedSlot).oneShot.load(), juce::dontSendNotification);
    normaliseToggle.setToggleState(processor.getSlot(selectedSlot).normalise.load(), juce::dontSendNotification);
    loopToggle.setSelectedId(!processor.getSlot(selectedSlot).loop.load() ? 1 : processor.getSlot(selectedSlot).sustainLoop.load() ? 3 : 2, juce::dontSendNotification);
    loopCrossfadeSlider.setEnabled(loopToggle.getSelectedId() > 1);
    loopCrossfadeLabel.setEnabled(loopToggle.getSelectedId() > 1);
    if (!loopCrossfadeSlider.isMouseButtonDown() && !(loopCrossfadeSlider.hasKeyboardFocus(true) && dynamic_cast<juce::TextEditor*>(juce::Component::getCurrentlyFocusedComponent()) != nullptr))
        loopCrossfadeSlider.setValue(processor.getSlot(selectedSlot).loopCrossfadeMs.load(), juce::dontSendNotification);
    polyphonySlider.setValue(processor.getSlot(selectedSlot).polyphony.load(), juce::dontSendNotification);
    refreshPlayModeControls();
    if (!speedSlider.isMouseButtonDown() && !(speedSlider.hasKeyboardFocus(true) && dynamic_cast<juce::TextEditor*>(juce::Component::getCurrentlyFocusedComponent()) != nullptr))
        speedSlider.setValue(100.0 * processor.getSlot(selectedSlot).speed.load(), juce::dontSendNotification);
    refreshPitchModeButton();
    keepLengthToggle.setToggleState(processor.getSlot(selectedSlot).keepLength.load(), juce::dontSendNotification);
    bendLabel.setText("BEND RANGE", juce::dontSendNotification);
    pitchBendRangeSlider.setValue(processor.getSlot(selectedSlot).bendRange.load(), juce::dontSendNotification);
    filterModeBox.setSelectedId(global ? 2 : 1, juce::dontSendNotification);
    if (global)
    {
        filterEnable.setToggleState(processor.globalFilterEnabled.load(), juce::dontSendNotification);
        filterTypeBox.setSelectedId(juce::jlimit(0, 3, processor.globalFilterType.load()) + 1, juce::dontSendNotification);
        filterCutoffSlider.setValue(processor.globalFilterCutoff.load(), juce::dontSendNotification);
        filterResonanceSlider.setValue(processor.globalFilterResonance.load(), juce::dontSendNotification);
        filterLabel.setText("FILTER - ALL SAMPLES", juce::dontSendNotification);
    }
    else
    {
        const auto& slot = processor.getSlot(selectedSlot);
        filterEnable.setToggleState(slot.filterEnabled.load(), juce::dontSendNotification);
        filterTypeBox.setSelectedId(juce::jlimit(0, 3, slot.filterType.load()) + 1, juce::dontSendNotification);
        filterCutoffSlider.setValue(slot.filterCutoff.load(), juce::dontSendNotification);
        filterResonanceSlider.setValue(slot.filterResonance.load(), juce::dontSendNotification);
        filterLabel.setText("FILTER - SLOT " + juce::String(selectedSlot + 1).paddedLeft('0', 2), juce::dontSendNotification);
    }
}

void MultiSamplomaticAudioProcessorEditor::refreshControlsFromProcessor()
{
    syncMuteSolo();
    refreshUndoButtons();
    pitchBendRangeSlider.setValue(processor.getSlot(selectedSlot).bendRange.load(), juce::dontSendNotification);
    midiFollowToggle.setToggleState(processor.midiFollowSelection.load(), juce::dontSendNotification);
    for (int i = 0; i < (int)rows.size(); ++i)
    {
        auto& r = rows[(size_t)i];
        const auto& s = processor.getSlot(i);
        r.name.setText(processor.getSampleName(i), juce::dontSendNotification);
        r.name.setColour(juce::Label::textColourId, processor.isSampleMissing(i) ? juce::Colours::salmon : juce::Colour(textMain));
        r.name.setTooltip(processor.getSamplePath(i));
        r.load.setButtonText(processor.isSampleMissing(i) ? "Locate" : "Load");
        r.load.setTooltip(processor.isSampleMissing(i) ? "Locate missing sample: " + processor.getSamplePath(i) : juce::String("Load audio sample"));
        r.reverse.setToggleState(s.reverse.load(), juce::dontSendNotification);
        r.note.setValue(s.midiNote.load(), juce::dontSendNotification);
        r.pitch.setValue(s.pitch.load(), juce::dontSendNotification);
        r.output.setValue(s.output.load() + 1, juce::dontSendNotification);
        r.gain.setValue(s.gain.load(), juce::dontSendNotification);
        r.pan.setValue(s.pan.load(), juce::dontSendNotification);
        r.start.setValue(s.start.load(), juce::dontSendNotification);
        r.end.setValue(s.end.load(), juce::dontSendNotification);
        r.attack.setValue(s.attack.load(), juce::dontSendNotification);
        r.decay.setValue(s.decay.load(), juce::dontSendNotification);
        r.sustain.setValue(s.sustain.load(), juce::dontSendNotification);
        r.release.setValue(s.release.load(), juce::dontSendNotification);
    }
    lowKeySlider.setValue(processor.getSlot(selectedSlot).lowKey.load(), juce::dontSendNotification);
    highKeySlider.setValue(processor.getSlot(selectedSlot).highKey.load(), juce::dontSendNotification);
    selectSlot(juce::jmin(selectedSlot, juce::jmax(0, processor.laneCount.load() - 1)));
    refreshFilterControls();
    waveform.repaint();
    adsr.repaint();
}


void MultiSamplomaticAudioProcessorEditor::updateVisibleLaneCount()
{
    const int actualCount = juce::jlimit(1, MultiSamplomaticAudioProcessor::numSlots, processor.laneCount.load());
    // Temporarily reveal the full destination range during a multi-file drag,
    // including lanes that will be created only when the files are dropped.
    const int previewCount = (fileDragActive && dragTargetSlot >= 0)
        ? juce::jmin(MultiSamplomaticAudioProcessor::numSlots, dragTargetSlot + dragFileCount)
        : actualCount;
    const int count = juce::jmax(actualCount, previewCount);
    const bool laneCountChanged = count != lastDisplayedLaneCount;
    lastDisplayedLaneCount = count;
    updateRowVisibility();
    if (laneCountChanged) resized();
}


void MultiSamplomaticAudioProcessorEditor::updateRowVisibility()
{
    const bool editor = !studioLayout || !studioMappingExpanded;
    for (int i = 0; i < (int)rows.size(); ++i)
    {
        const bool listed = i < lastDisplayedLaneCount;
        // In Studio only the focused slot's detail controls are shown, in the right panel.
        const bool focused = studioLayout ? i == selectedSlot : listed;
        const bool sample = focused && (!studioLayout || (editor && studioTab == 0));
        const bool envelope = focused && (!studioLayout || (editor && studioTab == 1 && !adsr.isFilterMode()));
        auto& r = rows[(size_t)i];
        r.highlight.setVisible(listed); r.number.setVisible(listed); r.name.setVisible(listed);
        r.select.setVisible(listed && !studioLayout);
        r.mute.setVisible(listed); r.solo.setVisible(listed);
        r.pitch.setVisible(listed); r.gain.setVisible(listed); r.pan.setVisible(listed);
        r.load.setVisible(focused); r.clear.setVisible(focused); r.audition.setVisible(focused);
        r.reverse.setVisible(sample);
        r.note.setVisible(sample && processor.hasSlotBeenAssigned(i));
        for (auto* slider : { &r.output, &r.start, &r.end })
            slider->setVisible(sample);
        for (auto* slider : { &r.attack, &r.decay, &r.sustain, &r.release })
            slider->setVisible(envelope);
    }
}

void MultiSamplomaticAudioProcessorEditor::setStudioTab(int tab)
{
    studioTab = tab;
    studioMappingExpanded = false;
    if (tab != 0) adsr.setFilterMode(tab == 2);
    resized();
}

void MultiSamplomaticAudioProcessorEditor::restoreStandardLayout()
{
    studioSampleTab.setVisible(false); studioEnvelopeTab.setVisible(false); studioFilterTab.setVisible(false);
    studioCutoffLabel.setVisible(false); studioResonanceLabel.setVisible(false);
    filterGraph.setVisible(false);
    normaliseToggle.setVisible(false); spreadKeysButton.setVisible(false);
    adsr.setModeButtonsShown(true);
    for (auto& s : studioFilterAdsr) s.setVisible(false);
    selectedSlotLabel.setText("WAVEFORM - SLOT " + juce::String(selectedSlot + 1).paddedLeft('0', 2) + "  |  " + processor.getSampleName(selectedSlot), juce::dontSendNotification);
    for (auto& r : rows)
    {
        for (auto* s : { &r.attack, &r.decay, &r.sustain, &r.release })
            if (s->textFromValueFunction) { s->textFromValueFunction = nullptr; s->valueFromTextFunction = nullptr; s->updateText(); }
        for (auto* s : { &r.output, &r.start, &r.end, &r.attack, &r.decay, &r.sustain, &r.release })
            s->setDoubleClickReturnValue(false, 0.0);
    }
    for (auto* s : { &lowVelocitySlider, &highVelocitySlider, &filterCutoffSlider, &filterResonanceSlider, &loopCrossfadeSlider, &pitchBendRangeSlider })
        s->setDoubleClickReturnValue(false, 0.0);
    for (auto& r : rows)
    {
        for (juce::Component* c : { (juce::Component*)&r.load, (juce::Component*)&r.clear, (juce::Component*)&r.audition,
                                    (juce::Component*)&r.reverse, (juce::Component*)&r.note, (juce::Component*)&r.output,
                                    (juce::Component*)&r.start, (juce::Component*)&r.end, (juce::Component*)&r.attack,
                                    (juce::Component*)&r.decay, (juce::Component*)&r.sustain, (juce::Component*)&r.release })
            if (c->getParentComponent() == &layoutContent) rowsContent.addChildComponent(*c);
        for (auto* s : { &r.pitch, &r.gain, &r.pan })
            s->setDoubleClickReturnValue(false, 0.0);
    }
    for (juce::Component* c : std::initializer_list<juce::Component*> {
             &waveform, &waveformSnapZero, &waveformAutoZoom, &zoomInButton, &zoomOutButton, &fitButton, &viewLabel, &viewSlider,
             &keepLengthToggle, &adsr, &volumeVelocityLabel, &volumeVelocitySlider, &startVelocityLabel, &startVelocitySlider,
             &invertVolumeVelocityToggle, &velocityCurveLabel, &velocityCurveBox, &filterEnvAmountLabel, &filterEnvAmountSlider,
             &filterEnvVelocityLabel, &filterEnvVelocitySlider, &filterLabel, &filterModeBox, &filterEnable, &filterTypeBox,
             &filterCutoffSlider, &filterResonanceSlider, &keyZoneLabel, &lowKeyLabel, &lowKeySlider, &highKeyLabel, &highKeySlider,
             &oneShotToggle, &loopToggle, &loopCrossfadeLabel, &loopCrossfadeSlider, &lowVelocityLabel, &lowVelocitySlider,
             &highVelocityLabel, &highVelocitySlider, &rrGroupLabel, &rrGroupBox, &chokeGroupLabel, &chokeGroupBox })
        c->setVisible(true);
    for (auto& label : controlHeaders) label.setVisible(true);
    mappingToggle.setButtonText(displayedMappingOpen ? "HIDE MAPPING" : "SHOW MAPPING");
    for (juce::Component* c : std::initializer_list<juce::Component*> {
             &mapping, &mappingLarger, &mappingSmaller, &mappingZoomIn, &mappingZoomOut, &mappingFit,
             &mappingAutoFollow, &velocityLayers, &velocityOrder, &mappingScroll })
        c->setVisible(displayedMappingOpen);
    updateRowVisibility();
}

void MultiSamplomaticAudioProcessorEditor::layoutStudio()
{
    const int W = layoutContent.getWidth(), H = layoutContent.getHeight();
    const bool expanded = studioMappingExpanded;
    const bool sample = !expanded && studioTab == 0, envelope = !expanded && studioTab == 1, filter = !expanded && studioTab == 2;
    const int bottom = expanded ? H - 40 : H - 128;
    const int x = 466, w = W - x - 20;
    auto place = [](juce::Component& c, bool visible, int cx, int cy, int cw, int ch)
    {
        c.setVisible(visible);
        c.setBounds(cx, cy, cw, ch);
    };

    // Top bar
    title.setBounds(24, 14, 420, 36);
    subtitle.setBounds(26, 48, 520, 24);
    pitchModeLabel.setBounds(560, 15, 82, 22);
    pitchModeButton.setBounds(644, 15, 210, 22);
    undoButton.setBounds(W - 310, 15, 52, 22);
    redoButton.setBounds(W - 252, 15, 52, 22);
    saveKitButton.setBounds(W - 176, 15, 70, 22);
    loadKitButton.setBounds(W - 100, 15, 76, 22);
    importFromReaperButton.setBounds(548, 47, 146, 26);
    importMultipleFromReaperButton.setBounds(700, 47, 130, 26);
    midiFollowToggle.setBounds(838, 47, 118, 26);
    playModeBox.setBounds(958, 47, 80, 26);
    polyphonySlider.setBounds(1040, 49, 56, 22);
    glideSlider.setBounds(1040, 49, 56, 22);
    stopAllButton.setBounds(W - 100, 47, 76, 26);

    // Left panel: slot list
    headers.setText("SLOT   SAMPLE", juce::dontSendNotification);
    headers.setBounds(29, 110, 140, 20);
    headerSelect.setVisible(false);
    headerSample.setVisible(false);
    for (int h = 0; h < (int)controlHeaders.size(); ++h) controlHeaders[(size_t)h].setVisible(false);
    auto header = [this, &place](int index, int cx, int cy, int cw, bool visible)
    {
        place(controlHeaders[(size_t)index], visible, cx, cy, cw, 24);
    };
    header(2, 188, 108, 70, true);
    header(4, 262, 108, 60, true);
    header(5, 326, 108, 54, true);
    selectAllButton.setBounds(24, 86, 96, 18);
    invertSelectionButton.setBounds(126, 86, 90, 18);
    clearSelectionButton.setBounds(222, 86, 116, 18);
    deleteSlotsButton.setBounds(344, 86, 100, 18);
    const int rowH = rowHeight();
    const int contentWidth = 420;
    rowsContent.setSize(contentWidth, juce::jlimit(1, MultiSamplomaticAudioProcessor::numSlots, processor.laneCount.load()) * rowH);
    rowsViewport.setBounds(20, 132, contentWidth + 14, juce::jmax(40, bottom - 132));

    // Right panel: focused slot
    selectedSlotLabel.setBounds(x, 86, w - 232, 26);
    studioSampleTab.setToggleState(sample, juce::dontSendNotification);
    studioEnvelopeTab.setToggleState(envelope, juce::dontSendNotification);
    studioFilterTab.setToggleState(filter, juce::dontSendNotification);
    place(studioSampleTab, true, x, 118, 110, 26);
    place(studioEnvelopeTab, true, x + 114, 118, 110, 26);
    place(studioFilterTab, true, x + 228, 118, 110, 26);

    for (int i = 0; i < (int)rows.size(); ++i)
    {
        auto& r = rows[(size_t)i];
        const int y = i * rowH;
        r.highlight.setBounds(0, y - 2, contentWidth, 32);
        r.number.setBounds(4, y, 26, 28);
        r.name.setBounds(32, y, 132, 28);
        r.pitch.setBounds(168, y, 70, 28);
        r.gain.setBounds(242, y, 60, 28);
        r.pan.setBounds(306, y, 54, 28);
        r.mute.setBounds(364, y, 24, 28);
        r.solo.setBounds(390, y, 26, 28);
        r.pitch.setDoubleClickReturnValue(true, 0.0);
        r.gain.setDoubleClickReturnValue(true, 1.0);
        r.pan.setDoubleClickReturnValue(true, 0.0);

        const std::initializer_list<juce::Component*> detail { &r.load, &r.clear, &r.audition, &r.reverse, &r.note,
            &r.output, &r.start, &r.end, &r.attack, &r.decay, &r.sustain, &r.release };
        for (auto* c : detail)
        {
            if (i == selectedSlot) { if (c->getParentComponent() != &layoutContent) layoutContent.addChildComponent(*c); }
            else if (c->getParentComponent() == &layoutContent) rowsContent.addChildComponent(*c);
        }
    }

    auto& r = rows[(size_t)selectedSlot];
    selectedSlotLabel.setText("SLOT " + juce::String(selectedSlot + 1).paddedLeft('0', 2) + "  |  " + processor.getSampleName(selectedSlot), juce::dontSendNotification);
    // A/D/R read in milliseconds and S in percent; a typed "1.5 s" also works.
    auto asTime = [](juce::Slider& s)
    {
        if (s.textFromValueFunction) return;
        s.textFromValueFunction = [](double v) { return juce::String(v * 1000.0, v < 0.01 ? 1 : 0) + " ms"; };
        s.valueFromTextFunction = [](const juce::String& text)
        {
            const auto t = text.trim().toLowerCase();
            const bool seconds = t.endsWithChar('s') && !t.endsWith("ms");
            return seconds ? t.getDoubleValue() : t.getDoubleValue() / 1000.0;
        };
        s.updateText();
    };
    auto asPercent = [](juce::Slider& s)
    {
        if (s.textFromValueFunction) return;
        s.textFromValueFunction = [](double v) { return juce::String(v * 100.0, 1) + " %"; };
        s.valueFromTextFunction = [](const juce::String& text) { return text.getDoubleValue() / 100.0; };
        s.updateText();
    };
    for (auto* s : { &r.attack, &r.decay, &r.release, &studioFilterAdsr[0], &studioFilterAdsr[1], &studioFilterAdsr[3] })
        asTime(*s);
    asPercent(r.sustain);
    asPercent(studioFilterAdsr[2]);
    // Double-click puts a box back to its default.
    auto reset = [](juce::Slider& s, double v) { s.setDoubleClickReturnValue(true, v); };
    reset(r.output, 1.0); reset(r.start, 0.0); reset(r.end, 1.0);
    reset(r.attack, 0.005); reset(r.decay, 0.080); reset(r.sustain, 0.85); reset(r.release, 0.120);
    reset(studioFilterAdsr[0], 0.005); reset(studioFilterAdsr[1], 0.200); reset(studioFilterAdsr[2], 0.0); reset(studioFilterAdsr[3], 0.200);
    reset(lowVelocitySlider, 1.0); reset(highVelocitySlider, 127.0); reset(loopCrossfadeSlider, 0.0);
    reset(filterCutoffSlider, 12000.0); reset(filterResonanceSlider, 0.707); reset(pitchBendRangeSlider, 2.0);
    r.load.setBounds(x + w - 224, 86, 90, 26);
    r.clear.setBounds(x + w - 130, 86, 34, 26);
    r.audition.setBounds(x + w - 90, 86, 90, 26);

    // Sample tab
    place(zoomInButton, sample, x, 150, 58, 24);
    place(zoomOutButton, sample, x + 62, 150, 58, 24);
    place(fitButton, sample, x + 124, 150, 44, 24);
    place(viewLabel, sample, x + 172, 150, 42, 24);
    place(viewSlider, sample, x + 216, 150, w - 216 - 236, 24);
    place(waveformSnapZero, sample, x + w - 232, 150, 112, 24);
    place(waveformAutoZoom, sample, x + w - 116, 150, 116, 24);
    const int s0 = bottom - 178;
    place(waveform, sample, x, 178, w, juce::jmax(40, s0 - 178 - 4));
    const int half = (w - 80) / 2;
    header(6, x, s0, 46, sample);
    r.start.setBounds(x + 48, s0, half - 48, 26);
    header(7, x + half + 6, s0, 40, sample);
    r.end.setBounds(x + half + 48, s0, half - 48, 26);
    r.reverse.setBounds(x + w - 70, s0, 70, 26);
    const int s1 = s0 + 30;
    header(1, x, s1, 42, sample);
    r.note.setBounds(x + 14, s1, 90, 26); // the box is the right-hand 60 px
    place(lowKeyLabel, sample, x + 118, s1, 38, 26);
    place(lowKeySlider, sample, x + 156, s1, 90, 26);
    place(highKeyLabel, sample, x + 250, s1, 44, 26);
    place(highKeySlider, sample, x + 294, s1, 90, 26);
    header(3, x + 388, s1, 36, sample);
    r.output.setBounds(x + 424, s1, 54, 26);
    place(oneShotToggle, sample, x + 484, s1, 101, 26);
    place(loopToggle, sample, x + 589, s1, 108, 26);
    const int s2 = s1 + 30;
    place(lowVelocityLabel, sample, x, s2, 68, 26);
    place(lowVelocitySlider, sample, x + 68, s2, 90, 26);
    place(highVelocityLabel, sample, x + 164, s2, 72, 26);
    place(highVelocitySlider, sample, x + 236, s2, 90, 26);
    place(loopCrossfadeLabel, sample, x + 334, s2, 50, 26);
    place(loopCrossfadeSlider, sample, x + 384, s2, 76, 26);
    place(chokeGroupLabel, sample, x + 466, s2, 56, 26);
    place(chokeGroupBox, sample, x + 522, s2, 66, 26);
    place(rrGroupLabel, sample, x + 594, s2, 35, 26);
    place(rrGroupBox, sample, x + 630, s2, 70, 26);
    const int s3 = s2 + 30;
    const int column = w / 2;
    place(volumeVelocityLabel, sample, x, s3, 112, 26);
    place(volumeVelocitySlider, sample, x + 112, s3, column - 120, 26);
    place(startVelocityLabel, sample, x + column, s3, 112, 26);
    place(startVelocitySlider, sample, x + column + 112, s3, column - 112, 26);
    const int s4 = s3 + 30;
    place(invertVolumeVelocityToggle, sample, x, s4, 166, 26);
    place(velocityCurveLabel, sample, x + 174, s4, 56, 26);
    place(velocityCurveBox, sample, x + 232, s4, 98, 26);
    place(keepLengthToggle, sample, x + 346, s4, 136, 26);
    place(speedSlider, sample, x + 490, s4 + 2, 150, 22);
    place(normaliseToggle, sample, x, s4 + 30, 130, 26);
    place(spreadKeysButton, sample, x + 174, s4 + 30, 156, 26);

    // Filter tab
    place(filterModeBox, filter, x, 150, 125, 28);
    place(filterEnable, filter, x + 135, 150, 82, 28);
    place(filterTypeBox, filter, x + 225, 150, 120, 28);
    place(studioCutoffLabel, filter, x, 182, 100, 28);
    place(filterCutoffSlider, filter, x + 100, 182, w - 100, 28);
    place(studioResonanceLabel, filter, x, 214, 100, 28);
    place(filterResonanceSlider, filter, x + 100, 214, w - 100, 28);

    // Envelope tab, with the filter envelope amounts shared with the Filter tab
    const int amountY = filter ? 246 : bottom - 28;
    place(filterEnvAmountLabel, envelope || filter, x, amountY, 100, 26);
    place(filterEnvAmountSlider, envelope || filter, x + 100, amountY, column - 108, 26);
    place(filterEnvVelocityLabel, envelope || filter, x + column, amountY, 100, 26);
    place(filterEnvVelocitySlider, envelope || filter, x + column + 100, amountY, column - 100, 26);
    // Filter tab: response graph on the left, filter envelope on the right.
    adsr.setModeButtonsShown(!filter);
    const int graphWidth = (w - 10) * 44 / 100;
    // The envelope draws its plot inset by 8 x 6, so the graph is inset to match and both line up.
    const int plotHeight = juce::jmax(60, bottom - 278);
    place(filterGraph, filter, x, 284, graphWidth, plotHeight - 12);
    if (filter) place(adsr, true, x + graphWidth + 2, 278, w - graphWidth + 6, plotHeight);
    else place(adsr, envelope, x, 150, w, juce::jmax(60, bottom - 150 - 62));
    const int quarter = w / 4;
    const int adsrY = bottom - 58;
    int column4 = 0;
    for (auto* slider : { &r.attack, &r.decay, &r.sustain, &r.release })
    {
        header(8 + column4, x + column4 * quarter, adsrY, 24, envelope);
        slider->setBounds(x + column4 * quarter + 26, adsrY, quarter - 34, 26);
        place(studioFilterAdsr[(size_t)column4], envelope && adsr.isFilterMode(), x + column4 * quarter + 26, adsrY, quarter - 34, 26);
        ++column4;
    }

    // Mapping: a strip along the bottom, or the whole right panel when expanded
    mappingToggle.setButtonText(expanded ? "CLOSE MAPPING" : "EXPAND MAPPING");
    if (expanded)
    {
        mapping.setBounds(x, 176, w, juce::jmax(60, bottom - 176 - 20));
        mappingScroll.setBounds(x + 40, bottom - 20, w - 48, 18);
    }
    else
        mapping.setBounds(24, H - 122, W - 48, 86);
    mapping.setVisible(true);
    mappingScroll.setVisible(expanded);
    mappingLarger.setVisible(false); mappingSmaller.setVisible(false);
    place(mappingZoomIn, expanded, x, 148, 76, 24);
    place(mappingZoomOut, expanded, x + 80, 148, 76, 24);
    place(mappingFit, expanded, x + 160, 148, 48, 24);
    place(mappingAutoFollow, expanded, x + 214, 148, 130, 24);
    place(velocityLayers, expanded, x + 348, 148, 150, 24);
    place(velocityOrder, expanded, x + 502, 148, 130, 24);
    mapping.syncNavigation();

    // Bottom bar
    mappingToggle.setBounds(24, H - 34, 140, 22);
    masterVolumeLabel.setBounds(184, H - 34, 110, 22); masterVolumeSlider.setBounds(296, H - 34, 180, 22);
    masterPanLabel.setBounds(500, H - 34, 110, 22); masterPanSlider.setBounds(612, H - 34, 180, 22);
    bendLabel.setBounds(816, H - 34, 90, 22);
    pitchBendRangeSlider.setBounds(908, H - 33, 90, 20); // same size and line as the master value boxes
    filterLabel.setVisible(false);
    keyZoneLabel.setVisible(false);

    updateRowVisibility();
}

void MultiSamplomaticAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colour(bg));
    g.setColour(juce::Colour(panel));
    g.addTransform(juce::AffineTransform::scale(fitScale));
    g.fillRoundedRectangle(layoutContent.getLocalBounds().toFloat().reduced(10.0f), 10.0f);
    g.setColour(juce::Colour(0xff344255));
    g.drawLine(22.0f, 78.0f, (float)layoutContent.getWidth() - 22.0f, 78.0f, 1.0f);
    if (studioLayout)
        g.drawLine(459.0f, 86.0f, 459.0f, (float)layoutContent.getHeight() - (studioMappingExpanded ? 40.0f : 128.0f), 1.0f);
}


void MultiSamplomaticAudioProcessorEditor::refreshUndoButtons()
{
    undoButton.setEnabled(processor.canUndo());
    redoButton.setEnabled(processor.canRedo());
}

void MultiSamplomaticAudioProcessorEditor::resized()
{
    layoutContent.setBounds(0, 0, juce::roundToInt(getWidth() / fitScale), juce::roundToInt(getHeight() / fitScale));
    placeSearchBox();
    if (studioLayout) { layoutStudio(); return; }
    restoreStandardLayout();
    headers.setText("SLOT", juce::dontSendNotification);
    headerSelect.setVisible(true);
    headerSample.setVisible(true);
    const int waveReduction = compactLayout ? 60 : 0;
    const int adsrReduction = compactLayout ? 20 : 0;
    const int envelopeExtra = 56; // height given to the envelope from the slot list
    const int reduction = waveReduction + adsrReduction - envelopeExtra;
    title.setBounds(24, 14, 420, 36);
    masterVolumeLabel.setBounds(474, 440 - reduction, 105, 22); masterVolumeSlider.setBounds(581, 440 - reduction, 125, 22);
    masterPanLabel.setBounds(714, 440 - reduction, 110, 22); masterPanSlider.setBounds(826, 440 - reduction, 155, 22);
    rrGroupLabel.setBounds(987, 440 - reduction, 35, 22);
    rrGroupBox.setBounds(1025, 440 - reduction, 70, 22);
    chokeGroupLabel.setBounds(1106, 440 - reduction, 56, 22);
    chokeGroupBox.setBounds(1164, 440 - reduction, 66, 22);
    undoButton.setBounds(layoutContent.getWidth() - 310, 15, 52, 22);
    redoButton.setBounds(layoutContent.getWidth() - 252, 15, 52, 22);
    saveKitButton.setBounds(layoutContent.getWidth() - 176, 15, 70, 22);
    loadKitButton.setBounds(layoutContent.getWidth() - 100, 15, 76, 22);
    subtitle.setBounds(26, 48, 500, 24);
    importFromReaperButton.setBounds(560, 47, 170, 26);
    importMultipleFromReaperButton.setBounds(738, 47, 170, 26);
    midiFollowToggle.setBounds(910, 47, 126, 26);
    stopAllButton.setBounds(layoutContent.getWidth() - 100, 47, 76, 26);
    selectedSlotLabel.setBounds(26, 78, 326, 22);
    waveformSnapZero.setBounds(354, 78, 112, 24);
    waveformAutoZoom.setBounds(470, 78, 116, 24);
    waveform.setBounds(24, 104, layoutContent.getWidth() - 48, 154 - waveReduction);
    zoomInButton.setBounds(590, 78, 58, 24); zoomOutButton.setBounds(652, 78, 58, 24); fitButton.setBounds(714, 78, 48, 24); viewLabel.setBounds(770, 78, 42, 24); viewSlider.setBounds(812, 78, layoutContent.getWidth() - 1120, 24);
    speedSlider.setBounds(layoutContent.getWidth() - 300, 79, 134, 22);
    speedSlider.setVisible(true);
    keepLengthToggle.setBounds(layoutContent.getWidth() - 160, 78, 136, 24);
    adsr.setBounds(24, 262 - waveReduction, layoutContent.getWidth() - 390, 113 - adsrReduction + envelopeExtra);
    const int velocityX = layoutContent.getWidth() - 350;
    volumeVelocityLabel.setBounds(velocityX, 263 - waveReduction, 112, 26);
    volumeVelocitySlider.setBounds(velocityX + 112, 263 - waveReduction, 214, 26);
    startVelocityLabel.setBounds(velocityX, 292 - waveReduction, 112, 26);
    startVelocitySlider.setBounds(velocityX + 112, 292 - waveReduction, 214, 26);
    invertVolumeVelocityToggle.setBounds(velocityX, 322 - waveReduction, 166, 26);
    velocityCurveLabel.setBounds(velocityX + 170, 322 - waveReduction, 56, 26);
    velocityCurveBox.setBounds(velocityX + 228, 322 - waveReduction, 98, 26);
    filterEnvAmountLabel.setBounds(velocityX, 352 - waveReduction, 112, 26);
    filterEnvAmountSlider.setBounds(velocityX + 112, 352 - waveReduction, 214, 26);
    filterEnvVelocityLabel.setBounds(velocityX, 380 - waveReduction, 112, 26);
    filterEnvVelocitySlider.setBounds(velocityX + 112, 380 - waveReduction, 214, 26);
    filterLabel.setBounds(26, 378 - reduction, 190, 22);
    filterModeBox.setBounds(215, 377 - reduction, 125, 28);
    filterEnable.setBounds(345, 377 - reduction, 82, 28);
    filterTypeBox.setBounds(432, 377 - reduction, 105, 28);
    filterCutoffSlider.setBounds(542, 377 - reduction, 280, 28);
    filterResonanceSlider.setBounds(827, 377 - reduction, 180, 28);
    bendLabel.setBounds(1008, 377 - reduction, 84, 28);
    pitchBendRangeSlider.setBounds(1096, 377 - reduction, 140, 28);
    pitchModeLabel.setBounds(640, 15, 82, 22);
    pitchModeButton.setBounds(724, 15, 210, 22);
    playModeBox.setBounds(1032, 47, 76, 26);
    polyphonySlider.setBounds(1110, 49, 50, 22);
    glideSlider.setBounds(1110, 49, 50, 22);
    keyZoneLabel.setBounds(26, 412 - reduction, 210, 20);
    lowKeyLabel.setBounds(238, 412 - reduction, 38, 20);
    lowKeySlider.setBounds(278, 412 - reduction, 98, 20);
    highKeyLabel.setBounds(381, 412 - reduction, 46, 20);
    highKeySlider.setBounds(429, 412 - reduction, 98, 20);
    oneShotToggle.setBounds(533, 412 - reduction, 101, 20);
    loopToggle.setBounds(636, 412 - reduction, 108, 20);
    loopCrossfadeLabel.setBounds(746, 412 - reduction, 50, 20);
    loopCrossfadeSlider.setBounds(797, 412 - reduction, 72, 20);
    lowVelocityLabel.setBounds(872, 412 - reduction, 75, 20);
    lowVelocitySlider.setBounds(947, 412 - reduction, 100, 20);
    highVelocityLabel.setBounds(1050, 412 - reduction, 80, 20);
    highVelocitySlider.setBounds(1130, 412 - reduction, 100, 20);
    headers.setBounds(20, 466 - reduction, 25, 22);
    headerSelect.setBounds(50, 466 - reduction, 38, 22);
    headerSample.setBounds(96, 466 - reduction, 90, 22);
    selectAllButton.setBounds(26, 441 - reduction, 90, 16);
    invertSelectionButton.setBounds(120, 441 - reduction, 76, 16);
    clearSelectionButton.setBounds(200, 441 - reduction, 126, 16);
    deleteSlotsButton.setBounds(332, 441 - reduction, 126, 16);
    const std::array<juce::Rectangle<int>, 13> headerBounds {
        juce::Rectangle<int>(296, 466 - reduction, 48, 22),
        juce::Rectangle<int>(361, 466 - reduction, 60, 22),
        juce::Rectangle<int>(408, 466 - reduction, 68, 22),
        juce::Rectangle<int>(478, 466 - reduction, 34, 22),
        juce::Rectangle<int>(514, 466 - reduction, 60, 22),
        juce::Rectangle<int>(576, 466 - reduction, 55, 22),
        juce::Rectangle<int>(633, 466 - reduction, 72, 22),
        juce::Rectangle<int>(707, 466 - reduction, 72, 22),
        juce::Rectangle<int>(781, 466 - reduction, 70, 22),
        juce::Rectangle<int>(853, 466 - reduction, 70, 22),
        juce::Rectangle<int>(925, 466 - reduction, 70, 22),
        juce::Rectangle<int>(997, 466 - reduction, 70, 22),
        juce::Rectangle<int>(1069, 466 - reduction, 60, 22)
    };
    for (int h = 0; h < (int)controlHeaders.size(); ++h)
        controlHeaders[(size_t)h].setBounds(headerBounds[(size_t)h]);
    const int rowH = 37;
    const int contentWidth = layoutContent.getWidth() - 44;
    rowsContent.setSize(contentWidth, juce::jlimit(1, MultiSamplomaticAudioProcessor::numSlots, processor.laneCount.load()) * rowH);
    const int listTop = 492 - reduction;
    const int dock = displayedMappingOpen ? juce::jmin(displayedMappingHeight, juce::jmax(0, layoutContent.getHeight() - 34 - listTop - 48)) : 0;
    const int barY = layoutContent.getHeight() - 34 - dock;
    rowsViewport.setBounds(22, listTop, contentWidth, juce::jmax(40, barY - listTop - 4));
    mappingToggle.setBounds(24, barY, 140, 24);
    mappingSmaller.setBounds(170, barY, 32, 24);
    mappingLarger.setBounds(206, barY, 32, 24);
    mappingZoomOut.setBounds(246, barY, 76, 24);
    mappingZoomIn.setBounds(326, barY, 76, 24);
    mappingFit.setBounds(406, barY, 48, 24);
    mappingAutoFollow.setBounds(460, barY, 130, 24);
    velocityLayers.setBounds(594, barY, 150, 24);
    velocityOrder.setBounds(748, barY, 130, 24);
    mapping.setBounds(24, barY + 26, layoutContent.getWidth() - 48, juce::jmax(0, dock - 18));
    mappingScroll.setBounds(64, barY + 26 + juce::jmax(0, dock - 18), layoutContent.getWidth() - 96, 18);
    for (int i = 0; i < (int)rows.size(); ++i)
    {
        auto& r = rows[(size_t)i];
        const int y = i * rowH;
        r.highlight.setBounds(0, y - 2, contentWidth, 32);
        r.number.setBounds(2, y, 25, 25);
        r.select.setBounds(27, y, 40, 28);
        r.name.setBounds(69, y, 130, 28);
        r.load.setBounds(201, y, 43, 28);
        r.clear.setBounds(246, y, 24, 28);
        r.reverse.setBounds(274, y, 48, 28);
        r.note.setBounds(324, y, 60, 28);
        r.pitch.setBounds(386, y, 68, 28);
        r.output.setBounds(456, y, 34, 28);
        r.gain.setBounds(492, y, 60, 28);
        r.pan.setBounds(554, y, 55, 28);
        r.start.setBounds(611, y, 72, 28);
        r.end.setBounds(685, y, 72, 28);
        r.attack.setBounds(759, y, 70, 28);
        r.decay.setBounds(831, y, 70, 28);
        r.sustain.setBounds(903, y, 70, 28);
        r.release.setBounds(975, y, 70, 28);
        r.audition.setBounds(1047, y, 60, 28);
        r.mute.setBounds(1109, y, 32, 28);
        r.solo.setBounds(1143, y, 32, 28);
    }
}


bool MultiSamplomaticAudioProcessorEditor::isInterestedInFileDrag(const juce::StringArray& files)
{
    return !files.isEmpty();
}

int MultiSamplomaticAudioProcessorEditor::getDropTargetSlot(int x, int y) const
{
    const auto list = rowsViewport.getBounds();
    if (x < list.getX() || x >= list.getRight() || y < list.getY()) return -1;
    if (mapping.isVisible() && mapping.getBounds().contains(x, y)) return -1;
    if (list.contains(x, y))
    {
        const int row = (y - list.getY() + rowsViewport.getViewPositionY()) / rowHeight();
        if (row < processor.laneCount.load()) return row;
    }
    // The empty space under the list means new slots, after the last sample.
    // (This can be numSlots when all are full, which then reports the limit.)
    int next = MultiSamplomaticAudioProcessor::numSlots;
    while (next > 0 && std::atomic_load(&processor.getSlot(next - 1).sample) == nullptr) --next;
    return next;
}

void MultiSamplomaticAudioProcessorEditor::fileDragEnter(const juce::StringArray& files, int x, int y)
{
    const auto logical = layoutContent.getLocalPoint(this, juce::Point<int>(x, y));
    x = logical.x; y = logical.y;
    fileDragActive = true;
    dragFileCount = files.size();
    dragMouseX = x;
    dragMouseY = y;
    updateMappingDrop(x, y);
    updateWaveformDropHint(x, y, files.size());
    dragTargetSlot = getDropTargetSlot(x, y);
    dragPreviewInvalid = dragTargetSlot >= 0
        && dragFileCount > MultiSamplomaticAudioProcessor::numSlots - dragTargetSlot;
    repaint();
}

void MultiSamplomaticAudioProcessorEditor::fileDragMove(const juce::StringArray& files, int x, int y)
{
    const auto logical = layoutContent.getLocalPoint(this, juce::Point<int>(x, y));
    x = logical.x; y = logical.y;
    fileDragActive = true;
    dragFileCount = files.size();
    dragMouseX = x;
    dragMouseY = y;
    updateMappingDrop(x, y);
    updateWaveformDropHint(x, y, files.size());
    const int nextTarget = getDropTargetSlot(x, y);
    const bool nextInvalid = nextTarget >= 0
        && dragFileCount > MultiSamplomaticAudioProcessor::numSlots - nextTarget;
    if (nextTarget != dragTargetSlot || nextInvalid != dragPreviewInvalid)
    {
        dragTargetSlot = nextTarget;
        dragPreviewInvalid = nextInvalid;
        repaint();
    }
}

void MultiSamplomaticAudioProcessorEditor::fileDragExit(const juce::StringArray&)
{
    clearMappingDrop();
    dropHint.setVisible(false);
    fileDragActive = false;
    dragFileCount = 0;
    dragTargetSlot = -1;
    dragPreviewInvalid = false;
    repaint();
}

// Reads a note such as C3, F#2 or Bb4 from a file name, written on its own
// ("Piano C3.wav", "bass_F#1.wav"). Returns -1 if there is none. C4 is note 60.
static int noteFromFileName(const juce::String& name)
{
    const int offsets[] { 9, 11, 0, 2, 4, 5, 7 }; // A to G
    int result = -1;
    for (int i = 0; i < name.length(); ++i)
    {
        const auto letter = juce::CharacterFunctions::toUpperCase(name[i]);
        if (letter < 'A' || letter > 'G') continue;
        if (i > 0 && (juce::CharacterFunctions::isLetterOrDigit(name[i - 1]) || name[i - 1] == '#')) continue;
        int j = i + 1, accidental = 0;
        if (name[j] == '#') { accidental = 1; ++j; }
        else if (name[j] == 'b') { accidental = -1; ++j; }
        if (!juce::CharacterFunctions::isDigit(name[j]) || juce::CharacterFunctions::isLetterOrDigit(name[j + 1])) continue;
        const int note = ((int)(name[j] - '0') + 1) * 12 + offsets[letter - 'A'] + accidental;
        if (note >= 0 && note < 128) result = note; // the last one in the name wins
    }
    return result;
}

bool MultiSamplomaticAudioProcessorEditor::loadUserSampleAtSlot(int slotIndex, const juce::File& file)
{
    if (slotIndex < 0 || slotIndex >= MultiSamplomaticAudioProcessor::numSlots || !file.existsAsFile())
        return false;

    if (protectMissingSlots(slotIndex, 1)) return false;
    const bool alreadyAssigned = processor.hasSlotBeenAssigned(slotIndex);
    const bool wasEmpty = std::atomic_load(&processor.getSlot(slotIndex).sample) == nullptr;
    if (!processor.loadSample(slotIndex, file))
        return false;

    auto& slot = processor.getSlot(slotIndex);
    slot.speed.store(1.0f); // a newly loaded file is not stretched
    // A new file in a used lane keeps its sound settings. Only what belonged to the old
    // audio starts again: trim, loop points and stretch. Clear (X) first for a fresh slot.
    if (alreadyAssigned)
    {
        slot.start.store(0.0f);
        slot.end.store(1.0f);
        slot.loopStart.store(0.0f); slot.loopEnd.store(1.0f);
    }
    else
    {
        slot.bendRange.store(2.0f); // a new lane starts at 2 semitones
        processor.assignNextAvailableKey(slotIndex);
    }
    // A note in the file name sets the key of any empty slot, including one cleared with X.
    const int named = wasEmpty ? noteFromFileName(file.getFileNameWithoutExtension()) : -1;
    if (named >= 0) { slot.midiNote.store(named); slot.lowKey.store(named); slot.highKey.store(named); }

    processor.applyEmbeddedWaveLoop(slotIndex, file);

    auto& r = rows[(size_t)slotIndex];
    r.note.setValue(slot.midiNote.load(), juce::dontSendNotification);
    r.reverse.setToggleState(slot.reverse.load(), juce::dontSendNotification);
    r.gain.setValue(slot.gain.load(), juce::dontSendNotification);
    r.pan.setValue(slot.pan.load(), juce::dontSendNotification);
    r.start.setValue(slot.start.load(), juce::dontSendNotification);
    r.end.setValue(slot.end.load(), juce::dontSendNotification);
    r.attack.setValue(slot.attack.load(), juce::dontSendNotification);
    r.decay.setValue(slot.decay.load(), juce::dontSendNotification);
    r.sustain.setValue(slot.sustain.load(), juce::dontSendNotification);
    r.release.setValue(slot.release.load(), juce::dontSendNotification);
    r.pitch.setValue(slot.pitch.load(), juce::dontSendNotification);
    r.output.setValue(slot.output.load() + 1, juce::dontSendNotification);
    r.name.setText(file.getFileName(), juce::dontSendNotification);
    r.name.setColour(juce::Label::textColourId, juce::Colour(textMain));
    r.name.setTooltip(file.getFullPathName());
    r.load.setButtonText("Load");
    r.load.setTooltip("Load audio sample");
    processor.notifyStateChanged();
    updateVisibleLaneCount();
    selectSlot(slotIndex);
    return true;
}

bool MultiSamplomaticAudioProcessorEditor::protectMissingSlots(int start, int count)
{
    juce::StringArray missing;
    for (int i = juce::jmax(0, start); i < MultiSamplomaticAudioProcessor::numSlots && i - start < count; ++i)
        if (processor.isSampleMissing(i)) missing.add(juce::String(i + 1));
    if (missing.isEmpty()) return false;
    juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
        "Missing samples protected", "Import cancelled. Missing sample references in slots " + missing.joinIntoString(", ")
        + " would be overwritten. Locate them first, or explicitly clear them if you want to replace them.");
    return true;
}

bool MultiSamplomaticAudioProcessorEditor::loadUserSamples(const juce::StringArray& paths, int startSlot)
{
    if (paths.isEmpty()) return false;
    if (startSlot < 0 || startSlot >= MultiSamplomaticAudioProcessor::numSlots
        || paths.size() > MultiSamplomaticAudioProcessor::numSlots - startSlot)
    {
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
            "Import exceeds slot limit",
            "This drop would go beyond slot 128. No files have been loaded.");
        return false;
    }

    if (protectMissingSlots(startSlot, paths.size())) return false;

    // Check all files before mutating the sampler, preventing partial imports
    // caused by unsupported file types.
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    for (const auto& path : paths)
    {
        const juce::File f(path);
        std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(f));
        if (!f.existsAsFile() || reader == nullptr || reader->lengthInSamples <= 0)
        {
            juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                "Unsupported audio file", "One or more dropped files could not be opened as audio. Nothing was imported.");
            return false;
        }
    }

    processor.recordUndoState();
    refreshUndoButtons();
    int loaded = 0;
    // Files with a note in their name go first, so the others are given keys around them.
    std::vector<int> order((size_t)paths.size());
    for (int i = 0; i < paths.size(); ++i) order[(size_t)i] = i;
    std::stable_partition(order.begin(), order.end(), [&paths](int i)
        { return noteFromFileName(juce::File(paths[i]).getFileNameWithoutExtension()) >= 0; });
    for (const int i : order)
    {
        if (loadUserSampleAtSlot(startSlot + i, juce::File(paths[i])))
            ++loaded;
        else
            break;
    }
    if (loaded > 0) selectSlot(startSlot);
    if (loaded != paths.size())
    {
        juce::String message("A file could not be decoded. ");
        message += juce::String(loaded) + " of " + juce::String(paths.size()) + " files were loaded.";
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
            "Import incomplete", message);
    }
    return loaded == paths.size();
}

void MultiSamplomaticAudioProcessorEditor::filesDropped(const juce::StringArray& files, int x, int y)
{
    const auto logical = layoutContent.getLocalPoint(this, juce::Point<int>(x, y));
    x = logical.x; y = logical.y;
    // Resolve the destination before clearing the live preview state.
    const int target = getDropTargetSlot(x, y);
    const bool onMapping = mapping.isVisible() && mapping.getBounds().contains(x, y);
    const int note = onMapping ? mapping.dropNote(mapping.getLocalPoint(&layoutContent, juce::Point<int>(x,y)).toFloat()) : -1;
    const int span = onMapping ? mapping.dropSpan(mapping.getLocalPoint(&layoutContent, juce::Point<int>(x,y)).toFloat()) : 1;
    clearMappingDrop();
    dropHint.setVisible(false);
    fileDragActive = false;
    dragFileCount = 0;
    dragTargetSlot = -1;
    dragPreviewInvalid = false;
    repaint();
    if (files.isEmpty()) return;
    if (onMapping) { if (note >= 0) importMappingFiles(files, note, span == 128 ? 1 : span, span == 128); return; }
    // A lane drop starts exactly there; the waveform and background start at the selection.
    loadUserSamples(files, target >= 0 ? target : selectedSlot);
}

void MultiSamplomaticAudioProcessorEditor::updateMappingLayout()
{
    displayedMappingOpen = processor.mappingOpen.load();
    displayedMappingHeight = processor.mappingHeight.load();
    mappingToggle.setButtonText(displayedMappingOpen ? "HIDE MAPPING" : "SHOW MAPPING");
    mapping.setVisible(displayedMappingOpen);
    mappingLarger.setVisible(displayedMappingOpen);
    mappingSmaller.setVisible(displayedMappingOpen);
    mappingZoomIn.setVisible(displayedMappingOpen); mappingZoomOut.setVisible(displayedMappingOpen);
    mappingFit.setVisible(displayedMappingOpen); mappingAutoFollow.setVisible(displayedMappingOpen);
    velocityLayers.setVisible(displayedMappingOpen); velocityOrder.setVisible(displayedMappingOpen);
    mappingScroll.setVisible(displayedMappingOpen); mapping.syncNavigation();
    resized();
}

juce::Rectangle<float> MultiSamplomaticAudioProcessorEditor::MappingView::plot() const
{
    return getLocalBounds().toFloat().withTrimmedLeft(40.0f).withTrimmedRight(8.0f).withTrimmedTop(8.0f).withTrimmedBottom(42.0f);
}
juce::Rectangle<float> MultiSamplomaticAudioProcessorEditor::MappingView::zone(int i) const
{
    auto p = plot();
    const auto& s = owner.processor.getSlot(i);
    const float dx = p.getWidth() / owner.processor.mappingSpan.load(), dy = p.getHeight() / 127.0f;
    return { p.getX() + (s.lowKey.load() - owner.processor.mappingStart.load()) * dx, p.getY() + (127 - s.highVelocity.load()) * dy,
             (s.highKey.load() - s.lowKey.load() + 1) * dx, (s.highVelocity.load() - s.lowVelocity.load() + 1) * dy };
}
void MultiSamplomaticAudioProcessorEditor::MappingView::repaintIfChanged()
{
    // Covers everything that can change without this view knowing about it.
    juce::uint64 state = 1469598103934665603ull;
    auto add = [&state](juce::int64 value) { state = (state ^ (juce::uint64)value) * 1099511628211ull; };
    auto& p = owner.processor;
    add((juce::int64)(p.mappingStart.load() * 1000.0f)); add((juce::int64)(p.mappingSpan.load() * 1000.0f));
    add(p.heldKeyboardNote.load());
    for (const auto& key : p.heldMidiKeys) add(key.load());
    for (int i = 0; i < MultiSamplomaticAudioProcessor::numSlots; ++i)
    {
        const auto& s = p.getSlot(i);
        add((juce::int64)reinterpret_cast<std::uintptr_t>(std::atomic_load(&s.sample).get()));
        add(s.lowKey.load()); add(s.highKey.load()); add(s.midiNote.load());
        add(s.lowVelocity.load()); add(s.highVelocity.load()); add(owner.selectedSlots[(size_t)i] ? 1 : 0);
        add((juce::int64)(s.start.load() * 1.0e6f)); add((juce::int64)(s.end.load() * 1.0e6f)); add(s.reverse.load() ? 1 : 0);
    }
    const bool busy = dragging() || owner.fileDragActive || owner.laneDragActive || owner.mappingDropNote >= 0;
    if (busy || wasBusy || state != paintedState) repaint();
    paintedState = state;
    wasBusy = busy;
}

// Drawn from the peak table made when the file was loaded, so no audio is read here.
void MultiSamplomaticAudioProcessorEditor::MappingView::drawThumbnail(juce::Graphics& g, int index,
    juce::Rectangle<float> area, juce::Rectangle<float> visible) const
{
    const auto& slot = owner.processor.getSlot(index);
    const auto sample = std::atomic_load(&slot.sample);
    if (sample == nullptr || sample->peaks.empty()) return;
    const int total = sample->audio.getNumSamples();
    const int first = juce::jlimit(0, total - 1, (int)(total * slot.start.load()));
    const int last = juce::jlimit(first + 1, total, (int)(total * slot.end.load()));
    const bool reverse = slot.reverse.load();
    constexpr int block = MultiSamplomaticAudioProcessor::SampleData::peakBlock;
    auto peakAt = [&](int block0, int block1)
    {
        float peak = 0.0f;
        for (int b = block0; b <= block1 && b < (int)sample->peaks.size(); ++b)
            peak = juce::jmax(peak, sample->peaks[(size_t)b]);
        return peak;
    };
    const float loudest = peakAt(first / block, (last - 1) / block);
    if (loudest <= 0.0f) return;
    const float from = juce::jmax(area.getX(), visible.getX()), to = juce::jmin(area.getRight(), visible.getRight());
    if (to <= from) return;
    // One smooth outline. Where several blocks share a column it takes the loudest of them;
    // where a block is wider than a column it glides from one block's level to the next.
    auto levelAt = [&](float x)
    {
        const double step = 2.0 / area.getWidth();
        double a = juce::jlimit(0.0, 1.0, (x - area.getX()) / (double)area.getWidth());
        if (reverse) a = 1.0 - a;
        const double length = last - first;
        const double centre = first + a * length, half = 0.5 * step * length;
        if (half * 2.0 >= block)
            return peakAt((int)(juce::jmax((double)first, centre - half) / block),
                          (int)(juce::jmin((double)last - 1, centre + half) / block));
        const double position = juce::jlimit((double)(first / block), (double)((last - 1) / block), centre / block - 0.5);
        const int b0 = (int)position;
        const float mix = (float)(position - b0);
        const float one = peakAt(b0, b0), two = peakAt(juce::jmin(b0 + 1, (last - 1) / block), juce::jmin(b0 + 1, (last - 1) / block));
        return one + (two - one) * mix;
    };
    std::vector<juce::Point<float>> top;
    for (float x = from; ; x += 2.0f)
    {
        const float at = juce::jmin(x, to);
        top.push_back({ at, juce::jmax(0.5f, 0.5f * area.getHeight() * juce::jmin(1.0f, levelAt(at) / loudest)) });
        if (at >= to) break;
    }
    juce::Path outline;
    const float middle = area.getCentreY();
    outline.startNewSubPath(top.front().x, middle - top.front().y);
    for (const auto& point : top) outline.lineTo(point.x, middle - point.y);
    for (auto it = top.rbegin(); it != top.rend(); ++it) outline.lineTo(it->x, middle + it->y);
    outline.closeSubPath();
    g.setColour(juce::Colours::white.withAlpha(0.22f));
    g.fillPath(outline);
}

void MultiSamplomaticAudioProcessorEditor::MappingView::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colour(0xff151c25));
    auto p = plot();
    const float dx = p.getWidth() / owner.processor.mappingSpan.load();
    g.setFont(10.0f);
    g.saveState();
    g.reduceClipRegion(juce::Rectangle<int>(juce::roundToInt(p.getX()), 0, juce::roundToInt(p.getWidth()), getHeight()));
    for (int n = 0; n < 128; ++n)
    {
        const int pc = n % 12;
        const bool black = pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
        const float x = p.getX() + (n - owner.processor.mappingStart.load()) * dx;
        g.setColour(juce::Colour(black ? 0xff202833 : 0xff2a3441));
        g.fillRect(x, p.getY(), dx, p.getHeight());
        if (pc == 0) { g.setColour(juce::Colours::white); g.drawText("C" + juce::String(n / 12 - 1), juce::Rectangle<float>(x, p.getBottom()+31, 30, 11), juce::Justification::left); }
    }
    const auto isBlack = [](int n) { const int pc = n % 12; return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10; };
    const auto isHeld = [this](int n) { return owner.processor.heldMidiKeys[(size_t)n].load() != 0 || owner.processor.heldKeyboardNote.load() == n; };
    const float keyTop = p.getBottom() + 2;
    const auto keyX = [&](int n) { return p.getX() + (n - owner.processor.mappingStart.load()) * dx; };
    // White keys reach half way under each neighbouring black key.
    for (int n = 0; n < 128; ++n)
    {
        if (isBlack(n)) continue;
        const float left = keyX(n) - (n > 0 && isBlack(n - 1) ? dx * 0.5f : 0.0f);
        const float right = keyX(n) + dx + (n < 127 && isBlack(n + 1) ? dx * 0.5f : 0.0f);
        g.setColour(juce::Colour(isHeld(n) ? 0xff36c7b2 : 0xffe5e8eb));
        g.fillRect(left, keyTop, right - left - 0.7f, 29.0f);
    }
    for (int n = 0; n < 128; ++n)
    {
        if (!isBlack(n)) continue;
        g.setColour(juce::Colour(isHeld(n) ? 0xff36c7b2 : 0xff10151c));
        g.fillRect(keyX(n), keyTop, dx, 18.0f);
    }
    g.restoreState();
    for (int v : {1, 32, 64, 96, 127})
    {
        float y = p.getY() + (127-v) * p.getHeight()/126.0f;
        g.setColour(juce::Colours::white.withAlpha(0.22f)); g.drawHorizontalLine((int)y, p.getX(), p.getRight());
        g.setColour(juce::Colours::white); g.drawText(juce::String(v), juce::Rectangle<float>(0, y-6, 35, 12), juce::Justification::centredRight);
    }
    g.saveState();
    g.reduceClipRegion(p.toNearestInt());
    for (int pass = 0; pass < 2; ++pass)
        for (int i = 0; i < MultiSamplomaticAudioProcessor::numSlots; ++i)
        {
            bool sel = owner.selectedSlots[(size_t)i];
            if (sel != (pass == 1) || !std::atomic_load(&owner.processor.getSlot(i).sample)) continue;
            auto r = zone(i);
            auto c = owner.processor.isSampleMissing(i) ? juce::Colours::salmon : juce::Colour(sel ? 0xff36c7b2 : 0xff729cda);
            g.setColour(c.withAlpha(0.40f)); g.fillRect(r);
            // A faint picture of the trimmed sample, when the zone is big enough to read it.
            const bool thumbnail = r.getWidth() >= 40.0f && r.getHeight() >= 34.0f && !owner.processor.isSampleMissing(i);
            if (thumbnail) {
                const auto space = r.reduced(3.0f, 2.0f).withTrimmedTop(10.0f);
                drawThumbnail(g, i, space.withSizeKeepingCentre(space.getWidth(), juce::jmin(space.getHeight(), 110.0f)), p);
            }
            g.setColour(c); g.drawRect(r, sel ? 2.0f : 1.0f);
            float root = p.getX() + (owner.processor.getSlot(i).midiNote.load()+0.5f-owner.processor.mappingStart.load())*dx;
            g.setColour(juce::Colours::white); g.drawLine(root, r.getY(), root, r.getBottom(), 1.0f);
            if (sel) {
                g.fillEllipse(root - 3.0f, r.getCentreY() - 3.0f, 6.0f, 6.0f);
                for (float x : {r.getX(), r.getRight()})
                    for (float y : {r.getY(), r.getBottom()})
                        g.fillRect(x - 2.0f, y - 2.0f, 4.0f, 4.0f);
            }
            g.setColour(juce::Colours::white);
            if (r.getWidth() > 35 && r.getHeight() > 13) g.drawFittedText(owner.processor.getSampleName(i), r.toNearestInt().reduced(2),
                thumbnail ? juce::Justification::centredTop : juce::Justification::centred, 1);
        }
    if (copyDrag && editMoved)
    {
        const float dy = p.getHeight() / 127.0f;
        auto r = juce::Rectangle<float>(p.getX() + (low + copyX - owner.processor.mappingStart.load()) * dx,
            p.getY() + (127 - vhi - copyY) * dy, (high - low + 1) * dx, (vhi - vlo + 1) * dy);
        auto c = juce::Colour(copyValid ? 0xff36c7b2 : 0xffef6464);
        g.setColour(c.withAlpha(0.55f)); g.fillRect(r);
        g.setColour(c); g.drawRect(r, 2.0f);
        const float rx = p.getX() + (root + copyX + 0.5f - owner.processor.mappingStart.load()) * dx;
        g.setColour(juce::Colours::white); g.drawLine(rx, r.getY(), rx, r.getBottom(), 1.0f);
        g.setColour(c); g.drawFittedText(copyValid ? "COPY" : "INVALID COPY", p.toNearestInt().removeFromTop(18), juce::Justification::centred, 1);
    }
    g.restoreState();
    if (owner.mappingDropNote >= 0) {
        g.saveState();
        g.reduceClipRegion(p.toNearestInt().withBottom(juce::roundToInt(p.getBottom()+31)));
        auto c = juce::Colour(owner.mappingDropInvalid ? 0xffef6464 : 0xff36c7b2);
        const float x = p.getX() + (owner.mappingDropNote-owner.processor.mappingStart.load())*dx;
        juce::Rectangle<float> r(x,p.getY(),dx*owner.mappingDropCount,p.getHeight()+31);
        g.setColour(c.withAlpha(0.35f)); g.fillRect(r);
        g.setColour(c); g.drawRect(r,2.0f);
        if (!owner.laneDragActive) {
            const bool layers = owner.velocityLayers.getToggleState();
            const int count = layers ? owner.dragFileCount : (owner.mappingDropFull ? 1 : owner.dragFileCount);
            for (int i=0; i<count; ++i) {
                const float left = x + (layers?0:i)*owner.mappingDropSpan*dx;
                const float top = layers ? p.getY() + p.getHeight()*(127-(i+1)*127/count)/127.0f : p.getY();
                const float height = layers ? p.getHeight()*((i+1)*127/count-i*127/count)/127.0f : p.getHeight();
                const float root = p.getX() + ((owner.mappingDropFull ? owner.mappingDropRoot : owner.mappingDropNote+(layers?0:i)*owner.mappingDropSpan+owner.mappingDropSpan/2)+0.5f-owner.processor.mappingStart.load())*dx;
                g.setColour(c); g.drawRect(juce::Rectangle<float>(left,top,dx*(owner.mappingDropFull?128:owner.mappingDropSpan),height),1.0f);
                g.setColour(juce::Colours::white); g.drawLine(root,top,root,top+height,1.0f);
            }
            g.setColour(c); g.drawFittedText(owner.mappingDropInvalid ? "INVALID DROP - key or slot limit" : juce::String(owner.dragFileCount)+(layers?" velocity layers - ":" samples - ")+(owner.mappingDropFull ? juce::String("Full keyboard") : juce::String(owner.mappingDropSpan)+" keys each"), p.toNearestInt().removeFromTop(18),juce::Justification::centred,1);
        }
        g.restoreState();
    }
}
void MultiSamplomaticAudioProcessorEditor::MappingView::releaseKeyboard()
{
    owner.processor.keyboardRequest.store(0);
    keyboardHeld = false; keyboardNote = -1;
}
bool MultiSamplomaticAudioProcessorEditor::MappingView::playKeyboardAt(juce::Point<float> pos)
{
    const auto p = plot();
    if (p.getWidth() <= 0 || pos.x < p.getX() || pos.x >= p.getRight() || pos.y < p.getBottom()+2 || pos.y >= p.getBottom()+31) return false;
    const float column = owner.processor.mappingStart.load() + (pos.x-p.getX())*owner.processor.mappingSpan.load()/p.getWidth();
    int note = juce::jlimit(0, 127, (int)std::floor(column));
    const int pc = note % 12;
    const bool black = pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
    float height = black ? 18.0f : 29.0f;
    // Below a black key, the click belongs to whichever white key is on that side.
    if (black && pos.y >= p.getBottom()+2+height)
    {
        note = juce::jlimit(0, 127, note + (column - std::floor(column) < 0.5f ? -1 : 1));
        height = 29.0f;
    }
    if (pos.y >= p.getBottom()+2+height) return false;
    if (note != keyboardNote)
    {
        const int velocity = juce::jlimit(1, 127, 1 + juce::roundToInt(126.0f*(pos.y-p.getBottom()-2)/(height - 1.0f)));
        owner.processor.keyboardRequest.store(1 + note*128 + velocity);
        keyboardNote = note;
    }
    return true;
}
void MultiSamplomaticAudioProcessorEditor::MappingView::mouseDown(const juce::MouseEvent& e)
{
    grabKeyboardFocus();
    if (e.mods.isPopupMenu()) {
        juce::PopupMenu menu;
        menu.addItem(1,"Distribute by filename"); menu.addItem(2,"Distribute by RMS loudness"); menu.addItem(3,"Distribute by peak level");
        menu.addSeparator(); menu.addItem(4,"Invert velocity layers"); menu.addItem(5,"Reset velocity ranges");
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this), [safe=juce::Component::SafePointer<MultiSamplomaticAudioProcessorEditor>(&owner)](int result){ if(safe!=nullptr && result>0) safe->velocityAction(result); });
        return;
    }
    dragSlot = -1; recorded = false; dragMode = 0; dragZones.clear(); editMoved = false;
    copyDrag = copyValid = false; copyX = copyY = 0;
    if (playKeyboardAt(e.position)) { keyboardHeld = true; repaint(); return; }
    if (!plot().contains(e.position)) return;
    // Repeated clicks on overlapping zones cycle through matching slots.
    for (int offset = 1; offset <= MultiSamplomaticAudioProcessor::numSlots; ++offset)
    {
        int i = (owner.selectedSlot + offset) % MultiSamplomaticAudioProcessor::numSlots;
        if (std::atomic_load(&owner.processor.getSlot(i).sample) && zone(i).contains(e.position))
        {
            const bool keepGroup = !e.mods.isCtrlDown() && !e.mods.isShiftDown()
                && owner.selectedSlots[(size_t)i]
                && std::count(owner.selectedSlots.begin(), owner.selectedSlots.end(), true) > 1;
            if (!keepGroup) owner.selectSlotWithModifiers(i, e.mods);
            owner.lastMappingFocus = owner.selectedSlot;
            owner.rowsViewport.setViewPosition(owner.rowsViewport.getViewPositionX(), juce::jmax(0, i*37 - owner.rowsViewport.getHeight()/2));
            dragSlot = i; origin = editPointer = e.position; editStart = owner.processor.mappingStart.load();
            const auto& slot = owner.processor.getSlot(i);
            low = slot.lowKey.load(); high = slot.highKey.load(); root = slot.midiNote.load();
            vlo = slot.lowVelocity.load(); vhi = slot.highVelocity.load();
            if (e.mods.isAltDown())
            {
                copyDrag = true;
                dragZones.push_back({i, low, high, root, vlo, vhi});
                repaint(); return;
            }
            auto r = zone(i);
            const float rx = plot().getX() + (root + 0.5f - owner.processor.mappingStart.load()) * plot().getWidth() / owner.processor.mappingSpan.load();
            const float ex = juce::jmin(5.0f, r.getWidth() * 0.28f);
            const float ey = juce::jmin(5.0f, r.getHeight() * 0.28f);
            if (std::abs(e.position.x - r.getX()) <= ex) dragMode |= 1;
            else if (std::abs(e.position.x - r.getRight()) <= ex) dragMode |= 2;
            if (std::abs(e.position.y - r.getY()) <= ey) dragMode |= 4;
            else if (std::abs(e.position.y - r.getBottom()) <= ey) dragMode |= 8;
            if (dragMode == 0 && high > low && std::abs(e.position.x - rx) <= 3.0f
                && std::abs(e.position.y - r.getCentreY()) <= 5.0f) dragMode = 16;
            for (int j = 0; j < MultiSamplomaticAudioProcessor::numSlots; ++j)
            {
                const auto& z = owner.processor.getSlot(j);
                if ((j == i || (dragMode != 16 && owner.selectedSlots[(size_t)j])) && std::atomic_load(&z.sample))
                    dragZones.push_back({j, z.lowKey.load(), z.highKey.load(), z.midiNote.load(), z.lowVelocity.load(), z.highVelocity.load()});
            }
            repaint(); return;
        }
    }
}

void MultiSamplomaticAudioProcessorEditor::MappingView::mouseDrag(const juce::MouseEvent& e)
{
    if (keyboardHeld)
    {
        if (!playKeyboardAt(e.position)) { owner.processor.keyboardRequest.store(0); keyboardNote = -1; }
        repaint(); return;
    }
    if (dragSlot < 0 || !e.mouseWasDraggedSinceMouseDown()) return;
    editMoved = true; editPointer = e.position;
    applyDrag(editPointer);
}
void MultiSamplomaticAudioProcessorEditor::MappingView::applyDrag(juce::Point<float> pos)
{
    auto p = plot();
    if (p.getWidth() <= 0 || p.getHeight() <= 0) return;
    const float px = juce::jlimit(p.getX(), p.getRight(), pos.x);
    const int dx = juce::roundToInt((px - origin.x) * owner.processor.mappingSpan.load() / p.getWidth() + owner.processor.mappingStart.load() - editStart);
    const int dy = juce::roundToInt((origin.y - pos.y) * 127.0f / p.getHeight());
    int xmin = -127, xmax = 127, ymin = -126, ymax = 126;
    for (const auto& z : dragZones)
    {
        if (dragMode == 0) { xmin = juce::jmax(xmin, -z.low); xmax = juce::jmin(xmax, 127-z.high); ymin = juce::jmax(ymin, 1-z.vlo); ymax = juce::jmin(ymax, 127-z.vhi); }
        else if (dragMode == 16) { xmin = z.low-z.root; xmax = z.high-z.root; }
        else {
            if (dragMode & 1) { xmin = juce::jmax(xmin, -z.low); xmax = juce::jmin(xmax, z.root-z.low); }
            if (dragMode & 2) { xmin = juce::jmax(xmin, z.root-z.high); xmax = juce::jmin(xmax, 127-z.high); }
            if (dragMode & 4) { ymin = juce::jmax(ymin, z.vlo-z.vhi); ymax = juce::jmin(ymax, 127-z.vhi); }
            if (dragMode & 8) { ymin = juce::jmax(ymin, 1-z.vlo); ymax = juce::jmin(ymax, z.vhi-z.vlo); }
        }
    }
    const int x = juce::jlimit(xmin, xmax, dx), y = juce::jlimit(ymin, ymax, dy);
    if (copyDrag)
    {
        copyX = x; copyY = y;
        // Match normal zone movement: clamp offsets at MIDI boundaries.
        // Full velocity zones cannot move vertically, but remain valid copies.
        copyValid = p.contains(pos);
        bool free = false;
        for (int i = 0; i < MultiSamplomaticAudioProcessor::numSlots; ++i)
            if (!std::atomic_load(&owner.processor.getSlot(i).sample)) { free = true; break; }
        copyValid = copyValid && free;
        repaint(); return;
    }
    bool changed = false;
    for (const auto& z : dragZones)
    {
        int l=z.low, h=z.high, r=z.root, vl=z.vlo, vh=z.vhi;
        if (dragMode == 0) { l+=x; h+=x; r+=x; vl+=y; vh+=y; }
        else if (dragMode == 16) r+=x;
        else { if (dragMode & 1) l+=x; if (dragMode & 2) h+=x; if (dragMode & 4) vh+=y; if (dragMode & 8) vl+=y; }
        auto& slot = owner.processor.getSlot(z.slot);
        if (l == slot.lowKey.load() && h == slot.highKey.load() && r == slot.midiNote.load() && vl == slot.lowVelocity.load() && vh == slot.highVelocity.load()) continue;
        if (!recorded) { owner.processor.recordUndoState(); owner.refreshUndoButtons(); recorded = true; }
        slot.lowKey.store(l); slot.highKey.store(h); slot.midiNote.store(r); slot.lowVelocity.store(vl); slot.highVelocity.store(vh);
        owner.rows[(size_t)z.slot].note.setValue(r, juce::dontSendNotification);
        changed = true;
    }
    if (changed) { owner.syncSelectedRowControls(); owner.processor.notifyStateChanged(); repaint(); }
}
void MultiSamplomaticAudioProcessorEditor::MappingView::scrollEdit()
{
    if (!dragging() || !editMoved || !isShowing() || !juce::ModifierKeys::getCurrentModifiersRealtime().isAnyMouseButtonDown()) return;
    if (dragMode != 0 && dragMode != 16 && !(dragMode & 3)) return;
    const auto p = plot();
    const float span = owner.processor.mappingSpan.load();
    if (span >= 128.0f || p.getWidth() <= 0) return;
    const float edge = juce::jmin(24.0f, p.getWidth() * 0.2f);
    const float left = juce::jlimit(0.0f, 1.0f, (p.getX()+edge-editPointer.x)/edge);
    const float right = juce::jlimit(0.0f, 1.0f, (editPointer.x-p.getRight()+edge)/edge);
    const float old = owner.processor.mappingStart.load();
    const float next = juce::jlimit(0.0f, 128.0f-span, old + (right-left)*0.65f);
    if (next == old) return;
    owner.processor.mappingStart.store(next);
    applyDrag(editPointer);
    syncNavigation(); repaint(); owner.processor.notifyStateChanged();
}
bool MultiSamplomaticAudioProcessorEditor::MappingView::cancelCopy()
{
    if (!copyDrag) return false;
    copyDrag = copyValid = editMoved = false;
    dragSlot = -1; dragZones.clear(); repaint();
    return true;
}
bool MultiSamplomaticAudioProcessorEditor::MappingView::keyPressed(const juce::KeyPress& key)
{
    if (key.getKeyCode() == juce::KeyPress::escapeKey && cancelCopy()) return true;
    return false;
}
void MultiSamplomaticAudioProcessorEditor::MappingView::mouseUp(const juce::MouseEvent& e)
{
    releaseKeyboard();
    int dest = -1;
    if (copyDrag && editMoved && dragSlot >= 0)
    {
        applyDrag(e.position);
        if (copyValid)
            dest = owner.processor.duplicateZone(dragSlot, low + copyX, root + copyX, high + copyX, vlo + copyY, vhi + copyY);
    }
    copyDrag = copyValid = false;
    dragSlot = -1; recorded = false; editMoved = false; dragZones.clear();
    if (dest >= 0)
    {
        owner.selectedSlot = dest;
        owner.refreshControlsFromProcessor(); owner.updateVisibleLaneCount();
        owner.rowsViewport.setViewPosition(owner.rowsViewport.getViewPositionX(), juce::jmax(0, dest*37 - owner.rowsViewport.getHeight()/2));
    }
    repaint();
}

void MultiSamplomaticAudioProcessorEditor::MappingView::setView(float start, float span)
{
    if (dragging()) return;
    span = juce::jlimit(4.0f, 128.0f, span);
    start = juce::jlimit(0.0f, 128.0f - span, start);
    if (start == owner.processor.mappingStart.load() && span == owner.processor.mappingSpan.load()) return;
    owner.processor.mappingSpan.store(span); owner.processor.mappingStart.store(start);
    syncNavigation(); repaint(); owner.processor.notifyStateChanged();
}
void MultiSamplomaticAudioProcessorEditor::MappingView::zoom(float factor, float anchor)
{
    const float old = owner.processor.mappingSpan.load();
    const float span = juce::jlimit(4.0f, 128.0f, old * factor);
    setView(owner.processor.mappingStart.load() + anchor * (old - span), span);
}
void MultiSamplomaticAudioProcessorEditor::MappingView::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (dragging() || plot().getWidth() <= 0) return;
    if (e.mods.isShiftDown() || std::abs(w.deltaX) > std::abs(w.deltaY))
        setView(owner.processor.mappingStart.load() - (w.deltaX != 0 ? w.deltaX : w.deltaY) * owner.processor.mappingSpan.load() * 0.5f, owner.processor.mappingSpan.load());
    else if (w.deltaY != 0)
        zoom(std::pow(2.0f, -w.deltaY), juce::jlimit(0.0f, 1.0f, (e.position.x - plot().getX()) / plot().getWidth()));
}
void MultiSamplomaticAudioProcessorEditor::MappingView::fit()
{
    int lo = 128, hi = -1;
    for (int i = 0; i < MultiSamplomaticAudioProcessor::numSlots; ++i) {
        const auto& s = owner.processor.getSlot(i);
        if (std::atomic_load(&s.sample)) { lo = juce::jmin(lo, s.lowKey.load()); hi = juce::jmax(hi, s.highKey.load()); }
    }
    if (hi < lo) { setView(0, 128); return; }
    const float span = juce::jlimit(4.0f, 128.0f, (float)(hi - lo + 3));
    setView((lo + hi + 1 - span) * 0.5f, span);
}
void MultiSamplomaticAudioProcessorEditor::MappingView::follow()
{
    const auto& s = owner.processor.getSlot(owner.selectedSlot);
    if (!std::atomic_load(&s.sample)) return;
    const float lo = (float)s.lowKey.load(), hi = (float)s.highKey.load() + 1;
    const float start = owner.processor.mappingStart.load(), span = owner.processor.mappingSpan.load();
    if (lo >= start && hi <= start + span) return;
    const float nextSpan = juce::jmax(span, hi - lo);
    setView((lo + hi - nextSpan) * 0.5f, nextSpan);
}
void MultiSamplomaticAudioProcessorEditor::MappingView::syncNavigation()
{
    const float span = owner.processor.mappingSpan.load();
    owner.mappingScroll.setEnabled(span < 128.0f && !dragging());
    owner.mappingScroll.setValue(span < 128.0f ? owner.processor.mappingStart.load() / (128.0f - span) : 0.0f, juce::dontSendNotification);
    owner.mappingAutoFollow.setToggleState(owner.processor.mappingFollow.load(), juce::dontSendNotification);
}

int MultiSamplomaticAudioProcessorEditor::MappingView::dropNote(juce::Point<float> pos) const
{
    auto p = plot();
    if (p.getWidth() <= 0 || pos.x < p.getX() || pos.x >= p.getRight() || pos.y < p.getY() || pos.y >= p.getBottom()+31) return -1;
    return juce::jlimit(0,127,(int)std::floor(owner.processor.mappingStart.load()+(pos.x-p.getX())*owner.processor.mappingSpan.load()/p.getWidth()));
}
int MultiSamplomaticAudioProcessorEditor::MappingView::dropSpan(juce::Point<float> pos) const
{
    const auto p = plot();
    if (p.getHeight() <= 0 || pos.y >= p.getBottom()) return 1;
    const float height = juce::jlimit(0.0f,1.0f,(p.getBottom()-pos.y)/p.getHeight());
    if (height >= 0.95f) return 128;
    return 1+2*juce::jlimit(0,18,juce::roundToInt(height/0.95f*18.0f));
}
void MultiSamplomaticAudioProcessorEditor::MappingView::scrollDrop(juce::Point<float> pos)
{
    auto p = plot(); if (dropNote(pos)<0) return;
    float delta = pos.x < p.getX()+24 ? -0.25f : (pos.x > p.getRight()-24 ? 0.25f : 0.0f);
    if (delta != 0) setView(owner.processor.mappingStart.load()+delta,owner.processor.mappingSpan.load());
}
void MultiSamplomaticAudioProcessorEditor::clearMappingDrop()
{
    mappingDropNote=-1; mappingDropCount=0; mappingDropSpan=1; mappingDropFull=false; mappingDropInvalid=false; mapping.repaint();
}
void MultiSamplomaticAudioProcessorEditor::updateMappingDrop(int x,int y)
{
    clearMappingDrop();
    if (!mapping.isVisible()) return;
    int note=mapping.dropNote(mapping.getLocalPoint(&layoutContent,juce::Point<int>(x,y)).toFloat());
    if (note<0) return;
    mappingDropNote=note;
    if (laneDragActive && laneDragSlot>=0) {
        auto& s=processor.getSlot(laneDragSlot);
        mappingDropNote=note+s.lowKey.load()-s.midiNote.load();
        mappingDropCount=s.highKey.load()-s.lowKey.load()+1;
        mappingDropInvalid=mappingDropNote<0 || mappingDropNote+mappingDropCount>128;
        if (mappingDropNote<0) mappingDropNote=0;
    } else {
        mappingDropRoot=note;
        mappingDropSpan=mapping.dropSpan(mapping.getLocalPoint(&layoutContent,juce::Point<int>(x,y)).toFloat());
        mappingDropFull=mappingDropSpan==128;
        mappingDropNote=mappingDropFull?0:note;
        mappingDropCount=mappingDropFull?128:(velocityLayers.getToggleState()?1:dragFileCount)*mappingDropSpan;
        int free=0; for(int i=0;i<MultiSamplomaticAudioProcessor::numSlots;++i) if(!std::atomic_load(&processor.getSlot(i).sample)) ++free;
        mappingDropInvalid=(!mappingDropFull && note+mappingDropCount>128) || dragFileCount>free || (velocityLayers.getToggleState() && dragFileCount>127);
    }
    mapping.repaint();
}
static void assignVelocityRanges(MultiSamplomaticAudioProcessor& processor, std::vector<int> ids, int order)
{
    struct Entry { int slot; juce::String name; double level; };
    std::vector<Entry> entries;
    for (int i : ids) {
        auto sample=std::atomic_load(&processor.getSlot(i).sample);
        if (!sample) continue;
        double sum=0, peak=0; std::int64_t n=0;
        if (order!=1) for(int c=0;c<sample->audio.getNumChannels();++c) {
            auto* data=sample->audio.getReadPointer(c);
            for(int j=0;j<sample->audio.getNumSamples();++j) { double v=data[j]; sum+=v*v; peak=juce::jmax(peak,std::abs(v)); ++n; }
        }
        entries.push_back({i,juce::File(sample->path).getFileName(),order==3?peak:(n>0?sum/n:0)});
    }
    std::stable_sort(entries.begin(),entries.end(),[order](const Entry& a,const Entry& b){
        if(order!=1 && a.level!=b.level) return a.level<b.level;
        return a.name.compareNatural(b.name)<0;
    });
    const int count=(int)entries.size();
    for(int i=0;i<count;++i) { auto& slot=processor.getSlot(entries[(size_t)i].slot); slot.lowVelocity.store(1+i*127/count); slot.highVelocity.store((i+1)*127/count); }
}

void MultiSamplomaticAudioProcessorEditor::importMappingFiles(const juce::StringArray& paths,int note,int span,bool full)
{
    std::vector<int> free;
    for(int i=0;i<MultiSamplomaticAudioProcessor::numSlots;++i) if(!std::atomic_load(&processor.getSlot(i).sample)) free.push_back(i);
    if(paths.isEmpty()) return;
    const bool layers=velocityLayers.getToggleState();
    if((!full && note+(layers?1:paths.size())*span>128) || paths.size()>(int)free.size() || (layers && paths.size()>127)) {
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,"Mapping drop exceeds limits","Not enough MIDI notes or empty slots. Nothing imported."); return;
    }
    juce::AudioFormatManager formats; formats.registerBasicFormats();
    for(const auto& path:paths) { std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(juce::File(path))); if(!reader || reader->lengthInSamples<=0) { juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,"Unsupported audio","Nothing imported."); return; } }
    processor.recordUndoState(); refreshUndoButtons();
    for(int i=0;i<paths.size();++i) {
        if(!loadUserSampleAtSlot(free[(size_t)i],juce::File(paths[i]))) { processor.undo(); refreshControlsFromProcessor(); refreshUndoButtons(); return; }
        auto& s=processor.getSlot(free[(size_t)i]); s.lowKey.store(full?0:note+(layers?0:i)*span); s.highKey.store(full?127:note+((layers?0:i)+1)*span-1); s.midiNote.store(full?note:note+(layers?0:i)*span+span/2); s.lowVelocity.store(1); s.highVelocity.store(127); s.output.store(0);
    }
    if (layers) {
        std::vector<int> ids(free.begin(), free.begin()+paths.size());
        assignVelocityRanges(processor, ids, velocityOrder.getSelectedId());
    }
    selectedSlot=free.front(); refreshControlsFromProcessor(); updateVisibleLaneCount();
    if (layers) { selectedSlots.fill(false); for(int i=0;i<paths.size();++i) selectedSlots[(size_t)free[(size_t)i]]=true; for(int i=0;i<(int)rows.size();++i) rows[(size_t)i].select.setButtonText(selectedSlots[(size_t)i]?"ON":"SEL"); }
    processor.notifyStateChanged(); mapping.repaint();
}
void MultiSamplomaticAudioProcessorEditor::locateAllMissingSamples()
{
    chooser = std::make_unique<juce::FileChooser>("Search folder for missing samples");
    auto safe = juce::Component::SafePointer<MultiSamplomaticAudioProcessorEditor>(this);
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
        [safe](const juce::FileChooser& fc)
        {
            if (safe == nullptr) return;
            const auto folder = fc.getResult();
            if (!folder.isDirectory()) return;
            auto& p = safe->processor;
            juce::StringArray originals;
            for (int i = 0; i < MultiSamplomaticAudioProcessor::numSlots; ++i)
                if (p.isSampleMissing(i)) originals.addIfNotAlreadyThere(p.getSamplePath(i));
            if (originals.isEmpty()) return;
            std::map<juce::String, juce::Array<juce::File>> matches;
            std::map<juce::String, int> originalCounts;
            for (const auto& path : originals)
            {
                const auto name = juce::File(path).getFileName().toLowerCase();
                ++originalCounts[name];
                matches[name];
            }
            for (const auto& entry : juce::RangedDirectoryIterator(folder, true, "*", juce::File::findFiles, juce::File::FollowSymlinks::no))
            {
                const auto file = entry.getFile();
                auto it = matches.find(file.getFileName().toLowerCase());
                if (it != matches.end()) it->second.add(file);
            }
            std::vector<std::pair<juce::String, juce::File>> candidates;
            juce::StringArray unresolved;
            std::vector<std::pair<juce::String, juce::Array<juce::File>>> ambiguous;
            for (const auto& path : originals)
            {
                const auto name = juce::File(path).getFileName().toLowerCase();
                const auto& files = matches.at(name);
                if (files.isEmpty()) unresolved.add("Not found: " + path);
                else if (originalCounts.at(name) > 1 || files.size() > 1)
                    ambiguous.emplace_back(path, files);
                else candidates.emplace_back(path, files[0]);
            }
            auto apply = [safe, total = originals.size()](int result, const auto& candidates, juce::StringArray unresolved)
            {
                if (!result || safe == nullptr) return;
                int recovered = 0, slotsRecovered = 0;
                for (const auto& candidate : candidates)
                {
                    int count = 0;
                    for (int i = 0; i < MultiSamplomaticAudioProcessor::numSlots; ++i)
                        if (safe->processor.isSampleMissing(i) && safe->processor.getSamplePath(i) == candidate.first) ++count;
                    if (count > 0 && safe->processor.locateMissingSamples(candidate.first, candidate.second, recovered == 0))
                    { ++recovered; slotsRecovered += count; }
                    else unresolved.add("Could not recover: " + candidate.first);
                }
                safe->refreshControlsFromProcessor();
                safe->refreshUndoButtons();
                safe->mapping.repaint();
                auto message = juce::String(recovered) + " of " + juce::String(total) + " original files recovered (" + juce::String(slotsRecovered) + " slots).";
                if (!unresolved.isEmpty()) message += "\n\nUnresolved: " + juce::String(unresolved.size()) + "\n" + unresolved.joinIntoString("\n").substring(0, 1800);
                juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon, "Sample recovery summary", message);
            };
            // Resolve ambiguous originals one at a time, then commit as one undo step.
            struct RecoveryChoices
            {
                std::vector<std::pair<juce::String, juce::File>> candidates;
                std::vector<std::pair<juce::String, juce::Array<juce::File>>> ambiguous;
                juce::StringArray unresolved;
                size_t next = 0;
            };
            auto state = std::make_shared<RecoveryChoices>();
            state->candidates = std::move(candidates);
            state->ambiguous = std::move(ambiguous);
            state->unresolved = unresolved;
            auto advance = std::make_shared<std::function<void()>>();
            std::weak_ptr<std::function<void()>> weakAdvance = advance;
            *advance = [safe, state, weakAdvance, apply]()
            {
                if (safe == nullptr) return;
                if (state->next >= state->ambiguous.size())
                {
                    if (state->candidates.empty()) { apply(1, state->candidates, state->unresolved); return; }
                    juce::AlertWindow::showOkCancelBox(juce::MessageBoxIconType::QuestionIcon, "Recover missing samples?",
                        juce::String((int)state->candidates.size()) + " selected matches. " + juce::String(state->unresolved.size()) + " unresolved.\nExisting settings will be retained. Matches are not verified by audio content.",
                        "Recover", "Cancel", safe.getComponent(), juce::ModalCallbackFunction::create([state, apply](int result) { apply(result, state->candidates, state->unresolved); }));
                    return;
                }
                const auto& item = state->ambiguous[state->next];
                juce::PopupMenu menu;
                menu.addSectionHeader("Multiple matches found / choose explicitly");
                menu.addSectionHeader(item.first);
                menu.addItem(1, "Skip - leave sample missing");
                menu.addSeparator();
                juce::AudioFormatManager formats; formats.registerBasicFormats();
                for (int i = 0; i < item.second.size(); ++i)
                {
                    const auto file = item.second[i];
                    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
                    auto details = juce::File::descriptionOfSizeInBytes(file.getSize());
                    const bool valid = reader && reader->sampleRate > 0 && reader->lengthInSamples > 0 && reader->numChannels > 0;
                    if (valid) details += " | " + juce::String(reader->lengthInSamples / reader->sampleRate, 2) + " s | " + juce::String(reader->sampleRate, 0) + " Hz | " + juce::String((int)reader->numChannels) + " ch";
                    else details += " | unreadable audio";
                    menu.addItem(i + 2, file.getFullPathName() + "  [" + details + "]", valid);
                }
                if (auto keep = weakAdvance.lock())
                    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(safe.getComponent()), [safe, state, keep](int result)
                    {
                        if (safe == nullptr || result == 0) return; // dismiss cancels the whole search
                        const auto& current = state->ambiguous[state->next++];
                        if (result >= 2 && result - 2 < current.second.size()) state->candidates.emplace_back(current.first, current.second[result - 2]);
                        else state->unresolved.add("Skipped: " + current.first);
                        (*keep)();
                    });
            };
            (*advance)();
        });
}

void MultiSamplomaticAudioProcessorEditor::locateSampleFile(int slot, const juce::String& originalPath, const juce::File& file)
{
    auto safe = juce::Component::SafePointer<MultiSamplomaticAudioProcessorEditor>(this);
    auto perform = [safe, slot, originalPath, file](int result)
    {
        if (!result || safe == nullptr) return;
        if (safe->processor.locateMissingSamples(originalPath, file, true, result == 1 ? slot : -1))
        {
            safe->refreshControlsFromProcessor();
            safe->refreshUndoButtons();
            safe->selectSlot(slot);
        }
        else juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
            "Sample not located", "The file could not be decoded or the missing reference has changed. No samples were replaced.");
    };
    if (file.getFileName() != juce::File(originalPath).getFileName())
        juce::AlertWindow::showYesNoCancelBox(juce::MessageBoxIconType::WarningIcon, "Sample mismatch",
            "Original: " + originalPath + "\nSelected: " + file.getFullPathName() + "\n\nExisting settings will be retained. Playback may differ. Choose which slots to replace.",
            "This Slot Only", "Replace All", "Cancel", this, juce::ModalCallbackFunction::create(perform));
    else perform(2);
}

void MultiSamplomaticAudioProcessorEditor::mouseEnter(const juce::MouseEvent& e)
{
    for (int i = 0; i < (int)rows.size(); ++i)
        if (e.eventComponent == &rows[(size_t)i].name && processor.isSampleMissing(i))
        {
            hoverPreviousSubtitle = subtitle.getText();
            hoverPath = processor.getSamplePath(i);
            subtitle.setText(hoverPath, juce::dontSendNotification);
            sampleTooltips.displayTip(e.getScreenPosition() + juce::Point<int>(12, 18), hoverPath);
            break;
        }
}
void MultiSamplomaticAudioProcessorEditor::mouseExit(const juce::MouseEvent&)
{
    if (hoverPath.isEmpty()) return;
    sampleTooltips.hideTip();
    if (subtitle.getText() == hoverPath) subtitle.setText(hoverPreviousSubtitle, juce::dontSendNotification);
    hoverPath.clear();
}

void MultiSamplomaticAudioProcessorEditor::mouseDown(const juce::MouseEvent& e)
{
    laneDragSlot=-1; laneDragActive=false;
    if (e.mods.isPopupMenu() && (e.eventComponent == this || e.eventComponent == &title)) { showLayoutMenu(); return; }
    if (e.mods.isPopupMenu())
        for (int i = 0; i < (int)rows.size(); ++i)
            if ((e.eventComponent == &rows[(size_t)i].number || e.eventComponent == &rows[(size_t)i].name) && !processor.isSampleMissing(i))
            {
                showSlotSettingsMenu(i);
                return;
            }
    if (e.mods.isPopupMenu())
        for (int i = 0; i < (int)rows.size(); ++i)
            if (e.eventComponent == &rows[(size_t)i].name && processor.isSampleMissing(i))
            {
                auto path = processor.getSamplePath(i);
                juce::PopupMenu menu;
                menu.addItem(1, "Show Original File Path");
                menu.addItem(2, "Copy Original File Path");
                menu.addSeparator();
                menu.addItem(3, "Locate All Missing Samples...");
                auto safe = juce::Component::SafePointer<MultiSamplomaticAudioProcessorEditor>(this);
                menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&rows[(size_t)i].name), [path, safe](int result)
                {
                    if (result == 3 && safe != nullptr) safe->locateAllMissingSamples();
                    if (result == 1) juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon, "Original File Path", path);
                    if (result == 2) juce::SystemClipboard::copyTextToClipboard(path);
                });
                return;
            }
    if(!e.mods.isLeftButtonDown() || e.mods.isPopupMenu()) return;
    for(int i=0;i<(int)rows.size();++i) if(e.eventComponent==&rows[(size_t)i].name)
    { grabKeyboardFocus(); laneDragSlot=i; break; }
    else if(studioLayout && e.eventComponent==&rows[(size_t)i].number)
    { grabKeyboardFocus(); laneDragSlot=i; break; }
}
void MultiSamplomaticAudioProcessorEditor::mouseDrag(const juce::MouseEvent& e)
{
    if(laneDragSlot<0 || !e.mouseWasDraggedSinceMouseDown() || !std::atomic_load(&processor.getSlot(laneDragSlot).sample)) return;
    laneDragActive=true; auto pos=e.getEventRelativeTo(&layoutContent).getPosition(); dragMouseX=pos.x; dragMouseY=pos.y; updateMappingDrop(pos.x,pos.y);
}
void MultiSamplomaticAudioProcessorEditor::mouseUp(const juce::MouseEvent& e)
{
    auto pos=e.getEventRelativeTo(&layoutContent).getPosition();
    int note=laneDragActive && mapping.isVisible()?mapping.dropNote(mapping.getLocalPoint(&layoutContent,pos).toFloat()):-1;
    int slot=laneDragSlot; const bool wasDrag=laneDragActive || e.mouseWasDraggedSinceMouseDown(); laneDragSlot=-1; laneDragActive=false; clearMappingDrop();
    if (slot >= 0 && !wasDrag) { selectSlotWithModifiers(slot, e.mods); return; }
    if(note<0 || slot<0) return;
    auto& s=processor.getSlot(slot); int delta=note-s.midiNote.load();
    if(delta==0 || s.lowKey.load()+delta<0 || s.highKey.load()+delta>127) return;
    processor.recordUndoState(); s.lowKey.store(s.lowKey.load()+delta); s.highKey.store(s.highKey.load()+delta); s.midiNote.store(note);
    selectedSlot=slot; refreshControlsFromProcessor(); refreshUndoButtons(); processor.notifyStateChanged(); mapping.repaint();
}

void MultiSamplomaticAudioProcessorEditor::assignFilterCC(int cc)
{
    processor.recordUndoState();
    if (ccGlobal) (ccResonance ? processor.globalResonanceCC : processor.globalCutoffCC).store(cc);
    else for (int i=0; i<MultiSamplomaticAudioProcessor::numSlots; ++i)
        if (ccTargets[(size_t)i]) {
            auto& slot = processor.getSlot(i);
            (ccResonance ? slot.resonanceCC : slot.cutoffCC).store(cc);
        }
    refreshFilterControls(); refreshUndoButtons(); processor.notifyStateChanged();
}
void MultiSamplomaticAudioProcessorEditor::filterCCMenu(bool resonance)
{
    ccLearning = false;
    ccGlobal = processor.globalFilterMode.load(); ccResonance = resonance;
    ccTargets = selectedSlots;
    if (std::none_of(ccTargets.begin(), ccTargets.end(), [](bool b){return b;})) ccTargets[(size_t)selectedSlot] = true;
    auto& slot = processor.getSlot(selectedSlot);
    const int current = ccGlobal ? (resonance ? processor.globalResonanceCC.load() : processor.globalCutoffCC.load()) : (resonance ? slot.resonanceCC.load() : slot.cutoffCC.load());
    juce::PopupMenu menu, numbers;
    menu.addSectionHeader(current < 0 ? juce::String("CC: unassigned") : juce::String("CC: ") + juce::String(current));
    menu.addItem(1, "MIDI Learn (move controller)");
    menu.addItem(2, "Remove assignment");
    menu.addItem(3, "Cancel learning");
    menu.addItem(4, "Edit MIDI CC Mapping...");
    for (int base=0; base<120; base+=20) {
        juce::PopupMenu group;
        for (int cc=base; cc<base+20; ++cc) group.addItem(100+cc, "CC " + juce::String(cc), cc != 7 && cc != 10, cc==current);
        numbers.addSubMenu(juce::String(base)+" - "+juce::String(base+19), group);
    }
    menu.addSubMenu("Assign MIDI CC", numbers);
    auto safe = juce::Component::SafePointer<MultiSamplomaticAudioProcessorEditor>(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(resonance ? &filterResonanceSlider : &filterCutoffSlider), [safe](int result) {
        if (safe == nullptr) return;
        if (result == 1) { safe->ccLearnSerial = safe->processor.filterCCSerial.load(); safe->ccLearning = true; safe->filterLabel.setText("MOVE MIDI CONTROLLER...", juce::dontSendNotification); }
        else if (result == 2) safe->assignFilterCC(-1);
        else if (result == 4) safe->editFilterCC();
        else if (result >= 100 && result < 220) safe->assignFilterCC(result-100);
        else safe->refreshFilterControls();
    });
}

namespace {
class CCMappingPanel : public juce::Component, private juce::Timer
{
public:
    CCMappingPanel(int cc, int packed, bool res, std::function<int(int)> read, std::function<void(int,int)> apply)
        : resonance(res), readCC(std::move(read)), commit(std::move(apply))
    {
        for (int i=0;i<120;++i) if ((i!=7 && i!=10) || i==cc) selector.addItem("CC " + juce::String(i), i+1);
        selector.setSelectedId(juce::jmax(0,cc)+1);
        addAndMakeVisible(selector);
        for (auto* slider : {&low,&high}) {
            slider->setRange(0,100,1); slider->setSliderStyle(juce::Slider::LinearHorizontal);
            slider->setTextBoxStyle(juce::Slider::TextBoxRight,false,65,24); slider->setTextValueSuffix("%");
            slider->onValueChange=[this]{ repaint(); }; addAndMakeVisible(*slider);
        }
        low.setValue(packed%101); high.setValue(packed/101);
        for (auto* button : {&invert,&full,&ok,&cancel}) addAndMakeVisible(*button);
        invert.onClick=[this]{ auto a=low.getValue(); low.setValue(high.getValue()); high.setValue(a); };
        full.onClick=[this]{ low.setValue(0); high.setValue(100); };
        ok.onClick=[this]{ commit(selector.getSelectedId()-1, (int)low.getValue()+101*(int)high.getValue()); close(); };
        cancel.onClick=[this]{ close(); };
        setSize(420,360); startTimerHz(25);
    }
    void resized() override {
        selector.setBounds(130,10,270,26); low.setBounds(130,45,270,28); high.setBounds(130,80,270,28);
        invert.setBounds(20,115,110,25); full.setBounds(140,115,110,25);
        ok.setBounds(220,320,85,28); cancel.setBounds(315,320,85,28);
    }
    void paint(juce::Graphics& g) override {
        g.fillAll(juce::Colour(0xff151a22)); g.setColour(juce::Colours::white);
        g.drawText("Controller",20,10,105,26,juce::Justification::centredLeft);
        g.drawText("CC value 0",20,45,105,28,juce::Justification::centredLeft);
        g.drawText("CC value 127",20,80,105,28,juce::Justification::centredLeft);
        juce::Rectangle<float> r(45,155,350,115); g.setColour(juce::Colour(0xff252e3b)); g.fillRect(r);
        for(int i=0;i<=4;++i) { float y=r.getBottom()-r.getHeight()*i/4; g.setColour(juce::Colours::grey.withAlpha(0.4f)); g.drawHorizontalLine((int)y,r.getX(),r.getRight()); g.setColour(juce::Colours::white); g.drawText(juce::String(i*25)+"%",0,(int)y-8,40,16,juce::Justification::centredRight); }
        float a=(float)low.getValue(), b=(float)high.getValue(); int cc=selector.getSelectedId()-1;
        int v=cc>=0?readCC(cc):0; float t=v/127.0f, x=a+(b-a)*t;
        auto y=[&](float n){return r.getBottom()-r.getHeight()*n/100;};
        g.setColour(juce::Colour(0xff49b6a6)); g.drawLine(r.getX(),y(a),r.getRight(),y(b),2.0f);
        g.setColour(juce::Colours::white); g.fillEllipse(r.getX()+r.getWidth()*t-4,y(x)-4,8,8);
        g.drawText("0",45,272,40,18,juce::Justification::centredLeft); g.drawText("127",355,272,40,18,juce::Justification::centredRight);
        juce::String value=resonance?juce::String(0.1f+9.9f*x/100,2)+" Q":juce::String(20.0f*std::pow(1000.0f,x/100),1)+" Hz";
        g.drawText("CC " + juce::String(v)+"  ->  "+juce::String(x,1)+"%  /  "+value,20,294,380,22,juce::Justification::centred);
    }
private:
    void timerCallback() override { repaint(); }
    void close() { if(auto* w=findParentComponentOfClass<juce::DialogWindow>()) w->exitModalState(0); }
    bool resonance; std::function<int(int)> readCC; std::function<void(int,int)> commit;
    juce::ComboBox selector; juce::Slider low,high;
    juce::TextButton invert{"Invert"},full{"Full range"},ok{"Apply"},cancel{"Cancel"};
};
}
void MultiSamplomaticAudioProcessorEditor::editFilterCC()
{
    auto& slot=processor.getSlot(selectedSlot);
    bool global=ccGlobal, res=ccResonance; auto targets=ccTargets;
    int cc=global?(res?processor.globalResonanceCC:processor.globalCutoffCC).load():(res?slot.resonanceCC:slot.cutoffCC).load();
    int range=global?(res?processor.globalResonanceRange:processor.globalCutoffRange).load():(res?slot.resonanceRange:slot.cutoffRange).load();
    auto safe=juce::Component::SafePointer<MultiSamplomaticAudioProcessorEditor>(this);
    auto* panel=new CCMappingPanel(cc,range,res,[safe](int n){return safe!=nullptr?safe->processor.ccValues[(size_t)n].load():0;},[safe,global,res,targets](int n,int packed){
        if(safe==nullptr) return;
        auto& p=safe->processor; p.recordUndoState();
        if(global) { (res?p.globalResonanceRange:p.globalCutoffRange).store(packed); (res?p.globalResonanceCC:p.globalCutoffCC).store(n); }
        else for(int i=0;i<MultiSamplomaticAudioProcessor::numSlots;++i) if(targets[(size_t)i]) { auto& s=p.getSlot(i); (res?s.resonanceRange:s.cutoffRange).store(packed); (res?s.resonanceCC:s.cutoffCC).store(n); }
        safe->refreshFilterControls(); safe->refreshUndoButtons(); p.notifyStateChanged();
    });
    juce::DialogWindow::LaunchOptions options; options.content.setOwned(panel); options.dialogTitle="Edit MIDI CC Mapping";
    options.dialogBackgroundColour=juce::Colour(0xff151a22); options.componentToCentreAround=this; options.escapeKeyTriggersCloseButton=true; options.resizable=false; options.launchAsync();
}

void MultiSamplomaticAudioProcessorEditor::velocityAction(int action)
{
    std::vector<int> ids;
    for(int i=0;i<(int)selectedSlots.size();++i) if(selectedSlots[(size_t)i] && std::atomic_load(&processor.getSlot(i).sample)) ids.push_back(i);
    if(ids.empty() || (action<=3 && ids.size()>127)) return;
    processor.recordUndoState();
    if(action<=3) assignVelocityRanges(processor,ids,action);
    else if(action==4) {
        std::stable_sort(ids.begin(),ids.end(),[this](int a,int b){return processor.getSlot(a).lowVelocity.load()<processor.getSlot(b).lowVelocity.load();});
        std::vector<std::pair<int,int>> ranges;
        for(int i:ids) ranges.emplace_back(processor.getSlot(i).lowVelocity.load(),processor.getSlot(i).highVelocity.load());
        for(size_t i=0;i<ids.size();++i) { auto& slot=processor.getSlot(ids[i]); auto r=ranges[ids.size()-1-i]; slot.lowVelocity.store(r.first); slot.highVelocity.store(r.second); }
    } else for(int i:ids) { processor.getSlot(i).lowVelocity.store(1); processor.getSlot(i).highVelocity.store(127); }
    auto selection=selectedSlots; refreshControlsFromProcessor(); selectedSlots=selection;
    for(int i=0;i<(int)rows.size();++i) rows[(size_t)i].select.setButtonText(selectedSlots[(size_t)i]?"ON":"SEL");
    refreshUndoButtons(); processor.notifyStateChanged(); mapping.repaint();
}
bool MultiSamplomaticAudioProcessorEditor::keyPressed(const juce::KeyPress& key)
{
    if (key.getKeyCode() == juce::KeyPress::escapeKey && mapping.cancelCopy()) return true;
    auto* focused=juce::Component::getCurrentlyFocusedComponent();
    if(dynamic_cast<juce::TextEditor*>(focused)!=nullptr || fileDragActive || laneDragActive || mapping.dragging()) return false;
    const auto mods = key.getModifiers();
    if (mods.isCtrlDown() && !mods.isAltDown()
        && (key.getKeyCode() == 'Z' || key.getKeyCode() == 'z'))
    {
        // Use the same synchronous action as the toolbar, including gesture reset.
        // Consume the shortcut even when history is empty.
        auto& button = mods.isShiftDown() ? redoButton : undoButton;
        if (button.onClick) button.onClick();
        return true;
    }
    const bool up = key.getKeyCode() == juce::KeyPress::upKey, down = key.getKeyCode() == juce::KeyPress::downKey;
    if ((up || down) && !mods.isCtrlDown() && !mods.isAltDown())
    {
        const int lastSlot = juce::jlimit(1, MultiSamplomaticAudioProcessor::numSlots, processor.laneCount.load()) - 1;
        const int next = juce::jlimit(0, lastSlot, selectedSlot + (down ? 1 : -1));
        if (next != selectedSlot)
        {
            selectSlotWithModifiers(next, mods); // Shift extends the selection
            const int top = next * rowHeight(), viewY = rowsViewport.getViewPositionY();
            const int height = rowsViewport.getViewArea().getHeight();
            if (top < viewY) rowsViewport.setViewPosition(rowsViewport.getViewPositionX(), top);
            else if (top + rowHeight() > viewY + height) rowsViewport.setViewPosition(rowsViewport.getViewPositionX(), top + rowHeight() - height);
            mapping.repaint();
        }
        return true;
    }
    if(key.getKeyCode()==juce::KeyPress::deleteKey && !key.getModifiers().isAnyModifierKeyDown()) { deleteSelectedSlots(); return true; }
    if(key.getModifiers().isCtrlDown() && (key.getKeyCode()=='A' || key.getKeyCode()=='a')) { updateBulkSelection(0); mapping.repaint(); return true; }
    return false;
}
