#include "PluginEditor.h"
#include "ui/ReaperImport.h"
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
    if (e.eventComponent != &owner) owner.resetMasterGesture();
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
        const int columns = juce::jmax(1, (int)area.getWidth());
        const int viewFirst = juce::jlimit(0, samples - 1, (int)(viewStart * samples));
        const int viewLast = juce::jlimit(viewFirst + 1, samples, (int)(viewEnd * samples));
        const int viewSamples = viewLast - viewFirst;
        g.setColour(juce::Colour(accent));
        if ((double)viewWidth * samples <= 4.0 * columns)
        {
            // At close and intermediate zoom, min/max columns can become disconnected.
            // Draw the actual linear sample segments instead, using the same
            // frame / sample-count coordinate system as trim and snap.
            juce::Graphics::ScopedSaveState saved(g);
            g.reduceClipRegion(area.toNearestInt());
            const double firstFrame = (double)viewStart * samples;
            const double lastFrame = (double)viewEnd * samples;
            const int first = juce::jlimit(0, samples - 1, (int)std::floor(firstFrame));
            const int last = juce::jlimit(first, samples - 1, (int)std::ceil(lastFrame));
            const float mid = area.getCentreY();
            const float scale = area.getHeight() * 0.44f;
            const bool showPoints = area.getWidth() / ((double)viewWidth * samples) >= 6.0;
            auto xForFrame = [&](int frame) { return area.getX() + (float)((frame - firstFrame) / ((double)viewWidth * samples) * area.getWidth()); };
            for (int ch = 0; ch < channels; ++ch)
            {
                g.setColour(juce::Colour(accent).withAlpha(ch == 0 ? 1.0f : 0.65f));
                juce::Path path;
                for (int i = first; i <= last; ++i)
                {
                    const float x = xForFrame(i);
                    const float y = mid - audio.getSample(ch, i) * scale;
                    if (i == first) path.startNewSubPath(x, y);
                    else path.lineTo(x, y);
                }
                // Match the snap search's constant final-frame segment.
                if (last == samples - 1)
                    path.lineTo(xForFrame(samples), mid - audio.getSample(ch, last) * scale);
                g.strokePath(path, juce::PathStrokeType(1.3f));
                if (showPoints || first == last)
                    for (int i = first; i <= last; ++i)
                        g.fillEllipse(xForFrame(i) - 1.8f, mid - audio.getSample(ch, i) * scale - 1.8f, 3.6f, 3.6f);
            }
        }
        else
        {
            for (int px = 0; px < columns; ++px)
            {
                const int s0 = viewFirst + (int)((int64_t)px * viewSamples / columns);
                const int s1 = juce::jmax(s0 + 1, viewFirst + (int)((int64_t)(px + 1) * viewSamples / columns));
                float minV = 1.0f, maxV = -1.0f;
                for (int s = s0; s < juce::jmin(samples, s1); ++s)
                {
                    for (int ch = 0; ch < channels; ++ch)
                    {
                        const float v = audio.getSample(ch, s);
                        minV = juce::jmin(minV, v);
                        maxV = juce::jmax(maxV, v);
                    }
                }
                const float mid = area.getCentreY();
                const float scale = area.getHeight() * 0.44f;
                const float x = area.getX() + (float)px;
                g.drawLine(x, mid - maxV * scale, x, mid - minV * scale, 1.0f);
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
    if (start >= viewStart && start <= viewEnd) g.drawText("START", (int)xStart - 22, (int)area.getBottom() - 17, 44, 14, juce::Justification::centred);
    if (end >= viewStart && end <= viewEnd) g.drawText("END", (int)xEnd - 18, (int)area.getBottom() - 17, 36, 14, juce::Justification::centred);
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
    const float anchor = juce::jlimit(0.0f, 1.0f, (e.position.x - 12.0f) / juce::jmax(1.0f, (float)getWidth() - 24.0f));
    zoomAt(anchor, wheel.deltaY > 0.0f ? 0.8f : 1.25f);
}


juce::Rectangle<float> MultiSamplomaticADSRComponent::graphArea() const
{
    return getLocalBounds().toFloat().reduced(14.0f, 12.0f);
}

void MultiSamplomaticADSRComponent::paint(juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    g.setColour(juce::Colour(panel));
    g.fillRoundedRectangle(area, 8.0f);
    auto plot = graphArea();
    plot.removeFromTop(8.0f);
    g.setColour(juce::Colour(0xff1a222d));
    g.fillRoundedRectangle(plot, 5.0f);

    auto& slot = processor.getSlot(selectedSlot);
    const float attack = slot.attack.load();
    const float decay = slot.decay.load();
    const float sustain = slot.sustain.load();
    const float release = slot.release.load();
    const float baseY = plot.getBottom() - 10.0f;
    const float peakY = plot.getY() + 12.0f;
    const float height = juce::jmax(1.0f, baseY - peakY);
    const float x0 = plot.getX() + 8.0f;
    const float x4 = plot.getRight() - 8.0f;
    const float x1 = x0 + (attack / 5.0f) * plot.getWidth() * 0.25f;
    const float x2 = x1 + (decay / 5.0f) * plot.getWidth() * 0.25f;
    const float x3 = x4 - (release / 10.0f) * plot.getWidth() * 0.25f;
    const float yS = baseY - sustain * height;
    

    g.setColour(juce::Colour(0xff354456));
    for (int i = 1; i < 8; ++i)
    {
        const float x = plot.getX() + plot.getWidth() * i / 8.0f;
        g.drawVerticalLine((int)x, plot.getY(), plot.getBottom());
    }
    g.drawHorizontalLine((int)baseY, plot.getX(), plot.getRight());
    // Schematic envelope preview: the trimmed source spans the existing
    // graphical ADSR axis, not an absolute playback-time axis.
    const auto sample = std::atomic_load(&slot.sample);
    if (sample && sample->audio.getNumSamples() > 0)
    {
        const auto& audio = sample->audio;
        const int n = audio.getNumSamples();
        const int first = juce::jlimit(0, n - 1, (int)(slot.start.load() * n));
        const int last = juce::jlimit(first + 1, n, (int)std::ceil(slot.end.load() * n));
        const int length = last - first;
        const bool reverse = slot.reverse.load();
        const int columns = juce::jmax(1, (int)(x4 - x0));
        const float scale = juce::jmax(1.0f, height * 0.48f);
        const float centre = (baseY + peakY) * 0.5f;
        auto ramp = [](float x, float a, float b, float from, float to)
        {
            return from + (to - from) * juce::jlimit(0.0f, 1.0f, (x - a) / juce::jmax(0.0001f, b - a));
        };
        for (int px = 0; px < columns; ++px)
        {
            const int a = (int)((int64_t)px * length / columns);
            const int b = juce::jmin(length, juce::jmax(a + 1, (int)((int64_t)(px + 1) * length / columns)));
            // Bound preview work for long recordings; short regions use every sample.
            const int step = juce::jmax(1, (b - a) / 128);
            float lo = 0.0f, hi = 0.0f;
            for (int j = a; j < b; j += step)
                for (int ch = 0; ch < audio.getNumChannels(); ++ch)
                {
                    const float v = audio.getSample(ch, reverse ? last - 1 - j : first + j);
                    lo = juce::jmin(lo, v); hi = juce::jmax(hi, v);
                }
            lo = juce::jlimit(-1.0f, 1.0f, lo); hi = juce::jlimit(-1.0f, 1.0f, hi);
            const float x = x0 + (float)px + 0.5f;
            const float level = x < x1 ? ramp(x, x0, x1, 0.0f, 1.0f)
                : x < x2 ? ramp(x, x1, x2, 1.0f, sustain)
                : x < x3 ? sustain : ramp(x, x3, x4, sustain, 0.0f);
            g.setColour(juce::Colour(0xff52616e));
            g.drawVerticalLine((int)x, centre - hi * scale, centre - lo * scale);
            g.setColour(juce::Colour(accent).withAlpha(0.85f));
            g.drawVerticalLine((int)x, centre - hi * scale * level, centre - lo * scale * level);
        }
    }
    g.setColour(juce::Colour(textMuted));
    g.setFont(11.0f);
    g.drawText("A", (int)x1 - 8, (int)plot.getY(), 16, 12, juce::Justification::centred);
    g.drawText("D", (int)x2 - 8, (int)plot.getY(), 16, 12, juce::Justification::centred);
    g.drawText("S", (int)((x2 + x3) * 0.5f) - 8, (int)plot.getY(), 16, 12, juce::Justification::centred);
    g.drawText("R", (int)x3 - 8, (int)plot.getY(), 16, 12, juce::Justification::centred);

    juce::Path envelope;
    envelope.startNewSubPath(x0, baseY);
    envelope.lineTo(x1, peakY);
    envelope.lineTo(x2, yS);
    envelope.lineTo(x3, yS);
    envelope.lineTo(x4, baseY);
    g.setColour(juce::Colour(accent));
    g.strokePath(envelope, juce::PathStrokeType(2.5f));
    for (const auto point : { juce::Point<float>(x1, peakY), juce::Point<float>(x2, yS), juce::Point<float>(x3, yS) })
    {
        g.fillEllipse(point.x - 5.5f, point.y - 5.5f, 11.0f, 11.0f);
        g.setColour(juce::Colour(0xffe5f5f2));
        g.drawEllipse(point.x - 5.5f, point.y - 5.5f, 11.0f, 11.0f, 1.2f);
        g.setColour(juce::Colour(accent));
    }
    g.setColour(juce::Colour(textMuted));
    g.setFont(11.0f);
    g.drawText("Illustrative envelope preview - release depends on note-off", plot.toNearestInt().withTrimmedTop(plot.getHeight() - 15.0f), juce::Justification::centredRight);

}

void MultiSamplomaticADSRComponent::mouseDown(const juce::MouseEvent& e)
{
    auto plot = graphArea();
    plot.removeFromTop(8.0f);
    auto& slot = processor.getSlot(selectedSlot);
    const float x0 = plot.getX() + 8.0f;
    const float x4 = plot.getRight() - 8.0f;
    const float x1 = x0 + (slot.attack.load() / 5.0f) * plot.getWidth() * 0.25f;
    const float x2 = x1 + (slot.decay.load() / 5.0f) * plot.getWidth() * 0.25f;
    const float x3 = x4 - (slot.release.load() / 10.0f) * plot.getWidth() * 0.25f;
    const float baseY = plot.getBottom() - 10.0f;
    const float peakY = plot.getY() + 12.0f;
    const float yS = baseY - slot.sustain.load() * (baseY - peakY);
    const std::array<juce::Point<float>, 3> points { juce::Point<float>(x1, peakY), juce::Point<float>(x2, yS), juce::Point<float>(x3, yS) };
    dragPoint = 0;
    editRecorded = false;
    float best = 16.0f;
    for (int i = 0; i < 3; ++i)
    {
        const float d = points[(size_t)i].getDistanceFrom(e.position);
        if (d < best) { best = d; dragPoint = i + 1; }
    }
}

void MultiSamplomaticADSRComponent::mouseDrag(const juce::MouseEvent& e)
{
    if (dragPoint == 0 || !e.mouseWasDraggedSinceMouseDown()) return;
    auto plot = graphArea();
    plot.removeFromTop(8.0f);
    auto& slot = processor.getSlot(selectedSlot);
    const float x0 = plot.getX() + 8.0f;
    const float x4 = plot.getRight() - 8.0f;
    const float span = plot.getWidth() * 0.25f;
    const float baseY = plot.getBottom() - 10.0f;
    const float peakY = plot.getY() + 12.0f;
    float attack = slot.attack.load(), decay = slot.decay.load(), sustain = slot.sustain.load(), release = slot.release.load();
    if (dragPoint == 1)
    {
        const float maxX = x0 + span;
        attack = juce::jlimit(0.001f, 5.0f, (juce::jlimit(x0 + span * 0.001f, maxX, e.position.x) - x0) / span * 5.0f);
    }
    else if (dragPoint == 2)
    {
        const float attackX = x0 + (slot.attack.load() / 5.0f) * span;
        const float maxX = juce::jmin(attackX + span, x4 - 30.0f);
        decay = juce::jlimit(0.001f, 5.0f, (juce::jlimit(attackX + span * 0.001f, maxX, e.position.x) - attackX) / span * 5.0f);
        sustain = juce::jlimit(0.0f, 1.0f, (baseY - e.position.y) / juce::jmax(1.0f, baseY - peakY));
    }
    else if (dragPoint == 3)
    {
        const float minX = x4 - span;
        release = juce::jlimit(0.001f, 10.0f, (x4 - juce::jlimit(minX, x4 - span * 0.001f, e.position.x)) / span * 10.0f);
    }
    if (attack == slot.attack.load() && decay == slot.decay.load() && sustain == slot.sustain.load() && release == slot.release.load()) return;
    if (!editRecorded) { if (onBeginEdit) onBeginEdit(); editRecorded = true; }
    slot.attack.store(attack); slot.decay.store(decay); slot.sustain.store(sustain); slot.release.store(release);
    if (onEnvelopeChanged)
        onEnvelopeChanged(selectedSlot, slot.attack.load(), slot.decay.load(), slot.sustain.load(), slot.release.load());
    processor.notifyStateChanged();
    repaint();
}


void MultiSamplomaticADSRComponent::mouseUp(const juce::MouseEvent&)
{
    dragPoint = 0; editRecorded = false;
}

juce::PropertiesFile::Options layoutOptions()
{
    juce::PropertiesFile::Options o;
    o.applicationName = "MultiSamplomatic V5";
    o.filenameSuffix = "settings";
    o.folderName = "Open Audio Tools";
    return o;
}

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

juce::Point<int> MultiSamplomaticAudioProcessorEditor::availableEditorSize() const { return availableEditorSizeFor(*this); }

void MultiSamplomaticAudioProcessorEditor::applyLayoutSize()
{
    juce::PropertiesFile prefs(layoutOptions());
    const juce::String prefix = compactLayout ? "compact" : "classic";
    const int minH = compactLayout ? 660 : 740;
    lastAvailableEditorSize = availableEditorSize();
    const int availableW = lastAvailableEditorSize.x;
    const int availableH = lastAvailableEditorSize.y;
    const int preferredW = juce::jmax(1260, prefs.getIntValue(prefix + "Width", 1260));
    const int preferredH = juce::jmax(minH, prefs.getIntValue(prefix + "Height", compactLayout ? 850 : 1080));
    // Fit the preferred layout, not just its minimum height.
    fitScale = juce::jmin(1.0f, juce::jmin((float)availableW / preferredW, (float)availableH / preferredH));
    layoutContent.setTransform(juce::AffineTransform::scale(fitScale));
    setResizable(true, true);
    setResizeLimits(juce::jmax(1, juce::roundToInt(1260 * fitScale)), juce::jmax(1, juce::roundToInt(minH * fitScale)), availableW, availableH);
    setSize(juce::jmax(1, juce::roundToInt(preferredW * fitScale)), juce::jmax(1, juce::roundToInt(preferredH * fitScale)));
    initialLayoutSize = {getWidth(), getHeight()};
    resized();
}

void MultiSamplomaticAudioProcessorEditor::saveLayoutPreference()
{
    if (!layoutReady) return;
    juce::PropertiesFile prefs(layoutOptions());
    const juce::String prefix = compactLayout ? "compact" : "classic";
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
    menu.addItem(1, "Compact layout", true, compactLayout);
    menu.addItem(2, "Classic layout", true, !compactLayout);
    if (onShowNewWindow)
    {
        menu.addSeparator();
        menu.addItem(3, "New window (preview)");
    }
    juce::Component::SafePointer<MultiSamplomaticAudioProcessorEditor> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&title), [safe](int result) {
        if (safe != nullptr && result == 3) { safe->onShowNewWindow(); return; }
        if (safe == nullptr || result == 0 || safe->compactLayout == (result == 1)) return;
        safe->saveLayoutPreference();
        safe->compactLayout = result == 1;
        { juce::PropertiesFile prefs(layoutOptions()); prefs.setValue("compact", safe->compactLayout); prefs.saveIfNeeded(); }
        safe->applyLayoutSize();
    });
}

void showPitchModeMenu(MultiSamplomaticAudioProcessor& processor, juce::Component& target, std::function<void()> onChange, juce::LookAndFeel* lookAndFeel)
{
    // Menu IDs are the pitch mode + 3, because 0 means that the menu was dismissed.
    constexpr int idOffset = 3;
    // Some engines encode every combination of their settings as a separate submode
    // (thousands of entries). Those are offered with their default settings only.
    constexpr int maxListedSubModes = 100;
    const auto& reaper = processor.getReaperPitchShift();
    const int current = processor.getPitchMode();
    juce::PopupMenu menu;
    menu.setLookAndFeel(lookAndFeel);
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
    juce::Component::SafePointer<juce::Component> safe(&target);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&target), [safe, &processor, onChange = std::move(onChange)](int result) {
        if (safe == nullptr || result == 0 || result - idOffset == processor.getPitchMode()) return;
        processor.recordUndoState();
        processor.setPitchMode(result - idOffset);
        onChange();
        processor.notifyStateChanged();
    });
}

void MultiSamplomaticAudioProcessorEditor::showPitchModeMenu()
{
    ::showPitchModeMenu(processor, pitchModeButton, [this] { refreshUndoButtons(); refreshPitchModeButton(); });
}

PitchModeText describePitchMode(const MultiSamplomaticAudioProcessor& processor)
{
    const auto& reaper = processor.getReaperPitchShift();
    const int mode = processor.getActivePitchMode(), shownPitchMode = processor.getPitchMode();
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
    return { text, details };
}

void MultiSamplomaticAudioProcessorEditor::refreshPitchModeButton()
{
    shownPitchMode = processor.getPitchMode();
    shownActivePitchMode = processor.getActivePitchMode();
    const auto shown = describePitchMode(processor);
    pitchModeButton.setButtonText(shown.name);
    pitchModeButton.setTooltip("Pitch mode for all samples\n" + shown.details);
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
    mappingToggle.onClick = [this] { processor.mappingOpen.store(!processor.mappingOpen.load()); updateMappingLayout(); processor.notifyStateChanged(); };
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
    }
    applyLayoutSize();
    lastMappingFocus = selectedSlot;
    updateMappingLayout();
    title.setText("MultiSamplomatic V5", juce::dontSendNotification);
    title.setFont(juce::Font(25.0f, juce::Font::bold));
    title.setColour(juce::Label::textColourId, juce::Colour(0xfff1f4f8));
    layoutContent.addAndMakeVisible(title);
    title.addMouseListener(this, false);
    title.setTooltip("Right-click to choose Compact or Classic layout, or the new window");
    layoutContent.addAndMakeVisible(undoButton);
    layoutContent.addAndMakeVisible(redoButton);
    undoButton.setTooltip("Undo the last sampler edit (Ctrl+Z; 20-step history)");
    redoButton.setTooltip("Redo the last undone sampler edit (Ctrl+Shift+Z)");
    undoButton.onClick = [this] { volumeVelocitySlider.resetMasterGesture(); masterVolumeSlider.resetMasterGesture(); masterPanSlider.resetMasterGesture(); if (processor.undo()) { refreshControlsFromProcessor(); updateVisibleLaneCount(); waveform.setSelectedSlot(selectedSlot); adsr.setSelectedSlot(selectedSlot); } refreshUndoButtons(); };
    redoButton.onClick = [this] { volumeVelocitySlider.resetMasterGesture(); masterVolumeSlider.resetMasterGesture(); masterPanSlider.resetMasterGesture(); if (processor.redo()) { refreshControlsFromProcessor(); updateVisibleLaneCount(); waveform.setSelectedSlot(selectedSlot); adsr.setSelectedSlot(selectedSlot); } refreshUndoButtons(); };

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
    layoutContent.addAndMakeVisible(adsrLabel);
    layoutContent.addAndMakeVisible(adsr);
    volumeVelocityLabel.setText("VOLUME VELOCITY SENSITIVITY", juce::dontSendNotification);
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
    polyphonyLabel.setText("SLOT POLY", juce::dontSendNotification);
    polyphonyLabel.setColour(juce::Label::textColourId, juce::Colour(textMuted));
    layoutContent.addAndMakeVisible(polyphonyLabel);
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
                const int delta = juce::jlimit(-low, 127 - high, v - root);
                slot.lowKey.store(low + delta);
                slot.highKey.store(high + delta);
                slot.midiNote.store(root + delta);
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
    selectSlot(0);
    syncMuteSolo();
    updateVisibleLaneCount();
    refreshUndoButtons();
    layoutReady = true;
    startTimer(33); // Smooth drag-edge scrolling and responsive drop previews.
}


juce::File reaperBridgeFolder()
{
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("MultiSamplOmaticV4");
}

void publishActiveSlot(int slot)
{
    const auto folder = reaperBridgeFolder();
    folder.createDirectory();
    folder.getChildFile("active_slot.txt").replaceWithText(juce::String(slot));
}

juce::File MultiSamplomaticAudioProcessorEditor::getReaperBridgeFolder() const { return reaperBridgeFolder(); }

void MultiSamplomaticAudioProcessorEditor::publishSelectedSlot() { publishActiveSlot(selectedSlot); }

void MultiSamplomaticAudioProcessorEditor::timerCallback()
{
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
    if (displayedMappingOpen) {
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
                const int top = triggeredSlot * 37, y = rowsViewport.getViewPositionY();
                const int height = rowsViewport.getViewArea().getHeight();
                if (top < y || top + 37 > y + height)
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

    if (ui::ReaperImport::isAnyWaiting()) return; // it is for another window
    const auto importFile = getReaperBridgeFolder().getChildFile("reaper_import.txt");
    if (!importFile.existsAsFile()) return;
    const auto content = importFile.loadFileAsString();
    juce::StringArray lines;
    lines.addLines(content);
    importFile.deleteFile();

    if (lines.size() < 5 || lines[0].trim() != "MSOM_IMPORT_V1")
    {
        if (lines.size() >= 2 && lines[0].trim() == "MSOM_IMPORT_MULTI_V1")
        {
            const int count = lines[1].getIntValue();
            if (count < 1 || count > MultiSamplomaticAudioProcessor::numSlots || lines.size() < 2 + count * 4)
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
            };
            std::vector<PendingImport> pending;
            pending.reserve((size_t)count);
            int expectedSlot = -1;
            for (int n = 0; n < count; ++n)
            {
                const int base = 2 + n * 4;
                PendingImport entry;
                entry.slot = lines[base].trim().getIntValue();
                entry.start = lines[base + 1].trim().getDoubleValue();
                entry.end = lines[base + 2].trim().getDoubleValue();
                entry.file = juce::File(lines[base + 3].trim());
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
                    ++imported;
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
    invertVolumeVelocityToggle.setToggleState(processor.getSlot(selectedSlot).invertVolumeVelocity.load(), juce::dontSendNotification);
    const bool global = processor.globalFilterMode.load();
    lowVelocitySlider.setValue(processor.getSlot(selectedSlot).lowVelocity.load(), juce::dontSendNotification);
    highVelocitySlider.setValue(processor.getSlot(selectedSlot).highVelocity.load(), juce::dontSendNotification);
    chokeGroupBox.setSelectedId(processor.getSlot(selectedSlot).chokeGroup.load() + 1, juce::dontSendNotification);
    rrGroupBox.setSelectedId(processor.getSlot(selectedSlot).rrGroup.load() + 1, juce::dontSendNotification);
    oneShotToggle.setToggleState(processor.getSlot(selectedSlot).oneShot.load(), juce::dontSendNotification);
    loopToggle.setSelectedId(!processor.getSlot(selectedSlot).loop.load() ? 1 : processor.getSlot(selectedSlot).sustainLoop.load() ? 3 : 2, juce::dontSendNotification);
    loopCrossfadeSlider.setEnabled(loopToggle.getSelectedId() > 1);
    loopCrossfadeLabel.setEnabled(loopToggle.getSelectedId() > 1);
    if (!loopCrossfadeSlider.isMouseButtonDown() && !(loopCrossfadeSlider.hasKeyboardFocus(true) && dynamic_cast<juce::TextEditor*>(juce::Component::getCurrentlyFocusedComponent()) != nullptr))
        loopCrossfadeSlider.setValue(processor.getSlot(selectedSlot).loopCrossfadeMs.load(), juce::dontSendNotification);
    polyphonySlider.setValue(processor.getSlot(selectedSlot).polyphony.load(), juce::dontSendNotification);
    refreshPitchModeButton();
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
    for (int i = 0; i < (int)rows.size(); ++i)
    {
        const bool visible = i < count;
        auto& r = rows[(size_t)i];
        r.highlight.setVisible(visible); r.number.setVisible(visible); r.name.setVisible(visible);
        r.select.setVisible(visible); r.load.setVisible(visible); r.clear.setVisible(visible);
        r.audition.setVisible(visible); r.reverse.setVisible(visible);
        r.mute.setVisible(visible); r.solo.setVisible(visible);
        r.note.setVisible(visible && processor.hasSlotBeenAssigned(i));
        for (auto* slider : { &r.output, &r.gain, &r.pan, &r.start, &r.end,
                              &r.attack, &r.decay, &r.sustain, &r.release, &r.pitch })
            slider->setVisible(visible);
    }
    if (laneCountChanged) resized();
}


void MultiSamplomaticAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colour(bg));
    g.setColour(juce::Colour(panel));
    g.addTransform(juce::AffineTransform::scale(fitScale));
    g.fillRoundedRectangle(layoutContent.getLocalBounds().toFloat().reduced(10.0f), 10.0f);
    g.setColour(juce::Colour(0xff344255));
    g.drawLine(22.0f, 78.0f, (float)layoutContent.getWidth() - 22.0f, 78.0f, 1.0f);
}


void MultiSamplomaticAudioProcessorEditor::refreshUndoButtons()
{
    undoButton.setEnabled(processor.canUndo());
    redoButton.setEnabled(processor.canRedo());
}

void MultiSamplomaticAudioProcessorEditor::resized()
{
    layoutContent.setBounds(0, 0, juce::roundToInt(getWidth() / fitScale), juce::roundToInt(getHeight() / fitScale));
    const int waveReduction = compactLayout ? 60 : 0;
    const int adsrReduction = compactLayout ? 20 : 0;
    const int reduction = waveReduction + adsrReduction;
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
    subtitle.setBounds(26, 48, 600, 24);
    importFromReaperButton.setBounds(640, 47, 170, 26);
    importMultipleFromReaperButton.setBounds(818, 47, 170, 26);
    midiFollowToggle.setBounds(990, 47, 126, 26);
    selectedSlotLabel.setBounds(26, 78, 326, 22);
    waveformSnapZero.setBounds(354, 78, 112, 24);
    waveformAutoZoom.setBounds(470, 78, 116, 24);
    waveform.setBounds(24, 104, layoutContent.getWidth() - 48, 154 - waveReduction);
    zoomInButton.setBounds(590, 78, 58, 24); zoomOutButton.setBounds(652, 78, 58, 24); fitButton.setBounds(714, 78, 48, 24); viewLabel.setBounds(770, 78, 42, 24); viewSlider.setBounds(812, 78, layoutContent.getWidth() - 840, 24);
    adsrLabel.setBounds(26, 263 - waveReduction, 360, 20);
    adsr.setBounds(24, 283 - waveReduction, layoutContent.getWidth() - 390, 92 - adsrReduction);
    volumeVelocityLabel.setBounds(layoutContent.getWidth() - 350, 263 - waveReduction, 326, 20);
    volumeVelocitySlider.setBounds(layoutContent.getWidth() - 350, 288 - waveReduction, 326, 28);
    invertVolumeVelocityToggle.setBounds(layoutContent.getWidth() - 350, 322 - waveReduction, 326, 26);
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
    polyphonyLabel.setBounds(1120, 47, 64, 26);
    polyphonySlider.setBounds(1186, 49, 42, 22);
    keyZoneLabel.setBounds(26, 412 - reduction, 210, 20);
    lowKeyLabel.setBounds(238, 412 - reduction, 38, 20);
    lowKeySlider.setBounds(278, 412 - reduction, 120, 20);
    highKeyLabel.setBounds(405, 412 - reduction, 46, 20);
    highKeySlider.setBounds(453, 412 - reduction, 120, 20);
    oneShotToggle.setBounds(580, 412 - reduction, 100, 20);
    loopToggle.setBounds(680, 412 - reduction, 65, 20);
    loopCrossfadeLabel.setBounds(746, 412 - reduction, 50, 20);
    loopCrossfadeSlider.setBounds(797, 412 - reduction, 72, 20);
    lowVelocityLabel.setBounds(872, 412 - reduction, 75, 20);
    lowVelocitySlider.setBounds(947, 412 - reduction, 100, 20);
    highVelocityLabel.setBounds(1050, 412 - reduction, 80, 20);
    highVelocitySlider.setBounds(1130, 412 - reduction, 100, 20);
    headers.setBounds(25, 466 - reduction, 190, 22);
    selectAllButton.setBounds(26, 441 - reduction, 90, 16);
    invertSelectionButton.setBounds(120, 441 - reduction, 76, 16);
    clearSelectionButton.setBounds(200, 441 - reduction, 126, 16);
    deleteSlotsButton.setBounds(332, 441 - reduction, 126, 16);
    const std::array<juce::Rectangle<int>, 13> headerBounds {
        juce::Rectangle<int>(296, 466 - reduction, 48, 22),
        juce::Rectangle<int>(346, 466 - reduction, 60, 22),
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
        r.number.setBounds(3, y, 27, 25);
        r.select.setBounds(31, y, 35, 28);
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
    if (!rowsViewport.getBounds().contains(x, y)) return -1;
    const int contentY = y - rowsViewport.getY() + rowsViewport.getViewPositionY();
    const int row = contentY / 37;
    const int actualCount = processor.laneCount.load();
    const int previewCount = (fileDragActive && dragTargetSlot >= 0)
        ? juce::jmin(MultiSamplomaticAudioProcessor::numSlots, dragTargetSlot + dragFileCount)
        : actualCount;
    const int availableRows = juce::jmax(actualCount, previewCount);
    return (row >= 0 && row < availableRows) ? row : -1;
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
    fileDragActive = false;
    dragFileCount = 0;
    dragTargetSlot = -1;
    dragPreviewInvalid = false;
    repaint();
}

bool MultiSamplomaticAudioProcessorEditor::loadUserSampleAtSlot(int slotIndex, const juce::File& file)
{
    if (slotIndex < 0 || slotIndex >= MultiSamplomaticAudioProcessor::numSlots || !file.existsAsFile())
        return false;

    if (protectMissingSlots(slotIndex, 1)) return false;
    const bool alreadyAssigned = processor.hasSlotBeenAssigned(slotIndex);
    if (!processor.loadSample(slotIndex, file))
        return false;

    auto& slot = processor.getSlot(slotIndex);
    // Replacing/refilling a lane resets sample sound controls but keeps the
    // lane's instrument placement, output, polyphony and bend range.
    if (alreadyAssigned)
    {
        slot.reverse.store(false);
        slot.oneShot.store(false);
        slot.muted.store(false); slot.soloed.store(false);
        slot.chokeGroup.store(0);
        slot.rrGroup.store(0);
        slot.loop.store(false);
        slot.sustainLoop.store(false); slot.loopStart.store(0.0f); slot.loopEnd.store(1.0f);
        slot.loopCrossfadeMs.store(0.0f);
        slot.gain.store(1.0f);
        slot.pan.store(0.0f);
        slot.pitch.store(0.0f);
        slot.start.store(0.0f);
        slot.end.store(1.0f);
        slot.volumeVelocitySensitivity.store(1.0f);
        slot.invertVolumeVelocity.store(false);
        slot.attack.store(0.005f);
        slot.decay.store(0.080f);
        slot.sustain.store(0.85f);
        slot.release.store(0.120f);
        slot.filterEnabled.store(false);
        slot.filterCutoff.store(12000.0f);
        slot.filterResonance.store(0.707f);
        slot.filterType.store(0);
    }
    else
        processor.assignNextAvailableKey(slotIndex);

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
    for (int i = 0; i < paths.size(); ++i)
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
    fileDragActive = false;
    dragFileCount = 0;
    dragTargetSlot = -1;
    dragPreviewInvalid = false;
    repaint();
    if (files.isEmpty()) return;
    if (onMapping) { if (note >= 0) importMappingFiles(files, note, span == 128 ? 1 : span, span == 128); return; }
    // A lane drop starts exactly there; a background drop starts at selection.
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
    auto add = [&state](auto value) { state = (state ^ (juce::uint64)value) * 1099511628211ull; };
    auto& p = owner.processor;
    add(p.mappingStart.load() * 1000.0f); add(p.mappingSpan.load() * 1000.0f); add(p.heldKeyboardNote.load() + 1);
    for (const auto& key : p.heldMidiKeys) add(key.load());
    for (int i = 0; i < MultiSamplomaticAudioProcessor::numSlots; ++i)
    {
        const auto& s = p.getSlot(i);
        add(reinterpret_cast<std::uintptr_t>(std::atomic_load(&s.sample).get()));
        add(s.lowKey.load()); add(s.highKey.load()); add(s.midiNote.load());
        add(s.lowVelocity.load()); add(s.highVelocity.load()); add(owner.selectedSlots[(size_t)i] ? 1 : 0);
    }
    const bool busy = dragging() || owner.fileDragActive || owner.laneDragActive || owner.mappingDropNote >= 0;
    if (busy || wasBusy || state != paintedState) repaint();
    paintedState = state;
    wasBusy = busy;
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
        const bool active = owner.processor.heldMidiKeys[(size_t)n].load() != 0 || owner.processor.heldKeyboardNote.load() == n;
        g.setColour(juce::Colour(active ? 0xff36c7b2 : (black ? 0xff10151c : 0xffe5e8eb)));
        g.fillRect(x, p.getBottom() + 2, dx - 0.5f, 29.0f);
        if (pc == 0) { g.setColour(juce::Colours::white); g.drawText("C" + juce::String(n / 12 - 1), juce::Rectangle<float>(x, p.getBottom()+31, 30, 11), juce::Justification::left); }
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
            g.setColour(c); g.drawRect(r, sel ? 2.0f : 1.0f);
            float root = p.getX() + (owner.processor.getSlot(i).midiNote.load()+0.5f-owner.processor.mappingStart.load())*dx;
            g.setColour(juce::Colours::white); g.drawLine(root, r.getY(), root, r.getBottom(), 1.0f);
            if (sel) {
                g.fillEllipse(root - 3.0f, r.getCentreY() - 3.0f, 6.0f, 6.0f);
                for (float x : {r.getX(), r.getRight()})
                    for (float y : {r.getY(), r.getBottom()})
                        g.fillRect(x - 2.0f, y - 2.0f, 4.0f, 4.0f);
            }
            if (r.getWidth() > 35 && r.getHeight() > 13) g.drawFittedText(owner.processor.getSampleName(i), r.toNearestInt().reduced(2), juce::Justification::centred, 1);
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
    const int note = juce::jlimit(0, 127, (int)std::floor(owner.processor.mappingStart.load() + (pos.x-p.getX())*owner.processor.mappingSpan.load()/p.getWidth()));
    const float height = 29.0f;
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
    if(key.getKeyCode()==juce::KeyPress::deleteKey && !key.getModifiers().isAnyModifierKeyDown()) { deleteSelectedSlots(); return true; }
    if(key.getModifiers().isCtrlDown() && (key.getKeyCode()=='A' || key.getKeyCode()=='a')) { updateBulkSelection(0); mapping.repaint(); return true; }
    return false;
}
