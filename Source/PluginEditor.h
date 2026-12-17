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

class MultiSamplomaticWaveformComponent final : public juce::Component
{
public:
    explicit MultiSamplomaticWaveformComponent(MultiSamplomaticAudioProcessor& p) : processor(p) {}
    void setSelectedSlot(int slot) { selectedSlot = juce::jlimit(0, MultiSamplomaticAudioProcessor::numSlots - 1, slot); updateAutoZoom(); repaint(); }
    void updateAutoZoom();
    void zoomIn();
    void zoomOut();
    void fitView();
    void setViewStartFromSlider(float value);
    float getViewStart() const { return viewStart; }
    float getViewWidth() const { return viewEnd - viewStart; }
    std::function<void(float)> onViewChanged;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    std::function<void(int, float, float)> onTrimChanged;
    std::function<void()> onBeginEdit;
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
private:
    MultiSamplomaticAudioProcessor& processor;
    int selectedSlot = 0;
    enum DragMode { none, startHandle, endHandle, panView } dragMode = none;
    float viewStart = 0.0f, viewEnd = 1.0f;
    int lastAutoSlot = -1;
    bool lastAutoEnabled = false;
    float lastAutoStart = -1.0f, lastAutoEnd = -1.0f;
    std::weak_ptr<const MultiSamplomaticAudioProcessor::SampleData> lastAutoSample;
    float panDragStart = 0.0f;
    float panMouseStart = 0.0f;
    juce::String viewPath;
    unsigned viewRevision = 0;
    void setView(float start, float width, bool notify = true, bool remember = true);
    void zoomAt(float anchorPercent, float factor);
    float xToPercent(float x) const;
    void setTrimFromMouse(float x);
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MultiSamplomaticWaveformComponent)
};



class MultiSamplomaticADSRComponent final : public juce::Component
{
public:
    explicit MultiSamplomaticADSRComponent(MultiSamplomaticAudioProcessor& p) : processor(p) {}
    void setSelectedSlot(int slot) { selectedSlot = juce::jlimit(0, MultiSamplomaticAudioProcessor::numSlots - 1, slot); repaint(); }
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    std::function<void(int, float, float, float, float)> onEnvelopeChanged;
    std::function<void()> onBeginEdit;
private:
    MultiSamplomaticAudioProcessor& processor;
    int selectedSlot = 0;
    bool editRecorded = false;
    int dragPoint = 0; // 1 attack, 2 decay/sustain, 3 release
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
    bool layoutReady = false;
    juce::Point<int> initialLayoutSize;
    juce::Point<int> lastAvailableEditorSize;
    juce::Point<int> availableEditorSize() const;
    void applyLayoutSize();
    void saveLayoutPreference();
    void showLayoutMenu();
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
        juce::ToggleButton reverse { "REV" };
        MultiSamplomaticFineSlider note, output, gain, pan, start, end, attack, decay, sustain, release, pitch;
    };
    MultiSamplomaticAudioProcessor& processor;
    MultiSamplomaticWaveformComponent waveform;
    MultiSamplomaticADSRComponent adsr;
    juce::Label volumeVelocityLabel;
    MultiSamplomaticFineSlider volumeVelocitySlider;
    juce::ToggleButton invertVolumeVelocityToggle { "INVERT VELOCITY" };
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
    juce::Label title, subtitle, headers, selectedSlotLabel, adsrLabel, filterLabel, bendLabel, polyphonyLabel, keyZoneLabel, lowKeyLabel, highKeyLabel;
    juce::TextButton selectAllButton { "SELECT ALL" }, invertSelectionButton { "INVERT" }, clearSelectionButton { "CLEAR SELECTION" }, deleteSlotsButton { "DELETE SLOT(S)" };
    void deleteSelectedSlots();
    juce::TextButton undoButton { "UNDO" }, redoButton { "REDO" };
    void refreshUndoButtons();
    juce::ToggleButton oneShotToggle { "ONE-SHOT" };
    juce::ToggleButton loopToggle { "LOOP" };
    juce::Label loopCrossfadeLabel;
    MultiSamplomaticFineSlider loopCrossfadeSlider;
    juce::ToggleButton filterEnable { "FILTER" };
    juce::ToggleButton midiFollowToggle { "MIDI FOLLOW" };
    unsigned int lastSeenMidiTriggerSerial = 0;
    MultiSamplomaticFineSlider pitchBendRangeSlider, lowKeySlider, highKeySlider, lowVelocitySlider, highVelocitySlider;
    juce::Label lowVelocityLabel, highVelocityLabel;
    MultiSamplomaticFineSlider polyphonySlider;
    juce::ComboBox filterModeBox, filterTypeBox;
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
