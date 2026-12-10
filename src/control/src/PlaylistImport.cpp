#include "aidj/control/PlaylistImport.h"

#include "aidj/control/LibraryScanner.h"

namespace aidj::control
{

std::int64_t matchInLibrary (const SpotifyTrack& song, const std::vector<data::TrackRecord>& library)
{
    std::int64_t best = 0;
    double bestScore = kMatchThreshold;
    for (const auto& t : library)
    {
        if (t.status != data::TrackStatus::ok)
            continue;
        const auto score = matchScore (song, { t.displayTitle(), t.artist, {}, t.durationSeconds });
        if (score > bestScore || (score == bestScore && best == 0 && score >= kMatchThreshold))
        {
            bestScore = score;
            best = t.id;
        }
    }
    return best;
}

const OnlineTrack* bestOnlineMatch (const SpotifyTrack& song, const std::vector<OnlineTrack>& results)
{
    const OnlineTrack* best = nullptr;
    double bestScore = kMatchThreshold;
    for (const auto& r : results)
    {
        if (! r.streamable)
            continue;
        const auto score = matchScore (song, { r.title, r.artist, r.isrc, r.durationSeconds });
        if (score >= bestScore && (best == nullptr || score > bestScore))
        {
            bestScore = score;
            best = &r;
        }
    }
    return best;
}

ImportSummary importSongs (data::LibraryDatabase& db, LibraryScanner& scanner, StreamCache& cache, const std::string& playlistName,
                           const std::vector<SpotifyTrack>& songs, const std::function<bool (const ImportProgress&)>& progress)
{
    ImportSummary summary;
    summary.total = static_cast<int> (songs.size());
    const auto library = db.tracks();
    std::vector<std::shared_ptr<OnlineProvider>> online;
    for (const auto& id : { "audius", "soundcloud" })
        if (auto p = cache.provider (id); p != nullptr && p->ready())
            online.push_back (p);

    std::vector<data::ImportItem> items;
    std::vector<std::int64_t> playlistTracks;
    auto problem = [&] (const std::string& text)
    {
        if (summary.problems.size() < 12)
            summary.problems.push_back (text);
    };

    for (std::size_t i = 0; i < songs.size(); ++i)
    {
        const auto& song = songs[i];
        if (progress && ! progress ({ static_cast<int> (i), summary.total, song.artistLine() + " - " + song.title }))
        {
            summary.cancelled = true;
            break;
        }
        data::ImportItem item;
        item.title = song.title;
        item.artist = song.artistLine();
        item.album = song.album;
        item.isrc = song.isrc;
        item.durationSeconds = song.durationSeconds;

        if (const auto local = matchInLibrary (song, library); local != 0)
        {
            item.matchedTrackId = local;
            item.matchedFrom = "library";
            ++summary.fromLibrary;
        }
        else
        {
            const auto query = (song.artists.empty() ? std::string() : song.artists.front() + " ") + song.title;
            for (const auto& provider : online)
            {
                std::string error;
                const auto results = provider->search (query, 10, error);
                if (! error.empty())
                {
                    problem (provider->name() + ": " + error);
                    continue;
                }
                const auto* hit = bestOnlineMatch (song, results);
                if (hit == nullptr)
                    continue;
                const auto added = addOnlineTrack (db, scanner, cache, *hit);
                if (added.trackId == 0)
                {
                    problem (song.title + ": " + added.error);
                    continue;
                }
                item.matchedTrackId = added.trackId;
                item.matchedFrom = provider->id();
                if (! added.alreadyInLibrary)
                    summary.newTrackIds.push_back (added.trackId);
                (provider->id() == "audius" ? summary.fromAudius : summary.fromSoundCloud)++;
                break;
            }
        }
        if (item.matchedTrackId == 0)
            ++summary.unmatched;
        else
            playlistTracks.push_back (item.matchedTrackId);
        items.push_back (std::move (item));
    }

    summary.playlistId = db.createPlaylist (playlistName);
    db.setPlaylistTracks (summary.playlistId, playlistTracks);
    db.setImportItems (summary.playlistId, items);
    if (progress)
        progress ({ summary.total, summary.total, {} });
    return summary;
}

} // namespace aidj::control
