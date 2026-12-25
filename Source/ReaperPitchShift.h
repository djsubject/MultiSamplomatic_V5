#pragma once
// Minimal declarations for REAPER's host-provided pitch shifters.
//
// IReaperPitchShift and IReaperHostApplication are taken from the REAPER SDK
// (https://github.com/justinfrankel/reaper-sdk), Copyright (C) Cockos Incorporated,
// under its zlib-style licence; see THIRD_PARTY_NOTICES.md. This is an altered,
// reduced version: only what MultiSamplomatic needs is declared, and COM types
// are spelled out so no VST3 SDK header is required. The order of the virtual
// functions is a binary interface and must not change.
#include <JuceHeader.h>
#include <memory>

class IReaperPitchShift
{
public:
    virtual ~IReaperPitchShift() {}
    virtual void set_srate(double srate) = 0;
    virtual void set_nch(int nch) = 0;
    virtual void set_shift(double shift) = 0;
    virtual void set_formant_shift(double shift) = 0;
    virtual void set_tempo(double tempo) = 0;
    virtual void Reset() = 0;
    virtual double* GetBuffer(int size) = 0;
    virtual void BufferDone(int input_filled) = 0;
    virtual void FlushSamples() = 0;
    virtual bool IsReset() = 0;
    virtual int GetSamples(int requested_output, double* buffer) = 0; // returns frames written
    virtual void SetQualityParameter(int parm) = 0; // (mode << 16) + submode
    virtual int Extended(int, void*, void*, void*) { return 0; }
};

// Looks up REAPER's pitch shift API through the VST3 host context. In any other
// host the lookup fails and isAvailable() stays false.
class ReaperPitchShiftApi
{
public:
    ReaperPitchShiftApi() = default;
    ~ReaperPitchShiftApi();
    void connect(Steinberg::FUnknown* hostContext);
    bool isAvailable() const noexcept { return create != nullptr && enumModes != nullptr && enumSubModes != nullptr; }

    // Returns false after the last mode. The name is empty if REAPER lists the mode as unsupported.
    bool getMode(int mode, juce::String& name) const;
    juce::StringArray getSubModes(int mode) const;
    bool isSupported(int quality) const;
    // Current default pitch shift mode of the project this plug-in belongs to, or -1 if unknown.
    int getProjectMode() const;
    std::unique_ptr<IReaperPitchShift> createShifter(int quality, double sampleRate) const;

private:
    IReaperPitchShift* (*create)(int version) = nullptr;
    bool (*enumModes)(int mode, const char** name) = nullptr;
    const char* (*enumSubModes)(int mode, int subMode) = nullptr;
    int (*getProjectConfigOffset)(const char* name, int* size) = nullptr;
    void* (*getProjectConfigAddress)(void* project, int offset) = nullptr;
    struct IReaperHostApplication* host = nullptr;
    JUCE_DECLARE_NON_COPYABLE(ReaperPitchShiftApi)
};
