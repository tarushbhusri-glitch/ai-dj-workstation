#include "aidj/control/AnalysisService.h"

#include "aidj/analysis/Analyzer.h"
#include "aidj/audio/DecodedTrack.h"
#include "aidj/control/StreamCache.h"

namespace aidj::control
{

AnalysisService::AnalysisService (AppPaths p) : juce::Thread ("Track analysis"), paths (std::move (p)) {}

AnalysisService::~AnalysisService()
{
    alive->store (false);
    cancelCurrent = true;
    signalThreadShouldExit();
    wake.signal();
    stopThread (10000);
}

void AnalysisService::start()
{
    if (! isThreadRunning())
        startThread (juce::Thread::Priority::low);
}

void AnalysisService::poke() { wake.signal(); }

void AnalysisService::analyseNow (const std::vector<std::int64_t>& ids, bool force)
{
    {
        std::lock_guard<std::mutex> g (lock);
        for (auto it = ids.rbegin(); it != ids.rend(); ++it)
            priority.emplace_front (*it, force);
    }
    wake.signal();
}

void AnalysisService::setPaused (bool shouldPause)
{
    paused = shouldPause;
    if (! shouldPause)
        wake.signal();
}

bool AnalysisService::analyseTrack (data::LibraryDatabase& db, audio::TrackLoader& loader, std::int64_t trackId,
                                    const std::atomic<bool>* cancel, const std::function<void (double)>& onProgress)
{
    const auto track = db.track (trackId);
    if (! track)
        return false;
    const juce::File file (juce::String::fromUTF8 (track->filePath.c_str()));
    if (const auto restore = ensureFileAvailable (file); ! restore.empty() || ! file.existsAsFile())
    {
        // A streamed track that cannot be fetched right now (offline) is not "missing".
        if (! isStreamCacheFile (file))
            db.setStatus (trackId, data::TrackStatus::missing);
        else
            db.setAnalysisStatus (trackId, core::AnalysisStatus::failed, restore);
        return false;
    }
    db.setAnalysisStatus (trackId, core::AnalysisStatus::running);
    const auto decoded = audio::decodeFile (loader, file, cancel);
    if (! decoded.ok())
    {
        if (cancel != nullptr && cancel->load())
        {
            db.setAnalysisStatus (trackId, core::AnalysisStatus::pending);
            return false;
        }
        db.setAnalysisStatus (trackId, core::AnalysisStatus::failed, decoded.error.toStdString());
        return false;
    }
    const auto& t = *decoded.track;
    analysis::AnalysisProgress progress;
    progress.cancel = cancel;
    progress.onProgress = onProgress;
    auto result = analysis::analyseAudio (t.left.data(), t.right.data(), t.numFrames, t.sampleRate, {}, progress);
    if (result.status != core::AnalysisStatus::done)
    {
        const bool cancelled = result.error == "cancelled";
        db.setAnalysisStatus (trackId, cancelled ? core::AnalysisStatus::pending : core::AnalysisStatus::failed, result.error);
        return false;
    }
    db.saveAnalysis (trackId, result);
    return true;
}

void AnalysisService::run()
{
    std::unique_ptr<data::LibraryDatabase> db;
    try
    {
        db = std::make_unique<data::LibraryDatabase> (toStdPath (paths.databaseFile()));
    }
    catch (const std::exception& e)
    {
        DBG ("Analysis service could not open the database: " << e.what());
        return;
    }
    audio::TrackLoader loader;

    while (! threadShouldExit())
    {
        if (paused.load())
        {
            wake.wait (500);
            continue;
        }
        std::int64_t next = 0;
        bool force = false;
        {
            std::lock_guard<std::mutex> g (lock);
            if (! priority.empty())
            {
                std::tie (next, force) = priority.front();
                priority.pop_front();
            }
        }
        try
        {
            if (next == 0)
            {
                const auto ids = db->tracksNeedingAnalysis (0);
                pendingCount = static_cast<int> (ids.size());
                if (! ids.empty())
                    next = ids.front();
            }
            if (next == 0)
            {
                wake.wait (5000);   // idle; woken by poke() after imports
                continue;
            }
            if (! force)
                if (auto a = db->analysis (next); a && a->status == core::AnalysisStatus::done)
                    continue;

            cancelCurrent = false;
            currentTrack = next;
            progress = 0.0;
            sendChangeMessage();
            const auto ok = analyseTrack (*db, loader, next, &cancelCurrent, [this] (double p) { progress = p; });
            juce::ignoreUnused (ok);
            currentTrack = 0;
            ++completed;
            pendingCount = std::max (0, pendingCount.load() - 1);
            sendChangeMessage();
            juce::MessageManager::callAsync ([this, next, flag = alive]
            {
                if (flag->load() && onTrackAnalysed)
                    onTrackAnalysed (next);
            });
            // Be a good citizen on a 4-core laptop: short breather between tracks.
            wait (50);
        }
        catch (const std::exception& e)
        {
            DBG ("Analysis error: " << e.what());
            currentTrack = 0;
            if (next != 0)
            {
                try { db->setAnalysisStatus (next, core::AnalysisStatus::failed, e.what()); }
                catch (...) {}
            }
            wait (200);
        }
    }
}

} // namespace aidj::control
