# Changelog

## 1.1.0 (2026-12-10)

Songs without downloading by hand.

* **Online Music page**: search Audius (free, no key) and SoundCloud (your own API keys) and play
  a song straight on a deck. Songs stream into the app's private cache, join the library with the
  service's title, artist, genre, BPM and key, and are analysed for beat-matched mixing.
* **AI DJ online songs**: Autopilot / Co-pilot fetch about 12 Audius songs that fit the request
  and mix them in; with an empty library Autopilot starts when the first ones are ready.
* **Spotify import**: Liked Songs and your playlists (official Web API, PKCE sign-in with your
  own Client ID, metadata only). Songs are matched to your files, Audius or SoundCloud; the rest
  are listed with Beatport / Bandcamp / Juno links. Saved as a "Spotify: name" playlist.
* **Stream cache** with a size limit (default 10 GB), least recently played removed first; removed
  songs stream again automatically when played.
* SoundCloud HLS streams (fMP4 and MPEG-TS AAC) are assembled for playback through Media
  Foundation. DRM-protected services stay unavailable, with the reason shown.
* Keyboard: F3 = Online Music; pages are now F1-F8.

## 1.0.0 (2026-12-10)

First complete version of every milestone in the master specification (Windows).

* **M0 Foundation**: C++20 / JUCE 9 / CMake app shell, audio device selection, real-time engine,
  tests and CI (VS 2022 + VS 2026).
* **M1 Core DJ**: library (import, tags, playlists, search, relinking, duplicates), two decks with
  waveforms, hot cues, loops, sync, key lock, EQ, filter, FX, crossfader.
* **M2 Music intelligence**: BPM, beat grid, downbeats, key, energy, sections, mix points, all
  correctable.
* **M3 AI DJ**: plain-English requests, explained track choices, beat-matched transitions run by
  the engine, session history.
* **M4 Advanced transitions**: bass swap, EQ band swap, filter fade, vocal swap, build-up into the
  drop, loop-out, echo / reverb out, quick cut, mid-song mixes, tempo glide, live re-planning.
* **M5 Modes**: Manual, Co-pilot (three levels) and Autopilot, switchable mid-set; beginner and
  professional interfaces; emergency stop.
* **M6 Personalisation**: learning from feedback, exclusions / favourites / familiar-first
  requests, set planner with export and queue playback, Session History page, MIDI learn,
  honest music-services page, configurable AI weights.
* **M7 Release readiness**: Windows installer tested in CI, opt-in update check, app icon,
  security audit with fixes and a robustness suite, performance tests, user guide, licensing and
  release documentation.
