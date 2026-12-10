# Technical Architecture

## Stack (verified 2026-12-09)

| Layer | Choice | Version |
|---|---|---|
| Language | C++20 | MSVC (VS 2022 17.x / VS 2026 18.x); GCC 13 for Linux CI |
| App + audio framework | JUCE | 9.0.7 (pinned tag) |
| Build | CMake + presets | >= 3.22 (CI runner has 4.5) |
| Tests | Catch2 v3 + CTest | v3.16.1 |
| Database | SQLite (Milestone 1) | not yet added |
| AI inference | ONNX Runtime (Milestone 2+) | not yet added |

## Module layout and dependency rules

```
 src/app       Presentation      JUCE GUI: pages, decks, mixer, library, settings
     |
 src/control   DJ Control        DeckController, LibraryScanner, TrackLoadService, AnalysisService
     |                           (message thread + worker threads; talks to the engine via commands)
     +--------------+------------------+
     |              |                  |
 src/audio      src/analysis       src/data
 Audio engine   Music intelligence  SQLite library (WAL, migrations)
 (JUCE)         (pure C++ DSP)      (pure C++)
     |              |                  |
     +--------------+------------------+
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

## Threads

| Thread | Owner | Work |
|---|---|---|
| Message thread | JUCE | UI, command validation, track preparation, garbage collection |
| Audio device thread | WASAPI/DirectSound via JUCE | `AudioEngine::getNextAudioBlock` only |
| Decode pool | `TrackLoadService` (2 threads) | decode files for the decks |
| Library scanner | `LibraryScanner` | import, tags, fingerprints, relinking (own DB connection) |
| Analysis | `AnalysisService` (low priority) | decode + analyse pending tracks (own DB connection) |
