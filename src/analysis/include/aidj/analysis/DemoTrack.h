#pragma once
// Synthetic dance tracks with a known tempo, key and structure. Used by the tests, the
// offline Autopilot renderer (aidj_automix --demo) and the app's "Create demo tracks" option,
// so the AI DJ can be tried and verified without any copyrighted music.

#include <cstdint>
#include <string>
#include <vector>

namespace aidj::analysis
{

struct DemoSection
{
    std::string name;   // intro, build, drop, breakdown, outro
    int bars = 8;
};

struct DemoTrackSpec
{
    double bpm = 124.0;
    int rootMidi = 57;      // A3
    bool minor = true;
    std::uint32_t seed = 1;
    double sampleRate = 44100.0;
    std::vector<DemoSection> sections { { "intro", 16 }, { "build", 8 }, { "drop", 32 }, { "breakdown", 16 },
                                        { "build", 8 },  { "drop", 32 }, { "outro", 16 } };
};

/** Renders a mono track (peak-normalised to about -1 dBFS). */
[[nodiscard]] std::vector<float> renderDemoTrack (const DemoTrackSpec& spec);

/** A compact structure (8 intro, 16 drop, 8 breakdown, 16 drop, 8 outro) for fast tests. */
[[nodiscard]] std::vector<DemoSection> shortDemoStructure();

} // namespace aidj::analysis
