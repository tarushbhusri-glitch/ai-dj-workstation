// Robustness (security audit, Milestone 7): every parser that reads user- or file-supplied input
// is fed thousands of random and mutated inputs. They must never crash, hang or throw, and
// must reject what they cannot read. Deterministic seeds keep failures reproducible.

#include "aidj/brain/SessionRequest.h"
#include "aidj/control/MidiMapping.h"
#include "aidj/control/UpdateCheck.h"
#include "aidj/core/MusicalKey.h"
#include "aidj/core/TagReader.h"
#include "aidj/core/Version.h"

#include <catch2/catch_test_macros.hpp>

#include <random>
#include <string>
#include <vector>

using namespace aidj;

namespace
{
std::string randomText (std::mt19937& rng, std::size_t maxLen, const std::string& alphabet = {})
{
    std::uniform_int_distribution<std::size_t> len (0, maxLen);
    std::uniform_int_distribution<int> byte (0, 255);
    std::string s (len (rng), '\0');
    for (auto& c : s)
        c = alphabet.empty() ? static_cast<char> (byte (rng)) : alphabet[static_cast<std::size_t> (byte (rng)) % alphabet.size()];
    return s;
}

std::string mutate (std::mt19937& rng, std::string s)
{
    std::uniform_int_distribution<int> byte (0, 255);
    if (s.empty())
        return s;
    std::uniform_int_distribution<std::size_t> pos (0, s.size() - 1);
    for (int k = 0; k < 4; ++k)
        s[pos (rng)] = static_cast<char> (byte (rng));
    if (byte (rng) < 64)
        s.resize (pos (rng));
    return s;
}
} // namespace

TEST_CASE ("session request parser survives any text", "[robustness]")
{
    std::mt19937 rng (1234);
    const std::string words = "abcdefghijklmnopqrstuvwxyz 0123456789-.,/hmbpBPM";
    for (int i = 0; i < 3000; ++i)
    {
        const auto text = i % 2 == 0 ? randomText (rng, 300) : randomText (rng, 300, words);
        const auto r = brain::parseSessionRequest (text);
        CHECK (r.durationMinutes > 0.0);
        CHECK (r.durationMinutes <= 24 * 60.0);
        for (const double p : { 0.0, 0.5, 1.0 })
        {
            const auto e = r.targetEnergy (p);
            CHECK ((e >= 0.0 && e <= 1.0));
        }
        (void) r.describe();
    }
    // Huge numbers and long input.
    CHECK (brain::parseSessionRequest ("99999999999999999999 hours of house").durationMinutes <= 24 * 60.0);
    CHECK (brain::parseSessionRequest (std::string (200000, 'a')).durationMinutes > 0.0);
}

TEST_CASE ("tag readers survive random and mutated files", "[robustness]")
{
    std::mt19937 rng (99);
    std::uniform_int_distribution<int> byte (0, 255);
    const std::vector<std::string> magics { "ID3\x04", "fLaC", "OggS", "RIFF", "FORM", "\0\0\0\x20" "ftypM4A " };
    for (int i = 0; i < 2000; ++i)
    {
        std::vector<std::uint8_t> data (static_cast<std::size_t> (std::uniform_int_distribution<int> (0, 3000) (rng)));
        for (auto& b : data)
            b = static_cast<std::uint8_t> (byte (rng));
        const auto& magic = magics[static_cast<std::size_t> (i) % magics.size()];
        for (std::size_t k = 0; k < magic.size() && k < data.size(); ++k)
            data[k] = static_cast<std::uint8_t> (magic[k]);
        core::TrackTags t;
        core::parseId3v2 (data, t);
        core::parseFlac (data, t);
        core::parseMp4 (data, t);
        core::parseOgg (data, t);
        core::parseRiff (data, t);
    }
    SUCCEED();
}

TEST_CASE ("MIDI mapping loader, version parser and update manifests reject garbage", "[robustness]")
{
    std::mt19937 rng (7);
    control::MidiMap map;
    map.beginLearn (control::MidiAction::volume, 0);
    REQUIRE (map.learn ({ control::MidiEvent::Kind::controlChange, 1, 7, 10 }));
    const auto good = map.save();
    const auto current = *core::Version::parse ("1.0.0");
    for (int i = 0; i < 3000; ++i)
    {
        control::MidiMap m;
        (void) m.load (i % 2 == 0 ? randomText (rng, 400) : mutate (rng, good));
        for (const auto& b : m.all())
        {
            CHECK ((b.channel >= 1 && b.channel <= 16));
            CHECK ((b.number >= 0 && b.number <= 127));
        }
        // Random MIDI events never crash the mapper.
        control::MidiEvent e;
        e.kind = static_cast<control::MidiEvent::Kind> (i % 4);
        e.channel = 1 + i % 16;
        e.number = i % 128;
        e.value = i % 128;
        (void) m.process (e);

        if (const auto v = core::Version::parse (randomText (rng, 20, "0123456789.-vrcab ")))
            CHECK (v->parts[0] >= 0);
        const auto manifest = i % 2 == 0 ? randomText (rng, 300)
                                         : mutate (rng, R"({"version":"2.0.0","url":"https://example.org/x.exe","notes":"n"})");
        const auto r = control::evaluateUpdateManifest (manifest, current);
        if (r.kind == control::UpdateCheckResult::Kind::updateAvailable)
            CHECK (control::isSafeHttpsUrl (r.info.url));
    }
}

TEST_CASE ("key names from tags never crash", "[robustness]")
{
    std::mt19937 rng (5);
    for (int i = 0; i < 3000; ++i)
        (void) core::parseKey (randomText (rng, 12, "ABCDEFGabcdefg#b0123456789mM minorjaor "));
    SUCCEED();
}
