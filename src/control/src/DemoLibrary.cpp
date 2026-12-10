#include "aidj/control/DemoLibrary.h"

#include "aidj/analysis/DemoTrack.h"

#include <algorithm>
#include <array>

namespace aidj::control
{

juce::Array<juce::File> writeDemoLibrary (const juce::File& folder, int count, bool shortTracks)
{
    struct Def
    {
        const char* name;
        double bpm;
        int root;
        bool minor;
    };
    // Tempos within a few % and keys around the Camelot wheel, so the AI has real choices.
    static constexpr std::array<Def, 8> defs { {
        { "AI DJ Demo 1 - Sunrise", 122.0, 57, true },     // A minor   8A
        { "AI DJ Demo 2 - Nightdrive", 124.0, 60, false }, // C major   8B
        { "AI DJ Demo 3 - Lift Off", 126.0, 52, true },    // E minor   9A
        { "AI DJ Demo 4 - Skyline", 125.0, 55, false },    // G major   9B
        { "AI DJ Demo 5 - Deep Blue", 123.0, 62, true },   // D minor   7A
        { "AI DJ Demo 6 - Afterglow", 127.0, 53, false },  // F major   7B
        { "AI DJ Demo 7 - Pulse", 128.0, 59, true },       // B minor  10A
        { "AI DJ Demo 8 - Horizon", 124.0, 50, false },    // D major  10B
    } };
    juce::Array<juce::File> files;
    folder.createDirectory();
    count = std::clamp (count, 1, static_cast<int> (defs.size()));
    for (int i = 0; i < count; ++i)
    {
        const auto& d = defs[static_cast<std::size_t> (i)];
        analysis::DemoTrackSpec spec;
        spec.bpm = d.bpm;
        spec.rootMidi = d.root;
        spec.minor = d.minor;
        spec.seed = static_cast<std::uint32_t> (i + 1);
        if (shortTracks)
            spec.sections = analysis::shortDemoStructure();
        const auto mono = analysis::renderDemoTrack (spec);

        const auto file = folder.getChildFile (juce::String (d.name) + ".wav");
        file.deleteFile();
        std::unique_ptr<juce::OutputStream> out = std::make_unique<juce::FileOutputStream> (file);
        if (static_cast<juce::FileOutputStream*> (out.get())->failedToOpen())
            continue;
        juce::WavAudioFormat wav;
        auto writer = wav.createWriterFor (out, juce::AudioFormatWriterOptions {}
                                                    .withSampleRate (spec.sampleRate)
                                                    .withNumChannels (2)
                                                    .withBitsPerSample (16));
        if (writer == nullptr)
            continue;
        const float* chans[] = { mono.data(), mono.data() };
        if (writer->writeFromFloatArrays (chans, 2, static_cast<int> (mono.size())))
            files.add (file);
    }
    return files;
}

} // namespace aidj::control
