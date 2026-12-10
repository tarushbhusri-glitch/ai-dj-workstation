# Database Schema (design, implemented in Milestone 1)

SQLite, one file at `%APPDATA%\AI DJ Workstation\library.db`. Audio is never stored in the database:
tracks reference original files; large analysis assets (beat arrays, waveforms, energy curves,
stems) live in `%LOCALAPPDATA%\AI DJ Workstation\analysis\<track_id>\` and are referenced by path +
content hash.

## Conventions

* `PRAGMA foreign_keys = ON`, `journal_mode = WAL`, `user_version` = schema version.
* Migrations are numbered SQL files applied in order inside a transaction (`migrations/0001_init.sql`, ...).
  Each has a test that migrates an empty DB and a DB at the previous version.
* Times are seconds (REAL) from track start; timestamps are UTC ISO-8601 TEXT.
* Every AI/DSP prediction stores `confidence` (0-1) and `model_version`; user corrections are kept
  separately so they survive re-analysis.
* All DB access runs off the audio thread.

## Entities

```sql
CREATE TABLE track (
  id INTEGER PRIMARY KEY,
  file_path TEXT NOT NULL UNIQUE,
  file_size INTEGER, file_mtime TEXT, content_hash TEXT,   -- duplicate + moved-file detection (LIB-06/07)
  title TEXT, artist TEXT, album TEXT, genre_tag TEXT,
  duration_s REAL, format TEXT, sample_rate INTEGER, channels INTEGER, bitrate INTEGER,
  artwork_path TEXT, metadata_json TEXT,
  status TEXT NOT NULL DEFAULT 'ok',                       -- ok | missing | moved | unreadable
  added_at TEXT NOT NULL, last_played_at TEXT
);

CREATE TABLE track_analysis (
  id INTEGER PRIMARY KEY,
  track_id INTEGER NOT NULL REFERENCES track(id) ON DELETE CASCADE,
  status TEXT NOT NULL,                                    -- pending | running | done | failed
  bpm REAL, bpm_confidence REAL, bpm_alternatives_json TEXT,
  beatgrid_path TEXT, first_downbeat_s REAL, time_signature TEXT, tempo_stability REAL,
  key TEXT, key_confidence REAL, key_changes_json TEXT,
  energy_mean REAL, energy_curve_path TEXT,
  vocal_ratio REAL, vocal_activity_path TEXT,
  genre TEXT, genre_confidence REAL, mood TEXT, mood_confidence REAL,
  model_versions_json TEXT NOT NULL,                       -- {"beats":"beat_this-final0@x", ...}
  analysed_at TEXT, error TEXT
);

CREATE TABLE track_section (
  id INTEGER PRIMARY KEY,
  track_id INTEGER NOT NULL REFERENCES track(id) ON DELETE CASCADE,
  start_s REAL NOT NULL, end_s REAL NOT NULL,
  label TEXT NOT NULL,                                     -- intro|verse|prechorus|chorus|bridge|breakdown|buildup|drop|outro|instrumental|other
  confidence REAL, energy REAL, has_vocals INTEGER,
  source TEXT NOT NULL,                                    -- model | user
  model_version TEXT
);

CREATE TABLE track_stem (
  id INTEGER PRIMARY KEY,
  track_id INTEGER NOT NULL REFERENCES track(id) ON DELETE CASCADE,
  stem TEXT NOT NULL,                                      -- vocals|drums|bass|other
  file_path TEXT NOT NULL, model_version TEXT, created_at TEXT
);

CREATE TABLE playlist (id INTEGER PRIMARY KEY, name TEXT NOT NULL, created_at TEXT, updated_at TEXT);
CREATE TABLE playlist_track (
  playlist_id INTEGER NOT NULL REFERENCES playlist(id) ON DELETE CASCADE,
  track_id INTEGER NOT NULL REFERENCES track(id) ON DELETE CASCADE,
  position INTEGER NOT NULL, PRIMARY KEY (playlist_id, position)
);

CREATE TABLE dj_session (
  id INTEGER PRIMARY KEY,
  config_json TEXT NOT NULL,                               -- duration, genres, mood, energy curve, exclusions
  mode TEXT NOT NULL,                                      -- autopilot | copilot | manual
  started_at TEXT NOT NULL, ended_at TEXT
);
CREATE TABLE session_track (
  id INTEGER PRIMARY KEY,
  session_id INTEGER NOT NULL REFERENCES dj_session(id) ON DELETE CASCADE,
  track_id INTEGER REFERENCES track(id) ON DELETE SET NULL,
  position INTEGER NOT NULL, started_at TEXT, ended_at TEXT,
  skipped INTEGER NOT NULL DEFAULT 0, chosen_by TEXT        -- ai | user
);

CREATE TABLE transition (
  id INTEGER PRIMARY KEY,
  session_id INTEGER REFERENCES dj_session(id) ON DELETE CASCADE,
  outgoing_track_id INTEGER REFERENCES track(id), incoming_track_id INTEGER REFERENCES track(id),
  exit_s REAL, entry_s REAL, duration_s REAL,
  technique TEXT,                                          -- blend|eq|bass_swap|filter|echo_out|loop|vocal_swap|stem|cut|...
  tempo_json TEXT, eq_json TEXT,
  score REAL, score_breakdown_json TEXT,
  status TEXT NOT NULL,                                    -- planned|approved|rejected|executed|aborted
  explanation TEXT, user_override INTEGER NOT NULL DEFAULT 0, created_at TEXT
);

CREATE TABLE user_profile (id INTEGER PRIMARY KEY, name TEXT NOT NULL, settings_json TEXT NOT NULL, updated_at TEXT);
CREATE TABLE feedback (
  id INTEGER PRIMARY KEY,
  profile_id INTEGER REFERENCES user_profile(id) ON DELETE CASCADE,
  kind TEXT NOT NULL,                                      -- transition_rating|skip|accept|reject|correction
  target_type TEXT, target_id INTEGER, value_json TEXT, created_at TEXT
);
CREATE TABLE device_profile (id INTEGER PRIMARY KEY, name TEXT, device_type TEXT, device_name TEXT,
                             sample_rate INTEGER, buffer_size INTEGER, settings_xml TEXT, updated_at TEXT);
CREATE TABLE provider_connection (
  id INTEGER PRIMARY KEY, provider TEXT NOT NULL,
  enabled INTEGER NOT NULL DEFAULT 0,                      -- disabled until rights are confirmed
  credential_ref TEXT,                                     -- key name in Windows Credential Manager, never the secret
  permissions_json TEXT, updated_at TEXT
);

CREATE INDEX idx_track_artist ON track(artist);
CREATE INDEX idx_track_title ON track(title);
CREATE INDEX idx_analysis_track ON track_analysis(track_id);
CREATE INDEX idx_section_track ON track_section(track_id, start_s);
```

Milestone 0 persists only the audio device choice (`audio-device.xml`, JUCE's format), which will
migrate into `device_profile`.

## Schema v2 (version 1.1, online music)

```sql
CREATE TABLE online_source (            -- a library track whose audio is streamed into the cache
  track_id INTEGER PRIMARY KEY REFERENCES track(id) ON DELETE CASCADE,
  provider TEXT NOT NULL,               -- audius | soundcloud
  remote_id TEXT NOT NULL, permalink TEXT, artwork_url TEXT, added_at TEXT,
  UNIQUE (provider, remote_id)
);
CREATE TABLE import_item (              -- every song of an imported (Spotify) playlist, in order
  id INTEGER PRIMARY KEY,
  playlist_id INTEGER NOT NULL REFERENCES playlist(id) ON DELETE CASCADE,
  position INTEGER NOT NULL, source TEXT,  title TEXT, artist TEXT, album TEXT, isrc TEXT, duration_s REAL,
  matched_track_id INTEGER REFERENCES track(id) ON DELETE SET NULL,   -- NULL = no playable copy found
  matched_from TEXT, created_at TEXT    -- library | audius | soundcloud
);
```
