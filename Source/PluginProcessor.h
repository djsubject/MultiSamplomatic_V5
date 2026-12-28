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

// Envelope curves, -1 to 1: 0 is a straight line, above 0 bows the line upwards.
// Shared by the audio engine and the envelope drawing so they always agree.
namespace EnvCurve
{
    inline float bend(float x, float m) noexcept { return x / (x + (1.0f - x) * m); }
    inline float slope(float curve) noexcept { return curve >= 0.0f ? 1.0f + 15.0f * curve : 1.0f / (1.0f - 15.0f * curve); }
    // Each takes the straight-line position (0 to 1) and returns the curved level.
    inline float attack(float level, float curve) noexcept { return bend(juce::jlimit(0.0f, 1.0f, level), slope(-curve)); }
    inline float decay(float progress, float sustain, float curve) noexcept
    { return 1.0f - (1.0f - sustain) * bend(juce::jlimit(0.0f, 1.0f, progress), slope(curve)); }
    inline float release(float remaining, float curve) noexcept // fraction of the starting level
    { return 1.0f - bend(juce::jlimit(0.0f, 1.0f, 1.0f - remaining), slope(curve)); }
}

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
        juce::Time modified;     // with fileSize: tells whether the file has changed since it was read
        juce::int64 fileSize = 0;
        std::vector<float> peaks; // loudest value in each block of peakBlock frames, for NORMALISE
        static constexpr int peakBlock = 256;
        // The boost (or cut) that brings the loudest peak between two frames to full level.
        // Never more than 24 dB, so near-silent audio is not turned into loud noise.
        float normaliseGain(int first, int last) const
        {
            float peak = 0.0f;
            for (int i = juce::jmax(0, first / peakBlock); i < (int)peaks.size() && i * peakBlock < last; ++i)
                peak = juce::jmax(peak, peaks[(size_t)i]);
            return peak > 0.0f ? juce::jmin(16.0f, 1.0f / peak) : 1.0f;
        }
    };

    struct Slot
    {
        std::shared_ptr<const SampleData> sample;
        std::atomic<bool> reverse { false };
        std::atomic<bool> normalise { false }; // play the trimmed region at full level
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
        std::atomic<float> attackCurve { 0.0f }, decayCurve { 0.0f }, releaseCurve { 0.0f };
        std::atomic<float> filterAttackCurve { 0.0f }, filterDecayCurve { 0.0f }, filterReleaseCurve { 0.0f };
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
        std::atomic<int> playMode { 0 }; // 0 poly, 1 mono, 2 legato
        std::atomic<float> glideMs { 0.0f }; // mono and legato: slide time between notes
        std::atomic<bool> glideAlways { false }; // also slide from the last note after its key was lifted
        std::atomic<float> speed { 1.0f }; // time stretch: 2 is twice as fast, pitch unchanged (needs a shifter)
    };

    MultiSamplomaticAudioProcessor();
    ~MultiSamplomaticAudioProcessor() override { stopTimer(); }

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    // Sample names for the host's piano roll keys.
    std::optional<juce::String> getNameForMidiNoteNumber(int note, int midiChannel) override;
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
    // "Stop all" button: handled on the audio thread at the start of the next block.
    void stopAllNotes() noexcept { stopAllRequested.store(true); }
    // Item settings carried over by "Keep settings" on import from REAPER.
    void applyReaperSettings(int index, double playRate, double pitch, bool preservePitch);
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
    // Off (default): a KEEP LENGTH note uses its pitch shifter from the very first sample.
    // On: the shifter's start-up is spread over several blocks to save CPU, and the note
    // starts resampled, so its beginning is not length-preserved.
    std::atomic<bool> lowCpuStart { false };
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
        double bendRatio = 1.0;
        double glideSemitones = 0.0, glideStep = 0.0; // distance still to slide, and per frame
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
        float normaliseGain = 1.0f;
        float velocity = 1.0f;
        float minimumAttack = 0.0f; // click protection when starting mid-waveform
        float envelope = 0.0f;
        float releaseStep = 0.0f;
        // What is actually heard: the envelopes above run straight and are bent into these.
        float level = 0.0f, releaseStart = -1.0f, releaseFrom = 0.0f;
        float filterLevel = 0.0f, filterReleaseStart = 0.0f, filterReleaseFrom = 0.0f;
        int terminationRemaining = 0, terminationTotal = 0;
        int stage = 0; // 0 off, 1 attack, 2 decay, 3 sustain, 4 release
        bool heldByPedal = false; // key is up, waiting for the sustain pedal
        // Length-preserving playback: position runs at the original speed and pitchRatio
        // is applied by this voice's entry in pitchShifters.
        bool keepsLength = false;
        double sourceStep = 1.0;
        double pitchRatio = 1.0;
        // idle: untransposed so far; priming: plays resampled while its shifter catches up.
        enum class ShifterState { idle, priming, running };
        ShifterState shifterState = ShifterState::idle;
        int shifter = -1;       // index in pitchShifters
        int shifterLag = 0;     // frames played since priming began
        double directPosition = 0.0; // position of the resampled signal
        bool playedDirect = false;
        float shiftMix = 0.0f;  // 0 resampled, 1 pitch shifter
    };

    // How far the start of a pitch shifter may be moved to align it with the resampled signal.
    static constexpr int maxAlignment = 480, alignmentWindow = 480;
    static constexpr int maxPrimingFrames = 1 << 17, maxLiveFeed = 1 << 13;
    // REAPER's engines need up to 8 MB each, so only this many are kept ready for live playback.
    static constexpr size_t maxLiveShifters = 16;

    // Reads ahead of its voice so that the shifter's latency is never heard.
    struct PitchShifter
    {
        std::unique_ptr<IReaperPitchShift> engine;
        bool warm = false;
        double readPosition = 0.0;
        double ratio = 1.0;
        int next = 0, available = 0;
        std::array<double, 64> frames {}; // interleaved stereo
        // Most recent output while priming, addressed by the number of frames since the start.
        int primed = 0, produced = 0, consumed = 0;
        std::array<float, 2048 * 2> recent {};
        float& history(int frame, int channel) { return recent[(size_t)(2 * (frame & 2047) + channel)]; }
        void push(float l, float r) { history(produced, 0) = l; history(produced, 1) = r; ++produced; }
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
        int playMode = 0;
        float glideMs = 0.0f;
        bool glideAlways = false;
        float speed = 1.0f;
        bool normalise = false;
        float start = 0.0f, end = 1.0f, attack = 0.005f, decay = 0.080f, sustain = 0.85f, release = 0.120f;
        float attackCurve = 0.0f, decayCurve = 0.0f, releaseCurve = 0.0f, filterAttackCurve = 0.0f, filterDecayCurve = 0.0f, filterReleaseCurve = 0.0f;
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
    // Slots that use the same, unchanged file share one copy of its audio.
    std::shared_ptr<const SampleData> readSample(const juce::File& file);
    std::vector<std::shared_ptr<const SampleData>> retiredSamples;
    using PitchShifters = std::array<PitchShifter, 64>; // shared by the voices
    std::unique_ptr<PitchShifters> pitchShifters; // null while playing classic; swapped under the callback lock
    std::atomic<int> pitchMode { classicPitchMode };
    ReaperPitchShiftApi reaperPitchShift;
    std::atomic<int> activePitchMode { classicPitchMode };
    int preparedPitchMode = classicPitchMode; // differs from the active mode if REAPER could not create it
    double preparedPitchRate = 0.0;
    juce::CriticalSection pitchShifterUpdateLock; // always taken before the callback lock
    void timerCallback() override { updatePitchShifters(); } // notices changes of the project's default mode
    void setIHostApplication(Steinberg::FUnknown* host) override;
    void updatePitchShifters();
    void applyVoiceBend(Voice& voice, double bendRatio);
    static void readSourceFrame(const SampleData& sample, const PlaybackRegion& region, double& position, double step, float& left, float& right);
    int shifterFramesFed = 0; // in the current block
    int feedPitchShifter(Voice& voice, const SampleData& sample, const PlaybackRegion& region, int maxFrames);
    bool acquirePitchShifter(Voice& voice);
    void continueResampled(Voice& voice);
    void primePitchShifters(int blockFrames);
    // Whether shifters are started at once, whatever that costs.
    bool startShiftersAtOnce() const noexcept { return isNonRealtime() || !lowCpuStart.load(); }
    static PlaybackRegion playbackRegion(const Voice& voice, const Slot& slot, const SampleData& sample);
    void joinPitchShifter(Voice& voice, const SampleData& sample, const PlaybackRegion& region);
    void readPitchShiftedFrame(Voice& voice, const SampleData& sample, const PlaybackRegion& region, float& left, float& right);
    juce::AudioFormatManager formatManager;
    float smoothedMasterGain = 1.0f, smoothedMasterPan = 0.0f;
    double currentSampleRate = 44100.0;
    int ageCounter = 0;
    std::atomic<int> pendingAuditionSlot { -1 };
    std::atomic<bool> stopAllRequested { false };
    std::atomic<int> heldAuditionSlot { -1 };
    std::array<std::atomic<int>, 16> pitchWheelValues; // 0..16383, centre 8192

    std::array<std::atomic<int>, 17> rrNextSlot {};
    std::array<int, 17> rrLastSlot {}, rrActiveMode {};
    std::array<std::bitset<numSlots>, 17> rrPlayed {};
    std::mt19937 rrRandom { std::random_device{}() };
    void resetRRHistory();
    int lastKeyboardRequest = 0;
    void chokeVoices(unsigned int groups, const std::bitset<numSlots>& spare = {});
    // Mono and Legato slots remember the keys still held, newest last. Audio thread only.
    struct HeldNote { int note = -1, channel = 1; bool keyboard = false; float velocity = 0.0f; };
    struct HeldNotes
    {
        std::array<HeldNote, 16> notes {};
        int size = 0;
        int lastNote = -1; // the last note started, for "glide every note"
        bool remove(int note, int channel, bool keyboard)
        {
            for (int i = 0; i < size; ++i)
                if (notes[(size_t)i].note == note && notes[(size_t)i].channel == channel && notes[(size_t)i].keyboard == keyboard)
                {
                    for (int j = i; j + 1 < size; ++j) notes[(size_t)j] = notes[(size_t)j + 1];
                    --size;
                    return true;
                }
            return false;
        }
        void push(const HeldNote& held)
        {
            remove(held.note, held.channel, held.keyboard);
            if (size == (int)notes.size()) remove(notes[0].note, notes[0].channel, notes[0].keyboard);
            notes[(size_t)size++] = held;
        }
    };
    std::array<HeldNotes, numSlots> heldNotes {};
    void clearHeldNotes() noexcept { for (auto& held : heldNotes) { held.size = 0; held.lastNote = -1; } }
    std::array<bool, numSlots> audibleSlots() const;
    void triggerMappedNote(int note, int velocity, int channel, bool keyboardVoice);
    void startVoice(int slot, float velocity, int midiChannel = 1, int triggeredNote = -1, bool keyboardVoice = false, bool auditionVoice = false);
    void releaseVoicesForNote(int note, int midiChannel, bool keyboardVoice = false);
    void releaseVoice(Voice& voice);
    void releasePedalVoices(int midiChannel);
    std::array<bool, 16> sustainPedalDown {}; // CC64 per channel; audio thread only
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MultiSamplomaticAudioProcessor)
};
