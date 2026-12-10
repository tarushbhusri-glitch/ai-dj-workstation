#pragma once
// The app's private cache of streamed audio (Audius / SoundCloud). Layout:
//   <local cache>\streams\<provider>\<track id>.<ext>
// Files here are the app's own working copies: they are not in any music folder, the size is
// capped (Settings), the least recently played are removed first, and a removed file is streamed
// again automatically the next time its track is loaded or analysed.

#include "aidj/control/OnlineMusic.h"
#include "aidj/data/LibraryDatabase.h"

#include <juce_core/juce_core.h>

#include <condition_variable>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>

namespace aidj::control
{

class LibraryScanner;

class StreamCache
{
public:
    explicit StreamCache (juce::File root);

    [[nodiscard]] const juce::File& root() const noexcept { return folder; }
    void addProvider (std::shared_ptr<OnlineProvider> provider);
    [[nodiscard]] std::shared_ptr<OnlineProvider> provider (const std::string& id) const;
    [[nodiscard]] std::vector<std::shared_ptr<OnlineProvider>> providers() const;

    /** Cached file of a track, or a non-existent file if it is not cached. */
    [[nodiscard]] juce::File find (const std::string& provider, const std::string& trackId) const;
    /** True if `file` lies in this cache; fills provider and id. */
    bool parse (const juce::File& file, std::string& provider, std::string& trackId) const;

    /** Returns the cached file, streaming it first if needed. Safe from any thread; two requests
        for the same track wait for one download. */
    juce::File fetch (const std::string& provider, const std::string& trackId, const DownloadProgress& progress,
                      std::string& error);
    /** For a file in this cache that was removed: streams it again to the same path. Returns an
        error text, empty when the file is there (or is not a cache file). */
    std::string ensureLocal (const juce::File& file);

    [[nodiscard]] std::int64_t sizeBytes() const;
    /** Deletes least recently used files until the cache is under `maxBytes`, never touching
        `keep` (full paths, e.g. tracks on the decks). Returns the number of files removed. */
    int trim (std::int64_t maxBytes, const std::set<std::string>& keep = {});
    /** Marks a file as just used (trim keeps recently used files). */
    static void touch (const juce::File& file);

private:
    juce::File folder;
    mutable std::mutex lock;
    std::condition_variable done;
    std::set<std::string> inFlight;
    std::map<std::string, std::shared_ptr<OnlineProvider>> sources;
};

/** Process-wide hook used before decoding any library file: brings back removed stream-cache
    files. Returns an error text, empty when the file can be read. */
void setRemoteFileResolver (const juce::File& cacheRoot, std::function<std::string (const juce::File&)> resolver);
[[nodiscard]] std::string ensureFileAvailable (const juce::File& file);
/** True for files in the registered stream cache (they may be absent and come back). */
[[nodiscard]] bool isStreamCacheFile (const juce::File& file);

//==============================================================================
struct OnlineAddResult
{
    std::int64_t trackId = 0;
    bool alreadyInLibrary = false;
    std::string error;
};

/** Adds an online track to the library: streams it into the cache (if needed), imports it with
    the service's title / artist / genre / tempo / key, records its source and queues analysis.
    Call from a worker thread (it waits for the stream). */
OnlineAddResult addOnlineTrack (data::LibraryDatabase& db, LibraryScanner& scanner, StreamCache& cache,
                                const OnlineTrack& track, const DownloadProgress& progress = {});

} // namespace aidj::control
