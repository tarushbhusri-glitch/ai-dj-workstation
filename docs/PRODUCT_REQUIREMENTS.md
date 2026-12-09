# Product Requirements

Source: *AI DJ Software Master Development Specification* (Parts 1-21). This file is the working
summary; the master spec remains the authority. Status columns are kept current per milestone.

**Scope decision (2026-12-09):** Windows desktop only for now. macOS is out of scope until further
notice, but the architecture stays portable (see TECHNICAL_ARCHITECTURE.md).

## Vision

An AI DJ workstation that understands music (rhythm, structure, harmony, energy, vocals), selects
tracks, chooses entry/exit points anywhere in a song, and executes professional transitions,
autonomously or alongside a human DJ. The differentiator is the decision-making intelligence, not
automated crossfading.

## Users

| User | Needs |
|---|---|
| Beginner | One-click mixing, simple choices (music, genre, mood, energy, duration), no jargon |
| Enthusiast | Recommendations, approve/reject/modify transitions, change preferences live |
| Professional DJ | Waveforms, manual BPM/pitch, EQ, filters, cues, loops, crossfader, FX, stems, take over/hand back control without interrupting audio |

## Music sources

* **Local files (MVP, fully functional):** MP3, WAV, FLAC, AIFF, AAC/M4A, Ogg Vorbis. Files are never modified.
* **Streaming (later, disabled by default):** provider-independent adapter framework. No integration
  is enabled until the provider's terms explicitly allow DJ mixing, overlap, time-stretch, stem
  separation and ML analysis. Spotify audio is excluded. No DRM circumvention.

## Functional requirement groups

| Group | IDs | Milestone |
|---|---|---|
| Music library | LIB-01 .. LIB-15 | M1 (import, SQLite), M2 (analysis status), M6 (monitoring) |
| Music intelligence | Part 7 (rhythm, structure, harmony, energy, vocals, instruments, confidence) | M2, stems M4 |
| AI DJ brain | Part 8 (selection, transition planning, technique, session progression, context, validation, scoring) | M3-M4 |
| Mixing engine | MIX-01 .. MIX-20 | M0 (engine core), M1 (decks, EQ, filters, xfader), M3-M4 |
| Operating modes | Autopilot, Co-pilot, Manual, emergency stop/fade | M5 |
| Set planner | Duration, genres, mood, energy curve, exclusions, NL requests -> structured params | M6 |
| UI | Home, Library, Sets, AI DJ Studio, Pro Decks, History, Settings | M1 onward |
| Personalisation | Profiles, feedback, resettable learning | M6 |

## Non-functional requirements

* Audio thread never waits on AI, network, database, file system or model loading.
* Playback continues if the AI fails or is slow; AI emits validated structured commands only.
* Local-first, offline local playback, no cloud dependency for core features.
* Must run on a 12th-gen Intel i3, 16 GB RAM, integrated graphics, no CUDA. Heavy work (stems) optional.
* Security: OS credential stores, no hardcoded secrets, explicit diagnostics consent, user data deletion.

## Milestone 0 requirements and status

| Spec step (Part 22) | Status | Evidence |
|---|---|---|
| 1. Inspect environment and tools | Done | DECISION_LOG D-001 |
| 2. Verify JUCE version and CMake compatibility | Done | JUCE 9.0.7, CMake >= 3.22 (D-002) |
| 3. Verify dependency licences | Done | DEPENDENCY_LICENCES.md |
| 4. Repository structure | Done | README "Repository layout" |
| 5. Initial documentation | Done | docs/ |
| 6. Configure C++ project | Done | CMakeLists.txt, CMakePresets.json |
| 7. Desktop app that launches | Done | GUI smoke test (Linux + Windows CI) |
| 8. Audio device discovery and selection | Done | Audio settings dialog, `aidj_playcheck --list-devices`, device tests |
| 9. Minimal playback proof of concept | Done | AudioEngine + deck A UI |
| 10. Verify local audio loads and plays | Done (offline render); real-speaker check is manual | Engine tests, `aidj_playcheck --play` |
| 11. Test framework | Done | Catch2 + CTest, 41 tests |
| 12. Document foundation and next milestone | Done | DEVELOPMENT_ROADMAP.md |

## MVP acceptance criteria (Part 20)

Tracked in TESTING_STRATEGY.md. None are claimed yet; they become testable from Milestone 1-5.
