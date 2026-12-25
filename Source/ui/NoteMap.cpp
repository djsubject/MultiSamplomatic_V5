#include "NoteMap.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <set>

namespace ui::notes
{
namespace
{
    using Char = juce::juce_wchar;
    constexpr Char sharpSign = 0x266f, flatSign = 0x266d;

    bool isDigit(Char c) { return c >= '0' && c <= '9'; }
    bool isLatin(Char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

    template <typename T> size_t countDifferent(const std::vector<T>& values) { return std::set<T>(values.begin(), values.end()).size(); }

    // The values that are there, out of a list with gaps.
    template <typename T> std::vector<T> present(const std::vector<std::optional<T>>& values)
    {
        std::vector<T> found;
        for (const auto& v : values) if (v) found.push_back(*v);
        return found;
    }

    juce::String stem(const juce::String& name)
    {
        auto s = name.substring(juce::jmax(name.lastIndexOfChar('/'), name.lastIndexOfChar('\\')) + 1);
        for (const char* extension : { ".wav", ".wave", ".aif", ".aiff", ".flac", ".ogg", ".mp3" })
            if (s.endsWithIgnoreCase(extension)) return s.dropLastCharacters((int)std::strlen(extension));
        return s;
    }

    //==============================================================================
    // A note such as C#3, Db3, Fs2, dis4 or h1. A letter without an octave is not enough.
    struct Note { Char letter; juce::String accidental; int octave; };

    std::vector<Note> findNotes(const juce::String& text)
    {
        std::vector<Char> s;
        for (auto p = text.getCharPointer(); !p.isEmpty();) s.push_back(p.getAndAdvance());
        const auto at = [&s](size_t i) { return i < s.size() ? s[i] : Char(0); };
        const auto partOfWord = [](Char c) { return isLatin(c) || isDigit(c) || c == '#'; };

        std::vector<Note> found;
        for (size_t i = 0; i < s.size(); ++i)
        {
            const Char letter = juce::CharacterFunctions::toLowerCase(s[i]);
            if (letter < 'a' || letter > 'h') continue;
            if (i > 0 && (partOfWord(s[i - 1]) || s[i - 1] == sharpSign || s[i - 1] == flatSign)) continue;
            size_t next = i + 1;
            Note note { letter, {}, 0 };
            if ((at(next) == 'i' || at(next) == 'e') && at(next + 1) == 's') { note.accidental = at(next) == 'i' ? "is" : "es"; next += 2; }
            else if (at(next) == 's') { note.accidental = "s"; ++next; }
            else if (at(next) == '#' || at(next) == sharpSign) { note.accidental = "#"; ++next; }
            else if (at(next) == 'b' || at(next) == flatSign) { note.accidental = "b"; ++next; }
            const bool below = at(next) == '-';
            if (below) ++next;
            if (!isDigit(at(next))) continue;
            note.octave = (int)(at(next) - '0') * (below ? -1 : 1);
            ++next;
            // Nothing else may follow, except a velocity or a repetition as in C3v2 and C3rr1.
            const bool attached = (at(next) == 'v' && isDigit(at(next + 1))) || (at(next) == 'r' && at(next + 1) == 'r' && isDigit(at(next + 2)));
            if (partOfWord(at(next)) && !attached) continue;
            found.push_back(note);
            i = next - 1;
        }
        return found;
    }

    bool isGerman(const Note& n)
    {
        return n.letter == 'h' || n.accidental == "is" || (n.accidental == "es" && n.letter != 'e' && n.letter != 'a');
    }

    int numberOf(const Note& n, bool german, int middleOctave)
    {
        constexpr int steps[] { 9, 11, 0, 2, 4, 5, 7, 11 }; // a to h
        int shift = 0;
        if (n.accidental == "#" || n.accidental == "is") shift = 1;
        else if (n.accidental == "b" || n.accidental == "es") shift = -1;
        else if (n.accidental == "s") shift = n.letter == 'e' || (german && n.letter == 'a') ? -1 : 1; // Es and As, but Fs
        else if (german && n.letter == 'b') shift = -1;
        return steps[n.letter - 'a'] + shift + 12 * (n.octave + 5 - middleOctave);
    }

    //==============================================================================
    std::vector<juce::String> split(const juce::String& name)
    {
        std::vector<juce::String> tokens;
        const auto lower = name.toLowerCase();
        juce::String token;
        for (auto p = lower.getCharPointer();;)
        {
            const Char c = p.isEmpty() ? Char(0) : p.getAndAdvance();
            if ((c >= 'a' && c <= 'z') || isDigit(c) || c == '#' || c == sharpSign || c == flatSign) { token += juce::String::charToString(c); continue; }
            if (token.isNotEmpty()) tokens.push_back(std::exchange(token, {}));
            if (c == 0) return tokens;
        }
    }

    // The number at the end of a token, if the token is exactly the given start and up to so many digits.
    std::optional<int> numberAfter(const juce::String& token, const juce::String& start, int digits)
    {
        const auto rest = token.substring(start.length());
        if (!token.startsWith(start) || rest.isEmpty() || rest.length() > digits || !rest.containsOnly("0123456789")) return {};
        return rest.getIntValue();
    }

    std::optional<int> velocityIn(const std::vector<juce::String>& tokens)
    {
        for (const auto& t : tokens)
        {
            std::optional<int> v;
            for (const char* start : { "v", "vel", "velocity" }) if (!v) v = numberAfter(t, start, 3);
            if (!v && t.length() > 3 && t[0] >= 'a' && t[0] <= 'h') // attached to the note: c#3v2
            {
                const int octave = t[1] == '#' || t[1] == 's' || t[1] == 'b' ? 2 : 1;
                if (isDigit(t[octave])) v = numberAfter(t.substring(octave + 1), "v", 3);
            }
            if (v && *v > 0 && *v < 128) return v;
        }
        return {};
    }

    std::optional<int> repeatIn(const std::vector<juce::String>& tokens)
    {
        for (const auto& t : tokens)
            if (const int at = t.lastIndexOf("rr"); at >= 0)
                if (const auto n = numberAfter(t.substring(at), "rr", 2)) return n;
        return {};
    }

    std::optional<double> dynamicsIn(const std::vector<juce::String>& tokens)
    {
        static const std::map<juce::String, double> words {
            { "ppp", 0 }, { "pp", 1 }, { "p", 2 }, { "mp", 3 }, { "mf", 4 }, { "f", 5 }, { "ff", 6 }, { "fff", 7 },
            { "softest", 0.5 }, { "soft", 1.5 }, { "quiet", 1.5 }, { "low", 1.5 }, { "medium", 2.5 }, { "med", 2.5 }, { "mid", 2.5 },
            { "hard", 3.5 }, { "loud", 3.5 }, { "high", 3.5 }, { "hardest", 4.5 } };
        for (const auto& t : tokens) if (const auto it = words.find(t); it != words.end()) return it->second;
        return {};
    }

    //==============================================================================
    // Values line up at the end of the names. A column is what stands at the same place there.
    struct Column { int fromEnd = 0; std::vector<std::optional<int>> values; size_t different = 0; };

    template <typename Accept>
    std::optional<Column> findColumn(const std::vector<std::vector<int>>& lists, Accept&& accept, bool leftmost = false)
    {
        std::optional<Column> best;
        const size_t needed = juce::jmax((size_t)1, (lists.size() * 3 + 4) / 5); // most files, 60 %
        for (int c = 0; c < 4; ++c)
        {
            Column column { c, {}, 0 };
            for (const auto& l : lists) column.values.push_back((int)l.size() > c ? std::optional<int>(l[l.size() - 1 - (size_t)c]) : std::nullopt);
            const auto got = present(column.values);
            if (got.size() < needed || !accept(got)) continue;
            column.different = countDifferent(got);
            if (!best || (leftmost ? column.different > 1 : column.different > best->different)) best = std::move(column);
        }
        return best;
    }
}

bool Reading::has(Source s) const { return std::any_of(items.begin(), items.end(), [s](const Item& i) { return i.source == s; }); }

Reading read(const std::vector<SampleFile>& files, int middleOctave)
{
    const size_t n = files.size();
    Reading result;
    result.items.resize(n);
    if (n == 0) return result;
    auto& items = result.items;

    std::vector<std::vector<Note>> written(n);
    std::vector<std::vector<juce::String>> tokens(n);
    bool german = false, aboveZero = false;
    for (size_t i = 0; i < n; ++i)
    {
        const auto name = stem(files[i].name);
        written[i] = findNotes(name);
        tokens[i] = split(name);
        for (const auto& note : written[i]) { german = german || isGerman(note); aboveZero = aboveZero || note.octave >= 0; }
        items[i].velocity = velocityIn(tokens[i]);
        items[i].repeat = repeatIn(tokens[i]);
        items[i].dynamics = dynamicsIn(tokens[i]);
    }
    const auto all = [&items](auto member)
    {
        std::vector<std::remove_reference_t<decltype(items[0].*member)>> values;
        for (const auto& item : items) values.push_back(item.*member);
        return present(values);
    };
    if (countDifferent(all(&Item::dynamics)) < 2) for (auto& item : items) item.dynamics.reset();

    // A minus is only a sign if all octaves have one; otherwise it separates words.
    std::vector<std::vector<int>> notes(n);
    for (size_t i = 0; i < n; ++i)
        for (const auto& note : written[i])
            if (const int number = numberOf(note, german, middleOctave); (note.octave >= 0 || aboveZero) && number >= 0 && number < 128) notes[i].push_back(number);

    // Plain numbers. In a single file only three digits with a leading zero are a MIDI number.
    std::vector<std::vector<int>> digits(n);
    for (size_t i = 0; i < n; ++i)
        for (const auto& t : tokens[i])
            if (t.length() <= 3 && t.containsOnly("0123456789")) digits[i].push_back(n > 1 || (t.length() == 3 && t[0] == '0') ? t.getIntValue() : 0);

    const bool layered = n > 1 && (countDifferent(all(&Item::velocity)) > 1 || countDifferent(all(&Item::repeat)) > 1 || countDifferent(all(&Item::dynamics)) > 1);
    const auto anything = [](const std::vector<int>&) { return true; };
    int used = -1;
    const auto take = [&items](const Column& column, Source source)
    {
        for (size_t i = 0; i < items.size(); ++i) if (column.values[i]) { items[i].root = column.values[i]; items[i].source = source; }
    };
    if (const auto column = findColumn(notes, anything); column && (n == 1 || column->different > 1 || layered)) take(*column, Source::name);
    else
    {
        const auto keys = [&](const std::vector<int>& v)
        {
            return std::all_of(v.begin(), v.end(), [](int x) { return x >= 21 && x < 128; }) && (n == 1 || countDifferent(v) > 1);
        };
        if (const auto number = findColumn(digits, keys, true)) { used = number->fromEnd; take(*number, Source::number); }
    }

    // Plain numbers next to the note: large ones are velocities, small ones count repetitions.
    if (!all(&Item::root).empty() && all(&Item::velocity).empty() && all(&Item::dynamics).empty())
    {
        auto rest = digits;
        for (auto& l : rest) if (used >= 0 && (int)l.size() > used) l.erase(l.end() - 1 - used);
        const auto column = findColumn(rest, [](const std::vector<int>& v) { return std::all_of(v.begin(), v.end(), [](int x) { return x > 0 && x < 128; }); });
        if (column && column->different > 1)
        {
            std::map<int, std::set<int>> perRoot;
            int largest = 0;
            for (size_t i = 0; i < n; ++i)
                if (const auto& value = column->values[i])
                {
                    largest = juce::jmax(largest, *value);
                    if (items[i].root) perRoot[*items[i].root].insert(*value);
                }
            if (std::any_of(perRoot.begin(), perRoot.end(), [](const auto& r) { return r.second.size() > 1; }))
                for (size_t i = 0; i < n; ++i)
                    if (const auto& value = column->values[i])
                    {
                        if (largest > 16) items[i].velocity = value;
                        else if (!items[i].repeat) items[i].repeat = value;
                    }
        }
    }

    // Headers are trusted unless every file says the same, which is what editors write when nobody has set a note.
    std::vector<int> roots, lowest;
    for (const auto& f : files) if (f.header) { roots.push_back(f.header->root); if (f.header->velocities) lowest.push_back(f.header->velocities->getStart()); }
    const bool single = n == 1 && !roots.empty() && (roots[0] != 60 || (items[0].root && (*items[0].root - 60) % 12 == 0));
    if (!roots.empty() && (countDifferent(roots) > 1 || countDifferent(lowest) > 1 || single))
    {
        // Files without a header follow the octave of the others.
        std::vector<int> difference;
        for (size_t i = 0; i < n; ++i) if (files[i].header && items[i].root) difference.push_back(files[i].header->root - *items[i].root);
        const int shift = countDifferent(difference) == 1 && difference[0] % 12 == 0 ? difference[0] : 0;
        for (size_t i = 0; i < n; ++i)
        {
            if (files[i].header) { items[i].header = files[i].header; items[i].root = files[i].header->root; items[i].source = Source::header; }
            else if (items[i].root) items[i].root = juce::jlimit(0, 127, *items[i].root + shift);
        }
    }
    result.found = (int)all(&Item::root).size();
    return result;
}

std::optional<int> middleOctave(const std::vector<SampleFile>& files)
{
    const auto reading = read(files);
    std::map<int, int> votes;
    int voters = 0;
    for (size_t i = 0; i < files.size(); ++i)
    {
        if (reading.items[i].source != Source::name || !files[i].pitch) continue;
        ++voters;
        const double difference = *files[i].pitch - *reading.items[i].root, octaves = std::floor(difference / 12.0 + 0.5);
        if (std::abs(difference - octaves * 12.0) < 0.7) ++votes[(int)octaves];
    }
    for (const auto& [octaves, count] : votes)
        if (count >= 2 && count * 5 >= voters * 3) // most files, 60 %
            return octaves == 0 ? std::optional<int>(4) : octaves == 1 ? std::optional<int>(3) : octaves == -1 ? std::optional<int>(5) : octaves == 3 ? std::optional<int>(1) : std::nullopt;
    return {};
}

Layout layOut(const std::vector<SampleFile>& files, int octave, int freeRobin)
{
    Layout result { read(files, octave), {}, false };
    const auto& items = result.reading.items;
    if (result.reading.found == 0) return result;
    auto& zones = result.zones;
    zones.resize(items.size());

    std::vector<int> roots;
    int hardest = 0;
    for (const auto& item : items) if (item.root) { roots.push_back(*item.root); hardest = juce::jmax(hardest, item.velocity.value_or(0)); }
    std::sort(roots.begin(), roots.end());
    roots.erase(std::unique(roots.begin(), roots.end()), roots.end());

    // The outermost zones are as wide as the largest gap, but not wider than an octave.
    int edge = roots.size() == 1 ? 13 : 0;
    for (size_t i = 1; i < roots.size(); ++i) edge = juce::jmin(13, juce::jmax(edge, roots[i] - roots[i - 1]));

    int highest = 0;
    for (size_t r = 0; r < roots.size(); ++r)
    {
        const int root = roots[r];
        const int down = r > 0 ? root - roots[r - 1] : edge, up = r + 1 < roots.size() ? roots[r + 1] - root : edge;
        const int low = juce::jlimit(0, 127, root - (down - 1) / 2), high = juce::jlimit(0, 127, root + up / 2);

        std::vector<size_t> here;
        std::vector<double> layers;
        bool numbered = hardest > 16; // velocities rather than numbers of layers
        const auto strength = [&items](size_t i) { return items[i].velocity ? (double)*items[i].velocity : items[i].dynamics.value_or(-1.0); };
        for (size_t i = 0; i < items.size(); ++i)
            if (items[i].root == root) { here.push_back(i); layers.push_back(strength(i)); numbered = numbered && items[i].velocity.has_value(); }
        std::sort(layers.begin(), layers.end());
        layers.erase(std::unique(layers.begin(), layers.end()), layers.end());

        const int count = (int)layers.size();
        for (const size_t i : here)
        {
            const int k = (int)(std::find(layers.begin(), layers.end(), strength(i)) - layers.begin());
            auto& z = zones[i];
            z = { low, high, root, 1, 127, 0 };
            if (k > 0) z.bottom = numbered ? (int)layers[(size_t)k - 1] + 1 : 1 + k * 127 / count;
            if (k < count - 1) z.top = numbered ? (int)layers[(size_t)k] : (k + 1) * 127 / count;
            if (const auto& h = items[i].header)
            {
                if (h->keys) { z.low = h->keys->getStart(); z.high = h->keys->getEnd(); }
                if (h->velocities) { z.bottom = h->velocities->getStart(); z.top = h->velocities->getEnd(); }
            }
            highest = juce::jmax(highest, z.high);
        }
        for (const size_t i : here)
            for (const size_t j : here)
                if (i != j && zones[i].low == zones[j].low && zones[i].high == zones[j].high && zones[i].bottom == zones[j].bottom && zones[i].top == zones[j].top)
                {
                    zones[i].robin = freeRobin;
                    result.repeats = true;
                }
    }
    for (size_t i = 0; i < items.size(); ++i)
        if (!items[i].root) { highest = juce::jmin(127, highest + 1); zones[i] = { highest, highest, highest, 1, 127, 0 }; }
    return result;
}

//==============================================================================
namespace
{
    std::optional<Header> headerFrom(int root, int lowKey, int highKey, int lowVelocity, int highVelocity)
    {
        if (root < 0 || root > 127) return {};
        Header h;
        h.root = root;
        // The whole keyboard and all velocities are the same as nothing.
        if (lowKey >= 0 && lowKey <= highKey && highKey < 128 && (lowKey > 0 || highKey < 127) && lowKey <= root && root <= highKey)
            h.keys = juce::Range<int>(lowKey, highKey);
        if (lowVelocity >= 0 && lowVelocity <= highVelocity && highVelocity < 128 && highVelocity > 0 && (lowVelocity > 1 || highVelocity < 127))
            h.velocities = juce::Range<int>(juce::jmax(1, lowVelocity), highVelocity);
        return h;
    }
}

std::optional<Header> readWavHeader(juce::InputStream& in)
{
    char start[12] {}, id[4] {};
    if (in.read(start, 12) != 12 || std::memcmp(start, "RIFF", 4) != 0 || std::memcmp(start + 8, "WAVE", 4) != 0) return {};
    std::optional<Header> instrument;
    std::optional<int> sampler, loops;
    while (in.read(id, 4) == 4 && in.getTotalLength() - in.getPosition() >= 4)
    {
        const auto size = (juce::int64)(juce::uint32)in.readInt();
        const auto begin = in.getPosition();
        if (begin + size > in.getTotalLength()) break;
        if (std::memcmp(id, "inst", 4) == 0 && size >= 7)
        {
            juce::uint8 v[7] {};
            in.read(v, 7);
            instrument = headerFrom(v[0], v[3], v[4], v[5], v[6]);
        }
        else if (std::memcmp(id, "smpl", 4) == 0 && size >= 36)
        {
            in.setPosition(begin + 12);
            if (const auto note = (juce::uint32)in.readInt(); note < 128) sampler = (int)note;
        }
        else if (std::memcmp(id, "acid", 4) == 0 && size >= 24)
        {
            const bool hasRoot = (in.readInt() & 2) != 0;
            if (const auto note = (juce::uint16)in.readShort(); hasRoot && note < 128) loops = note;
        }
        if (!in.setPosition(begin + size + (size & 1))) break;
    }
    if (instrument) return instrument;
    if (sampler || loops) { Header h; h.root = sampler ? *sampler : *loops; return h; }
    return {};
}

std::optional<Header> readAiffHeader(const juce::StringPairArray& metadata)
{
    const auto number = [&metadata](const char* key) { return metadata.getValue(key, "-1").getIntValue(); };
    return headerFrom(number("MidiUnityNote"), number("LowNote"), number("HighNote"), number("LowVelocity"), number("HighVelocity"));
}

// McLeod's normalised difference at three places behind the attack.
std::optional<double> pitchOf(const float* x, int count, double rate)
{
    int loudest = 0;
    for (int i = 0; i < count; ++i) if (std::abs(x[i]) > std::abs(x[loudest])) loudest = i;
    const int window = juce::roundToInt(rate * 0.09), longest = juce::roundToInt(rate / 38.0);
    std::vector<double> found, n((size_t)juce::jmax(0, longest));
    for (const double seconds : { 0.04, 0.12, 0.22 })
    {
        const int from = loudest + juce::roundToInt(seconds * rate);
        if (longest < 4 || from + window + longest > count) break;
        for (int lag = 0; lag < longest; ++lag)
        {
            double product = 0.0, energy = 0.0;
            for (int i = from; i < from + window; ++i)
            {
                const double a = x[i], b = x[i + lag];
                product += a * b;
                energy += a * a + b * b;
            }
            n[(size_t)lag] = energy > 0.0 ? 2.0 * product / energy : 0.0;
        }
        const auto below = std::find_if(n.begin(), n.end(), [](double v) { return v < 0.0; });
        std::vector<size_t> peaks;
        double best = 0.0;
        for (size_t lag = (size_t)(below - n.begin()) + 1; lag + 1 < n.size(); ++lag)
            if (n[lag] > 0.0 && n[lag] >= n[lag - 1] && n[lag] > n[lag + 1]) { peaks.push_back(lag); best = juce::jmax(best, n[lag]); }
        if (best < 0.8) continue;
        const size_t lag = *std::find_if(peaks.begin(), peaks.end(), [&](size_t p) { return n[p] >= 0.93 * best; });
        const double bend = 2.0 * (n[lag - 1] - 2.0 * n[lag] + n[lag + 1]);
        const double period = (double)lag + (juce::exactlyEqual(bend, 0.0) ? 0.0 : (n[lag - 1] - n[lag + 1]) / bend);
        found.push_back(69.0 + 12.0 * std::log2(rate / period / 440.0));
    }
    if (found.empty()) return {};
    std::sort(found.begin(), found.end());
    return found[found.size() / 2];
}
}
