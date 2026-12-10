#pragma once
// Background analysis queue (spec Part 7, Milestone 2; Part 9: analysis never affects playback).
//
// A low-priority worker thread with its own database connection and decoder takes tracks whose
// analysis is missing or pending, decodes them, runs aidj::analysis and stores the result with
// its confidences and algorithm versions. Progress and completions are reported on the message
// thread. Cancelling or pausing never blocks the caller for long.

#include "aidj/audio/TrackLoader.h"
#include "aidj/control/AppPaths.h"
#include "aidj/data/LibraryDatabase.h"

#include <juce_events/juce_events.h>

#include <atomic>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>

namespace aidj::control
{

class AnalysisService final : private juce::Thread, public juce::ChangeBroadcaster
{
public:
    explicit AnalysisService (AppPaths paths);
    ~AnalysisService() override;

    /** Starts working through the queue (call once the UI is up). */
    void start();
    /** Wakes the worker to look for new pending tracks (after an import). */
    void poke();
    /** Puts specific tracks at the front of the queue and resets their analysis (re-analyse). */
    void analyseNow (const std::vector<std::int64_t>& trackIds, bool force);
    void setPaused (bool shouldPause);
    [[nodiscard]] bool isPaused() const noexcept { return paused.load(); }

    [[nodiscard]] bool isBusy() const noexcept { return currentTrack.load() != 0; }
    [[nodiscard]] std::int64_t currentTrackId() const noexcept { return currentTrack.load(); }
    [[nodiscard]] double currentProgress() const noexcept { return progress.load(); }
    [[nodiscard]] int remaining() const noexcept { return pendingCount.load(); }
    [[nodiscard]] int completedThisSession() const noexcept { return completed.load(); }

    /** Message thread: a track's analysis was saved (success or failure). */
    std::function<void (std::int64_t trackId)> onTrackAnalysed;

    /** Synchronous analysis of one track on the calling thread (tools, tests). Returns true when saved as done. */
    static bool analyseTrack (data::LibraryDatabase& db, audio::TrackLoader& loader, std::int64_t trackId,
                              const std::atomic<bool>* cancel = nullptr,
                              const std::function<void (double)>& onProgress = {});

private:
    void run() override;

    AppPaths paths;
    std::atomic<bool> paused { false };
    std::atomic<bool> cancelCurrent { false };
    std::atomic<std::int64_t> currentTrack { 0 };
    std::atomic<double> progress { 0.0 };
    std::atomic<int> pendingCount { 0 };
    std::atomic<int> completed { 0 };
    std::mutex lock;
    std::deque<std::pair<std::int64_t, bool>> priority;   // (track, force)
    juce::WaitableEvent wake;
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
};

} // namespace aidj::control
