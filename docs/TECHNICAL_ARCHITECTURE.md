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
            +-------------------------+
            |  src/app  (Presentation)|  JUCE GUI only. Sends EngineCommands, reads DeckSnapshots.
            +-----------+-------------+
                        |
     (future)  AI DJ Decision layer, Music Intelligence, Library/DB -- same command API
                        |
            +-----------v-------------+
            |  src/audio (Audio)      |  AudioEngine, TrackLoader, DeviceSettings (JUCE)
            +-----------+-------------+
                        |
            +-----------v-------------+
            |  src/core  (Core)       |  Pure C++20: EngineCommand + validation, SpscQueue,
            +-------------------------+  formats, time/gain maths. No JUCE, no OS headers.
```

* `core` must compile with only the C++ standard library. This is where shared business logic
  (later: compatibility scoring, transition plans, session planning) lives, so it is unit-testable
  and portable.
* `audio` may use JUCE but no UI classes. It is the only module that touches audio buffers.
* `app` may not process audio. It talks to the engine only via `post()`/`loadTrack()`/`snapshot()`.
* Platform specifics go behind adapters. Today JUCE's `AudioDeviceManager` is the device adapter
  (WASAPI / DirectSound on Windows); OS-specific code (e.g. Windows Credential Manager, Media
  Foundation AAC decoder) will live in `src/platform/windows` behind interfaces declared in `core`.
* JUCE modules are compiled once into the static library `aidj_juce` and shared by the app, tool
  and tests.

## Real-time audio design (spec Part 5 "important architectural requirement")

```
 control thread (UI now, AI later)            audio thread (device callback)
 ---------------------------------            ------------------------------
 TrackLoader.open(file)   [disk I/O]
 engine.loadTrack()       [allocates, prepares]
 engine.post(cmd) -- validate --> SpscQueue<EngineMessage> --> drain at block start, apply
                                                                render decks -> fade/gain -> mix
 engine.collectGarbage() <------- SpscQueue<Track*> (retired) <-- old tracks handed back
 engine.snapshot()  <------------ atomics (playing, position, peak)
                     read-ahead TimeSliceThread fills BufferingAudioSource from disk
```

Guarantees, each covered by a test:

* No allocation in `getNextAudioBlock` (operator-new counting test, with seek and gain changes).
* No file I/O on the audio thread: decoding runs on the read-ahead thread; the audio thread copies
  from memory. (Inline decoding is used only by offline tests/tools.)
* No deletes on the audio thread: replaced/unloaded tracks are returned through a queue.
* Commands are validated before queuing (deck index, track loaded, seek range, gain range); the
  engine also tolerates bad input defensively.
* Click-free transport: 10 ms linear fade on play/pause/stop, 20 ms gain smoothing.
* Device rate changes: tracks are re-prepared in `prepareToPlay`; resampling ratio is file rate /
  device rate (tested 44.1 kHz file on 48 kHz and 96 kHz devices).
* Known compromise: `BufferingAudioSource` takes a short internal lock shared with the read-ahead
  thread (standard JUCE practice). A lock-free ring buffer may replace it in Milestone 1 if profiling
  shows contention.

The engine is already N-deck (2 by default) and sums decks to stereo, so Milestone 1 adds the
mixer (EQ, filters, crossfader) inside the engine rather than restructuring it.

## Future layers (designed, not implemented)

* **Music Intelligence** (M2): background analysis workers produce `TrackProfile` objects
  (value + confidence + model version + timestamps) stored in SQLite. Never runs on the audio thread.
* **AI DJ Decision** (M3+): consumes profiles, produces a `TransitionPlan` (structured, validated),
  which the DJ Control layer converts to time-stamped `EngineCommand`s. If the AI fails or times
  out, the engine keeps playing the current deck.
* **Data** (M1): SQLite with versioned migrations (DATABASE_SCHEMA.md).

## Threads

| Thread | Owner | Work |
|---|---|---|
| Message thread | JUCE | UI, command validation, track preparation, garbage collection |
| Audio device thread | WASAPI/DirectSound via JUCE | `AudioEngine::getNextAudioBlock` only |
| Read-ahead thread | `MainComponent` (`TimeSliceThread`) | disk reads and decoding into buffers |
| (M2) analysis workers | thread pool | DSP/ONNX analysis, low priority |
