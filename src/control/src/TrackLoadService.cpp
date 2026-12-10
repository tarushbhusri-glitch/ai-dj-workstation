#include "aidj/control/TrackLoadService.h"

#include "aidj/control/StreamCache.h"

namespace aidj::control
{

TrackLoadService::TrackLoadService (int threads, std::size_t cacheSize)
    : pool (juce::ThreadPoolOptions{}.withThreadName ("Track decoder").withNumberOfThreads (std::max (1, threads))),
      maxCached (cacheSize)
{
}

TrackLoadService::~TrackLoadService()
{
    alive->store (false);
    pool.removeAllJobs (true, 10000);
}

std::shared_ptr<const audio::DecodedTrack> TrackLoadService::cached (const juce::File& file) const
{
    std::scoped_lock l (cacheLock);
    for (const auto& t : cache)
        if (t->info.file == file)
            return t;
    return nullptr;
}

void TrackLoadService::remember (const std::shared_ptr<const audio::DecodedTrack>& track)
{
    std::scoped_lock l (cacheLock);
    cache.remove_if ([&] (const auto& t) { return t->info.file == track->info.file; });
    cache.push_front (track);
    while (cache.size() > maxCached)
        cache.pop_back();
}

audio::DecodeResult TrackLoadService::decodeNow (const juce::File& file)
{
    if (auto hit = cached (file))
        return { hit, {} };
    if (auto missing = ensureFileAvailable (file); ! missing.empty())
        return { nullptr, juce::String ("Could not stream the track again: ") + juce::String::fromUTF8 (missing.c_str()) };
    audio::TrackLoader loader;
    auto result = audio::decodeFile (loader, file);
    if (result.ok())
        remember (result.track);
    return result;
}

void TrackLoadService::decodeAsync (const juce::File& file, Callback callback)
{
    if (auto hit = cached (file))
    {
        audio::DecodeResult r { hit, {} };
        juce::MessageManager::callAsync ([r, callback, alive = alive] { if (alive->load()) callback (r); });
        return;
    }

    pool.addJob ([this, file, callback, alive = alive]
    {
        if (! alive->load())
            return;
        audio::DecodeResult result;
        if (auto missing = ensureFileAvailable (file); ! missing.empty())
        {
            result.error = juce::String ("Could not stream the track again: ") + juce::String::fromUTF8 (missing.c_str());
            juce::MessageManager::callAsync ([result, callback, alive] { if (alive->load()) callback (result); });
            return;
        }
        audio::TrackLoader loader;
        result = audio::decodeFile (loader, file);
        if (result.ok() && alive->load())
            remember (result.track);
        juce::MessageManager::callAsync ([result, callback, alive] { if (alive->load()) callback (result); });
    });
}

} // namespace aidj::control
