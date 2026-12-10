#pragma once
// Decodes tracks on background threads and hands results to the message thread.
// Keeps a small cache of recently decoded tracks so reloading (or the Autopilot preloading
// the next track) is instant. Never touches the audio thread.

#include "aidj/audio/DecodedTrack.h"

#include <juce_events/juce_events.h>

#include <functional>
#include <list>
#include <memory>
#include <mutex>

namespace aidj::control
{

class TrackLoadService
{
public:
    using Callback = std::function<void (const audio::DecodeResult&)>;

    explicit TrackLoadService (int threads = 2, std::size_t cacheSize = 4);
    ~TrackLoadService();

    /** Decodes `file`; `callback` runs on the message thread (never after this service is destroyed). */
    void decodeAsync (const juce::File& file, Callback callback);

    /** Blocking decode on the calling thread (tools, tests). Uses and fills the cache. */
    audio::DecodeResult decodeNow (const juce::File& file);

    [[nodiscard]] std::shared_ptr<const audio::DecodedTrack> cached (const juce::File& file) const;

private:
    void remember (const std::shared_ptr<const audio::DecodedTrack>& track);

    juce::ThreadPool pool;
    std::size_t maxCached;
    mutable std::mutex cacheLock;
    std::list<std::shared_ptr<const audio::DecodedTrack>> cache;
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
};

} // namespace aidj::control
