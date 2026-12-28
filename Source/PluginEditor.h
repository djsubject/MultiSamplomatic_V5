#pragma once
#include <JuceHeader.h>
#include "PluginProcessor.h"


class MultiSamplomaticFineSlider final : public juce::Slider
{
public:
    MultiSamplomaticFineSlider();
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    void setPitchWheelMode(bool enabled) { pitchWheelMode = enabled; }
    void setMusicalNoteWheelMode(bool enabled) { musicalNoteWheelMode = enabled; }
    std::function<void()> onBeginEdit, onCCMenu;
    std::function<void(bool)> onMasterValueEdit;
    void valueChanged() override;
    void resetMasterGesture() { masterRecorded = false; wheelUndoGroupActive = false; }
    void resetToDefault();
    bool syncingMaster = false;
    bool isWheelValueChange() const { return wheelValueChange; }
private:
    class ChildWheelListener final : public juce::MouseListener
    {
    public:
        explicit ChildWheelListener(MultiSamplomaticFineSlider& s) : owner(s) {}
        void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
        void mouseExit(const juce::MouseEvent&) override;
        void mouseDown(const juce::MouseEvent&) override;
    private:
        MultiSamplomaticFineSlider& owner;
    };
    void handleWheel(const juce::MouseEvent&, const juce::MouseWheelDetails&);
    void closeWheelGroupIfPointerOutside(const juce::MouseEvent&);
    ChildWheelListener childWheelListener;
    bool pitchWheelMode = false;
    bool musicalNoteWheelMode = false;
    bool masterRecorded = false, masterDragging = false;
    bool fineDrag = false;
    bool wheelUndoGroupActive = false;
    bool wheelValueChange = false;
    float dragStartValue = 0.0f;
};

// The filter's response, drawn for the Studio Filter tab. Drag across for cutoff and up or
// down for resonance. Based on the filter graph in Maciej Czub's (maciejczub) interface.
class MultiSamplomaticFilterGraph final : public juce::Component
{
public:
    struct State { double cutoff = 12000.0, resonance = 0.707, sampleRate = 48000.0; int type = 0; bool on = false; };
    MultiSamplomaticFilterGraph(MultiSamplomaticFineSlider& cutoffSlider, MultiSamplomaticFineSlider& resonanceSlider)
        : cutoff(cutoffSlider), resonance(resonanceSlider) { setMouseCursor(juce::MouseCursor::UpDownLeftRightResizeCursor); }
    std::function<State()> getState;
    std::function<void()> onBeginEdit, onTurnOn;
    std::function<void(bool)> onControllerMenu; // true: resonance
    void refreshIfChanged();
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseExit(const juce::MouseEvent&) override { editing = false; }
private:
    static double decibels(const State&, double frequency);
    void beginEdit();
    MultiSamplomaticFineSlider &cutoff, &resonance;
    State painted;
    bool editing = false, fine = false;
    juce::Point<float> last;
    double cutoffAt = 0.0, resonanceAt = 0.0; // slider positions, 0..1
};

// Laid over the sample or envelope view while a file is dragged there.
class MultiSamplomaticDropHint final : public juce::Component
{
public:
    MultiSamplomaticDropHint() { setInterceptsMouseClicks(false, false); }
    void show(juce::Rectangle<int> area, const juce::String& message)
    {
        if (message != text) { text = message; repaint(); }
        setBounds(area);
        setVisible(true);
        toFront(false);
    }
    void paint(juce::Graphics& g) override
    {
        const auto area = getLocalBounds().toFloat().reduced(2.0f);
        g.setColour(juce::Colour(0xaa087c70)); g.fillRoundedRectangle(area, 8.0f);
        g.setColour(juce::Colour(0xff36c7b2)); g.drawRoundedRectangle(area, 8.0f, 2.0f);
        g.setColour(juce::Colours::white); g.setFont(juce::Font(15.0f, juce::Font::bold));
        g.drawText(text, getLocalBounds(), juce::Justification::centred);
    }
private:
    juce::String text;
};

class MultiSamplomaticWaveformComponent final : public juce::Component, private juce::Timer
{
public:
    explicit MultiSamplomaticWaveformComponent(MultiSamplomaticAudioProcessor& p) : processor(p) { startTimerHz(30); }
    void setSelectedSlot(int slot) { selectedSlot = juce::jlimit(0, MultiSamplomaticAudioProcessor::numSlots - 1, slot); updateAutoZoom(); repaint(); }
    void updateAutoZoom();
    void zoomIn();
    void zoomOut();
    void fitView();
    void setViewStartFromSlider(double value);
    double getViewStart() const { return viewStart; }
    double getViewWidth() const { return viewEnd - viewStart; }
    std::function<void(double)> onViewChanged;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    std::function<void(int, float, float)> onTrimChanged;
    std::function<void()> onBeginEdit;
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
private:
    MultiSamplomaticAudioProcessor& processor;
    int selectedSlot = 0;
    enum DragMode { none, startHandle, endHandle, loopStartHandle, loopEndHandle, panView } dragMode = none;
    double viewStart = 0.0, viewEnd = 1.0;
    int lastAutoSlot = -1;
    bool lastAutoEnabled = false;
    float lastAutoStart = -1.0f, lastAutoEnd = -1.0f;
    std::weak_ptr<const MultiSamplomaticAudioProcessor::SampleData> lastAutoSample;
    double panDragStart = 0.0f;
    float panMouseStart = 0.0f;
    juce::String viewPath;
    unsigned viewRevision = 0;
    double minimumViewWidth() const;
    void setView(double start, double width, bool notify = true, bool remember = true);
    void zoomAt(float anchorPercent, float factor);
    double xToPercent(float x) const;
    void setTrimFromMouse(float x);
    void timerCallback() override; // moves the playback line
    float playheadX = -1.0f;
    // The wave itself is only rebuilt when the sample, zoom or size changes, so that
    // moving the playback line stays cheap even with very long samples.
    std::vector<juce::RectangleList<float>> waveBars;
    std::weak_ptr<const MultiSamplomaticAudioProcessor::SampleData> waveSample;
    juce::Rectangle<float> waveArea;
    double waveStart = -1.0, waveWidth = -1.0;
    float wavePixelScale = 0.0f;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MultiSamplomaticWaveformComponent)
};



class MultiSamplomaticADSRComponent final : public juce::Component
{
public:
    explicit MultiSamplomaticADSRComponent(MultiSamplomaticAudioProcessor& p);
    void resized() override;
    void setFilterMode(bool shouldShowFilter);
    bool isFilterMode() const { return filterMode; }
    // The Studio Filter tab is narrow and only ever shows the filter envelope.
    void setModeButtonsShown(bool shown) { volumeButton.setVisible(shown); filterButton.setVisible(shown); repaint(); }
    std::function<void()> onModeChanged;
    // Slot, A, D, S, R, then which of those four moved (bits 1, 2, 4, 8).
    std::function<void(int, float, float, float, float, int)> onFilterEnvelopeChanged;
    void setSelectedSlot(int slot)
    {
        const int next = juce::jlimit(0, MultiSamplomaticAudioProcessor::numSlots - 1, slot);
        if (next != selectedSlot) { zoom = 1.0f; manualNoteOff = -1.0f; }
        selectedSlot = next;
        repaint();
    }
    void refreshIfChanged();
    void paint(juce::Graphics&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;
    std::function<void(int, float, float, float, float)> onEnvelopeChanged;
    // Slot, which line (0 attack, 1 decay, 2 release) and its new bend.
    std::function<void(int, int, float)> onCurveChanged;
    std::function<void()> onBeginEdit;
private:
    MultiSamplomaticAudioProcessor& processor;
    int selectedSlot = 0;
    bool filterMode = false;
    juce::TextButton volumeButton { "VOLUME" }, filterButton { "FILTER" };
    struct Times { std::atomic<float>& attack; std::atomic<float>& decay; std::atomic<float>& sustain; std::atomic<float>& release; };
    Times shownEnvelope() const;
    std::atomic<float>& shownCurve(int line) const; // 0 attack, 1 decay, 2 release
    float shownLevelAt(float seconds) const;        // height of the envelope line, 0 to 1
    float dragCurve = 0.0f;
    bool editRecorded = false;
    int dragPoint = 0; // 1 attack, 2 decay/sustain, 3 release, 4 note-off, 5 sustain line, 6-8 attack/decay/release line
    int pointAt(juce::Point<float>) const; // what a drag from here would move
    float zoom = 1.0f, manualNoteOff = -1.0f;
    double dragSpan = 0.0;
    juce::Point<float> lastDrag;
    float dragAttack = 0.0f, dragDecay = 0.0f, dragSustain = 0.0f, dragRelease = 0.0f, dragNoteOff = 0.0f;
    std::array<double, 27> lastDrawn {};
    double playbackSpeed() const;
    double sampleSeconds() const;
    double visibleSeconds() const;
    float noteOffSeconds() const;
    std::array<juce::Point<float>, 4> handlePoints() const;
    juce::Rectangle<float> graphArea() const;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MultiSamplomaticADSRComponent)
};

class MultiSamplomaticAudioProcessorEditor final : public juce::AudioProcessorEditor, public juce::FileDragAndDropTarget, private juce::Timer
{
public:
    explicit MultiSamplomaticAudioProcessorEditor(MultiSamplomaticAudioProcessor&);
    ~MultiSamplomaticAudioProcessorEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
private:
    juce::Component layoutContent;
    float fitScale = 1.0f;
    bool compactLayout = true;
    // Studio layout: compact slot list on the left, tabbed editor on the right.
    bool studioLayout = true;
    bool studioMappingExpanded = false;
    int studioTab = 1; // 0 sample, 1 envelope, 2 filter
    juce::TextButton studioSampleTab { "SAMPLE" }, studioEnvelopeTab { "ENVELOPE" }, studioFilterTab { "FILTER" };
    // A/D/S/R boxes used in place of the volume ones while the filter envelope is shown.
    std::array<MultiSamplomaticFineSlider, 4> studioFilterAdsr;
    juce::Label studioCutoffLabel, studioResonanceLabel;
    MultiSamplomaticFilterGraph filterGraph { filterCutoffSlider, filterResonanceSlider };
    int rowHeight() const { return studioLayout ? 34 : 37; }
    void layoutStudio();
    void restoreStandardLayout();
    void updateRowVisibility();
    void setStudioTab(int tab);
    bool layoutReady = false;
    juce::Point<int> initialLayoutSize;
    juce::Point<int> lastAvailableEditorSize;
    juce::Point<int> availableEditorSize() const;
    void applyLayoutSize();
    void saveLayoutPreference();
    void showLayoutMenu();
    void showPitchModeMenu();
    void refreshPitchModeButton();
    int shownPitchMode = 0, shownActivePitchMode = 0;
    bool keyPressed(const juce::KeyPress&) override;
    void velocityAction(int action);
    void timerCallback() override;
    void mouseEnter(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    juce::String hoverPath, hoverPreviousSubtitle;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    int laneDragSlot = -1;
    bool laneDragActive = false;
    int mappingDropNote = -1;
    int mappingDropCount = 0;
    int mappingDropSpan = 1;
    int mappingDropRoot = 0;
    bool mappingDropFull = false;
    bool mappingDropInvalid = false;
    void updateMappingDrop(int x, int y);
    void clearMappingDrop();
    void importMappingFiles(const juce::StringArray&, int note, int span, bool full);
    juce::File getReaperBridgeFolder() const;
    void publishSelectedSlot();
    int heldAuditionRow = -1;
    struct Row
    {
        juce::Label highlight, number, name;
        juce::TextButton select { "SEL" }, load { "Load" }, clear { "X" }, audition { "Play" };
        juce::TextButton mute { "M" }, solo { "S" };
        juce::ToggleButton reverse { "REV" };
        MultiSamplomaticFineSlider note, output, gain, pan, start, end, attack, decay, sustain, release, pitch;
    };
    MultiSamplomaticAudioProcessor& processor;
    MultiSamplomaticWaveformComponent waveform;
    MultiSamplomaticADSRComponent adsr;
    juce::Label volumeVelocityLabel;
    MultiSamplomaticFineSlider volumeVelocitySlider;
    juce::ToggleButton invertVolumeVelocityToggle { "INVERT VELOCITY" };
    juce::Label startVelocityLabel, velocityCurveLabel;
    MultiSamplomaticFineSlider startVelocitySlider;
    juce::ComboBox velocityCurveBox;
    juce::Label filterEnvAmountLabel, filterEnvVelocityLabel;
    MultiSamplomaticFineSlider filterEnvAmountSlider, filterEnvVelocitySlider;
    // Declaration order ensures the viewport and row controls are destroyed
    // before their non-owning content component.
    juce::Component rowsContent;
    std::array<Row, MultiSamplomaticAudioProcessor::numSlots> rows;
    juce::Viewport rowsViewport;
    class MappingView final : public juce::Component
    {
    public:
        explicit MappingView(MultiSamplomaticAudioProcessorEditor& e) : owner(e) {}
        ~MappingView() override { releaseKeyboard(); }
        void visibilityChanged() override { if (!isShowing()) releaseKeyboard(); }
        void releaseKeyboard();
        void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
        void setView(float start, float span);
        void zoom(float factor, float anchor);
        void fit();
        void follow();
        void syncNavigation();
        void drawThumbnail(juce::Graphics&, int slot, juce::Rectangle<float> area, juce::Rectangle<float> visible) const;
        void repaintIfChanged();
        int dropNote(juce::Point<float>) const;
        int dropSpan(juce::Point<float>) const;
        void scrollDrop(juce::Point<float>);
        void scrollEdit();
        bool dragging() const { return dragSlot >= 0; }
        bool keyPressed(const juce::KeyPress&) override;
        bool cancelCopy();
        void paint(juce::Graphics&) override;
        void mouseDown(const juce::MouseEvent&) override;
        void mouseDrag(const juce::MouseEvent&) override;
        void mouseUp(const juce::MouseEvent&) override;
    private:
        MultiSamplomaticAudioProcessorEditor& owner;
        juce::Rectangle<float> plot() const;
        juce::Rectangle<float> zone(int) const;
        juce::uint64 paintedState = 0;
        bool wasBusy = false;
        bool keyboardHeld = false;
        int keyboardNote = -1;
        bool playKeyboardAt(juce::Point<float>);
        int dragSlot = -1, dragMode = 0;
        int low = 0, high = 0, root = 0, vlo = 1, vhi = 127;
        struct DragZone { int slot, low, high, root, vlo, vhi; };
        std::vector<DragZone> dragZones;
        bool recorded = false;
        bool copyDrag = false, copyValid = false;
        int copyX = 0, copyY = 0;
        juce::Point<float> origin, editPointer;
        float editStart = 0.0f;
        bool editMoved = false;
        void applyDrag(juce::Point<float>);
    };
    MappingView mapping { *this };
    juce::TextButton mappingToggle { "MAPPING" }, mappingLarger { "+" }, mappingSmaller { "-" };
    juce::TextButton mappingZoomIn { "ZOOM +" }, mappingZoomOut { "ZOOM -" }, mappingFit { "FIT" };
    juce::ToggleButton mappingAutoFollow { "AUTO FOLLOW" };
    juce::ToggleButton velocityLayers { "VELOCITY LAYERS" };
    juce::ComboBox velocityOrder;
    juce::Slider mappingScroll;
    int lastMappingFocus = -1;
    void updateMappingLayout();
    bool displayedMappingOpen = false;
    int displayedMappingHeight = 240;
    juce::Label headerSelect, headerSample; // separate, so each sits over its own column
    juce::Label title, subtitle, headers, selectedSlotLabel, adsrLabel, filterLabel, bendLabel, polyphonyLabel, keyZoneLabel, lowKeyLabel, highKeyLabel;
    juce::TextButton selectAllButton { "SELECT ALL" }, invertSelectionButton { "INVERT" }, clearSelectionButton { "CLEAR SELECTION" }, deleteSlotsButton { "DELETE SLOT(S)" };
    void deleteSelectedSlots();
    juce::TextButton undoButton { "UNDO" }, redoButton { "REDO" };
    void refreshUndoButtons();
    juce::ToggleButton oneShotToggle { "ONE-SHOT" };
    class RRCombo : public juce::ComboBox
    {
    public:
        std::function<void()> onModeMenu;
        RRCombo() { addMouseListener(&childListener, true); }
        ~RRCombo() override { removeMouseListener(&childListener); }
        struct ChildListener : juce::MouseListener
        {
            RRCombo& owner;
            explicit ChildListener(RRCombo& c) : owner(c) {}
            void mouseUp(const juce::MouseEvent& e) override
            {
                if (e.eventComponent != &owner && e.mods.isPopupMenu() && owner.onModeMenu)
                    owner.onModeMenu();
            }
        } childListener { *this };
        void mouseDown(const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu()) return;
            juce::ComboBox::mouseDown(e);
        }
        void mouseUp(const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu()) { if (e.eventComponent == this && onModeMenu) onModeMenu(); return; }
            juce::ComboBox::mouseUp(e);
        }
    };
    class RRLabel : public juce::Label
    {
    public:
        std::function<void()> onModeMenu;
        void mouseUp(const juce::MouseEvent& e) override
        {
            if (e.mouseWasClicked())
                if (onModeMenu) onModeMenu();
        }
    };
    juce::ComboBox loopToggle, chokeGroupBox;
    RRCombo rrGroupBox;
    juce::Label chokeGroupLabel;
    RRLabel rrGroupLabel;
    juce::Label loopCrossfadeLabel;
    MultiSamplomaticFineSlider loopCrossfadeSlider;
    juce::ToggleButton filterEnable { "FILTER" };
    juce::ToggleButton midiFollowToggle { "MIDI FOLLOW" };
    juce::TextButton stopAllButton { "STOP ALL" };
    juce::TextEditor searchBox;
    juce::Label searchCount;
    void findSample(int direction); // 0 = first match, 1 = next, -1 = previous
    void placeSearchBox();
    juce::ToggleButton normaliseToggle { "NORMALISE" };
    juce::TextButton spreadKeysButton { "SPREAD KEYS" };
    void spreadKeys();
    unsigned int lastSeenMidiTriggerSerial = 0;
    MultiSamplomaticFineSlider pitchBendRangeSlider, lowKeySlider, highKeySlider, lowVelocitySlider, highVelocitySlider;
    juce::Label lowVelocityLabel, highVelocityLabel;
    MultiSamplomaticFineSlider polyphonySlider, glideSlider, speedSlider;
    juce::ComboBox playModeBox; // Poly, Mono, Legato for the selected slots
    void refreshPlayModeControls();
    void updateWaveformDropHint(int x, int y, int fileCount);
    MultiSamplomaticDropHint dropHint;
    void showSlotSettingsMenu(int row);
    void pasteSlotSettings(int row);
    juce::ComboBox filterModeBox, filterTypeBox;
    juce::ToggleButton keepLengthToggle { "KEEP LENGTH" };
    juce::Label pitchModeLabel;
    juce::TextButton pitchModeButton;
    juce::Label masterVolumeLabel, masterPanLabel;
    MultiSamplomaticFineSlider masterVolumeSlider, masterPanSlider;
    MultiSamplomaticFineSlider filterCutoffSlider, filterResonanceSlider;
    void refreshFilterControls();
    void filterCCMenu(bool resonance);
    void assignFilterCC(int cc);
    void editFilterCC();
    bool ccLearning = false, ccGlobal = false, ccResonance = false;
    std::array<bool, MultiSamplomaticAudioProcessor::numSlots> ccTargets {};
    unsigned ccLearnSerial = 0, ccChangeSeen = 0;
    juce::ToggleButton waveformAutoZoom { "AUTO ZOOM" };
    juce::ToggleButton waveformSnapZero { "SNAP ZERO" };
    juce::TextButton zoomInButton { "Zoom +" }, zoomOutButton { "Zoom -" }, fitButton { "FIT" };
    juce::TextButton saveKitButton { "Save Kit" }, loadKitButton { "Load Kit" }, importFromReaperButton { "Import from REAPER" }, importMultipleFromReaperButton { "Import Multiple" };
    std::unique_ptr<juce::FileChooser> portableKitChooser;
    juce::FileChooser kitChooser { "Choose a MultiSamplOmatic kit" };
    juce::Slider viewSlider;
    juce::Label viewLabel;
    std::array<juce::Label, 13> controlHeaders;
    juce::TooltipWindow sampleTooltips { this, 650 };
    std::unique_ptr<juce::FileChooser> chooser;
    void locateAllMissingSamples();
    void locateSampleFile(int slot, const juce::String& originalPath, const juce::File& file);
    int selectedSlot = 0;
    int selectionAnchor = 0;
    std::array<bool, MultiSamplomaticAudioProcessor::numSlots> selectedSlots {};
    void selectSlot(int slot);
    void selectSlotWithModifiers(int slot, juce::ModifierKeys mods);
    void updateBulkSelection(int mode);
    void applyToSelectedSlots(const std::function<void(MultiSamplomaticAudioProcessor::Slot&)>& fn);
    void applyToRowOrSelection(int row, const std::function<void(MultiSamplomaticAudioProcessor::Slot&)>& fn);
    void syncMuteSolo();
    void editMuteSolo(int row, bool solo);
    void syncSelectedRowControls();
    void refreshControlsFromProcessor();
    void updateVisibleLaneCount();
    int lastDisplayedLaneCount = 0;
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void fileDragEnter(const juce::StringArray& files, int x, int y) override;
    void fileDragMove(const juce::StringArray& files, int x, int y) override;
    void fileDragExit(const juce::StringArray& files) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;
    int getDropTargetSlot(int x, int y) const;
    bool protectMissingSlots(int start, int count);
    bool loadUserSamples(const juce::StringArray& files, int startSlot);
    bool loadUserSampleAtSlot(int slot, const juce::File& file);
    int dragTargetSlot = -1;
    int dragFileCount = 0;
    int dragMouseX = 0, dragMouseY = 0;
    bool fileDragActive = false;
    bool dragPreviewInvalid = false;
    int bridgePollCounter = 0;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MultiSamplomaticAudioProcessorEditor)
};
