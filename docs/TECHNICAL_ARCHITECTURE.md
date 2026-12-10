# Technical Architecture

## Stack (verified 2026-12-09)

| Layer | Choice | Version |
|---|---|---|
| Language | C++20 | MSVC (VS 2022 17.x / VS 2026 18.x); GCC 13 for Linux CI |
| App + audio framework | JUCE | 9.0.7 (pinned tag) |
| Build | CMake + presets | >= 3.22 (CI runner has 4.5) |
| Tests | Catch2 v3 + CTest | v3.16.1 |
| Database | SQLite (vendored amalgamation) | 3.55.0 |
| Time-stretch (key lock) | Signalsmith Stretch (MIT) | 1.4.0 |
| AI inference | ONNX Runtime | not yet added (analysis and decisions are DSP + rules today) |

## Module layout and dependency rules

```
 src/app       Presentation      JUCE GUI: pages, decks, mixer, library, settings
     |
 src/control   DJ Control        DeckController, LibraryScanner, TrackLoadService, AnalysisService,
     |                           AutoDj (Autopilot / Co-pilot), DemoLibrary
     |                           (message thread + worker threads; talks to the engine via commands)
     +--------------+------------------+------------------+
     |              |                  |                  |
 src/audio      src/analysis       src/brain          src/data
 Audio engine   Music intelligence  AI DJ decisions    SQLite library (WAL, migrations)
 (JUCE)         (pure C++ DSP)      (pure C++ rules)   (pure C++)
     |              |                  |                  |
     +--------------+------------------+------------------+
                    |
 src/core       Pure C++20: commands + validation, automation scripts, mixer maths, musical keys,
                track profile types, tag reader, fingerprints. No JUCE, no OS headers.
```

* `core`, `analysis` and `data` compile with only the C++ standard library (plus the vendored
  SQLite). Business logic (analysis, and from M3 compatibility scoring, transition plans, session
  planning) lives there, so it is unit-testable and portable.
* `audio` may use JUCE but no UI classes. It is the only module that touches audio buffers.
* `app` may not process audio. It talks to the engine only via `post()`/`loadTrack()`/`snapshot()`.
* Platform specifics go behind adapters. Today JUCE's `AudioDeviceManager` is the device adapter
  (WASAPI / DirectSound on Windows); OS-specific code (e.g. Windows Credential Manager, Media
  Foundation AAC decoder) will live in `src/platform/windows` behind interfaces declared in `core`.
* JUCE modules are compiled once into the static library `aidj_juce` and shared by the app, tool
  and tests.

## Real-time audio design (spec Part 5 "important architectural requirement")

```
 control thread (UI, DJ control, later the AI DJ)       audio thread (device callback)
 ------------------------------------------------       ------------------------------
 TrackLoadService: decode on a worker thread
 engine.loadTrack(deck, shared_ptr<DecodedTrack>)  -->
 engine.post(cmd)      -- validate --> SpscQueue<EngineMessage> --> drain at block start, apply
 engine.submitScript() -- validate -->            (same queue)  --> run timed commands + ramps
                                                                    render decks (varispeed or
                                                                    Signalsmith key lock) -> EQ ->
                                                                    filter -> faders/crossfader ->
                                                                    FX -> master -> limiter
 engine.collectGarbage() <------- SpscQueue<Garbage> (retired tracks / scripts)
 engine.snapshot()        <------- atomics (position, rate, levels, loop, sync, script progress)
```

Guarantees, each covered by a test:

* No allocation, lock or file I/O in `getNextAudioBlock` (operator-new counting test while
  playing two decks with EQ, filter, FX, key lock, loops and a running automation script).
* Tracks are decoded fully into memory on worker threads (D-013); the audio thread only reads.
* Retired tracks and scripts are freed on the control thread.
* Commands are validated before queuing; the engine also tolerates bad input defensively.
* Click-free transport and seeks (10 ms fades, 4 ms de-click), smoothed gains.
* Automation scripts (the AI DJ's output from M3) run on the audio thread against deck positions,
  so a stalled AI cannot stall a transition; touching a ramped control cancels that ramp.

## Music intelligence (M2)

`aidj::analysis::analyseAudio()` turns decoded audio into a `core::TrackAnalysis`:

1. Features at 22.05 kHz, 2048/512 STFT: band-wise spectral flux (onsets, kick band), RMS, band
   energies, centroid, chroma, tonal peakiness and pitch motion in the vocal band.
2. Rhythm: comb-filter tempo search with a tempo prior; dynamic-programming beat tracking to measure
   steadiness; constant grid fitted at 0.01 BPM on the eighth-note comb; beat vs off-beat phase from
   kick onsets; downbeats from kick, bass and harmonic change.
3. Key: chroma correlated with Temperley profiles; windowed key changes.
4. Energy curve, loudness, dynamics, danceability; vocal activity estimate (low confidence).
5. Structure: bar-synchronous novelty (4- and 8-bar windows) on the phrase grid, labels from
   relative intensity, drums, bass and position; mixing points with scores and reasons.

Every result carries confidences and `modelVersions`; user corrections are stored separately and
applied on read. `control::AnalysisService` runs this on a low-priority thread with its own DB
connection. Genre is left empty until a classifier with a commercial-friendly licence is added.

## AI DJ (M3, M4)

```
 AI DJ Studio (UI) --request text--> brain::parseSessionRequest --> SessionRequest
 AutoDj.tick() 20 Hz (message thread)
   TrackSelector.rank(library, context)   compatibility (6 weighted factors) + energy plan
        |                                 + request fit + rating + seeded variety, with reasons
   DeckController.loadTrack(next) on the free deck (background decode)
   planTransition(from, to, position)     every (exit, entry, technique) option scored;
        |                                 output = setup commands + AutomationScript
   engine.post(setup); engine.submitScript(script)   (validated again by the engine)
        v
 audio thread: script fires play / ramps / pause at deck positions, sync keeps beats locked
   AutoDj sees the outgoing deck stop -> records the transition -> chooses the next track
```

Safety: the music never waits for the AI. If no transition is armed when a track ends, the next
one starts at once; if loading fails, another track is chosen; Emergency stop cancels the script
and fades the master in one second; touching a control the script is moving hands that control
back to the user. Sessions, tracks, transitions (technique, timing, score breakdown, explanation,
status) and feedback (rejected suggestions, overrides) are stored for history and learning.

## Personalisation, planning and controllers (M6)

* `brain::PreferenceModel` folds stored feedback (likes, skips, rejected / chosen suggestions,
  transition thumbs) into bounded biases per track, artist, genre and technique. The selector
  gives taste the top 20 points of a track's score; the planner multiplies technique options by
  at most 15 %. Both explain themselves.
* `brain::SetPlanner` runs the same selector over a simulated set clock to plan a whole set,
  re-plan after a point around locked tracks, and export it. `AutoDj` plays a plan as a queue.
* `control::MidiMap` (pure) + `app::MidiController` (JUCE MIDI inputs, message thread).
* `control::musicServices` / `CredentialStore` (Windows Credential Manager).
* `control::sessionReport` / `sessionCsv` for the history page and exports.

## Distribution (M7)

* Inno Setup installer (`installer/`), generated third-party notices (`cmake/ThirdPartyNotices.cmake`),
  app icon (`resources/`), `core::Version` + `control::evaluateUpdateManifest` for the opt-in
  update check (`AIDJ_UPDATE_FEED_URL`).

## Threads

| Thread | Owner | Work |
|---|---|---|
| Message thread | JUCE | UI, command validation, track preparation, garbage collection |
| Audio device thread | WASAPI/DirectSound via JUCE | `AudioEngine::getNextAudioBlock` only |
| Decode pool | `TrackLoadService` (2 threads) | decode files for the decks |
| Library scanner | `LibraryScanner` | import, tags, fingerprints, relinking (own DB connection) |
| Analysis | `AnalysisService` (low priority) | decode + analyse pending tracks (own DB connection) |
| MIDI input | JUCE / WinMM | decode MIDI, hand it to the message thread |
| Update check | short-lived thread (user-initiated) | one HTTPS request, result to the message thread |
