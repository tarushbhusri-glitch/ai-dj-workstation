// aidj_playcheck - verifies audio device discovery and local-file playback without the GUI.
//
//   aidj_playcheck --list-devices
//   aidj_playcheck --offline <file> [--seconds S] [--rate HZ]
//        Renders the file through the real AudioEngine with no audio hardware and
//        reports peak/RMS. Exit code 0 if audio was produced.
//   aidj_playcheck --play <file> [--seconds S] [--type "Windows Audio"] [--device "Speakers (...)"]
//        Plays the file on an output device for S seconds (default 5), printing
//        position and level. Exit code 0 if playback advanced and produced sound.

#include "aidj/audio/AudioEngine.h"
#include "aidj/audio/DeviceSettings.h"
#include "aidj/audio/TrackLoader.h"
#include "aidj/core/TimeFormat.h"

#include <juce_events/juce_events.h>

#include <cmath>
#include <iostream>

using namespace aidj;

namespace
{
juce::String argValue (const juce::StringArray& args, const juce::String& name, const juce::String& fallback = {})
{
    const auto i = args.indexOf (name);
    return (i >= 0 && i + 1 < args.size()) ? args[i + 1] : fallback;
}

void print (const juce::String& s) { std::cout << s.toStdString() << std::endl; }

int usage()
{
    print ("usage: aidj_playcheck --list-devices\n"
           "       aidj_playcheck --offline <file> [--seconds S] [--rate HZ]\n"
           "       aidj_playcheck --play <file> [--seconds S] [--type TYPE] [--device NAME]");
    return 2;
}

int listDevices()
{
    juce::AudioDeviceManager manager;
    const auto devices = audio::listOutputDevices (manager);
    for (const auto& d : devices)
    {
        print ("[" + d.typeName + "]");
        if (d.outputDevices.isEmpty())
            print ("  (no output devices)");
        for (const auto& name : d.outputDevices)
            print ("  " + name);
    }
    print ("device types: " + juce::String (devices.size()));
    return devices.isEmpty() ? 1 : 0;
}

int offline (const juce::File& file, double seconds, double rate)
{
    audio::TrackLoader loader;
    auto opened = loader.open (file);
    if (! opened.ok())
    {
        print ("ERROR: " + opened.error);
        return 1;
    }

    print ("file: " + file.getFullPathName());
    print ("format: " + opened.info.formatName + ", " + juce::String (opened.info.sampleRate, 0) + " Hz, "
           + juce::String (opened.info.numChannels) + " ch, "
           + juce::String (core::formatPlaybackTime (opened.info.lengthSeconds())));

    constexpr int block = 512;
    audio::AudioEngine engine;
    engine.prepareToPlay (block, rate);

    if (engine.loadTrack (0, std::move (opened)) != core::CommandError::none
        || engine.post ({ core::CommandType::play, 0, 0.0 }) != core::CommandError::none)
    {
        print ("ERROR: engine rejected the track");
        return 1;
    }

    juce::AudioBuffer<float> buffer (2, block);
    const auto totalBlocks = static_cast<int> (std::ceil (seconds * rate / block));
    double sumSquares = 0.0;
    float peak = 0.0f;
    juce::int64 frames = 0;

    for (int b = 0; b < totalBlocks; ++b)
    {
        engine.getNextAudioBlock (juce::AudioSourceChannelInfo (&buffer, 0, block));
        for (int ch = 0; ch < 2; ++ch)
        {
            peak = std::max (peak, buffer.getMagnitude (ch, 0, block));
            for (int i = 0; i < block; ++i)
                sumSquares += static_cast<double> (buffer.getSample (ch, i)) * buffer.getSample (ch, i);
        }
        frames += block;
        if (! engine.snapshot (0).playing)
            break;
    }

    const auto rms = std::sqrt (sumSquares / std::max<double> (1.0, 2.0 * static_cast<double> (frames)));
    const auto s = engine.snapshot (0);
    print ("rendered: " + juce::String (frames) + " frames @ " + juce::String (rate, 0) + " Hz");
    print ("position: " + juce::String (core::formatPlaybackTime (s.positionSeconds)));
    print ("peak: " + juce::String (core::gainToDecibels (peak), 1) + " dBFS, rms: "
           + juce::String (core::gainToDecibels (rms), 1) + " dBFS");

    const bool ok = peak > 1.0e-4f && s.positionSeconds > 0.0;
    print (ok ? "RESULT: PASS" : "RESULT: FAIL (no audio produced)");
    return ok ? 0 : 1;
}

int play (const juce::File& file, double seconds, const juce::String& type, const juce::String& deviceName)
{
    juce::AudioDeviceManager manager;
    if (type.isNotEmpty())
        manager.setCurrentAudioDeviceType (type, true);

    auto error = audio::initialiseAudioDevices (manager, nullptr);
    if (error.isEmpty() && deviceName.isNotEmpty())
    {
        auto setup = manager.getAudioDeviceSetup();
        setup.outputDeviceName = deviceName;
        error = manager.setAudioDeviceSetup (setup, true);
    }
    if (error.isNotEmpty())
    {
        print ("ERROR: " + error);
        return 1;
    }
    print ("device: " + audio::describeCurrentDevice (manager));

    juce::TimeSliceThread readAhead ("read-ahead");
    readAhead.startThread();

    audio::AudioEngine::Options options;
    options.readAheadThread = &readAhead;
    auto engine = std::make_unique<audio::AudioEngine> (options);
    juce::AudioSourcePlayer player;
    player.setSource (engine.get());
    manager.addAudioCallback (&player);

    audio::TrackLoader loader;
    auto opened = loader.open (file);
    if (! opened.ok())
    {
        print ("ERROR: " + opened.error);
        manager.removeAudioCallback (&player);
        return 1;
    }

    engine->loadTrack (0, std::move (opened));
    engine->post ({ core::CommandType::play, 0, 0.0 });

    float peak = 0.0f;
    const auto steps = static_cast<int> (seconds * 4.0);
    for (int i = 0; i < steps; ++i)
    {
        juce::Thread::sleep (250);
        engine->collectGarbage();
        const auto s = engine->snapshot (0);
        peak = std::max (peak, s.peakLevel);
        if (i % 2 == 1)
            print ("  " + juce::String (core::formatPlaybackTime (s.positionSeconds)) + "  peak "
                   + juce::String (core::gainToDecibels (s.peakLevel), 1) + " dBFS");
        if (! s.playing && i > 4)
            break;
    }

    const auto position = engine->snapshot (0).positionSeconds;
    manager.removeAudioCallback (&player);
    player.setSource (nullptr);
    engine.reset();
    readAhead.stopThread (1000);

    const bool ok = position > 0.1 && peak > 1.0e-4f;
    print (ok ? "RESULT: PASS" : "RESULT: FAIL (playback did not advance or was silent)");
    return ok ? 0 : 1;
}
} // namespace

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI juce;

    juce::StringArray args;
    for (int i = 1; i < argc; ++i)
        args.add (juce::String::fromUTF8 (argv[i]));

    const auto seconds = argValue (args, "--seconds", "5").getDoubleValue();

    if (args.contains ("--list-devices"))
        return listDevices();

    if (const auto f = argValue (args, "--offline"); f.isNotEmpty())
        return offline (juce::File::getCurrentWorkingDirectory().getChildFile (f), seconds,
                        argValue (args, "--rate", "48000").getDoubleValue());

    if (const auto f = argValue (args, "--play"); f.isNotEmpty())
        return play (juce::File::getCurrentWorkingDirectory().getChildFile (f), seconds,
                     argValue (args, "--type"), argValue (args, "--device"));

    return usage();
}
