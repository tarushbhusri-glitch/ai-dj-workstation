# Development Roadmap

Platform: Windows x64 (macOS deferred by product decision, architecture kept portable).

| Milestone | Deliverable | Status |
|---|---|---|
| M0 Foundation | Working application foundation | **Complete** (2026-12-09) |
| M1 Core DJ workstation | Working manual two-deck DJ app | Next |
| M2 Music intelligence | App analyses and describes songs | Planned |
| M3 Initial AI DJ | Working automatic mixing engine | Planned |
| M4 Advanced transitions | Mid-song, vocal-aware, stem transitions | Planned |
| M5 Operating modes | Autopilot / Co-pilot / Manual, beginner + pro UI | Planned |
| M6 Personalisation + integrations | Preferences, feedback, set planner, controllers | Planned |
| M7 Commercial readiness | Packaging, updates, audits, licensing | Planned |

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

## M1 - Core DJ workstation (next)

1. SQLite library (`src/library`): schema migrations 0001, import file/folder, metadata via TagLib
   (LGPL, dynamic link) or JUCE metadata, duplicate + missing-file detection, search/sort.
2. Two decks in the UI (engine already supports N decks), deck load from library.
3. Mixer in the engine: per-deck 3-band EQ (kill-capable), HP/LP filter, channel faders,
   crossfader with selectable curve, master limiter for headroom.
4. Tempo control (+/-8/16/50 %) with pitch-preserving time-stretch: evaluate Signalsmith Stretch (MIT)
   first; Rubber Band only if a commercial licence is bought.
5. Waveform overview + zoomed waveform, generated off-thread and cached on disk.
6. Cue points (hot cues) and basic loops.
7. AAC/M4A via Windows Media Foundation adapter.
8. Tests: mixer DSP (EQ/filter frequency response, crossfader law), library DB migrations, import of
   all formats, waveform generation, two-deck engine render, no-allocation test extended to the mixer.

## M2 - Music intelligence

ONNX Runtime integration (CPU EP), background analysis queue, BPM/beat/downbeat (Beat This!, MIT),
key detection, section segmentation, energy curve, mixing-point candidates, confidence + model
versions in DB. See AI_RESEARCH.md for model candidates and licence findings.

## M3-M7

As in the master spec Part 18. Detailed plans are written when the previous milestone closes.
