#include "aidj/data/LibraryDatabase.h"

#include "Schema.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <map>

namespace aidj::data
{

namespace
{
constexpr const char* kTrackColumns = R"SQL(
  t.id, t.file_path, t.file_size, t.file_mtime, COALESCE(t.content_hash, ''),
  t.title, t.artist, t.album, t.album_artist, t.genre_tag, t.year, t.comment, t.track_number,
  t.tagged_bpm, t.tagged_key, t.duration_s, t.format, t.sample_rate, t.channels, t.bitrate, t.artwork_path,
  t.status, t.metadata_user_edited, t.rating, t.play_count, t.added_at, COALESCE(t.last_played_at, ''),
  COALESCE(a.status, 'none'),
  COALESCE(c.bpm, a.bpm, 0),
  COALESCE(c.key_index, a.key_index),
  COALESCE(a.energy, 0),
  COALESCE(c.genre, NULLIF(a.genre, ''), ''),
  COALESCE(c.mood, NULLIF(a.mood, ''), ''),
  COALESCE(a.vocal_ratio, 0),
  COALESCE(o.provider, '')
)SQL";

constexpr const char* kTrackJoins = R"SQL(
  FROM track t
  LEFT JOIN track_analysis a ON a.track_id = t.id
  LEFT JOIN analysis_correction c ON c.track_id = t.id
  LEFT JOIN online_source o ON o.track_id = t.id
)SQL";

std::string lower (std::string s)
{
    for (auto& c : s)
        c = static_cast<char> (std::tolower (static_cast<unsigned char> (c)));
    return s;
}

std::vector<std::uint8_t> packKeyChanges (const std::vector<core::KeyChange>& changes)
{
    std::vector<double> flat;
    for (const auto& k : changes)
    {
        flat.push_back (k.time);
        flat.push_back (k.key.index());
        flat.push_back (k.confidence);
    }
    return packDoubles (flat);
}

std::vector<core::KeyChange> unpackKeyChanges (const std::vector<std::uint8_t>& blob)
{
    const auto flat = unpackDoubles (blob);
    std::vector<core::KeyChange> result;
    for (std::size_t i = 0; i + 2 < flat.size(); i += 3)
        result.push_back ({ flat[i], core::MusicalKey::fromIndex (static_cast<int> (flat[i + 1])), flat[i + 2] });
    return result;
}

const char* sortColumn (SortField f)
{
    switch (f)
    {
        case SortField::title: return "t.title COLLATE NOCASE";
        case SortField::artist: return "t.artist COLLATE NOCASE";
        case SortField::album: return "t.album COLLATE NOCASE";
        case SortField::bpm: return "COALESCE(c.bpm, a.bpm, 0)";
        case SortField::key: return "COALESCE(c.key_index, a.key_index, 99)";
        case SortField::energy: return "COALESCE(a.energy, 0)";
        case SortField::duration: return "t.duration_s";
        case SortField::genre: return "COALESCE(c.genre, NULLIF(a.genre, ''), t.genre_tag) COLLATE NOCASE";
        case SortField::addedAt: return "t.added_at";
        case SortField::lastPlayed: return "COALESCE(t.last_played_at, '')";
        case SortField::playCount: return "t.play_count";
        case SortField::rating: return "t.rating";
    }
    return "t.artist";
}
} // namespace

//==============================================================================
const char* toString (TrackStatus s) noexcept
{
    switch (s)
    {
        case TrackStatus::ok: return "ok";
        case TrackStatus::missing: return "missing";
        case TrackStatus::unreadable: return "unreadable";
    }
    return "ok";
}

TrackStatus trackStatusFromString (std::string_view s) noexcept
{
    if (s == "missing") return TrackStatus::missing;
    if (s == "unreadable") return TrackStatus::unreadable;
    return TrackStatus::ok;
}

std::string TrackRecord::displayTitle() const
{
    if (! title.empty())
        return title;
    const auto slash = filePath.find_last_of ("/\\");
    auto name = slash == std::string::npos ? filePath : filePath.substr (slash + 1);
    const auto dot = name.find_last_of ('.');
    return dot == std::string::npos ? name : name.substr (0, dot);
}

//==============================================================================
std::vector<std::uint8_t> packDoubles (const std::vector<double>& values)
{
    std::vector<std::uint8_t> out (values.size() * sizeof (double));
    if (! values.empty())
        std::memcpy (out.data(), values.data(), out.size());   // all supported targets are little-endian
    return out;
}

std::vector<double> unpackDoubles (const std::vector<std::uint8_t>& blob)
{
    std::vector<double> out (blob.size() / sizeof (double));
    if (! out.empty())
        std::memcpy (out.data(), blob.data(), out.size() * sizeof (double));
    return out;
}

std::vector<std::uint8_t> packFloats (const std::vector<float>& values)
{
    std::vector<std::uint8_t> out (values.size() * sizeof (float));
    if (! values.empty())
        std::memcpy (out.data(), values.data(), out.size());
    return out;
}

std::vector<float> unpackFloats (const std::vector<std::uint8_t>& blob)
{
    std::vector<float> out (blob.size() / sizeof (float));
    if (! out.empty())
        std::memcpy (out.data(), blob.data(), out.size() * sizeof (float));
    return out;
}

std::string normaliseForMatching (const std::string& text)
{
    auto s = lower (text);
    for (const char* marker : { " feat.", " feat ", " ft.", " ft ", " featuring " })
        if (const auto p = s.find (marker); p != std::string::npos)
            s = s.substr (0, p);
    std::string out;
    bool space = false;
    for (const char c : s)
    {
        const auto u = static_cast<unsigned char> (c);
        if (std::isalnum (u) || u >= 0x80)
        {
            if (space && ! out.empty())
                out.push_back (' ');
            out.push_back (c);
            space = false;
        }
        else
            space = true;
    }
    return out;
}

//==============================================================================
LibraryDatabase::LibraryDatabase (const std::filesystem::path& file) : db (std::make_unique<Database> (file))
{
    migrate();
}

int LibraryDatabase::schemaVersion()
{
    return static_cast<int> (schema::migrations().size());
}

int LibraryDatabase::currentVersion()
{
    return db->userVersion();
}

void LibraryDatabase::migrate()
{
    const auto& steps = schema::migrations();
    auto version = db->userVersion();
    if (version > static_cast<int> (steps.size()))
        throw DatabaseError ("The library was created by a newer version of the application (schema "
                             + std::to_string (version) + ")");
    while (version < static_cast<int> (steps.size()))
    {
        Database::Transaction tx (*db);
        db->exec (steps[static_cast<std::size_t> (version)]);
        db->setUserVersion (version + 1);
        tx.commit();
        ++version;
    }
}

//==============================================================================
TrackRecord LibraryDatabase::readTrack (Statement& s)
{
    TrackRecord t;
    int c = 0;
    t.id = s.getInt (c++);
    t.filePath = s.getText (c++);
    t.fileSize = s.getInt (c++);
    t.fileModified = s.getInt (c++);
    t.contentHash = s.getText (c++);
    t.title = s.getText (c++);
    t.artist = s.getText (c++);
    t.album = s.getText (c++);
    t.albumArtist = s.getText (c++);
    t.genreTag = s.getText (c++);
    t.year = s.getText (c++);
    t.comment = s.getText (c++);
    t.trackNumber = static_cast<int> (s.getInt (c++));
    t.taggedBpm = s.getDouble (c++);
    t.taggedKey = s.getText (c++);
    t.durationSeconds = s.getDouble (c++);
    t.format = s.getText (c++);
    t.sampleRate = static_cast<int> (s.getInt (c++));
    t.channels = static_cast<int> (s.getInt (c++));
    t.bitrate = static_cast<int> (s.getInt (c++));
    t.artworkPath = s.getText (c++);
    t.status = trackStatusFromString (s.getText (c++));
    t.metadataUserEdited = s.getInt (c++) != 0;
    t.rating = static_cast<int> (s.getInt (c++));
    t.playCount = static_cast<int> (s.getInt (c++));
    t.addedAt = s.getText (c++);
    t.lastPlayedAt = s.getText (c++);
    t.analysisStatus = core::analysisStatusFromString (s.getText (c++));
    t.bpm = s.getDouble (c++);
    if (! s.isNull (c))
        t.key = core::MusicalKey::fromIndex (static_cast<int> (s.getInt (c)));
    ++c;
    t.energy = s.getDouble (c++);
    t.genre = s.getText (c++);
    t.mood = s.getText (c++);
    t.vocalRatio = s.getDouble (c++);
    t.onlineProvider = s.getText (c++);
    return t;
}

std::int64_t LibraryDatabase::upsertTrack (const TrackRecord& t)
{
    Database::Transaction tx (*db);
    std::int64_t id = 0;
    bool userEdited = false;
    {
        auto find = db->prepare ("SELECT id, metadata_user_edited FROM track WHERE file_path = ?1");
        find.bind (1, t.filePath);
        if (find.step())
        {
            id = find.getInt (0);
            userEdited = find.getInt (1) != 0;
        }
    }

    if (id == 0)
    {
        auto ins = db->prepare (R"SQL(
INSERT INTO track (file_path, file_size, file_mtime, content_hash, title, artist, album, album_artist, genre_tag,
  year, comment, track_number, tagged_bpm, tagged_key, duration_s, format, sample_rate, channels, bitrate,
  artwork_path, status, added_at)
VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11, ?12, ?13, ?14, ?15, ?16, ?17, ?18, ?19, ?20, ?21, ?22))SQL");
        ins.bind (1, t.filePath).bind (2, t.fileSize).bind (3, t.fileModified).bind (4, t.contentHash)
            .bind (5, t.title).bind (6, t.artist).bind (7, t.album).bind (8, t.albumArtist).bind (9, t.genreTag)
            .bind (10, t.year).bind (11, t.comment).bind (12, t.trackNumber).bind (13, t.taggedBpm).bind (14, t.taggedKey)
            .bind (15, t.durationSeconds).bind (16, t.format).bind (17, t.sampleRate).bind (18, t.channels)
            .bind (19, t.bitrate).bind (20, t.artworkPath).bind (21, toString (t.status))
            .bind (22, t.addedAt.empty() ? utcNowIso() : t.addedAt);
        ins.run();
        id = db->lastInsertId();
    }
    else
    {
        // Technical fields always refresh; descriptive tags only if the user hasn't edited them.
        auto upd = db->prepare (R"SQL(
UPDATE track SET file_size = ?2, file_mtime = ?3, content_hash = ?4, duration_s = ?5, format = ?6,
  sample_rate = ?7, channels = ?8, bitrate = ?9, artwork_path = CASE WHEN ?10 <> '' THEN ?10 ELSE artwork_path END,
  status = ?11, tagged_bpm = ?12, tagged_key = ?13, year = ?14, comment = ?15, track_number = ?16, album_artist = ?17
WHERE id = ?1)SQL");
        upd.bind (1, id).bind (2, t.fileSize).bind (3, t.fileModified).bind (4, t.contentHash)
            .bind (5, t.durationSeconds).bind (6, t.format).bind (7, t.sampleRate).bind (8, t.channels)
            .bind (9, t.bitrate).bind (10, t.artworkPath).bind (11, toString (t.status)).bind (12, t.taggedBpm)
            .bind (13, t.taggedKey).bind (14, t.year).bind (15, t.comment).bind (16, t.trackNumber).bind (17, t.albumArtist);
        upd.run();
        if (! userEdited)
        {
            auto tags = db->prepare ("UPDATE track SET title = ?2, artist = ?3, album = ?4, genre_tag = ?5 WHERE id = ?1");
            tags.bind (1, id).bind (2, t.title).bind (3, t.artist).bind (4, t.album).bind (5, t.genreTag);
            tags.run();
        }
    }
    tx.commit();
    return id;
}

std::optional<TrackRecord> LibraryDatabase::track (std::int64_t id)
{
    auto s = db->prepare (std::string ("SELECT ") + kTrackColumns + kTrackJoins + " WHERE t.id = ?1");
    s.bind (1, id);
    if (s.step())
        return readTrack (s);
    return std::nullopt;
}

std::optional<TrackRecord> LibraryDatabase::trackByPath (const std::string& path)
{
    auto s = db->prepare (std::string ("SELECT ") + kTrackColumns + kTrackJoins + " WHERE t.file_path = ?1");
    s.bind (1, path);
    if (s.step())
        return readTrack (s);
    return std::nullopt;
}

std::vector<TrackRecord> LibraryDatabase::tracks (const TrackQuery& q)
{
    std::string sql = std::string ("SELECT ") + kTrackColumns + kTrackJoins;
    if (q.playlistId != 0)
        sql += " JOIN playlist_track pt ON pt.track_id = t.id AND pt.playlist_id = ?1";
    sql += " WHERE 1 = 1";

    // Parameters are bound by position; ?1 is reserved for the playlist id.
    struct Param
    {
        int kind;   // 0 text, 1 double, 2 int
        std::string text;
        double number = 0.0;
        std::int64_t integer = 0;
    };
    std::vector<Param> params;
    auto add = [&] (Param p) { params.push_back (std::move (p)); return "?" + std::to_string (params.size() + 1); };

    if (! q.text.empty())
    {
        // Every whitespace-separated word must match somewhere.
        std::string word;
        auto flush = [&]
        {
            if (word.empty())
                return;
            const auto p = add ({ 0, "%" + lower (word) + "%" });
            sql += " AND (lower(t.title) LIKE " + p + " ESCAPE '\\' OR lower(t.artist) LIKE " + p
                 + " ESCAPE '\\' OR lower(t.album) LIKE " + p + " ESCAPE '\\' OR lower(t.genre_tag) LIKE " + p
                 + " ESCAPE '\\' OR lower(COALESCE(c.genre, a.genre, '')) LIKE " + p
                 + " ESCAPE '\\' OR lower(COALESCE(a.key_camelot, '')) LIKE " + p
                 + " ESCAPE '\\' OR lower(t.file_path) LIKE " + p + " ESCAPE '\\')";
            word.clear();
        };
        for (const char ch : q.text)
        {
            if (std::isspace (static_cast<unsigned char> (ch)))
                flush();
            else if (ch == '%' || ch == '_' || ch == '\\')
            {
                word.push_back ('\\');
                word.push_back (ch);
            }
            else
                word.push_back (ch);
        }
        flush();
    }
    if (q.bpmMin)
        sql += " AND COALESCE(c.bpm, a.bpm, 0) >= " + add ({ 1, {}, *q.bpmMin });
    if (q.bpmMax)
        sql += " AND COALESCE(c.bpm, a.bpm, 0) <= " + add ({ 1, {}, *q.bpmMax });
    if (q.energyMin)
        sql += " AND COALESCE(a.energy, 0) >= " + add ({ 1, {}, *q.energyMin });
    if (q.energyMax)
        sql += " AND COALESCE(a.energy, 0) <= " + add ({ 1, {}, *q.energyMax });
    if (q.key)
    {
        std::vector<int> keys { q.key->index() };
        if (q.includeCompatibleKeys)
            for (int k = 0; k < 24; ++k)
                if (k != q.key->index() && core::harmonicCompatibility (*q.key, core::MusicalKey::fromIndex (k)) >= 0.85)
                    keys.push_back (k);
        sql += " AND COALESCE(c.key_index, a.key_index) IN (";
        for (std::size_t i = 0; i < keys.size(); ++i)
            sql += (i > 0 ? ", " : "") + add ({ 2, {}, 0.0, keys[i] });
        sql += ")";
    }
    if (! q.genre.empty())
        sql += " AND lower(COALESCE(c.genre, NULLIF(a.genre, ''), t.genre_tag)) = " + add ({ 0, lower (q.genre) });
    if (q.status)
        sql += " AND t.status = " + add ({ 0, toString (*q.status) });
    if (q.analysisStatus)
        sql += " AND COALESCE(a.status, 'none') = " + add ({ 0, core::toString (*q.analysisStatus) });

    if (q.playlistId != 0)
        sql += " ORDER BY pt.position";
    else
        sql += std::string (" ORDER BY ") + sortColumn (q.sortBy) + (q.ascending ? " ASC" : " DESC") + ", t.id";
    if (q.limit > 0)
        sql += " LIMIT " + std::to_string (q.limit) + " OFFSET " + std::to_string (std::max (0, q.offset));

    auto s = db->prepare (sql);
    if (q.playlistId != 0)
        s.bind (1, q.playlistId);
    else if (! params.empty())
        s.bindNull (1);   // ?1 is unused but exists because higher indices are present
    for (std::size_t i = 0; i < params.size(); ++i)
    {
        const auto idx = static_cast<int> (i) + 2;
        const auto& p = params[i];
        if (p.kind == 0)
            s.bind (idx, p.text);
        else if (p.kind == 1)
            s.bind (idx, p.number);
        else
            s.bind (idx, p.integer);
    }

    std::vector<TrackRecord> result;
    while (s.step())
        result.push_back (readTrack (s));
    return result;
}

int LibraryDatabase::trackCount()
{
    auto s = db->prepare ("SELECT COUNT(*) FROM track");
    return s.step() ? static_cast<int> (s.getInt (0)) : 0;
}

std::vector<TrackRecord> LibraryDatabase::tracksWithHash (const std::string& contentHash)
{
    auto s = db->prepare (std::string ("SELECT ") + kTrackColumns + kTrackJoins + " WHERE t.content_hash = ?1 ORDER BY t.id");
    s.bind (1, contentHash);
    std::vector<TrackRecord> result;
    while (s.step())
        result.push_back (readTrack (s));
    return result;
}

void LibraryDatabase::updateMetadata (std::int64_t id, const std::string& title, const std::string& artist,
                                      const std::string& album, const std::string& genre)
{
    auto s = db->prepare ("UPDATE track SET title = ?2, artist = ?3, album = ?4, genre_tag = ?5, metadata_user_edited = 1 WHERE id = ?1");
    s.bind (1, id).bind (2, title).bind (3, artist).bind (4, album).bind (5, genre);
    s.run();
}

void LibraryDatabase::setRating (std::int64_t id, int rating)
{
    auto s = db->prepare ("UPDATE track SET rating = ?2 WHERE id = ?1");
    s.bind (1, id).bind (2, std::clamp (rating, 0, 5));
    s.run();
}

void LibraryDatabase::setStatus (std::int64_t id, TrackStatus status)
{
    auto s = db->prepare ("UPDATE track SET status = ?2 WHERE id = ?1");
    s.bind (1, id).bind (2, toString (status));
    s.run();
}

void LibraryDatabase::relocate (std::int64_t id, const std::string& newPath)
{
    auto s = db->prepare ("UPDATE track SET file_path = ?2, status = 'ok' WHERE id = ?1");
    s.bind (1, id).bind (2, newPath);
    s.run();
}

void LibraryDatabase::removeTrack (std::int64_t id)
{
    Database::Transaction tx (*db);
    // Keep playlist positions contiguous.
    std::vector<std::int64_t> affected;
    {
        auto s = db->prepare ("SELECT DISTINCT playlist_id FROM playlist_track WHERE track_id = ?1");
        s.bind (1, id);
        while (s.step())
            affected.push_back (s.getInt (0));
    }
    std::map<std::int64_t, std::vector<std::int64_t>> remaining;
    for (const auto p : affected)
    {
        auto ids = playlistTrackIds (p);
        ids.erase (std::remove (ids.begin(), ids.end(), id), ids.end());
        remaining[p] = std::move (ids);
    }
    auto del = db->prepare ("DELETE FROM track WHERE id = ?1");
    del.bind (1, id);
    del.run();
    for (auto& [p, ids] : remaining)
    {
        auto clear = db->prepare ("DELETE FROM playlist_track WHERE playlist_id = ?1");
        clear.bind (1, p);
        clear.run();
        auto ins = db->prepare ("INSERT INTO playlist_track (playlist_id, track_id, position) VALUES (?1, ?2, ?3)");
        for (std::size_t i = 0; i < ids.size(); ++i)
        {
            ins.reset();
            ins.bind (1, p).bind (2, ids[i]).bind (3, static_cast<std::int64_t> (i));
            ins.run();
        }
    }
    tx.commit();
}

void LibraryDatabase::markPlayed (std::int64_t id)
{
    auto s = db->prepare ("UPDATE track SET play_count = play_count + 1, last_played_at = ?2 WHERE id = ?1");
    s.bind (1, id).bind (2, utcNowIso());
    s.run();
}

std::vector<TrackRecord> LibraryDatabase::recentlyPlayed (int limit)
{
    auto s = db->prepare (std::string ("SELECT ") + kTrackColumns + kTrackJoins
                          + " WHERE t.last_played_at IS NOT NULL ORDER BY t.last_played_at DESC, t.id DESC LIMIT ?1");
    s.bind (1, std::max (1, limit));
    std::vector<TrackRecord> result;
    while (s.step())
        result.push_back (readTrack (s));
    return result;
}

std::vector<std::vector<std::int64_t>> LibraryDatabase::duplicateGroups()
{
    auto s = db->prepare (R"SQL(
SELECT content_hash, group_concat(id) FROM track
WHERE content_hash IS NOT NULL AND content_hash <> ''
GROUP BY content_hash HAVING COUNT(*) > 1 ORDER BY MIN(id))SQL");
    std::vector<std::vector<std::int64_t>> groups;
    while (s.step())
    {
        std::vector<std::int64_t> ids;
        const auto list = s.getText (1);
        std::size_t start = 0;
        while (start < list.size())
        {
            auto comma = list.find (',', start);
            if (comma == std::string::npos)
                comma = list.size();
            ids.push_back (std::stoll (list.substr (start, comma - start)));
            start = comma + 1;
        }
        std::sort (ids.begin(), ids.end());
        groups.push_back (std::move (ids));
    }
    return groups;
}

std::vector<std::vector<std::int64_t>> LibraryDatabase::probableDuplicateGroups()
{
    struct Item
    {
        std::int64_t id;
        double duration;
    };
    std::map<std::string, std::vector<Item>> byName;
    auto s = db->prepare ("SELECT id, title, artist, duration_s FROM track WHERE title <> ''");
    while (s.step())
    {
        const auto key = normaliseForMatching (s.getText (2)) + "|" + normaliseForMatching (s.getText (1));
        byName[key].push_back ({ s.getInt (0), s.getDouble (3) });
    }
    std::vector<std::vector<std::int64_t>> groups;
    for (auto& [key, items] : byName)
    {
        if (items.size() < 2)
            continue;
        std::sort (items.begin(), items.end(), [] (const Item& a, const Item& b) { return a.duration < b.duration; });
        std::vector<std::int64_t> group { items[0].id };
        for (std::size_t i = 1; i < items.size(); ++i)
        {
            if (std::abs (items[i].duration - items[i - 1].duration) <= 2.0)
                group.push_back (items[i].id);
            else
            {
                if (group.size() > 1)
                    groups.push_back (group);
                group = { items[i].id };
            }
        }
        if (group.size() > 1)
            groups.push_back (group);
    }
    for (auto& g : groups)
        std::sort (g.begin(), g.end());
    return groups;
}

//==============================================================================
void LibraryDatabase::setAnalysisStatus (std::int64_t trackId, core::AnalysisStatus status, const std::string& error)
{
    auto s = db->prepare (R"SQL(
INSERT INTO track_analysis (track_id, status, error) VALUES (?1, ?2, ?3)
ON CONFLICT(track_id) DO UPDATE SET status = excluded.status, error = excluded.error)SQL");
    s.bind (1, trackId).bind (2, core::toString (status)).bind (3, error);
    s.run();
}

void LibraryDatabase::saveAnalysis (std::int64_t trackId, const core::TrackAnalysis& a)
{
    Database::Transaction tx (*db);
    {
        auto s = db->prepare (R"SQL(
INSERT OR REPLACE INTO track_analysis (track_id, status, error, bpm, bpm_confidence, bpm_alternatives, beats, downbeats,
  first_downbeat_s, beats_per_bar, tempo_stability, tempo_changes, key_index, key_camelot, key_confidence, key_changes,
  energy, energy_curve, loudness_db, dynamics, danceability, vocal_ratio, vocal_activity, vocal_confidence,
  genre, genre_confidence, mood, mood_confidence, valence, model_versions, analysed_at)
VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11, ?12, ?13, ?14, ?15, ?16, ?17, ?18, ?19, ?20, ?21, ?22, ?23, ?24,
  ?25, ?26, ?27, ?28, ?29, ?30, ?31))SQL");
        s.bind (1, trackId).bind (2, core::toString (a.status)).bind (3, a.error).bind (4, a.bpm)
            .bind (5, a.bpmConfidence).bindBlob (6, packDoubles (a.bpmAlternatives)).bindBlob (7, packDoubles (a.beats))
            .bindBlob (8, packDoubles (a.downbeats)).bind (9, a.firstDownbeat).bind (10, a.beatsPerBar)
            .bind (11, a.tempoStability).bind (12, a.tempoChanges ? 1 : 0);
        if (a.key)
            s.bind (13, a.key->index()).bind (14, a.key->camelot());
        else
            s.bindNull (13).bind (14, "");
        s.bind (15, a.keyConfidence).bindBlob (16, packKeyChanges (a.keyChanges)).bind (17, a.energy)
            .bindBlob (18, packFloats (a.energyCurve)).bind (19, a.loudnessDb).bind (20, a.dynamics)
            .bind (21, a.danceability).bind (22, a.vocalRatio).bindBlob (23, packFloats (a.vocalActivity))
            .bind (24, a.vocalConfidence).bind (25, a.genre).bind (26, a.genreConfidence).bind (27, a.mood)
            .bind (28, a.moodConfidence).bind (29, a.valence).bind (30, a.modelVersions)
            .bind (31, a.analysedAt.empty() ? utcNowIso() : a.analysedAt);
        s.run();
    }
    {
        auto del = db->prepare ("DELETE FROM track_section WHERE track_id = ?1 AND source = 'model'");
        del.bind (1, trackId);
        del.run();
        auto ins = db->prepare (R"SQL(
INSERT INTO track_section (track_id, start_s, end_s, label, confidence, energy, vocal_ratio, bars, source, model_version)
VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, 'model', ?9))SQL");
        for (const auto& sec : a.sections)
        {
            if (sec.userEdited)
                continue;
            ins.reset();
            ins.bind (1, trackId).bind (2, sec.start).bind (3, sec.end).bind (4, core::toString (sec.label))
                .bind (5, sec.confidence).bind (6, sec.energy).bind (7, sec.vocalRatio).bind (8, sec.bars)
                .bind (9, a.modelVersions);
            ins.run();
        }
    }
    {
        auto del = db->prepare ("DELETE FROM track_mixpoint WHERE track_id = ?1");
        del.bind (1, trackId);
        del.run();
        auto ins = db->prepare (R"SQL(
INSERT INTO track_mixpoint (track_id, time_s, kind, section, score, energy, vocals_nearby, phrase_bars, reason)
VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9))SQL");
        for (const auto& m : a.mixPoints)
        {
            ins.reset();
            ins.bind (1, trackId).bind (2, m.time).bind (3, m.kind == core::MixPointKind::entry ? "entry" : "exit")
                .bind (4, core::toString (m.section)).bind (5, m.score).bind (6, m.energy)
                .bind (7, m.vocalsNearby ? 1 : 0).bind (8, m.phraseBars).bind (9, m.reason);
            ins.run();
        }
    }
    tx.commit();
}

std::optional<core::TrackAnalysis> LibraryDatabase::rawAnalysis (std::int64_t trackId)
{
    auto s = db->prepare (R"SQL(
SELECT status, error, bpm, bpm_confidence, bpm_alternatives, beats, downbeats, first_downbeat_s, beats_per_bar,
  tempo_stability, tempo_changes, key_index, key_confidence, key_changes, energy, energy_curve, loudness_db, dynamics,
  danceability, vocal_ratio, vocal_activity, vocal_confidence, genre, genre_confidence, mood, mood_confidence, valence,
  model_versions, COALESCE(analysed_at, '')
FROM track_analysis WHERE track_id = ?1)SQL");
    s.bind (1, trackId);
    if (! s.step())
        return std::nullopt;

    core::TrackAnalysis a;
    int c = 0;
    a.status = core::analysisStatusFromString (s.getText (c++));
    a.error = s.getText (c++);
    a.bpm = s.getDouble (c++);
    a.bpmConfidence = s.getDouble (c++);
    a.bpmAlternatives = unpackDoubles (s.getBlob (c++));
    a.beats = unpackDoubles (s.getBlob (c++));
    a.downbeats = unpackDoubles (s.getBlob (c++));
    a.firstDownbeat = s.getDouble (c++);
    a.beatsPerBar = static_cast<int> (s.getInt (c++));
    a.tempoStability = s.getDouble (c++);
    a.tempoChanges = s.getInt (c++) != 0;
    if (! s.isNull (c))
        a.key = core::MusicalKey::fromIndex (static_cast<int> (s.getInt (c)));
    ++c;
    a.keyConfidence = s.getDouble (c++);
    a.keyChanges = unpackKeyChanges (s.getBlob (c++));
    a.energy = s.getDouble (c++);
    a.energyCurve = unpackFloats (s.getBlob (c++));
    a.loudnessDb = s.getDouble (c++);
    a.dynamics = s.getDouble (c++);
    a.danceability = s.getDouble (c++);
    a.vocalRatio = s.getDouble (c++);
    a.vocalActivity = unpackFloats (s.getBlob (c++));
    a.vocalConfidence = s.getDouble (c++);
    a.genre = s.getText (c++);
    a.genreConfidence = s.getDouble (c++);
    a.mood = s.getText (c++);
    a.moodConfidence = s.getDouble (c++);
    a.valence = s.getDouble (c++);
    a.modelVersions = s.getText (c++);
    a.analysedAt = s.getText (c++);

    auto sec = db->prepare (R"SQL(
SELECT start_s, end_s, label, confidence, energy, vocal_ratio, bars FROM track_section
WHERE track_id = ?1 AND source = 'model' ORDER BY start_s)SQL");
    sec.bind (1, trackId);
    while (sec.step())
    {
        core::Section x;
        x.start = sec.getDouble (0);
        x.end = sec.getDouble (1);
        x.label = core::sectionLabelFromString (sec.getText (2));
        x.confidence = sec.getDouble (3);
        x.energy = sec.getDouble (4);
        x.vocalRatio = sec.getDouble (5);
        x.bars = static_cast<int> (sec.getInt (6));
        a.sections.push_back (x);
    }

    auto mp = db->prepare (R"SQL(
SELECT time_s, kind, section, score, energy, vocals_nearby, phrase_bars, reason FROM track_mixpoint
WHERE track_id = ?1 ORDER BY time_s)SQL");
    mp.bind (1, trackId);
    while (mp.step())
    {
        core::MixPoint m;
        m.time = mp.getDouble (0);
        m.kind = mp.getText (1) == "exit" ? core::MixPointKind::exit : core::MixPointKind::entry;
        m.section = core::sectionLabelFromString (mp.getText (2));
        m.score = mp.getDouble (3);
        m.energy = mp.getDouble (4);
        m.vocalsNearby = mp.getInt (5) != 0;
        m.phraseBars = static_cast<int> (mp.getInt (6));
        m.reason = mp.getText (7);
        a.mixPoints.push_back (m);
    }
    return a;
}

std::optional<core::TrackAnalysis> LibraryDatabase::analysis (std::int64_t trackId)
{
    auto a = rawAnalysis (trackId);
    if (! a)
        return a;
    const auto corr = correction (trackId);
    if (! corr.empty())
    {
        double length = 0.0;
        auto s = db->prepare ("SELECT duration_s FROM track WHERE id = ?1");
        s.bind (1, trackId);
        if (s.step())
            length = s.getDouble (0);
        core::applyCorrection (*a, corr, length);
    }
    return a;
}

std::vector<std::int64_t> LibraryDatabase::tracksNeedingAnalysis (int limit)
{
    std::string sql = R"SQL(
SELECT t.id FROM track t LEFT JOIN track_analysis a ON a.track_id = t.id
WHERE t.status = 'ok' AND (a.status IS NULL OR a.status IN ('none', 'pending', 'running'))
ORDER BY t.id)SQL";
    if (limit > 0)
        sql += " LIMIT " + std::to_string (limit);
    auto s = db->prepare (sql);
    std::vector<std::int64_t> ids;
    while (s.step())
        ids.push_back (s.getInt (0));
    return ids;
}

void LibraryDatabase::saveCorrection (std::int64_t trackId, const core::AnalysisCorrection& c)
{
    Database::Transaction tx (*db);
    {
        auto s = db->prepare (R"SQL(
INSERT OR REPLACE INTO analysis_correction (track_id, bpm, first_downbeat_s, key_index, genre, mood, updated_at)
VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7))SQL");
        s.bind (1, trackId).bindOptional (2, c.bpm).bindOptional (3, c.firstDownbeat);
        if (c.key)
            s.bind (4, c.key->index());
        else
            s.bindNull (4);
        s.bindOptional (5, c.genre).bindOptional (6, c.mood).bind (7, utcNowIso());
        s.run();
    }
    {
        auto del = db->prepare ("DELETE FROM track_section WHERE track_id = ?1 AND source = 'user'");
        del.bind (1, trackId);
        del.run();
    }
    if (c.sections)
    {
        auto ins = db->prepare (R"SQL(
INSERT INTO track_section (track_id, start_s, end_s, label, confidence, energy, vocal_ratio, bars, source)
VALUES (?1, ?2, ?3, ?4, 1.0, ?5, ?6, ?7, 'user'))SQL");
        for (const auto& sec : *c.sections)
        {
            ins.reset();
            ins.bind (1, trackId).bind (2, sec.start).bind (3, sec.end).bind (4, core::toString (sec.label))
                .bind (5, sec.energy).bind (6, sec.vocalRatio).bind (7, sec.bars);
            ins.run();
        }
    }
    tx.commit();
}

core::AnalysisCorrection LibraryDatabase::correction (std::int64_t trackId)
{
    core::AnalysisCorrection c;
    auto s = db->prepare ("SELECT bpm, first_downbeat_s, key_index, genre, mood FROM analysis_correction WHERE track_id = ?1");
    s.bind (1, trackId);
    if (s.step())
    {
        c.bpm = s.getOptionalDouble (0);
        c.firstDownbeat = s.getOptionalDouble (1);
        if (! s.isNull (2))
            c.key = core::MusicalKey::fromIndex (static_cast<int> (s.getInt (2)));
        if (! s.isNull (3))
            c.genre = s.getText (3);
        if (! s.isNull (4))
            c.mood = s.getText (4);
    }
    auto sec = db->prepare (R"SQL(
SELECT start_s, end_s, label, energy, vocal_ratio, bars FROM track_section
WHERE track_id = ?1 AND source = 'user' ORDER BY start_s)SQL");
    sec.bind (1, trackId);
    std::vector<core::Section> sections;
    while (sec.step())
    {
        core::Section x;
        x.start = sec.getDouble (0);
        x.end = sec.getDouble (1);
        x.label = core::sectionLabelFromString (sec.getText (2));
        x.confidence = 1.0;
        x.energy = sec.getDouble (3);
        x.vocalRatio = sec.getDouble (4);
        x.bars = static_cast<int> (sec.getInt (5));
        x.userEdited = true;
        sections.push_back (x);
    }
    if (! sections.empty())
        c.sections = std::move (sections);
    return c;
}

void LibraryDatabase::clearCorrection (std::int64_t trackId)
{
    Database::Transaction tx (*db);
    auto a = db->prepare ("DELETE FROM analysis_correction WHERE track_id = ?1");
    a.bind (1, trackId);
    a.run();
    auto b = db->prepare ("DELETE FROM track_section WHERE track_id = ?1 AND source = 'user'");
    b.bind (1, trackId);
    b.run();
    tx.commit();
}

//==============================================================================
void LibraryDatabase::setCuePoint (std::int64_t trackId, const CuePoint& cue)
{
    auto s = db->prepare (R"SQL(
INSERT INTO cue_point (track_id, slot, time_s, label) VALUES (?1, ?2, ?3, ?4)
ON CONFLICT(track_id, slot) DO UPDATE SET time_s = excluded.time_s, label = excluded.label)SQL");
    s.bind (1, trackId).bind (2, cue.slot).bind (3, cue.time).bind (4, cue.label);
    s.run();
}

void LibraryDatabase::removeCuePoint (std::int64_t trackId, int slot)
{
    auto s = db->prepare ("DELETE FROM cue_point WHERE track_id = ?1 AND slot = ?2");
    s.bind (1, trackId).bind (2, slot);
    s.run();
}

std::vector<CuePoint> LibraryDatabase::cuePoints (std::int64_t trackId)
{
    auto s = db->prepare ("SELECT slot, time_s, label FROM cue_point WHERE track_id = ?1 ORDER BY slot");
    s.bind (1, trackId);
    std::vector<CuePoint> result;
    while (s.step())
        result.push_back ({ static_cast<int> (s.getInt (0)), s.getDouble (1), s.getText (2) });
    return result;
}

//==============================================================================
std::int64_t LibraryDatabase::createPlaylist (const std::string& name)
{
    auto s = db->prepare ("INSERT INTO playlist (name, created_at, updated_at) VALUES (?1, ?2, ?2)");
    s.bind (1, name).bind (2, utcNowIso());
    s.run();
    return db->lastInsertId();
}

void LibraryDatabase::renamePlaylist (std::int64_t id, const std::string& name)
{
    auto s = db->prepare ("UPDATE playlist SET name = ?2, updated_at = ?3 WHERE id = ?1");
    s.bind (1, id).bind (2, name).bind (3, utcNowIso());
    s.run();
}

void LibraryDatabase::deletePlaylist (std::int64_t id)
{
    auto s = db->prepare ("DELETE FROM playlist WHERE id = ?1");
    s.bind (1, id);
    s.run();
}

std::vector<Playlist> LibraryDatabase::playlists()
{
    auto s = db->prepare (R"SQL(
SELECT p.id, p.name, COUNT(pt.track_id), COALESCE(SUM(t.duration_s), 0), p.created_at, p.updated_at
FROM playlist p
LEFT JOIN playlist_track pt ON pt.playlist_id = p.id
LEFT JOIN track t ON t.id = pt.track_id
GROUP BY p.id ORDER BY p.name COLLATE NOCASE, p.id)SQL");
    std::vector<Playlist> result;
    while (s.step())
        result.push_back ({ s.getInt (0), s.getText (1), static_cast<int> (s.getInt (2)), s.getDouble (3), s.getText (4),
                            s.getText (5) });
    return result;
}

std::vector<std::int64_t> LibraryDatabase::playlistTrackIds (std::int64_t id)
{
    auto s = db->prepare ("SELECT track_id FROM playlist_track WHERE playlist_id = ?1 ORDER BY position");
    s.bind (1, id);
    std::vector<std::int64_t> ids;
    while (s.step())
        ids.push_back (s.getInt (0));
    return ids;
}

void LibraryDatabase::touchPlaylist (std::int64_t id)
{
    auto s = db->prepare ("UPDATE playlist SET updated_at = ?2 WHERE id = ?1");
    s.bind (1, id).bind (2, utcNowIso());
    s.run();
}

void LibraryDatabase::setPlaylistTracks (std::int64_t id, const std::vector<std::int64_t>& trackIds)
{
    Database::Transaction tx (*db);
    auto clear = db->prepare ("DELETE FROM playlist_track WHERE playlist_id = ?1");
    clear.bind (1, id);
    clear.run();
    auto ins = db->prepare ("INSERT INTO playlist_track (playlist_id, track_id, position) VALUES (?1, ?2, ?3)");
    for (std::size_t i = 0; i < trackIds.size(); ++i)
    {
        ins.reset();
        ins.bind (1, id).bind (2, trackIds[i]).bind (3, static_cast<std::int64_t> (i));
        ins.run();
    }
    touchPlaylist (id);
    tx.commit();
}

void LibraryDatabase::appendToPlaylist (std::int64_t id, const std::vector<std::int64_t>& trackIds)
{
    auto ids = playlistTrackIds (id);
    ids.insert (ids.end(), trackIds.begin(), trackIds.end());
    setPlaylistTracks (id, ids);
}

void LibraryDatabase::removeFromPlaylist (std::int64_t id, int position)
{
    auto ids = playlistTrackIds (id);
    if (position < 0 || position >= static_cast<int> (ids.size()))
        return;
    ids.erase (ids.begin() + position);
    setPlaylistTracks (id, ids);
}

void LibraryDatabase::movePlaylistItem (std::int64_t id, int from, int to)
{
    auto ids = playlistTrackIds (id);
    const auto n = static_cast<int> (ids.size());
    if (from < 0 || from >= n || to < 0 || to >= n || from == to)
        return;
    const auto item = ids[static_cast<std::size_t> (from)];
    ids.erase (ids.begin() + from);
    ids.insert (ids.begin() + to, item);
    setPlaylistTracks (id, ids);
}

//==============================================================================
std::int64_t LibraryDatabase::addWatchFolder (const std::string& path, bool recursive)
{
    auto s = db->prepare (R"SQL(
INSERT INTO watch_folder (path, recursive) VALUES (?1, ?2)
ON CONFLICT(path) DO UPDATE SET recursive = excluded.recursive)SQL");
    s.bind (1, path).bind (2, recursive ? 1 : 0);
    s.run();
    auto q = db->prepare ("SELECT id FROM watch_folder WHERE path = ?1");
    q.bind (1, path);
    return q.step() ? q.getInt (0) : 0;
}

void LibraryDatabase::removeWatchFolder (std::int64_t id)
{
    auto s = db->prepare ("DELETE FROM watch_folder WHERE id = ?1");
    s.bind (1, id);
    s.run();
}

std::vector<WatchFolder> LibraryDatabase::watchFolders()
{
    auto s = db->prepare ("SELECT id, path, recursive, COALESCE(last_scan_at, '') FROM watch_folder ORDER BY path");
    std::vector<WatchFolder> result;
    while (s.step())
        result.push_back ({ s.getInt (0), s.getText (1), s.getInt (2) != 0, s.getText (3) });
    return result;
}

void LibraryDatabase::markFolderScanned (std::int64_t id)
{
    auto s = db->prepare ("UPDATE watch_folder SET last_scan_at = ?2 WHERE id = ?1");
    s.bind (1, id).bind (2, utcNowIso());
    s.run();
}

//==============================================================================
void LibraryDatabase::setSetting (const std::string& key, const std::string& value)
{
    auto s = db->prepare ("INSERT OR REPLACE INTO app_setting (key, value) VALUES (?1, ?2)");
    s.bind (1, key).bind (2, value);
    s.run();
}

std::string LibraryDatabase::setting (const std::string& key, const std::string& fallback)
{
    auto s = db->prepare ("SELECT value FROM app_setting WHERE key = ?1");
    s.bind (1, key);
    return s.step() ? s.getText (0) : fallback;
}

void LibraryDatabase::deleteSession (std::int64_t sessionId)
{
    Database::Transaction tx (*db);
    for (const char* sql : { "DELETE FROM transition WHERE session_id = ?1", "DELETE FROM session_track WHERE session_id = ?1",
                             "DELETE FROM dj_session WHERE id = ?1" })
    {
        auto s = db->prepare (sql);
        s.bind (1, sessionId);
        s.run();
    }
    tx.commit();
}

//== Online music ================================================================
void LibraryDatabase::setOnlineSource (std::int64_t trackId, const OnlineSource& src)
{
    auto s = db->prepare ("INSERT INTO online_source (track_id, provider, remote_id, permalink, artwork_url, added_at) "
                          "VALUES (?1, ?2, ?3, ?4, ?5, ?6) ON CONFLICT(track_id) DO UPDATE SET provider = ?2, remote_id = ?3, "
                          "permalink = ?4, artwork_url = ?5");
    s.bind (1, trackId).bind (2, src.provider).bind (3, src.remoteId).bind (4, src.permalink).bind (5, src.artworkUrl)
        .bind (6, utcNowIso());
    s.step();
}

std::optional<OnlineSource> LibraryDatabase::onlineSource (std::int64_t trackId)
{
    auto s = db->prepare ("SELECT track_id, provider, remote_id, permalink, artwork_url FROM online_source WHERE track_id = ?1");
    s.bind (1, trackId);
    if (! s.step())
        return std::nullopt;
    return OnlineSource { s.getInt (0), s.getText (1), s.getText (2), s.getText (3), s.getText (4) };
}

std::int64_t LibraryDatabase::trackForOnline (const std::string& provider, const std::string& remoteId)
{
    auto s = db->prepare ("SELECT track_id FROM online_source WHERE provider = ?1 AND remote_id = ?2");
    s.bind (1, provider).bind (2, remoteId);
    return s.step() ? s.getInt (0) : 0;
}

std::vector<OnlineSource> LibraryDatabase::onlineSources()
{
    std::vector<OnlineSource> out;
    auto s = db->prepare ("SELECT track_id, provider, remote_id, permalink, artwork_url FROM online_source ORDER BY track_id");
    while (s.step())
        out.push_back ({ s.getInt (0), s.getText (1), s.getText (2), s.getText (3), s.getText (4) });
    return out;
}

void LibraryDatabase::setImportItems (std::int64_t playlistId, const std::vector<ImportItem>& items)
{
    Database::Transaction tx (*db);
    {
        auto del = db->prepare ("DELETE FROM import_item WHERE playlist_id = ?1");
        del.bind (1, playlistId);
        del.step();
    }
    const auto now = utcNowIso();
    int position = 0;
    for (const auto& it : items)
    {
        auto s = db->prepare ("INSERT INTO import_item (playlist_id, position, source, title, artist, album, isrc, duration_s, "
                              "matched_track_id, matched_from, created_at) VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11)");
        s.bind (1, playlistId).bind (2, static_cast<std::int64_t> (position++)).bind (3, it.source).bind (4, it.title)
            .bind (5, it.artist).bind (6, it.album).bind (7, it.isrc).bind (8, it.durationSeconds);
        if (it.matchedTrackId != 0)
            s.bind (9, it.matchedTrackId);
        else
            s.bindNull (9);
        s.bind (10, it.matchedFrom).bind (11, now);
        s.step();
    }
    tx.commit();
}

std::vector<ImportItem> LibraryDatabase::importItems (std::int64_t playlistId)
{
    std::vector<ImportItem> out;
    auto s = db->prepare ("SELECT id, playlist_id, source, title, artist, album, isrc, duration_s, COALESCE(matched_track_id, 0), "
                          "matched_from FROM import_item WHERE playlist_id = ?1 ORDER BY position");
    s.bind (1, playlistId);
    while (s.step())
    {
        ImportItem it;
        it.id = s.getInt (0);
        it.playlistId = s.getInt (1);
        it.source = s.getText (2);
        it.title = s.getText (3);
        it.artist = s.getText (4);
        it.album = s.getText (5);
        it.isrc = s.getText (6);
        it.durationSeconds = s.getDouble (7);
        it.matchedTrackId = s.getInt (8);
        it.matchedFrom = s.getText (9);
        out.push_back (std::move (it));
    }
    return out;
}

void LibraryDatabase::deleteFeedback()
{
    Database::Transaction tx (*db);
    db->exec ("DELETE FROM feedback; UPDATE transition SET rating = NULL;");
    tx.commit();
}

void LibraryDatabase::deleteHistoryAndFeedback()
{
    Database::Transaction tx (*db);
    db->exec ("DELETE FROM transition; DELETE FROM session_track; DELETE FROM dj_session; DELETE FROM feedback;"
              "UPDATE track SET play_count = 0, last_played_at = NULL;");
    tx.commit();
}

//== Sessions ======================================================================
std::int64_t LibraryDatabase::startSession (const std::string& mode, const std::string& config)
{
    auto s = db->prepare ("INSERT INTO dj_session (mode, config, started_at) VALUES (?1, ?2, ?3)");
    s.bind (1, mode).bind (2, config).bind (3, utcNowIso());
    s.run();
    return db->lastInsertId();
}

void LibraryDatabase::endSession (std::int64_t sessionId)
{
    auto s = db->prepare ("UPDATE dj_session SET ended_at = ?2 WHERE id = ?1 AND ended_at IS NULL");
    s.bind (1, sessionId).bind (2, utcNowIso());
    s.run();
}

void LibraryDatabase::addSessionOverride (std::int64_t sessionId)
{
    auto s = db->prepare ("UPDATE dj_session SET user_overrides = user_overrides + 1 WHERE id = ?1");
    s.bind (1, sessionId);
    s.run();
}

std::vector<SessionRecord> LibraryDatabase::sessions (int limit)
{
    auto s = db->prepare ("SELECT s.id, s.mode, s.config, s.started_at, COALESCE(s.ended_at, ''), s.user_overrides,"
                          " (SELECT COUNT(*) FROM session_track st WHERE st.session_id = s.id)"
                          " FROM dj_session s ORDER BY s.started_at DESC, s.id DESC LIMIT ?1");
    s.bind (1, std::max (1, limit));
    std::vector<SessionRecord> out;
    while (s.step())
    {
        SessionRecord r;
        r.id = s.getInt (0);
        r.mode = s.getText (1);
        r.config = s.getText (2);
        r.startedAt = s.getText (3);
        r.endedAt = s.getText (4);
        r.userOverrides = static_cast<int> (s.getInt (5));
        r.trackCount = static_cast<int> (s.getInt (6));
        out.push_back (std::move (r));
    }
    return out;
}

std::int64_t LibraryDatabase::addSessionTrack (std::int64_t sessionId, std::int64_t trackId, const std::string& chosenBy)
{
    auto s = db->prepare ("INSERT INTO session_track (session_id, track_id, position, started_at, chosen_by)"
                          " VALUES (?1, ?2, (SELECT COALESCE(MAX(position), 0) + 1 FROM session_track WHERE session_id = ?1), ?3, ?4)");
    s.bind (1, sessionId).bind (2, trackId).bind (3, utcNowIso()).bind (4, chosenBy);
    s.run();
    return db->lastInsertId();
}

void LibraryDatabase::endSessionTrack (std::int64_t sessionTrackId, bool skipped)
{
    auto s = db->prepare ("UPDATE session_track SET ended_at = ?2, skipped = ?3 WHERE id = ?1");
    s.bind (1, sessionTrackId).bind (2, utcNowIso()).bind (3, skipped ? 1 : 0);
    s.run();
}

std::vector<SessionTrackRecord> LibraryDatabase::sessionTracks (std::int64_t sessionId)
{
    auto s = db->prepare ("SELECT st.id, st.session_id, COALESCE(st.track_id, 0), st.position, COALESCE(st.started_at, ''),"
                          " COALESCE(st.ended_at, ''), st.skipped, st.chosen_by, COALESCE(t.title, ''), COALESCE(t.artist, '')"
                          " FROM session_track st LEFT JOIN track t ON t.id = st.track_id"
                          " WHERE st.session_id = ?1 ORDER BY st.position");
    s.bind (1, sessionId);
    std::vector<SessionTrackRecord> out;
    while (s.step())
    {
        SessionTrackRecord r;
        r.id = s.getInt (0);
        r.sessionId = s.getInt (1);
        r.trackId = s.getInt (2);
        r.position = static_cast<int> (s.getInt (3));
        r.startedAt = s.getText (4);
        r.endedAt = s.getText (5);
        r.skipped = s.getInt (6) != 0;
        r.chosenBy = s.getText (7);
        r.title = s.getText (8);
        r.artist = s.getText (9);
        out.push_back (std::move (r));
    }
    return out;
}

std::int64_t LibraryDatabase::addTransition (const TransitionRecord& t)
{
    auto s = db->prepare ("INSERT INTO transition (session_id, outgoing_track_id, incoming_track_id, exit_s, entry_s, duration_s,"
                          " technique, tempo_settings, score, score_breakdown, status, explanation, user_override, created_at)"
                          " VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11, ?12, ?13, ?14)");
    if (t.sessionId > 0) s.bind (1, t.sessionId); else s.bindNull (1);
    if (t.outgoingTrackId > 0) s.bind (2, t.outgoingTrackId); else s.bindNull (2);
    if (t.incomingTrackId > 0) s.bind (3, t.incomingTrackId); else s.bindNull (3);
    s.bind (4, t.exitSeconds).bind (5, t.entrySeconds).bind (6, t.durationSeconds).bind (7, t.technique)
        .bind (8, t.tempoSettings).bind (9, t.score).bind (10, t.scoreBreakdown)
        .bind (11, t.status.empty() ? std::string ("planned") : t.status).bind (12, t.explanation)
        .bind (13, t.userOverride ? 1 : 0).bind (14, utcNowIso());
    s.run();
    return db->lastInsertId();
}

void LibraryDatabase::setTransitionStatus (std::int64_t transitionId, const std::string& status)
{
    auto s = db->prepare ("UPDATE transition SET status = ?2, user_override = user_override OR (?2 = 'overridden') WHERE id = ?1");
    s.bind (1, transitionId).bind (2, status);
    s.run();
}

void LibraryDatabase::rateTransition (std::int64_t transitionId, int rating)
{
    auto s = db->prepare ("UPDATE transition SET rating = ?2 WHERE id = ?1");
    s.bind (1, transitionId).bind (2, std::clamp (rating, -1, 1));
    s.run();
}

std::vector<TransitionRecord> LibraryDatabase::transitions (std::int64_t sessionId)
{
    auto s = db->prepare ("SELECT id, COALESCE(session_id, 0), COALESCE(outgoing_track_id, 0), COALESCE(incoming_track_id, 0),"
                          " COALESCE(exit_s, 0), COALESCE(entry_s, 0), COALESCE(duration_s, 0), technique, tempo_settings,"
                          " COALESCE(score, 0), score_breakdown, status, explanation, user_override, rating, created_at"
                          " FROM transition WHERE session_id = ?1 ORDER BY id");
    s.bind (1, sessionId);
    std::vector<TransitionRecord> out;
    while (s.step())
    {
        TransitionRecord r;
        r.id = s.getInt (0);
        r.sessionId = s.getInt (1);
        r.outgoingTrackId = s.getInt (2);
        r.incomingTrackId = s.getInt (3);
        r.exitSeconds = s.getDouble (4);
        r.entrySeconds = s.getDouble (5);
        r.durationSeconds = s.getDouble (6);
        r.technique = s.getText (7);
        r.tempoSettings = s.getText (8);
        r.score = s.getDouble (9);
        r.scoreBreakdown = s.getText (10);
        r.status = s.getText (11);
        r.explanation = s.getText (12);
        r.userOverride = s.getInt (13) != 0;
        if (! s.isNull (14))
            r.rating = static_cast<int> (s.getInt (14));
        r.createdAt = s.getText (15);
        out.push_back (std::move (r));
    }
    return out;
}

std::vector<TransitionRecord> LibraryDatabase::ratedTransitions (int limit)
{
    auto s = db->prepare ("SELECT id, COALESCE(session_id, 0), COALESCE(outgoing_track_id, 0), COALESCE(incoming_track_id, 0),"
                          " COALESCE(exit_s, 0), COALESCE(entry_s, 0), COALESCE(duration_s, 0), technique, tempo_settings,"
                          " COALESCE(score, 0), score_breakdown, status, explanation, user_override, rating, created_at"
                          " FROM transition WHERE rating IS NOT NULL ORDER BY id DESC LIMIT ?1");
    s.bind (1, static_cast<std::int64_t> (limit));
    std::vector<TransitionRecord> out;
    while (s.step())
    {
        TransitionRecord r;
        r.id = s.getInt (0);
        r.sessionId = s.getInt (1);
        r.outgoingTrackId = s.getInt (2);
        r.incomingTrackId = s.getInt (3);
        r.exitSeconds = s.getDouble (4);
        r.entrySeconds = s.getDouble (5);
        r.durationSeconds = s.getDouble (6);
        r.technique = s.getText (7);
        r.tempoSettings = s.getText (8);
        r.score = s.getDouble (9);
        r.scoreBreakdown = s.getText (10);
        r.status = s.getText (11);
        r.explanation = s.getText (12);
        r.userOverride = s.getInt (13) != 0;
        if (! s.isNull (14))
            r.rating = static_cast<int> (s.getInt (14));
        r.createdAt = s.getText (15);
        out.push_back (std::move (r));
    }
    return out;
}

std::int64_t LibraryDatabase::addFeedback (const std::string& kind, const std::string& targetType, std::int64_t targetId,
                                           const std::string& value)
{
    auto s = db->prepare ("INSERT INTO feedback (kind, target_type, target_id, value, created_at) VALUES (?1, ?2, ?3, ?4, ?5)");
    s.bind (1, kind).bind (2, targetType).bind (3, targetId).bind (4, value).bind (5, utcNowIso());
    s.run();
    return db->lastInsertId();
}

std::vector<FeedbackRecord> LibraryDatabase::feedback (int limit)
{
    auto s = db->prepare ("SELECT id, kind, target_type, COALESCE(target_id, 0), value, created_at FROM feedback"
                          " ORDER BY id DESC LIMIT ?1");
    s.bind (1, std::max (1, limit));
    std::vector<FeedbackRecord> out;
    while (s.step())
    {
        FeedbackRecord r;
        r.id = s.getInt (0);
        r.kind = s.getText (1);
        r.targetType = s.getText (2);
        r.targetId = s.getInt (3);
        r.value = s.getText (4);
        r.createdAt = s.getText (5);
        out.push_back (std::move (r));
    }
    return out;
}

} // namespace aidj::data
