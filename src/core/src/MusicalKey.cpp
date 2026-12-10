#include "aidj/core/MusicalKey.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>

namespace aidj::core
{

namespace
{
constexpr std::array<const char*, 12> sharpNames { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
constexpr std::array<const char*, 12> flatNames { "C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B" };

// Camelot number for each major tonic (C major = 8B) and minor tonic (A minor = 8A).
constexpr std::array<int, 12> majorCamelot { 8, 3, 10, 5, 12, 7, 2, 9, 4, 11, 6, 1 };
constexpr std::array<int, 12> minorCamelot { 5, 12, 7, 2, 9, 4, 11, 6, 1, 8, 3, 10 };

std::string lowerTrim (std::string_view s)
{
    std::string r;
    for (const char c : s)
        if (! std::isspace (static_cast<unsigned char> (c)))
            r.push_back (static_cast<char> (std::tolower (static_cast<unsigned char> (c))));
    return r;
}
} // namespace

int MusicalKey::camelotNumber() const noexcept
{
    const auto t = static_cast<std::size_t> (((tonic % 12) + 12) % 12);
    return minor ? minorCamelot[t] : majorCamelot[t];
}

std::string MusicalKey::camelot() const
{
    return std::to_string (camelotNumber()) + camelotLetter();
}

std::string MusicalKey::name() const
{
    const auto t = static_cast<std::size_t> (((tonic % 12) + 12) % 12);
    // Conventional spelling: flats for F, Bb, Eb, Ab, Db majors and their relative minors.
    const bool useFlats = minor ? (t == 5 || t == 0 || t == 7 || t == 2 || t == 10 || t == 3)
                                : (t == 5 || t == 10 || t == 3 || t == 8 || t == 1);
    return std::string (useFlats ? flatNames[t] : sharpNames[t]) + (minor ? " minor" : " major");
}

std::string MusicalKey::shortName() const
{
    auto n = name();
    const auto space = n.find (' ');
    return n.substr (0, space) + (minor ? "m" : "");
}

MusicalKey MusicalKey::transposed (int semitones) const noexcept
{
    return { (((tonic + semitones) % 12) + 12) % 12, minor };
}

MusicalKey MusicalKey::fromCamelot (int number, bool isMinor) noexcept
{
    const auto& table = isMinor ? minorCamelot : majorCamelot;
    for (int t = 0; t < 12; ++t)
        if (table[static_cast<std::size_t> (t)] == number)
            return { t, isMinor };
    return { 0, isMinor };
}

std::optional<MusicalKey> parseKey (std::string_view text)
{
    const auto s = lowerTrim (text);
    if (s.empty())
        return std::nullopt;

    // Camelot / Open Key style "8a", "12B"
    if (std::isdigit (static_cast<unsigned char> (s[0])))
    {
        std::size_t i = 0;
        int number = 0;
        while (i < s.size() && std::isdigit (static_cast<unsigned char> (s[i])))
            number = number * 10 + (s[i++] - '0');
        if (i + 1 == s.size() && number >= 1 && number <= 12)
        {
            if (s[i] == 'a')
                return MusicalKey::fromCamelot (number, true);
            if (s[i] == 'b')
                return MusicalKey::fromCamelot (number, false);
            // Open Key notation: "1m" = C major ... "1d"; m = minor, d = major, offset from Camelot by 7.
            if (s[i] == 'm' || s[i] == 'd')
            {
                const int camelot = ((number + 6) % 12) + 1;
                return MusicalKey::fromCamelot (camelot, s[i] == 'm');
            }
        }
        return std::nullopt;
    }

    static constexpr std::array<int, 7> letterPc { 9, 11, 0, 2, 4, 5, 7 };   // a b c d e f g
    if (s[0] < 'a' || s[0] > 'g')
        return std::nullopt;
    int pc = letterPc[static_cast<std::size_t> (s[0] - 'a')];
    std::size_t i = 1;
    if (i < s.size() && (s[i] == '#' || s.compare (i, 5, "sharp") == 0))
    {
        pc += 1;
        i += s[i] == '#' ? 1 : 5;
    }
    else if (i < s.size() && (s[i] == 'b' || s.compare (i, 4, "flat") == 0))
    {
        // "b" could be a flat sign; "bm" (B minor) only when the first letter is b... here s[0] is the note.
        pc -= 1;
        i += s[i] == 'b' ? 1 : 4;
    }
    const auto rest = s.substr (i);
    bool isMinor = false;
    if (rest.empty() || rest == "maj" || rest == "major" || rest == "dur")
        isMinor = false;
    else if (rest == "m" || rest == "min" || rest == "minor" || rest == "moll")
        isMinor = true;
    else
        return std::nullopt;
    return MusicalKey { ((pc % 12) + 12) % 12, isMinor };
}

double harmonicCompatibility (const MusicalKey& a, const MusicalKey& b) noexcept
{
    const auto na = a.camelotNumber(), nb = b.camelotNumber();
    int d = std::abs (na - nb);
    d = std::min (d, 12 - d);   // wheel distance 0..6
    if (a.minor == b.minor)
    {
        switch (d)
        {
            case 0: return 1.0;
            case 1: return 0.9;
            case 2: return 0.6;    // "energy boost" (+2 / -2)
            case 3: return 0.3;
            default: return std::max (0.0, 0.25 - 0.08 * (d - 3));
        }
    }
    // Different mode
    if (d == 0)
        return 0.9;                // relative major / minor
    if (d == 1)
        return 0.5;                // diagonal move
    return std::max (0.0, 0.25 - 0.06 * (d - 1));
}

MusicalKey keyAtTempo (const MusicalKey& key, double tempoRatio) noexcept
{
    if (tempoRatio <= 0.0)
        return key;
    const auto semis = static_cast<int> (std::lround (12.0 * std::log2 (tempoRatio)));
    return key.transposed (semis);
}

} // namespace aidj::core
