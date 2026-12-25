#include "ReaperPitchShift.h"

namespace
{
constexpr int pitchShiftApiVersion = 0x14; // REAPER_PITCHSHIFT_API_VER

#if JUCE_WINDOWS
 #define MULTISAMPL_COM_CALL __stdcall
#else
 #define MULTISAMPL_COM_CALL
#endif

// 79655E36-77EE4267-A573FEF7-4912C27C, in the VST3 SDK's per-platform byte order.
constexpr unsigned char reaperHostApplicationIid[16] =
#if JUCE_WINDOWS
    { 0x36, 0x5E, 0x65, 0x79, 0xEE, 0x77, 0x67, 0x42, 0xA5, 0x73, 0xFE, 0xF7, 0x49, 0x12, 0xC2, 0x7C };
#else
    { 0x79, 0x65, 0x5E, 0x36, 0x77, 0xEE, 0x42, 0x67, 0xA5, 0x73, 0xFE, 0xF7, 0x49, 0x12, 0xC2, 0x7C };
#endif
}

// Binary-compatible view of REAPER's IReaperHostApplication (derived from FUnknown).
struct IReaperHostApplication
{
    virtual juce::int32 MULTISAMPL_COM_CALL queryInterface(const char* iid, void** object) = 0;
    virtual juce::uint32 MULTISAMPL_COM_CALL addRef() = 0;
    virtual juce::uint32 MULTISAMPL_COM_CALL release() = 0;
    virtual void* MULTISAMPL_COM_CALL getReaperApi(const char* functionName) = 0;
    virtual void* MULTISAMPL_COM_CALL getReaperParent(juce::uint32 what) = 0; // 3: project
};

ReaperPitchShiftApi::~ReaperPitchShiftApi()
{
    if (host != nullptr) host->release();
}

void ReaperPitchShiftApi::connect(Steinberg::FUnknown* hostContext)
{
    if (host != nullptr) host->release();
    host = nullptr;
    create = nullptr; enumModes = nullptr; enumSubModes = nullptr;
    getProjectConfigOffset = nullptr; getProjectConfigAddress = nullptr;
    if (hostContext == nullptr) return;
    void* object = nullptr;
    // Every COM-style interface starts with the three FUnknown functions.
    auto* unknown = reinterpret_cast<IReaperHostApplication*>(hostContext);
    if (unknown->queryInterface(reinterpret_cast<const char*>(reaperHostApplicationIid), &object) != 0 || object == nullptr)
        return;
    host = static_cast<IReaperHostApplication*>(object); // already retained by queryInterface
    create = reinterpret_cast<decltype(create)>(host->getReaperApi("ReaperGetPitchShiftAPI"));
    enumModes = reinterpret_cast<decltype(enumModes)>(host->getReaperApi("EnumPitchShiftModes"));
    enumSubModes = reinterpret_cast<decltype(enumSubModes)>(host->getReaperApi("EnumPitchShiftSubModes"));
    getProjectConfigOffset = reinterpret_cast<decltype(getProjectConfigOffset)>(host->getReaperApi("projectconfig_var_getoffs"));
    getProjectConfigAddress = reinterpret_cast<decltype(getProjectConfigAddress)>(host->getReaperApi("projectconfig_var_addr"));
}

bool ReaperPitchShiftApi::getMode(int mode, juce::String& name) const
{
    const char* text = nullptr;
    if (!isAvailable() || !enumModes(mode, &text)) return false;
    name = text != nullptr ? juce::String::fromUTF8(text) : juce::String();
    return true;
}

juce::StringArray ReaperPitchShiftApi::getSubModes(int mode) const
{
    juce::StringArray names;
    if (isAvailable())
        while (const char* text = enumSubModes(mode, names.size()))
            names.add(juce::String::fromUTF8(text));
    return names;
}

bool ReaperPitchShiftApi::isSupported(int quality) const
{
    juce::String name;
    return quality >= 0 && getMode(quality >> 16, name) && name.isNotEmpty()
        && enumSubModes(quality >> 16, quality & 0xffff) != nullptr;
}

int ReaperPitchShiftApi::getProjectMode() const
{
    if (getProjectConfigOffset == nullptr || getProjectConfigAddress == nullptr) return -1;
    int size = 0;
    const int offset = getProjectConfigOffset("defpitchcfg", &size);
    if (offset == 0 || size != (int)sizeof(int)) return -1;
    const auto* value = static_cast<const int*>(getProjectConfigAddress(host->getReaperParent(3), offset));
    return value != nullptr ? *value : -1;
}

std::unique_ptr<IReaperPitchShift> ReaperPitchShiftApi::createShifter(int quality, double sampleRate) const
{
    if (!isAvailable()) return {};
    std::unique_ptr<IReaperPitchShift> shifter(create(pitchShiftApiVersion));
    if (shifter != nullptr)
    {
        shifter->set_srate(sampleRate);
        shifter->set_nch(2);
        shifter->SetQualityParameter(quality);
        shifter->set_tempo(1.0);
        shifter->set_shift(1.0);
    }
    return shifter;
}
