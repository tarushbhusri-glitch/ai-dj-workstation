#pragma once
// Turns a list of songs from another service (Spotify) into a playable library playlist:
// each song is matched to the user's own files first, then to Audius, then SoundCloud (when set
// up). Matched online tracks are streamed into the cache and analysed so the AI DJ can use them.
// Songs without a playable copy are kept on the playlist's import list with store links.

#include "aidj/control/Spotify.h"
#include "aidj/control/StreamCache.h"
#include "aidj/data/LibraryDatabase.h"

#include <functional>
#include <string>
#include <vector>

namespace aidj::control
{

class LibraryScanner;

struct ImportProgress
{
    int done = 0, total = 0;
    std::string current;   // "Artist - Title"
};

struct ImportSummary
{
    std::int64_t playlistId = 0;
    int total = 0, fromLibrary = 0, fromAudius = 0, fromSoundCloud = 0, unmatched = 0;
    bool cancelled = false;
    std::vector<std::int64_t> newTrackIds;   // online tracks added to the library (need analysis)
    std::vector<std::string> problems;       // first few errors, plain English
};

/** Best library track for `song` (0 if none reaches the match threshold). */
[[nodiscard]] std::int64_t matchInLibrary (const SpotifyTrack& song, const std::vector<data::TrackRecord>& library);
/** Best streamable online result for `song`, or nullptr. */
[[nodiscard]] const OnlineTrack* bestOnlineMatch (const SpotifyTrack& song, const std::vector<OnlineTrack>& results);

/** Runs the import (worker thread). `progress` returns false to cancel. */
ImportSummary importSongs (data::LibraryDatabase& db, LibraryScanner& scanner, StreamCache& cache,
                           const std::string& playlistName, const std::vector<SpotifyTrack>& songs,
                           const std::function<bool (const ImportProgress&)>& progress = {});

} // namespace aidj::control
