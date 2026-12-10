#include "aidj/control/StreamCache.h"

#include "aidj/control/LibraryScanner.h"

#include <algorithm>
#include <vector>

namespace aidj::control
{

namespace
{
const char* const kExtensions[] = { ".mp3", ".m4a", ".aac", ".flac", ".wav", ".ogg", ".opus", ".aiff" };

std::mutex resolverLock;
std::function<std::string (const juce::File&)> resolverFn;
juce::File resolverRoot;
} // namespace

StreamCache::StreamCache (juce::File root) : folder (std::move (root)) {}

void StreamCache::addProvider (std::shared_ptr<OnlineProvider> p)
{
    std::lock_guard<std::mutex> g (lock);
    sources[p->id()] = std::move (p);
}

std::shared_ptr<OnlineProvider> StreamCache::provider (const std::string& id) const
{
    std::lock_guard<std::mutex> g (lock);
    const auto it = sources.find (id);
    return it == sources.end() ? nullptr : it->second;
}

std::vector<std::shared_ptr<OnlineProvider>> StreamCache::providers() const
{
    std::lock_guard<std::mutex> g (lock);
    std::vector<std::shared_ptr<OnlineProvider>> out;
    for (const auto& [k, p] : sources)
        out.push_back (p);
    return out;
}

juce::File StreamCache::find (const std::string& provider, const std::string& trackId) const
{
    if (! isSafeRemoteId (provider) || ! isSafeRemoteId (trackId))
        return {};
    const auto base = folder.getChildFile (provider).getChildFile (trackId);
    for (const auto* ext : kExtensions)
        if (const auto f = base.withFileExtension (ext); f.existsAsFile())
            return f;
    return base.withFileExtension ("mp3");
}

bool StreamCache::parse (const juce::File& file, std::string& provider, std::string& trackId) const
{
    if (! file.isAChildOf (folder))
        return false;
    const auto dir = file.getParentDirectory();
    if (dir.getParentDirectory() != folder)
        return false;
    provider = dir.getFileName().toStdString();
    trackId = file.getFileNameWithoutExtension().toStdString();
    return isSafeRemoteId (provider) && isSafeRemoteId (trackId);
}

juce::File StreamCache::fetch (const std::string& providerId, const std::string& trackId, const DownloadProgress& progress,
                               std::string& error)
{
    if (auto f = find (providerId, trackId); f.existsAsFile())
    {
        touch (f);
        return f;
    }
    const auto src = provider (providerId);
    if (src == nullptr)
    {
        error = "unknown music source \"" + providerId + "\"";
        return {};
    }
    if (! src->ready())
    {
        error = src->name() + " is not set up (Settings > Music sources)";
        return {};
    }
    const auto key = providerId + "/" + trackId;
    {
        std::unique_lock<std::mutex> g (lock);
        done.wait (g, [&] { return inFlight.count (key) == 0; });
        if (auto f = find (providerId, trackId); f.existsAsFile())
            return f;
        inFlight.insert (key);
    }
    const auto base = folder.getChildFile (providerId).getChildFile (trackId);
    base.getParentDirectory().createDirectory();
    auto file = src->fetchAudio (trackId, base, progress, error);
    {
        std::lock_guard<std::mutex> g (lock);
        inFlight.erase (key);
    }
    done.notify_all();
    if (! error.empty() || ! file.existsAsFile())
    {
        if (error.empty())
            error = "the stream could not be saved";
        return {};
    }
    return file;
}

std::string StreamCache::ensureLocal (const juce::File& file)
{
    if (file.existsAsFile())
        return {};
    std::string providerId, trackId;
    if (! parse (file, providerId, trackId))
        return {};
    std::string error;
    auto got = fetch (providerId, trackId, {}, error);
    if (! error.empty())
        return error;
    if (got != file && got.existsAsFile())
    {
        // The service now sends another format: keep the library's path working.
        if (! got.copyFileTo (file))
            return "could not restore the cached stream";
    }
    return {};
}

std::int64_t StreamCache::sizeBytes() const
{
    std::int64_t total = 0;
    for (const auto& entry : juce::RangedDirectoryIterator (folder, true, "*", juce::File::findFiles))
        total += entry.getFileSize();
    return total;
}

int StreamCache::trim (std::int64_t maxBytes, const std::set<std::string>& keep)
{
    struct Item
    {
        juce::File file;
        std::int64_t size;
        juce::int64 used;
    };
    std::vector<Item> items;
    std::int64_t total = 0;
    for (const auto& entry : juce::RangedDirectoryIterator (folder, true, "*", juce::File::findFiles))
    {
        const auto f = entry.getFile();
        items.push_back ({ f, entry.getFileSize(), f.getLastModificationTime().toMilliseconds() });
        total += entry.getFileSize();
    }
    std::sort (items.begin(), items.end(), [] (const Item& a, const Item& b) { return a.used < b.used; });
    int removed = 0;
    for (const auto& it : items)
    {
        if (total <= maxBytes)
            break;
        if (keep.count (it.file.getFullPathName().toStdString()) != 0)
            continue;
        if (it.file.deleteFile())
        {
            total -= it.size;
            ++removed;
        }
    }
    return removed;
}

void StreamCache::touch (const juce::File& file)
{
    file.setLastModificationTime (juce::Time::getCurrentTime());
}

void setRemoteFileResolver (const juce::File& cacheRoot, std::function<std::string (const juce::File&)> resolver)
{
    std::lock_guard<std::mutex> g (resolverLock);
    resolverRoot = cacheRoot;
    resolverFn = std::move (resolver);
}

bool isStreamCacheFile (const juce::File& file)
{
    std::lock_guard<std::mutex> g (resolverLock);
    return resolverRoot != juce::File() && file.isAChildOf (resolverRoot);
}

std::string ensureFileAvailable (const juce::File& file)
{
    if (file.existsAsFile())
        return {};
    std::function<std::string (const juce::File&)> fn;
    {
        std::lock_guard<std::mutex> g (resolverLock);
        fn = resolverFn;
    }
    return fn ? fn (file) : std::string();
}

//==============================================================================
OnlineAddResult addOnlineTrack (data::LibraryDatabase& db, LibraryScanner& scanner, StreamCache& cache, const OnlineTrack& t,
                                const DownloadProgress& progress)
{
    OnlineAddResult result;
    if (! t.streamable)
    {
        result.error = "\"" + t.title + "\" cannot be streamed: " + t.unavailableReason;
        return result;
    }
    if (const auto existing = db.trackForOnline (t.provider, t.id); existing != 0)
    {
        result.trackId = existing;
        result.alreadyInLibrary = true;
        if (auto rec = db.track (existing); rec)
            result.error = ensureFileAvailable (juce::File (juce::String::fromUTF8 (rec->filePath.c_str())));
        return result;
    }

    const auto file = cache.fetch (t.provider, t.id, progress, result.error);
    if (! result.error.empty())
        return result;

    ScanReport report;
    const auto id = scanner.importOne (db, file, report);
    if (id == 0)
    {
        result.error = report.errors.isEmpty() ? std::string ("the streamed audio could not be read") : report.errors[0].toStdString();
        return result;
    }
    auto rec = db.track (id);
    if (rec && ! rec->metadataUserEdited)
    {
        // The service's information is better than the file's tags (often empty for streams).
        if (! t.title.empty())
            rec->title = t.title;
        if (! t.artist.empty())
            rec->artist = t.artist;
        if (! t.genre.empty())
            rec->genreTag = t.genre;
        if (t.bpm > 0.0)
            rec->taggedBpm = t.bpm;
        if (! t.key.empty())
            rec->taggedKey = t.key;
        rec->comment = "Streamed from " + std::string (t.provider == "audius" ? "Audius" : "SoundCloud")
                     + (t.permalink.empty() ? std::string() : ": " + t.permalink);
        db.upsertTrack (*rec);
    }
    db.setOnlineSource (id, { id, t.provider, t.id, t.permalink, t.artworkUrl });
    result.trackId = id;
    return result;
}

} // namespace aidj::control
