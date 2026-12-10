#pragma once
// Where the application keeps its data (spec Part 13 / 15). Windows:
//   %APPDATA%\AI DJ Workstation\            library.db, settings, audio-device.xml
//   %LOCALAPPDATA%\AI DJ Workstation\cache\ artwork thumbnails, waveform cache
// Original audio files are only ever read.

#include <juce_core/juce_core.h>

#include <filesystem>

namespace aidj::control
{

struct AppPaths
{
    juce::File dataDir;      // roaming: database and settings
    juce::File cacheDir;     // local: regenerable caches

    [[nodiscard]] juce::File databaseFile() const { return dataDir.getChildFile ("library.db"); }
    [[nodiscard]] juce::File artworkDir() const { return cacheDir.getChildFile ("artwork"); }
    [[nodiscard]] juce::File streamCacheDir() const { return cacheDir.getChildFile ("streams"); }
    [[nodiscard]] juce::File logFile() const { return dataDir.getChildFile ("aidj.log"); }

    /** Standard per-user locations; creates the folders. */
    static AppPaths standard();
    /** Everything under one folder (tests, portable mode). */
    static AppPaths inFolder (const juce::File& root);
};

/** Converts a JUCE file to a std::filesystem path without losing non-ASCII characters on Windows. */
std::filesystem::path toStdPath (const juce::File& file);

} // namespace aidj::control
