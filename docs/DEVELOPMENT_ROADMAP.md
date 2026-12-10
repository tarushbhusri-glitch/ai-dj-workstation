# Development Roadmap

Platform: Windows x64 (macOS deferred by product decision, architecture kept portable).

| Milestone | Deliverable | Status |
|---|---|---|
| M0 Foundation | Working application foundation | **Complete** (2026-12-09) |
| M1 Core DJ workstation | Working manual two-deck DJ app | **Complete** (2026-12-10) |
| M2 Music intelligence | App analyses and describes songs | **Complete** (2026-12-10) |
| M3 Initial AI DJ | Working automatic mixing engine | **Complete** (2026-12-10) |
| M4 Advanced transitions | Mid-song, vocal-aware, stem-style transitions | **Complete** (2026-12-10) |
| M5 Operating modes | Autopilot / Co-pilot / Manual, beginner + pro UI | **Complete** (2026-12-10) |
| M6 Personalisation + integrations | Preferences, feedback, set planner, history, controllers | **Complete** (2026-12-10) |
| M7 Commercial readiness | Packaging, updates, audits, licensing | **Complete** (2026-12-10), release decisions open (see below) |

## M0 - Foundation (complete)

Done: environment inspection; JUCE 9.0.7 + CMake 3.22+ verified; licence register; docs; CMake
C++20 project with presets for VS 2022 / VS 2026; layered modules (core / audio / app / tools);
JUCE desktop app; audio device discovery, selection and persistence; real-time-safe engine with
lock-free command queue and off-thread track retirement; single-deck playback with play, pause, stop,
seek, gain, level meter, drag-and-drop; decoders WAV/AIFF/FLAC/Ogg Vorbis/Opus/MP3; Catch2 test
suite (41 tests) + CLI verifier + GUI smoke test; GitHub Actions Windows build producing the .exe.

Open items carried forward:
* AAC/M4A decoding (needs a Media Foundation adapter on Windows).
* Real-speaker verification is manual (CI machines have no audio endpoint): run
  `aidj_playcheck --play` on the dev PC.
* ASIO not enabled (requires Steinberg SDK licence acceptance).

## M1 - Core DJ workstation (complete)

Two in-memory decks; 3-band isolator EQ with kills, one-knob filter, channel faders, crossfader
curves, master limiter, headphone cue (outputs 3/4); echo / reverb / flanger / gate FX; tempo
fader with ranges, key lock and key shift (Signalsmith Stretch); CDJ cue, 8 hot cues, beat loops,
loop in/out, beat jump, sync with phase lock, nudge; automation scripts with manual takeover;
SQLite library (schema v1, all spec entities) with import, watched folders, tags, artwork,
relinking of moved files, missing / duplicate detection, playlists, ratings, metadata edits;
AAC/M4A via Media Foundation; desktop UI with navigation, decks, waveforms, mixer, library and
settings; GUI smoke test with screenshots in CI.

## M2 - Music intelligence (complete)

Pure C++ analysis library (`src/analysis`): tempo (0.01 BPM grid fit), beats, downbeats, key and key
changes, energy curve, loudness, danceability, vocal estimate, sections (intro / build-up / drop /
breakdown / outro ...), mixing points with reasons, mood estimate; confidences and algorithm
versions stored. Background `AnalysisService`; deck shows BPM, key, current section and bars to
the next one; overview shows structure and mixing points; beat-grid corrections (halve / double /
set bar start / shift / reset) and re-analysis. `aidj_analyze` CLI.

Deferred: neural models via ONNX Runtime (Beat This! for beats, a licensed vocal / genre model).
The DSP pipeline keeps the .exe self-contained and fast on an i3; the neural models will plug in
behind the same `TrackAnalysis` interface when ONNX Runtime is added to the build.

## M3 - Initial AI DJ (complete)

`src/brain` (pure C++): plain-English session requests parsed by rules into duration, genres, BPM
range, energy arc, vocals, mood and mixing style; six-factor compatibility score with the spec's
default weights (configurable) and reasons; next-track selection (request filters, energy plan,
no repeats, artist spacing, seeded variety, relaxes instead of stopping); transition planner that
outputs a validated engine script plus deck preparation. `control::AutoDj` runs Autopilot and
Co-pilot sessions (preloading, safety net when a track ends, pick another, mix now, play longer,
stop, emergency stop) and records sessions, transitions and feedback. AI DJ Studio page, demo
tracks, `aidj_automix` offline renderer used as an end-to-end test in CI.

## M4 - Advanced transitions (complete)

The planner scores every (exit, entry, technique) option: mid-song exits and entries, vocal-aware
vocal swaps, genre-adaptive styles (house/techno, progressive/trance, drum and bass, hip hop/pop,
ambient), build-up into the drop (drop-to-drop), 32-bar EQ band swap, loop-out for abrupt endings,
filter fade for key clashes, echo / reverb out when tempos are too far apart, quick cuts; a tempo
glide back to each track's own tempo after the mix. Live re-planning when the request changes
(Update plan), when the outgoing track is moved past the transition point or its tempo changes, and
manual takeover is detected and respected.

Stem-based transitions: implemented as EQ-band swaps and labelled as such. True stems need a
source-separation model; the well-known ones (Demucs, Spleeter/Open-Unmix weights trained on
MUSDB18) have non-commercial training-data terms, so none is bundled (see AI_RESEARCH.md). The
engine and planner are ready for a stem layer once a commercially usable model is chosen.

## M5 - Multiple operating modes (complete)

Manual, Co-pilot and Autopilot share one engine and switch at any moment without touching the
audio: switching to Autopilot adopts the playing deck, switching to Co-pilot turns a planned mix
back into a suggestion, switching to Manual lets a running transition finish on its own.
Co-pilot has three automation levels (suggest only; suggest and prepare the free deck; mix when
approved). When the user mixes by hand, the AI follows and records it. Mode switch and a
collapsible AI assistant strip on the Professional Decks page, mode in the status bar, Shift+Esc
emergency stop. Beginner interface (default): Home with START MIXING / Create a Mix / Continue a
Mix / Explore Music, simple pickers in AI DJ Studio (genre, mood, energy, length, style, playlist),
simplified decks; Professional interface adds hot cues, loops, beat jump, grid editing, key shift.

## M6 - Personalisation, history, set planner, controllers (complete)

* **Learning from feedback**: likes, dislikes, skips, rejected suggestions, chosen alternatives
  and thumbs on transitions build a transparent preference model (recency-weighted) that nudges
  track choice (track, artist, genre) and the transition technique, always with a reason shown.
  Settings shows what was learned and can forget it.
* **Requests**: exclusions ("no techno", artists / tracks in the planner), favourites, "start with
  familiar songs", "increase the energy gradually", "house party" is not a genre, "commercial" =
  pop; Bollywood / bhangra and Latin / Afro genre families. Scoring weights are user settings.
* **Set planner** (Playlists and Sets page): whole-set plans on a simulated set clock, energy
  curve vs. tracks, notes when the library cannot fill the request, edit / lock / re-plan,
  save as playlist, M3U / text export, play with Autopilot as a dynamic queue.
* **Session History** page: tracks, who chose them, transitions with technique, score and
  explanation; rate afterwards, save as playlist, export text / CSV, replay request, delete.
* **MIDI controllers**: MIDI learn for deck, mixer and AI actions (relative jog wheels).
* **Streaming services**: listed honestly as not available (no agreements, no fake sign-in);
  Windows Credential Manager store ready for permitted integrations.

## M7 - Commercial readiness (complete; owner decisions open)

* Windows installer (Inno Setup): per-user install, Start menu, optional desktop icon, uninstaller
  that keeps or deletes the library on request; built and silently installed, run and uninstalled
  in CI on every push.
* Opt-in update check (HTTPS manifest, never installs by itself), app icon, version 1.0.0.
* Security audit (`docs/SECURITY_AUDIT.md`): three fixes, robustness (fuzz) suite, sanitizer runs.
* Performance: ranking 3,000 tracks ~7 ms, planning a 2-hour set from 1,500 tracks ~0.1 s
  (Release, Linux CI-class machine); offline 14-minute Autopilot render with analysis of 4 tracks
  ~17 s. Real-time audio path unchanged (allocation-free callback test).
* Docs: `USER_GUIDE.md`, `LICENSING.md`, `RELEASE.md`, `SECURITY_AUDIT.md`, `CHANGELOG.md`.

Open decisions for the owner before a public release: JUCE licence (AGPLv3 vs commercial),
product name / publisher, code-signing certificate, update server, and whether to add a learned
beat tracker (Beat This!, MIT) and a commercially licensed stem model.
