#pragma once
// Background library import and monitoring (spec LIB-01..07, LIB-15).
//
// Runs on its own thread with its own database connection. It reads files (tags, headers,
// a content fingerprint) and never writes to them. Moved files are recognised by their
// fingerprint and relinked instead of being imported twice.

#include "aidj/audio/TrackLoader.h"
#include "aidj/control/AppPaths.h"
#include "aidj/core/TagReader.h"
#include "aidj/data/LibraryDatabase.h"

#include <juce_events/juce_events.h>

#include <atomic>
#include <deque>
#include <optional>
#include <mutex>

namespace aidj::control
{

struct ScanReport
{
    int filesSeen = 0;
    int added = 0;
    int updated = 0;
    int unchanged = 0;
    int relinked = 0;       // moved files found again (LIB-07)
    int markedMissing = 0;
    int failed = 0;
    juce::StringArray errors;   // first few problems, for the UI
};

class LibraryScanner final : private juce::Thread, public juce::ChangeBroadcaster
{
public:
    LibraryScanner (AppPaths paths);
    ~LibraryScanner() override;

    /** Queue work. All are asynchronous; listen for change messages and read progress()/lastReport(). */
    void importFiles (const juce::Array<juce::File>& files);
    void importFolder (const juce::File& folder, bool recursive = true, bool watch = true);
    /** Re-checks every watched folder (new files) and every known track (missing / changed). */
    void rescanAll();

    /** True while a job is queued or running (so a caller that just queued one sees it as busy). */
    [[nodiscard]] bool isBusy() const noexcept { return busy.load() || pendingJobs.load() > 0; }
    /** 0..1 progress of the current job, -1 when idle. */
    [[nodiscard]] double progress() const noexcept { return currentProgress.load(); }
    [[nodiscard]] juce::String currentActivity() const;
    [[nodiscard]] ScanReport lastReport() const;

    /** Synchronous single-file import (used by tests and the scanner itself). Returns the track id or 0. */
    std::int64_t importOne (data::LibraryDatabase& db, const juce::File& file, ScanReport& report);

    /** Recursively lists importable audio files. */
    static juce::Array<juce::File> findAudioFiles (const juce::File& folder, bool recursive,
                                                   const audio::TrackLoader& loader);

private:
    struct Job
    {
        enum class Kind { files, folder, rescan } kind;
        juce::Array<juce::File> files;
        juce::File folder;
        bool recursive = true;
        bool watch = true;
    };

    void run() override;
    void runJob (data::LibraryDatabase& db, const Job& job);
    void setActivity (const juce::String& text);
    juce::String saveArtwork (const core::TrackTags& tags, const std::string& hash);

    AppPaths paths;
    audio::TrackLoader loader;

    mutable std::mutex lock;
    std::deque<Job> jobs;
    ScanReport report;
    juce::String activity;
    std::atomic<bool> busy { false };
    std::atomic<int> pendingJobs { 0 };
    std::atomic<double> currentProgress { -1.0 };
    juce::WaitableEvent wake;
};

} // namespace aidj::control
