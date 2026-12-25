#include "Names.h"

namespace ui
{
namespace
{
    constexpr float measuredSize = 12.0f;

    struct CharacterWidths
    {
        explicit CharacterWidths(const juce::Font& f)
        {
            for (int i = 0; i < 128; ++i)
                widths[(size_t)i] = i < 32 ? 0.0f : juce::GlyphArrangement::getStringWidth(f, juce::String::charToString((juce::juce_wchar)i));
        }
        std::array<float, 128> widths;
    };
}

juce::String noteName(int note) { return juce::MidiMessage::getMidiNoteName(note, true, true, 4); }

float textWidth(const juce::String& text, float size, bool semiBold)
{
    static const CharacterWidths regular(font(measuredSize)), bold(font(measuredSize, true));
    const auto& widths = (semiBold ? bold : regular).widths;
    float w = 0.0f;
    for (auto p = text.getCharPointer(); !p.isEmpty();) { const auto c = p.getAndAdvance(); w += widths[c < 128 ? (size_t)c : (size_t)'m']; }
    return w * size / measuredSize;
}

juce::String shortened(const juce::String& name, float width, float size, bool semiBold)
{
    if (textWidth(name, size, semiBold) <= width) return name;
    const auto dots = juce::String::charToString(0x2026);
    int left = name.length() / 2, right = left;
    juce::String result = name;
    while (left > 0 || right < name.length())
    {
        result = name.substring(0, left) + dots + name.substring(right);
        if (textWidth(result, size, semiBold) <= width) break;
        if (left > 0 && left >= name.length() - right) --left; else ++right;
    }
    return result;
}
}
