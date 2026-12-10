# Testing Strategy

## Framework

* **Catch2 v3.16.1** (BSL-1.0) for unit and integration tests, registered with **CTest** via
  `catch_discover_tests`, so `ctest` runs everything.
* Test executables per layer: `aidj_core_tests` (no JUCE), `aidj_audio_tests` (engine, decoders,
  devices). End-to-end checks use the `aidj_playcheck` tool and the app's `--smoke-test` mode.
* Audio tests synthesise their own input (sine files written with JUCE's WAV/AIFF/FLAC/Ogg writers)
  and analyse rendered output numerically (RMS, peak, zero-crossing frequency). The only binary
  fixture is a 1 s, 17 KB generated 440 Hz MP3 (`tests/fixtures/sine_440hz_1s.mp3`, made with
  ffmpeg/LAME, no third-party content).

## Commands

```powershell
ctest --preset windows-release                        # everything (VS 2022 build)
ctest --preset windows-release -R "audio:"            # audio layer only
build\windows\tests\Release\aidj_audio_tests.exe "[realtime]"   # by Catch2 tag
```

## Milestone 0 test inventory (41 CTest entries)

| Area | What is proven |
|---|---|
| Lock-free queue | FIFO order, full/empty behaviour, wrap-around, 1M items across two threads in order |
| Command validation | deck range, play requires a track, seek inside track and finite, gain 0..+6 dB, names |
| Formats / time / gain | extension handling, all spec formats tracked, time formatting edge cases, dB maths |
| Track loading | WAV (stereo/mono), AIFF, FLAC 96 kHz, Ogg Vorbis, MP3 decode with correct rate/channels/length; missing, empty, unsupported, corrupt files give clear errors; source file bytes and mtime unchanged |
| Engine playback | silence before play; 44.1 kHz file on 48 kHz device has correct RMS and 440 Hz pitch; fade-in (no click); pause holds position; stop returns to 0; seek; auto-stop at end + restart; gain; two decks mixed independently; mono and 4-channel outputs; device-rate change to 96 kHz keeps pitch; MP3 through the engine |
| Real-time safety | zero heap allocations in the audio callback across 150 blocks with seek + gain changes, using the read-ahead thread; self-check proves the allocation counter works |
| Devices | device types enumerate without crashing (and WASAPI present on Windows); no-device description; device-state XML load/reject; settings path |
| End-to-end | `aidj_playcheck --list-devices`, offline MP3 render PASS, missing file rejected; GUI `--smoke-test` launches the app, loads an MP3, writes a report and exits 0 |

## Suites (Milestone 7)

| Executable / step | What it proves |
|---|---|
| `aidj_core_tests` | queue, commands, formats, keys, tag readers (incl. malformed tags) |
| `aidj_data_tests` | library, playlists, sessions, transitions, feedback, migrations |
| `aidj_analysis_tests` | tempo, grid, key, sections and mix points on synthetic music |
| `aidj_brain_tests` | request parsing (incl. the spec's house-party example), compatibility, selection, exclusions, favourites, learning, transition plans, set planner, performance limits |
| `aidj_audio_tests` | decoding, engine playback, real-time safety, devices |
| `aidj_control_tests` | decks, analysis service, Autopilot end to end through the engine, advanced transitions, mode switching, feedback, planned-set queue, session reports, MIDI learn, music services, update checks |
| `aidj_robustness_tests` | thousands of random / mutated inputs for every parser of external data |
| e2e (CTest) | `aidj_playcheck`, `aidj_automix` demo set must stay on the beat |
| CI smoke test | launches the app, imports, analyses, starts Autopilot, plans a set, learns a MIDI control, screenshots every page |
| CI installer test | silent install, installed app smoke test, silent uninstall |
| Sanitizers (manual, Linux) | ASan + UBSan over core, brain, data and robustness suites |

## What is NOT automatically verified yet

* Sound from real speakers. CI runners have no audio endpoint, so `--play` is a manual check on the
  developer PC: `aidj_playcheck --play tests\fixtures\sine_440hz_1s.mp3` must print `RESULT: PASS`
  and you should hear a tone.
* UI interaction (clicks, dialogs). Planned: JUCE component tests from M1, and a Windows UI
  automation pass (UIA) for key flows in M5.
* Long-run stability, latency, CPU usage (performance suite from M1).

## Plan for later milestones (spec Part 17)

| System | Approach |
|---|---|
| Audio engine | offline render tests, allocation guard, xrun counters under load, 8-hour soak test |
| Music analysis | rights-cleared benchmark set + public annotations (GTZAN-style splits, Harmonix-style structure labels) scored with mir_eval (F-measure for beats, weighted key score, segment boundary HR@0.5 s) |
| AI decisions | deterministic scenario tests (given profiles -> expected plan constraints), property tests on validation, failure injection (model timeout/crash must not stop audio) |
| Transition execution | render transitions offline, measure beat alignment error, loudness continuity, vocal overlap |
| Database | migration tests from every prior version, corruption recovery |
| Security | no secrets in repo (CI scan), credential storage tests, dependency vulnerability alerts |
| Windows compatibility | CI on VS 2022 + VS 2026; manual matrix of WASAPI shared/exclusive, DirectSound, USB interfaces |
| Musical quality | DJ listening panels with rating forms; results stored as feedback to calibrate weights |

## MVP acceptance criteria tracking (Part 20)

| # | Criterion | Earliest milestone | Automated test planned |
|---|---|---|---|
| 1 | Import supported files | M1 | import tests per format |
| 2-3 | Analyse tracks, structured profile | M2 | analysis on fixture set vs annotations |
| 4 | Select tracks/playlist | M1 | library/playlist tests |
| 5-7 | AI sequence, auto transition, mid-song mix | M3-M4 | scenario + offline render tests |
| 8-9 | Beat sync, automated EQ/crossfade | M3 | phase-alignment and EQ automation tests |
| 10 | User can intervene | M5 | mode-switch tests during render |
| 11 | Continuous playback | M3 | soak test |
| 12 | Model failure cannot stop audio | M2-M3 | fault injection |
| 13 | Save session history | M6 | DB tests + session report tests (done) |
| 14 | Offline local playback | M0 (now) | all tests run offline after first dependency fetch |
| 15 | Beginner / pro / AI modes | M5 | UI automation |
