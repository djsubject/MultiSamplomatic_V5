#include "Values.h"
#include "Names.h"
#include <cmath>

namespace ui
{
namespace
{
    juce::String signedText(double v, int decimals)
    {
        const double unit = std::pow(10.0, decimals), rounded = std::round(v * unit) / unit;
        if (juce::exactlyEqual(rounded, 0.0)) return juce::String(0.0, decimals);
        return (rounded > 0.0 ? "+" : "") + juce::String(rounded, decimals);
    }

    // "-6,5 dB" and "+3 st" are numbers with something around them.
    std::optional<double> number(juce::String text)
    {
        text = text.replaceCharacter(',', '.').replaceCharacter((juce::juce_wchar)0x2212, '-').retainCharacters("0123456789.-");
        if (!text.containsAnyOf("0123456789")) return {};
        return text.getDoubleValue();
    }

    std::optional<double> note(const juce::String& typed) // "C3", "f#2", "Bb1" or a MIDI number
    {
        const auto text = typed.trim().toLowerCase();
        const int letter = juce::String("c d ef g a bh").indexOfChar(text[0]);
        if (text.isEmpty() || text[0] == ' ' || letter < 0) return number(text);
        const int key = letter == 12 ? 11 : letter; // H is the German B
        auto rest = text.substring(1);
        int shift = 0;
        if (rest.startsWithChar('#')) shift = 1; else if (rest.startsWithChar('b')) shift = -1;
        if (shift != 0) rest = rest.substring(1);
        if (rest.isEmpty() || !rest.containsOnly("-0123456789")) return {};
        return 12 * (rest.getIntValue() + 1) + key + shift;
    }
}

juce::String nameOf(Value v)
{
    switch (v)
    {
        case Value::level:        return "Level";
        case Value::pan:          return "Pan";
        case Value::pitch:        return "Pitch";
        case Value::velocity:     return "Velocity";
        case Value::attack:       return "Attack";
        case Value::decay:        return "Decay";
        case Value::sustain:      return "Sustain";
        case Value::release:      return "Release";
        case Value::cutoff:       return "Cutoff";
        case Value::resonance:    return "Resonance";
        case Value::crossfade:    return "Loop crossfade";
        case Value::bend:         return "Pitch bend range";
        case Value::voices:       return "Voices";
        case Value::output:       return "Output";
        case Value::choke:        return "Choke group";
        case Value::robin:        return "Round robin group";
        case Value::lowKey:       return "Lowest key";
        case Value::highKey:      return "Highest key";
        case Value::root:         return "Root key";
        case Value::lowVelocity:  return "Lowest velocity";
        case Value::highVelocity: return "Highest velocity";
        case Value::count:        break;
    }
    return {};
}

juce::String textOf(Value v, double x)
{
    const auto whole = juce::String(juce::roundToInt(x));
    switch (v)
    {
        case Value::level:   return x < 0.001 ? "-" + juce::String::charToString(0x221e) + " dB" : signedText(20.0 * std::log10(x), 1) + " dB";
        case Value::pan:     { const int n = juce::roundToInt(100.0 * x); return n == 0 ? "Centre" : (n < 0 ? "L " : "R ") + juce::String(std::abs(n)); }
        case Value::pitch:   return signedText(x, std::abs(x - std::round(x)) < 0.005 ? 0 : 2) + " st";
        case Value::velocity:
        case Value::sustain: return juce::String(juce::roundToInt(100.0 * x)) + " %";
        case Value::bend:    return x <= 0.0 ? juce::String("Off") : juce::String::charToString(0x00b1) + juce::String(std::round(x * 100.0) / 100.0) + " st";
        case Value::choke:
        case Value::robin:   return x < 1.0 ? juce::String("Off") : whole;
        case Value::lowKey:
        case Value::highKey:
        case Value::root:    return noteName(juce::roundToInt(x));
        case Value::voices:
        case Value::output:
        case Value::lowVelocity:
        case Value::highVelocity: return whole;
        case Value::attack: case Value::decay: case Value::release: case Value::cutoff: case Value::resonance: case Value::crossfade: case Value::count: break;
    }
    return juce::String(x, 2);
}

std::optional<double> fromText(Value v, const juce::String& typed)
{
    const auto n = number(typed);
    switch (v)
    {
        case Value::level:
            if (typed.containsIgnoreCase("inf") || typed.containsChar((juce::juce_wchar)0x221e)) return 0.0;
            return n ? std::optional(std::pow(10.0, *n / 20.0)) : n;
        case Value::pan: // "L 30", "30 L", "-30" or "30"
            if (typed.trim().startsWithIgnoreCase("c")) return 0.0;
            return n ? std::optional((typed.containsAnyOf("lL") ? -std::abs(*n) : *n) / 100.0) : n;
        case Value::velocity:
        case Value::sustain: return n ? std::optional(*n / 100.0) : n;
        case Value::bend:
        case Value::choke:
        case Value::robin:   return typed.trim().equalsIgnoreCase("off") ? 0.0 : n;
        case Value::lowKey:
        case Value::highKey:
        case Value::root:    return note(typed);
        default:             return n;
    }
}
}
