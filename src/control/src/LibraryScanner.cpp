#include "aidj/control/LibraryScanner.h"

#include "aidj/control/StreamCache.h"

#include "aidj/core/FileFingerprint.h"
#include "aidj/core/TagReader.h"

namespace aidj::control
{

LibraryScanner::LibraryScanner (AppPaths p) : juce::Thread ("Library scanner"), paths (std::move (p))
{
    startThread (juce::Thread::Priority::low);
}

LibraryScanner::~LibraryScanner()
{
    signalThreadShouldExit();
    wake.signal();
    stopThread (10000);
}

void LibraryScanner::importFiles (const juce::Array<juce::File>& files)
{
    {
        std::scoped_lock l (lock);
        jobs.push_back ({ Job::Kind::files, files, {}, true, false });
        ++pendingJobs;
    }
    wake.signal();
}

void LibraryScanner::importFolder (const juce::File& folder, bool recursive, bool watch)
{
    {
        std::scoped_lock l (lock);
        jobs.push_back ({ Job::Kind::folder, {}, folder, recursive, watch });
        ++pendingJobs;
    }
    wake.signal();
}

void LibraryScanner::rescanAll()
{
    {
        std::scoped_lock l (lock);
        for (const auto& j : jobs)
            if (j.kind == Job::Kind::rescan)
                return;   // already queued
        jobs.push_back ({ Job::Kind::rescan, {}, {}, true, false });
        ++pendingJobs;
    }
    wake.signal();
}

juce::String LibraryScanner::currentActivity() const
{
    std::scoped_lock l (lock);
    return activity;
}

ScanReport LibraryScanner::lastReport() const
{
    std::scoped_lock l (lock);
    return report;
}

void LibraryScanner::setActivity (const juce::String& text)
{
    {
        std::scoped_lock l (lock);
        activity = text;
    }
    sendChangeMessage();
}

juce::Array<juce::File> LibraryScanner::findAudioFiles (const juce::File& folder, bool recursive,
                                                        const audio::TrackLoader& loader)
{
    juce::Array<juce::File> result;
    if (! folder.isDirectory())
        return result;
    for (const auto& entry : juce::RangedDirectoryIterator (folder, recursive, "*", juce::File::findFiles))
    {
        const auto& f = entry.getFile();
        if (f.getFileName().startsWithChar ('.'))
            continue;   // hidden / macOS resource forks
        if (loader.canDecodeExtension (f.getFileExtension()))
            result.add (f);
    }
    result.sort();
    return result;
}

juce::String LibraryScanner::saveArtwork (const core::TrackTags& tags, const std::string& hash)
{
    if (tags.artwork.empty() || hash.empty())
        return {};
    const auto ext = tags.artworkMime == "image/png" ? ".png" : ".jpg";
    auto file = paths.artworkDir().getChildFile (juce::String (hash) + ext);
    if (! file.existsAsFile())
        file.replaceWithData (tags.artwork.data(), tags.artwork.size());
    return file.getFullPathName();
}

std::int64_t LibraryScanner::importOne (data::LibraryDatabase& db, const juce::File& file, ScanReport& r)
{
    ++r.filesSeen;
    const auto path = file.getFullPathName().toStdString();
    const auto size = file.getSize();
    const auto mtime = file.getLastModificationTime().toMilliseconds() / 1000;

    const auto existing = db.trackByPath (path);
    if (existing && existing->fileSize == size && existing->fileModified == mtime
        && existing->status == data::TrackStatus::ok)
    {
        ++r.unchanged;
        return existing->id;
    }

    const auto stdPath = toStdPath (file);
    const auto hash = core::contentFingerprint (stdPath);

    // A file we already know under another path whose old path no longer exists: it moved.
    if (! existing && ! hash.empty())
    {
        for (const auto& candidate : db.tracksWithHash (hash))
        {
            if (! juce::File (juce::String (candidate.filePath)).existsAsFile())
            {
                db.relocate (candidate.id, path);
                ++r.relinked;
                return candidate.id;
            }
        }
    }

    auto opened = loader.open (file);
    data::TrackRecord t;
    t.filePath = path;
    t.fileSize = size;
    t.fileModified = mtime;
    t.contentHash = hash;
    if (! opened.ok())
    {
        t.status = data::TrackStatus::unreadable;
        ++r.failed;
        if (r.errors.size() < 20)
            r.errors.add (opened.error);
    }
    else
    {
        t.durationSeconds = opened.info.lengthSeconds();
        t.format = opened.info.formatName.toStdString();
        t.sampleRate = static_cast<int> (opened.info.sampleRate);
        t.channels = static_cast<int> (opened.info.numChannels);
        if (t.durationSeconds > 0.0)
            t.bitrate = static_cast<int> (static_cast<double> (size) * 8.0 / t.durationSeconds / 1000.0);
    }

    auto tags = core::readTags (stdPath);
    core::fillFromFileName (tags, file.getFileNameWithoutExtension().toStdString());
    t.title = tags.title;
    t.artist = tags.artist;
    t.album = tags.album;
    t.albumArtist = tags.albumArtist;
    t.genreTag = tags.genre;
    t.year = tags.year;
    t.comment = tags.comment;
    t.trackNumber = tags.trackNumber;
    t.taggedBpm = tags.bpm;
    t.taggedKey = tags.key;
    t.artworkPath = saveArtwork (tags, hash).toStdString();

    const auto id = db.upsertTrack (t);
    if (existing)
        ++r.updated;
    else if (opened.ok())
        ++r.added;
    if (opened.ok() && (! existing || existing->fileSize != size || existing->fileModified != mtime))
        db.setAnalysisStatus (id, core::AnalysisStatus::pending);
    return id;
}

void LibraryScanner::runJob (data::LibraryDatabase& db, const Job& job)
{
    ScanReport r;
    auto importList = [&] (const juce::Array<juce::File>& files)
    {
        for (int i = 0; i < files.size() && ! threadShouldExit(); ++i)
        {
            currentProgress.store (static_cast<double> (i) / std::max (1, files.size()));
            if (i % 10 == 0)
                setActivity ("Importing " + files[i].getFileName() + " (" + juce::String (i + 1) + "/"
                             + juce::String (files.size()) + ")");
            try
            {
                importOne (db, files[i], r);
            }
            catch (const std::exception& e)
            {
                ++r.failed;
                if (r.errors.size() < 20)
                    r.errors.add (files[i].getFileName() + ": " + e.what());
            }
        }
    };

    switch (job.kind)
    {
        case Job::Kind::files:
        {
            juce::Array<juce::File> files;
            for (const auto& f : job.files)
            {
                if (f.isDirectory())
                    files.addArray (findAudioFiles (f, true, loader));
                else
                    files.add (f);
            }
            importList (files);
            break;
        }
        case Job::Kind::folder:
        {
            setActivity ("Scanning " + job.folder.getFullPathName());
            if (job.watch)
                db.addWatchFolder (job.folder.getFullPathName().toStdString(), job.recursive);
            importList (findAudioFiles (job.folder, job.recursive, loader));
            if (job.watch)
                for (const auto& w : db.watchFolders())
                    if (w.path == job.folder.getFullPathName().toStdString())
                        db.markFolderScanned (w.id);
            break;
        }
        case Job::Kind::rescan:
        {
            setActivity ("Checking library files");
            // Missing / changed files (LIB-07)
            const auto all = db.tracks();
            for (std::size_t i = 0; i < all.size() && ! threadShouldExit(); ++i)
            {
                currentProgress.store (0.5 * static_cast<double> (i) / static_cast<double> (std::max<std::size_t> (1, all.size())));
                const auto& t = all[i];
                const juce::File f (juce::String (t.filePath));
                if (! t.onlineProvider.empty() || isStreamCacheFile (f))
                    continue;   // streamed tracks live in the cache, which manages them itself
                if (! f.existsAsFile())
                {
                    if (t.status != data::TrackStatus::missing)
                    {
                        db.setStatus (t.id, data::TrackStatus::missing);
                        ++r.markedMissing;
                    }
                }
                else if (t.status == data::TrackStatus::missing
                         || f.getSize() != t.fileSize
                         || f.getLastModificationTime().toMilliseconds() / 1000 != t.fileModified)
                {
                    importOne (db, f, r);
                }
            }
            // New files in watched folders (LIB-15)
            const auto folders = db.watchFolders();
            for (const auto& w : folders)
            {
                if (threadShouldExit())
                    break;
                const juce::File folder (juce::String (w.path));
                setActivity ("Scanning " + folder.getFullPathName());
                importList (findAudioFiles (folder, w.recursive, loader));
                db.markFolderScanned (w.id);
            }
            break;
        }
    }

    {
        std::scoped_lock l (lock);
        report = r;
    }
}

void LibraryScanner::run()
{
    std::unique_ptr<data::LibraryDatabase> db;
    while (! threadShouldExit())
    {
        std::optional<Job> job;
        {
            std::scoped_lock l (lock);
            if (! jobs.empty())
            {
                job = std::move (jobs.front());
                jobs.pop_front();
            }
        }
        if (! job)
        {
            wake.wait (500);
            continue;
        }

        busy.store (true);
        try
        {
            if (db == nullptr)
                db = std::make_unique<data::LibraryDatabase> (toStdPath (paths.databaseFile()));
            runJob (*db, *job);
        }
        catch (const std::exception& e)
        {
            std::scoped_lock l (lock);
            report = {};
            report.errors.add (juce::String ("Library error: ") + e.what());
        }
        currentProgress.store (-1.0);
        busy.store (false);
        --pendingJobs;
        setActivity ({});
    }
}

} // namespace aidj::control
