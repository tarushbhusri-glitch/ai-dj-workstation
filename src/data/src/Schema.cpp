// Versioned schema migrations (spec Part 13: "Use database migrations").
// Each entry upgrades the schema by one version inside a transaction. Never edit a released
// migration: append a new one.
#include "Schema.h"

namespace aidj::data::schema
{

const std::vector<std::string_view>& migrations()
{
    static const std::vector<std::string_view> list {
        // ---- v1: Milestone 1 initial schema (all entities from spec Part 13) ----------------
        R"SQL(
CREATE TABLE track (
  id INTEGER PRIMARY KEY,
  file_path TEXT NOT NULL UNIQUE,
  file_size INTEGER NOT NULL DEFAULT 0,
  file_mtime INTEGER NOT NULL DEFAULT 0,
  content_hash TEXT,
  title TEXT NOT NULL DEFAULT '', artist TEXT NOT NULL DEFAULT '', album TEXT NOT NULL DEFAULT '',
  album_artist TEXT NOT NULL DEFAULT '', genre_tag TEXT NOT NULL DEFAULT '', year TEXT NOT NULL DEFAULT '',
  comment TEXT NOT NULL DEFAULT '', track_number INTEGER NOT NULL DEFAULT 0,
  tagged_bpm REAL NOT NULL DEFAULT 0, tagged_key TEXT NOT NULL DEFAULT '',
  duration_s REAL NOT NULL DEFAULT 0, format TEXT NOT NULL DEFAULT '',
  sample_rate INTEGER NOT NULL DEFAULT 0, channels INTEGER NOT NULL DEFAULT 0, bitrate INTEGER NOT NULL DEFAULT 0,
  artwork_path TEXT NOT NULL DEFAULT '',
  status TEXT NOT NULL DEFAULT 'ok',
  metadata_user_edited INTEGER NOT NULL DEFAULT 0,
  rating INTEGER NOT NULL DEFAULT 0,
  play_count INTEGER NOT NULL DEFAULT 0,
  added_at TEXT NOT NULL,
  last_played_at TEXT
);
CREATE INDEX idx_track_artist ON track(artist COLLATE NOCASE);
CREATE INDEX idx_track_title ON track(title COLLATE NOCASE);
CREATE INDEX idx_track_hash ON track(content_hash);
CREATE INDEX idx_track_last_played ON track(last_played_at);

CREATE TABLE watch_folder (
  id INTEGER PRIMARY KEY,
  path TEXT NOT NULL UNIQUE,
  recursive INTEGER NOT NULL DEFAULT 1,
  last_scan_at TEXT
);

CREATE TABLE track_analysis (
  track_id INTEGER PRIMARY KEY REFERENCES track(id) ON DELETE CASCADE,
  status TEXT NOT NULL DEFAULT 'pending',
  error TEXT NOT NULL DEFAULT '',
  bpm REAL NOT NULL DEFAULT 0, bpm_confidence REAL NOT NULL DEFAULT 0, bpm_alternatives BLOB,
  beats BLOB, downbeats BLOB, first_downbeat_s REAL NOT NULL DEFAULT 0, beats_per_bar INTEGER NOT NULL DEFAULT 4,
  tempo_stability REAL NOT NULL DEFAULT 0, tempo_changes INTEGER NOT NULL DEFAULT 0,
  key_index INTEGER, key_camelot TEXT NOT NULL DEFAULT '', key_confidence REAL NOT NULL DEFAULT 0, key_changes BLOB,
  energy REAL NOT NULL DEFAULT 0, energy_curve BLOB, loudness_db REAL NOT NULL DEFAULT 0,
  dynamics REAL NOT NULL DEFAULT 0, danceability REAL NOT NULL DEFAULT 0,
  vocal_ratio REAL NOT NULL DEFAULT 0, vocal_activity BLOB, vocal_confidence REAL NOT NULL DEFAULT 0,
  genre TEXT NOT NULL DEFAULT '', genre_confidence REAL NOT NULL DEFAULT 0,
  mood TEXT NOT NULL DEFAULT '', mood_confidence REAL NOT NULL DEFAULT 0, valence REAL NOT NULL DEFAULT 0.5,
  model_versions TEXT NOT NULL DEFAULT '',
  analysed_at TEXT
);
CREATE INDEX idx_analysis_status ON track_analysis(status);

CREATE TABLE track_section (
  id INTEGER PRIMARY KEY,
  track_id INTEGER NOT NULL REFERENCES track(id) ON DELETE CASCADE,
  start_s REAL NOT NULL, end_s REAL NOT NULL,
  label TEXT NOT NULL,
  confidence REAL NOT NULL DEFAULT 0, energy REAL NOT NULL DEFAULT 0, vocal_ratio REAL NOT NULL DEFAULT 0,
  bars INTEGER NOT NULL DEFAULT 0,
  source TEXT NOT NULL,              -- model | user
  model_version TEXT NOT NULL DEFAULT ''
);
CREATE INDEX idx_section_track ON track_section(track_id, source, start_s);

CREATE TABLE track_mixpoint (
  id INTEGER PRIMARY KEY,
  track_id INTEGER NOT NULL REFERENCES track(id) ON DELETE CASCADE,
  time_s REAL NOT NULL, kind TEXT NOT NULL, section TEXT NOT NULL,
  score REAL NOT NULL, energy REAL NOT NULL, vocals_nearby INTEGER NOT NULL, phrase_bars INTEGER NOT NULL,
  reason TEXT NOT NULL DEFAULT ''
);
CREATE INDEX idx_mixpoint_track ON track_mixpoint(track_id);

CREATE TABLE analysis_correction (
  track_id INTEGER PRIMARY KEY REFERENCES track(id) ON DELETE CASCADE,
  bpm REAL, first_downbeat_s REAL, key_index INTEGER, genre TEXT, mood TEXT,
  updated_at TEXT NOT NULL
);

CREATE TABLE cue_point (
  id INTEGER PRIMARY KEY,
  track_id INTEGER NOT NULL REFERENCES track(id) ON DELETE CASCADE,
  slot INTEGER NOT NULL,             -- 0 = main cue, 1..8 hot cues
  time_s REAL NOT NULL,
  label TEXT NOT NULL DEFAULT '',
  UNIQUE (track_id, slot)
);

CREATE TABLE track_stem (
  id INTEGER PRIMARY KEY,
  track_id INTEGER NOT NULL REFERENCES track(id) ON DELETE CASCADE,
  stem TEXT NOT NULL, file_path TEXT NOT NULL, model_version TEXT NOT NULL DEFAULT '', created_at TEXT
);

CREATE TABLE playlist (
  id INTEGER PRIMARY KEY, name TEXT NOT NULL, created_at TEXT NOT NULL, updated_at TEXT NOT NULL
);
CREATE TABLE playlist_track (
  playlist_id INTEGER NOT NULL REFERENCES playlist(id) ON DELETE CASCADE,
  track_id INTEGER NOT NULL REFERENCES track(id) ON DELETE CASCADE,
  position INTEGER NOT NULL,
  PRIMARY KEY (playlist_id, position)
);
CREATE INDEX idx_playlist_track_track ON playlist_track(track_id);

CREATE TABLE user_profile (
  id INTEGER PRIMARY KEY, name TEXT NOT NULL, settings TEXT NOT NULL DEFAULT '', updated_at TEXT NOT NULL
);

CREATE TABLE dj_session (
  id INTEGER PRIMARY KEY,
  profile_id INTEGER REFERENCES user_profile(id) ON DELETE SET NULL,
  config TEXT NOT NULL DEFAULT '',
  mode TEXT NOT NULL,
  started_at TEXT NOT NULL, ended_at TEXT,
  user_overrides INTEGER NOT NULL DEFAULT 0
);
CREATE TABLE session_track (
  id INTEGER PRIMARY KEY,
  session_id INTEGER NOT NULL REFERENCES dj_session(id) ON DELETE CASCADE,
  track_id INTEGER REFERENCES track(id) ON DELETE SET NULL,
  position INTEGER NOT NULL, started_at TEXT, ended_at TEXT,
  skipped INTEGER NOT NULL DEFAULT 0, chosen_by TEXT NOT NULL DEFAULT 'user'
);
CREATE INDEX idx_session_track_session ON session_track(session_id, position);

CREATE TABLE transition (
  id INTEGER PRIMARY KEY,
  session_id INTEGER REFERENCES dj_session(id) ON DELETE CASCADE,
  outgoing_track_id INTEGER REFERENCES track(id) ON DELETE SET NULL,
  incoming_track_id INTEGER REFERENCES track(id) ON DELETE SET NULL,
  exit_s REAL, entry_s REAL, duration_s REAL,
  technique TEXT NOT NULL DEFAULT '',
  tempo_settings TEXT NOT NULL DEFAULT '', eq_changes TEXT NOT NULL DEFAULT '',
  score REAL, score_breakdown TEXT NOT NULL DEFAULT '',
  status TEXT NOT NULL,
  explanation TEXT NOT NULL DEFAULT '',
  user_override INTEGER NOT NULL DEFAULT 0,
  rating INTEGER,
  created_at TEXT NOT NULL
);
CREATE INDEX idx_transition_session ON transition(session_id);

CREATE TABLE feedback (
  id INTEGER PRIMARY KEY,
  profile_id INTEGER REFERENCES user_profile(id) ON DELETE CASCADE,
  kind TEXT NOT NULL,
  target_type TEXT NOT NULL DEFAULT '', target_id INTEGER,
  value TEXT NOT NULL DEFAULT '',
  created_at TEXT NOT NULL
);
CREATE INDEX idx_feedback_kind ON feedback(kind, created_at);

CREATE TABLE device_profile (
  id INTEGER PRIMARY KEY, name TEXT NOT NULL, device_type TEXT NOT NULL DEFAULT '', device_name TEXT NOT NULL DEFAULT '',
  sample_rate INTEGER NOT NULL DEFAULT 0, buffer_size INTEGER NOT NULL DEFAULT 0, settings_xml TEXT NOT NULL DEFAULT '',
  updated_at TEXT NOT NULL
);

CREATE TABLE provider_connection (
  id INTEGER PRIMARY KEY,
  provider TEXT NOT NULL UNIQUE,
  enabled INTEGER NOT NULL DEFAULT 0,
  credential_ref TEXT NOT NULL DEFAULT '',
  permissions TEXT NOT NULL DEFAULT '',
  updated_at TEXT NOT NULL
);

CREATE TABLE app_setting (
  key TEXT PRIMARY KEY, value TEXT NOT NULL
);
)SQL",
        // ---- v2: online music (Audius / SoundCloud streams cached locally, Spotify imports) --
        R"SQL(
CREATE TABLE online_source (
  track_id INTEGER PRIMARY KEY REFERENCES track(id) ON DELETE CASCADE,
  provider TEXT NOT NULL,
  remote_id TEXT NOT NULL,
  permalink TEXT NOT NULL DEFAULT '',
  artwork_url TEXT NOT NULL DEFAULT '',
  added_at TEXT NOT NULL,
  UNIQUE (provider, remote_id)
);
CREATE TABLE import_item (
  id INTEGER PRIMARY KEY,
  playlist_id INTEGER NOT NULL REFERENCES playlist(id) ON DELETE CASCADE,
  position INTEGER NOT NULL,
  source TEXT NOT NULL DEFAULT 'spotify',
  title TEXT NOT NULL DEFAULT '', artist TEXT NOT NULL DEFAULT '', album TEXT NOT NULL DEFAULT '',
  isrc TEXT NOT NULL DEFAULT '', duration_s REAL NOT NULL DEFAULT 0,
  matched_track_id INTEGER REFERENCES track(id) ON DELETE SET NULL,
  matched_from TEXT NOT NULL DEFAULT '',
  created_at TEXT NOT NULL
);
CREATE INDEX idx_import_item_playlist ON import_item(playlist_id, position);
)SQL",
    };
    return list;
}

} // namespace aidj::data::schema
