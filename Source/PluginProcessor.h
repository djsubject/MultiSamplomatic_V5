#pragma once
#include <JuceHeader.h>
#include <array>
#include <bitset>
#include <random>
#include <map>
#include <memory>
#include <algorithm>
#include <deque>
#include <unordered_set>
#include "ReaperPitchShift.h"

class MultiSamplomaticAudioProcessor final : public juce::AudioProcessor,
                                             private juce::VST3ClientExtensions,
                                             private juce::Timer
{
public:
    static constexpr int numSlots = 128;
    static constexpr int numOutputs = 16;
    // Sequential default mapping: slot 1 starts at MIDI note 36 and
    // advances one semitone per slot, wrapping after MIDI note 127.
    // All 128 slots therefore receive one distinct MIDI note (0-127).
    static constexpr int defaultMidiNoteForSlot(int index)
    {
        return (36 + index) % 128;
    }

    struct SampleData
    {
        juce::AudioBuffer<float> audio;
        double sourceRate = 44100.0;
        juce::String path;
    };

    struct Slot
    {
        std::shared_ptr<const SampleData> sample;
        std::atomic<bool> reverse { false };
        std::atomic<bool> keepLength { false }; // transpose with the PITCH MODE shifter instead of resampling
        std::atomic<bool> oneShot { false };
        std::atomic<bool> muted { false }, soloed { false };
        std::atomic<int> chokeGroup { 0 };
        std::atomic<int> rrGroup { 0 };
        std::atomic<bool> loop { false };
        std::atomic<bool> sustainLoop { false };
        std::atomic<float> loopStart { 0.0f }, loopEnd { 1.0f };
        std::atomic<float> loopCrossfadeMs { 0.0f };
        std::atomic<int> lowVelocity { 1 }, highVelocity { 127 };
        std::atomic<float> volumeVelocitySensitivity { 1.0f };
        std::atomic<bool> invertVolumeVelocity { false };
        std::atomic<float> startVelocity { 0.0f }; // 0..1 of START-END that velocity can skip
        std::atomic<int> velocityCurve { 0 }; // 0 linear, 1 soft, 2 hard
        std::atomic<float> gain { 1.0f };
        std::atomic<float> pan { 0.0f };
        std::atomic<float> pitch { 0.0f }; // semitones
        std::atomic<float> bendRange { 2.0f }; // per-slot MIDI pitch bend range, semitones in either direction
        std::atomic<int> output { 0 };
        std::atomic<int> midiNote { 60 }; // root key (legacy single-note mapping)
        std::atomic<int> lowKey { 60 };
        std::atomic<int> highKey { 60 };
        std::atomic<float> start { 0.0f };
        std::atomic<float> end { 1.0f };
        std::atomic<float> attack { 0.005f };
        std::atomic<float> decay { 0.080f };
        std::atomic<float> sustain { 0.85f };
        std::atomic<float> release { 0.120f };
        std::atomic<int> cutoffCC { -1 }, resonanceCC { -1 };
        std::atomic<int> cutoffRange { 10100 }, resonanceRange { 10100 };
        std::atomic<bool> filterEnabled { false };
        std::atomic<float> filterCutoff { 12000.0f };
        std::atomic<float> filterResonance { 0.707f };
        std::atomic<int> filterType { 0 }; // 0 low-pass, 1 high-pass, 2 band-pass, 3 notch
        // Filter envelope: moves this slot's cutoff by up to filterEnvAmount octaves.
        std::atomic<float> filterEnvAmount { 0.0f }; // -8..+8, 0 = off
        std::atomic<float> filterEnvVelocity { 0.0f }; // 0..1, how much velocity scales the amount
        std::atomic<float> filterAttack { 0.005f }, filterDecay { 0.200f }, filterSustain { 0.0f }, filterRelease { 0.200f };
        std::atomic<int> polyphony { 64 }; // maximum simultaneous voices for this sample slot
    };

    MultiSamplomaticAudioProcessor();
    ~MultiSamplomaticAudioProcessor() override { stopTimer(); }

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "MultiSamplomatic V5"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    juce::VST3ClientExtensions* getVST3ClientExtensions() override { return this; }

    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

    bool loadSample(int slot, const juce::File& file);
    void applyEmbeddedWaveLoop(int slot, const juce::File& file);
    bool locateMissingSamples(const juce::String& originalPath, const juce::File& file, bool recordUndo = true, int onlySlot = -1);
    juce::String audioFileWildcard() const { return formatManager.getWildcardForAllFormats(); }
    void assignNextAvailableKey(int slot);
    bool hasSlotBeenAssigned(int slot) const { return slot >= 0 && slot < numSlots && slotWasAssigned[(size_t)slot].load(); }
    bool importSampleWithTrim(int slot, const juce::File& file, double startSeconds, double endSeconds);
    bool requestAudition(int slot);
    void releaseAudition() noexcept { heldAuditionSlot.store(-1); }
    // GUI publishes a single held key; audio thread owns all voices.
    std::atomic<int> keyboardRequest { 0 }; // 0 = released; otherwise 1 + note*128 + velocity
    std::array<std::atomic<int>, 17> rrMode {};
    std::array<std::atomic<unsigned int>, 128> heldMidiKeys {};
    std::atomic<int> heldKeyboardNote { -1 };
    void clearSample(int slot);
    int duplicateZone(int source, int low, int root, int high, int vlo, int vhi);
    bool deleteSlots(const std::array<bool, numSlots>& remove);
    Slot& getSlot(int i) { return slots[(size_t) juce::jlimit(0, numSlots - 1, i)]; }
    const Slot& getSlot(int i) const { return slots[(size_t) juce::jlimit(0, numSlots - 1, i)]; }
    juce::String getSampleName(int i) const;
    bool isSampleMissing(int i) const;
    juce::String getSamplePath(int i) const;
    bool saveKitToFile(const juce::File& file) const;
    juce::Result savePortableKit(const juce::File& parent, juce::File& savedKit, int& missing);
    int loadKitFromFile(const juce::File& file); // returns number of missing sample files, or -1 on failure
    std::atomic<int> globalCutoffCC { -1 }, globalResonanceCC { -1 };
    std::atomic<int> globalCutoffRange { 10100 }, globalResonanceRange { 10100 };
    std::array<std::atomic<int>, 120> ccValues {};
    std::atomic<int> lastFilterCC { -1 };
    std::atomic<unsigned> filterCCSerial { 0 }, filterChangeSerial { 0 };
    std::atomic<float> masterVolume { 1.0f }, masterPan { 0.0f }; // normalized volume, bipolar balance
    std::atomic<bool> globalFilterMode { false }; // false = per sample, true = all samples
    std::atomic<bool> globalFilterEnabled { false };
    std::atomic<int> globalFilterType { 0 };
    std::atomic<float> globalFilterCutoff { 12000.0f };
    std::atomic<float> globalFilterResonance { 0.707f };
    std::atomic<float> pitchBendRange { 24.0f }; // semitones in either direction; 0 disables pitch bend
    // How notes are transposed: classicPitchMode resamples (pitch and length change together);
    // projectPitchMode follows the REAPER project's default pitch shift mode; any other value is
    // a REAPER pitch shifter, (mode << 16) + submode. REAPER's pitch shifters keep the length.
    // A mode this host cannot provide is remembered but plays as classic.
    static constexpr int classicPitchMode = -1, projectPitchMode = -2;
    int getPitchMode() const noexcept { return pitchMode.load(); }
    int getActivePitchMode() const noexcept { return activePitchMode.load(); } // what is really used: classic or a pitch shifter
    void setPitchMode(int mode);
    const ReaperPitchShiftApi& getReaperPitchShift() const noexcept { return reaperPitchShift; }
    std::atomic<bool> midiFollowSelection { true }; // MIDI notes select their corresponding GUI lane
    std::atomic<int> lastMidiTriggeredSlot { -1 };
    std::atomic<unsigned int> midiTriggerSerial { 0 };
    std::array<std::atomic<bool>, numSlots> activeSlotVoices {};
    // Waveform playback line: the editor picks the slot, the audio thread reports how
    // far through the sample (0..1) that slot's newest voice is, or -1 when silent.
    std::atomic<int> playheadSlot { -1 };
    std::atomic<float> playheadPosition { -1.0f };
    // Number of visible lanes, including one spare empty lane (max 128).
    std::atomic<int> laneCount { 1 };
    std::atomic<bool> mappingOpen { false };
    std::atomic<int> mappingHeight { 240 };
    std::atomic<float> mappingSpan { 128.0f }, mappingStart { 0.0f };
    std::atomic<bool> mappingFollow { true };
    std::atomic<bool> waveformAutoZoom { false };
    std::atomic<bool> waveformSnapZero { false };
    struct WaveformView { double start = 0.0, width = 1.0; };
    WaveformView getWaveformView(const juce::String& path) const;
    void rememberWaveformView(const juce::String& path, double start, double width);
    std::atomic<unsigned> waveformViewRevision { 0 };
    std::array<std::atomic<bool>, numSlots> slotWasAssigned {};
    // Session-local, RAM-bounded undo/redo. Audio is retained through shared_ptrs,
    // so a replaced sample remains available while its history entry exists.
    void recordUndoState();
    void recordMasterUndoState(int target);
    void editMasterFromUI(int target, float value);
    void editSlotMixFromUI(int index, bool pan, float value);
    void editSlotFilterFromUI(int index, bool resonance, float value);
    void editGlobalFilterFromUI(bool resonance, float value);
    bool undo();
    bool redo();
    bool canUndo() const { return !undoHistory.empty(); }
    bool canRedo() const { return !redoHistory.empty(); }
    void notifyStateChanged() { updateHostDisplay(juce::AudioProcessorListener::ChangeDetails().withNonParameterStateChanged(true)); }

private:
    mutable juce::CriticalSection waveformViewLock;
    std::map<juce::String, WaveformView> waveformViews;
    juce::AudioProcessorParameter* masterVolumeParameter = nullptr;
    juce::AudioProcessorParameter* masterPanParameter = nullptr;
    juce::AudioProcessorParameter* globalFrequencyParameter = nullptr;
    juce::AudioProcessorParameter* globalQParameter = nullptr;
    std::array<juce::AudioProcessorParameter*, numSlots> slotVolumeParameters {}, slotPanParameters {};
    std::array<juce::AudioProcessorParameter*, numSlots> slotFrequencyParameters {}, slotQParameters {};
    struct Voice
    {
        // The audio this note started with, so a replaced sample can fade out.
        std::shared_ptr<const SampleData> sample;
        bool active = false;
        int slot = -1;
        double position = 0.0;
        bool hasLooped = false; // interpolation may then wrap across both loop edges
        double increment = 1.0;
        double baseIncrement = 1.0;
        int midiChannel = 1;
        int triggeredNote = -1;
        bool keyboardVoice = false;
        bool auditionVoice = false;
        float cachedCutoff = -1.0f, cachedResonance = -1.0f;
        int cachedFilterType = -1;
        int filterTick = 0;
        float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f, a1 = 0.0f, a2 = 0.0f;
        float appliedCutoff = -1.0f; // cutoff after the filter envelope
        float filterEnvelope = 0.0f, filterReleaseStep = 0.0f;
        int filterStage = 1; // 1 attack, 2 decay, 3 sustain, 4 release
        float z1L = 0.0f, z2L = 0.0f, z1R = 0.0f, z2R = 0.0f;
        int age = 0;
        float smoothedGain = 1.0f, smoothedPan = 0.0f;
        float velocity = 1.0f;
        float minimumAttack = 0.0f; // click protection when starting mid-waveform
        float envelope = 0.0f;
        float releaseStep = 0.0f;
        int terminationRemaining = 0, terminationTotal = 0;
        int stage = 0; // 0 off, 1 attack, 2 decay, 3 sustain, 4 release
        bool heldByPedal = false; // key is up, waiting for the sustain pedal
        // Length-preserving playback: position runs at the original speed and pitchRatio
        // is applied by this voice's entry in pitchShifters.
        bool keepsLength = false;
        double sourceStep = 1.0;
        double pitchRatio = 1.0;
        bool shifting = false;
        float shiftMix = 1.0f;
    };

    // Reads ahead of its voice so that the shifter's latency is never heard.
    struct PitchShifter
    {
        std::unique_ptr<IReaperPitchShift> engine;
        double readPosition = 0.0;
        double ratio = 1.0;
        int next = 0, available = 0;
        std::array<double, 64> frames {}; // interleaved stereo
    };

    struct PlaybackRegion
    {
        int first = 0, last = 1, loopFirst = 0, loopLast = 1;
        double fade = 0.0;
        bool looping = false, crossfading = false, reverse = false;
    };

    struct SlotSnapshot
    {
        std::shared_ptr<const SampleData> sample;
        bool assigned = false, reverse = false, filterEnabled = false, oneShot = false, loop = false;
        bool muted = false, soloed = false, keepLength = false;
        int chokeGroup = 0;
        int rrGroup = 0;
        bool sustainLoop = false;
        float loopStart = 0.0f, loopEnd = 1.0f;
        float loopCrossfadeMs = 0.0f;
        int lowVelocity = 1, highVelocity = 127;
        float volumeVelocitySensitivity = 1.0f;
        bool invertVolumeVelocity = false;
        float startVelocity = 0.0f;
        int velocityCurve = 0;
        float gain = 1.0f, pan = 0.0f, pitch = 0.0f, bendRange = 24.0f;
        int output = 0, midiNote = 60, lowKey = 60, highKey = 60, filterType = 0, polyphony = 64;
        float start = 0.0f, end = 1.0f, attack = 0.005f, decay = 0.080f, sustain = 0.85f, release = 0.120f;
        float filterCutoff = 12000.0f, filterResonance = 0.707f;
        float filterEnvAmount = 0.0f, filterEnvVelocity = 0.0f;
        float filterAttack = 0.005f, filterDecay = 0.200f, filterSustain = 0.0f, filterRelease = 0.200f;
        int cutoffCC = -1, resonanceCC = -1;
        int cutoffRange = 10100, resonanceRange = 10100;
    };
    struct UndoSnapshot
    {
        int masterTarget = 0; // 0: regular snapshot, 1: volume, 2: pan
        float masterValue = 0.0f;
        std::array<SlotSnapshot, numSlots> slots;
        std::array<int, 17> rrModes {};
        int laneCount = 1;
        bool globalFilterMode = false, globalFilterEnabled = false, midiFollowSelection = true;
        int globalFilterType = 0, globalCutoffCC = -1, globalResonanceCC = -1;
        int globalCutoffRange = 10100, globalResonanceRange = 10100;
        float globalFilterCutoff = 12000.0f, globalFilterResonance = 0.707f, pitchBendRange = 24.0f;
        int pitchMode = classicPitchMode;
    };
    UndoSnapshot makeUndoSnapshot() const;
    void restoreUndoSnapshot(const UndoSnapshot& snapshot);
    void pruneUndoHistoryMemory();
    std::deque<UndoSnapshot> undoHistory, redoHistory;
    static constexpr size_t maxUndoSteps = 20;
    static constexpr size_t maxUndoRetainedAudioBytes = 256u * 1024u * 1024u;
    std::array<Slot, numSlots> slots;
    std::array<Voice, 64> voices;
    // Every change of a slot's audio goes through publishSample. Removed audio is
    // parked here and only ever freed away from the audio thread.
    void publishSample(int slot, std::shared_ptr<const SampleData> next);
    std::vector<std::shared_ptr<const SampleData>> retiredSamples;
    using PitchShifters = std::array<PitchShifter, 64>; // one per voice
    std::unique_ptr<PitchShifters> pitchShifters; // null while playing classic; swapped under the callback lock
    std::atomic<int> pitchMode { classicPitchMode };
    ReaperPitchShiftApi reaperPitchShift;
    std::atomic<int> activePitchMode { classicPitchMode };
    double preparedPitchRate = 0.0;
    juce::CriticalSection pitchShifterUpdateLock; // always taken before the callback lock
    void timerCallback() override { updatePitchShifters(); } // notices changes of the project's default mode
    void setIHostApplication(Steinberg::FUnknown* host) override;
    void updatePitchShifters();
    void applyVoiceBend(Voice& voice, double bendRatio);
    static void readSourceFrame(const SampleData& sample, const PlaybackRegion& region, double& position, double step, float& left, float& right);
    void readPitchShiftedFrame(Voice& voice, const SampleData& sample, const PlaybackRegion& region, float& left, float& right);
    juce::AudioFormatManager formatManager;
    float smoothedMasterGain = 1.0f, smoothedMasterPan = 0.0f;
    double currentSampleRate = 44100.0;
    int ageCounter = 0;
    std::atomic<int> pendingAuditionSlot { -1 };
    std::atomic<int> heldAuditionSlot { -1 };
    std::array<std::atomic<int>, 16> pitchWheelValues; // 0..16383, centre 8192

    std::array<std::atomic<int>, 17> rrNextSlot {};
    std::array<int, 17> rrLastSlot {}, rrActiveMode {};
    std::array<std::bitset<numSlots>, 17> rrPlayed {};
    std::mt19937 rrRandom { std::random_device{}() };
    void resetRRHistory();
    int lastKeyboardRequest = 0;
    void chokeVoices(unsigned int groups);
    std::array<bool, numSlots> audibleSlots() const;
    void triggerMappedNote(int note, int velocity, int channel, bool keyboardVoice);
    void startVoice(int slot, float velocity, int midiChannel = 1, int triggeredNote = -1, bool keyboardVoice = false, bool auditionVoice = false);
    void releaseVoicesForNote(int note, int midiChannel, bool keyboardVoice = false);
    void releaseVoice(Voice& voice);
    void releasePedalVoices(int midiChannel);
    std::array<bool, 16> sustainPedalDown {}; // CC64 per channel; audio thread only
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MultiSamplomaticAudioProcessor)
};
