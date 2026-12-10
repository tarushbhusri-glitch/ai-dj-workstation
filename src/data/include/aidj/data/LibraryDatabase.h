#pragma once
// Music library persistence (spec Part 6 LIB-01..15, Part 13). Pure C++ over SQLite.
//
// Threading: one LibraryDatabase per thread. SQLite runs in WAL mode, so the UI thread can
// read while the scanner / analysis threads write through their own connections.
// Nothing here is ever called from the audio thread.

#include "aidj/core/MusicProfile.h"
#include "aidj/data/Database.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace aidj::data
{

enum class TrackStatus : std::uint8_t
{
    ok,
    missing,      // file not found at its path (LIB-07)
    unreadable    // file exists but could not be decoded
};

[[nodiscard]] const char* toString (TrackStatus s) noexcept;
[[nodiscard]] TrackStatus trackStatusFromString (std::string_view s) noexcept;

struct TrackRecord
{
    std::int64_t id = 0;
    std::string filePath;           // UTF-8, absolute
    std::int64_t fileSize = 0;
    std::int64_t fileModified = 0;  // seconds since epoch
    std::string contentHash;        // see core::contentFingerprint

    std::string title, artist, album, albumArtist, genreTag, year, comment;
    int trackNumber = 0;
    double taggedBpm = 0.0;
    std::string taggedKey;
    double durationSeconds = 0.0;
    std::string format;
    int sampleRate = 0, channels = 0, bitrate = 0;
    std::string artworkPath;

    TrackStatus status = TrackStatus::ok;
    bool metadataUserEdited = false;
    int rating = 0;                 // 0..5
    int playCount = 0;
    std::string addedAt;
    std::string lastPlayedAt;

    // Analysis summary (joined from track_analysis; read-only here)
    core::AnalysisStatus analysisStatus = core::AnalysisStatus::none;
    double bpm = 0.0;
    std::optional<core::MusicalKey> key;
    double energy = 0.0;
    std::string genre;              // predicted / corrected genre, falls back to the tag
    std::string mood;
    double vocalRatio = 0.0;
    std::string onlineProvider;     // "" for the user's own files, else "audius" / "soundcloud" (joined)

    /** Display title: tag title, else file name. */
    [[nodiscard]] std::string displayTitle() const;
    /** Genre for matching: corrected/predicted genre, else the tag. */
    [[nodiscard]] std::string effectiveGenre() const { return genre.empty() ? genreTag : genre; }
};

enum class SortField : std::uint8_t
{
    title,
    artist,
    album,
    bpm,
    key,
    energy,
    duration,
    genre,
    addedAt,
    lastPlayed,
    playCount,
    rating
};

struct TrackQuery
{
    std::string text;                        // matches title / artist / album / genre / key (LIB-08)
    std::optional<double> bpmMin, bpmMax;
    std::optional<core::MusicalKey> key;
    bool includeCompatibleKeys = false;      // key filter also accepts Camelot neighbours
    std::string genre;                       // exact (case-insensitive) on effective genre
    std::optional<double> energyMin, energyMax;
    std::optional<TrackStatus> status;
    std::optional<core::AnalysisStatus> analysisStatus;
    std::int64_t playlistId = 0;             // 0 = whole library; else tracks of the playlist in order
    SortField sortBy = SortField::artist;
    bool ascending = true;
    int limit = 0;                           // 0 = no limit
    int offset = 0;
};

struct Playlist
{
    std::int64_t id = 0;
    std::string name;
    int trackCount = 0;
    double totalSeconds = 0.0;
    std::string createdAt, updatedAt;
};

struct CuePoint
{
    int slot = 0;          // 0 = main cue, 1..8 hot cues
    double time = 0.0;
    std::string label;
};

struct WatchFolder
{
    std::int64_t id = 0;
    std::string path;
    bool recursive = true;
    std::string lastScanAt;
};

/** A DJ session (spec 13: session history). */
struct SessionRecord
{
    std::int64_t id = 0;
    std::string mode;               // "autopilot", "copilot", "manual"
    std::string config;             // the request as the user wrote it + parsed summary
    std::string startedAt, endedAt;
    int userOverrides = 0;
    int trackCount = 0;
};

struct SessionTrackRecord
{
    std::int64_t id = 0;
    std::int64_t sessionId = 0;
    std::int64_t trackId = 0;
    int position = 0;
    std::string startedAt, endedAt;
    bool skipped = false;
    std::string chosenBy;           // "ai" or "user"
    std::string title, artist;      // joined from the track (empty if it was removed)
};

struct TransitionRecord
{
    std::int64_t id = 0;
    std::int64_t sessionId = 0;
    std::int64_t outgoingTrackId = 0, incomingTrackId = 0;
    double exitSeconds = 0.0, entrySeconds = 0.0, durationSeconds = 0.0;
    std::string technique;
    std::string tempoSettings;      // e.g. "incoming x0.984, key lock"
    double score = 0.0;
    std::string scoreBreakdown;     // "rhythm=0.95;structure=0.9;..."
    std::string status;             // "planned", "done", "cancelled", "overridden"
    std::string explanation;
    bool userOverride = false;
    std::optional<int> rating;      // user's thumbs: 1 good, -1 bad
    std::string createdAt;
};

/** Where a streamed track came from (its audio lives in the stream cache). */
struct OnlineSource
{
    std::int64_t trackId = 0;
    std::string provider;           // "audius", "soundcloud"
    std::string remoteId;
    std::string permalink;          // page on the service
    std::string artworkUrl;
};

/** One song of an imported playlist (Spotify), matched to a playable track or not. */
struct ImportItem
{
    std::int64_t id = 0;
    std::int64_t playlistId = 0;
    std::string source = "spotify";
    std::string title, artist, album, isrc;
    double durationSeconds = 0.0;
    std::int64_t matchedTrackId = 0;   // 0 = no playable copy found
    std::string matchedFrom;           // "library", "audius", "soundcloud" or ""
};

struct FeedbackRecord
{
    std::int64_t id = 0;
    std::string kind;               // "skip", "like", "dislike", "transition_good", "transition_bad", "manual_override"
    std::string targetType;         // "track", "transition", "session"
    std::int64_t targetId = 0;
    std::string value;
    std::string createdAt;
};

class LibraryDatabase
{
public:
    /** Opens/creates the database and applies pending migrations. Throws DatabaseError. */
    explicit LibraryDatabase (const std::filesystem::path& file);

    [[nodiscard]] static int schemaVersion();
    [[nodiscard]] int currentVersion();
    [[nodiscard]] Database& raw() noexcept { return *db; }

    //== Tracks ===================================================================
    /** Inserts or updates by file path. User-edited metadata is never overwritten by tags. Returns the id. */
    std::int64_t upsertTrack (const TrackRecord& track);
    [[nodiscard]] std::optional<TrackRecord> track (std::int64_t id);
    [[nodiscard]] std::optional<TrackRecord> trackByPath (const std::string& path);
    [[nodiscard]] std::vector<TrackRecord> tracks (const TrackQuery& query = {});
    [[nodiscard]] int trackCount();
    [[nodiscard]] std::vector<TrackRecord> tracksWithHash (const std::string& contentHash);

    /** Manual metadata correction (LIB-14). Marks the record as user-edited. */
    void updateMetadata (std::int64_t id, const std::string& title, const std::string& artist, const std::string& album,
                         const std::string& genre);
    void setRating (std::int64_t id, int rating);
    void setStatus (std::int64_t id, TrackStatus status);
    /** Relinks a moved file (LIB-07), keeping analysis, cues and playlist membership. */
    void relocate (std::int64_t id, const std::string& newPath);
    void removeTrack (std::int64_t id);
    void markPlayed (std::int64_t id);
    [[nodiscard]] std::vector<TrackRecord> recentlyPlayed (int limit);   // LIB-11

    /** Groups of tracks that share identical audio content (LIB-06). */
    [[nodiscard]] std::vector<std::vector<std::int64_t>> duplicateGroups();
    /** Groups with the same normalised artist + title and duration within 2 s (different encodes). */
    [[nodiscard]] std::vector<std::vector<std::int64_t>> probableDuplicateGroups();

    //== Analysis (LIB-12/13, spec Part 7) ========================================
    void setAnalysisStatus (std::int64_t trackId, core::AnalysisStatus status, const std::string& error = {});
    void saveAnalysis (std::int64_t trackId, const core::TrackAnalysis& analysis);
    /** Analysis with user corrections applied. nullopt if never analysed. */
    [[nodiscard]] std::optional<core::TrackAnalysis> analysis (std::int64_t trackId);
    /** Raw model output without corrections. */
    [[nodiscard]] std::optional<core::TrackAnalysis> rawAnalysis (std::int64_t trackId);
    [[nodiscard]] std::vector<std::int64_t> tracksNeedingAnalysis (int limit = 0);

    void saveCorrection (std::int64_t trackId, const core::AnalysisCorrection& correction);
    [[nodiscard]] core::AnalysisCorrection correction (std::int64_t trackId);
    void clearCorrection (std::int64_t trackId);

    //== Cue points (MIX-14) ======================================================
    void setCuePoint (std::int64_t trackId, const CuePoint& cue);
    void removeCuePoint (std::int64_t trackId, int slot);
    [[nodiscard]] std::vector<CuePoint> cuePoints (std::int64_t trackId);

    //== Playlists (LIB-10) =======================================================
    std::int64_t createPlaylist (const std::string& name);
    void renamePlaylist (std::int64_t id, const std::string& name);
    void deletePlaylist (std::int64_t id);
    [[nodiscard]] std::vector<Playlist> playlists();
    [[nodiscard]] std::vector<std::int64_t> playlistTrackIds (std::int64_t id);
    void setPlaylistTracks (std::int64_t id, const std::vector<std::int64_t>& trackIds);
    void appendToPlaylist (std::int64_t id, const std::vector<std::int64_t>& trackIds);
    void removeFromPlaylist (std::int64_t id, int position);
    void movePlaylistItem (std::int64_t id, int from, int to);

    //== Watched folders (LIB-03 / LIB-15) =========================================
    std::int64_t addWatchFolder (const std::string& path, bool recursive = true);
    void removeWatchFolder (std::int64_t id);
    [[nodiscard]] std::vector<WatchFolder> watchFolders();
    void markFolderScanned (std::int64_t id);

    //== Settings ================================================================
    void setSetting (const std::string& key, const std::string& value);
    [[nodiscard]] std::string setting (const std::string& key, const std::string& fallback = {});

    //== Sessions, transitions and feedback (spec 13 / Part 9 learning) =============
    std::int64_t startSession (const std::string& mode, const std::string& config);
    void endSession (std::int64_t sessionId);
    void addSessionOverride (std::int64_t sessionId);
    [[nodiscard]] std::vector<SessionRecord> sessions (int limit = 100);
    /** Deletes one session with its track list and transitions (feedback is kept). */
    void deleteSession (std::int64_t sessionId);
    std::int64_t addSessionTrack (std::int64_t sessionId, std::int64_t trackId, const std::string& chosenBy);
    void endSessionTrack (std::int64_t sessionTrackId, bool skipped);
    [[nodiscard]] std::vector<SessionTrackRecord> sessionTracks (std::int64_t sessionId);
    std::int64_t addTransition (const TransitionRecord& transition);
    void setTransitionStatus (std::int64_t transitionId, const std::string& status);
    void rateTransition (std::int64_t transitionId, int rating);
    [[nodiscard]] std::vector<TransitionRecord> transitions (std::int64_t sessionId);
    /** Transitions the user rated (thumbs), newest first, across all sessions. */
    [[nodiscard]] std::vector<TransitionRecord> ratedTransitions (int limit = 500);
    std::int64_t addFeedback (const std::string& kind, const std::string& targetType, std::int64_t targetId,
                              const std::string& value = {});
    [[nodiscard]] std::vector<FeedbackRecord> feedback (int limit = 1000);

    //== Online music (streamed tracks and playlist imports) ======================
    void setOnlineSource (std::int64_t trackId, const OnlineSource& source);
    [[nodiscard]] std::optional<OnlineSource> onlineSource (std::int64_t trackId);
    /** Track id of a streamed track already in the library, 0 if none. */
    [[nodiscard]] std::int64_t trackForOnline (const std::string& provider, const std::string& remoteId);
    [[nodiscard]] std::vector<OnlineSource> onlineSources();
    /** Replaces the song list of an imported playlist (matched and unmatched, in order). */
    void setImportItems (std::int64_t playlistId, const std::vector<ImportItem>& items);
    [[nodiscard]] std::vector<ImportItem> importItems (std::int64_t playlistId);

    //== Data deletion (spec Part 15 "user-accessible data deletion") =============
    /** Removes listening history, sessions, transitions and feedback; keeps the library. */
    void deleteHistoryAndFeedback();
    /** Removes likes, skips and transition ratings (the AI's learned preferences). */
    void deleteFeedback();

private:
    void migrate();
    TrackRecord readTrack (Statement& s);
    void touchPlaylist (std::int64_t id);

    std::unique_ptr<Database> db;
};

//== Blob helpers (little-endian float / double arrays) ============================
[[nodiscard]] std::vector<std::uint8_t> packDoubles (const std::vector<double>& values);
[[nodiscard]] std::vector<double> unpackDoubles (const std::vector<std::uint8_t>& blob);
[[nodiscard]] std::vector<std::uint8_t> packFloats (const std::vector<float>& values);
[[nodiscard]] std::vector<float> unpackFloats (const std::vector<std::uint8_t>& blob);

/** Lower-case, strips punctuation, "feat." parts and bracketed remix tags for duplicate matching. */
[[nodiscard]] std::string normaliseForMatching (const std::string& text);

} // namespace aidj::data
