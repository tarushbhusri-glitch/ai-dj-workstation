# AI DJ Workstation

An AI-powered DJ workstation for Windows (C++20, JUCE 9, CMake). The long-term goal is a DJ that
understands music: it analyses tracks, plans transitions and mixes autonomously, while a human can
take over at any time. See [docs/PRODUCT_REQUIREMENTS.md](docs/PRODUCT_REQUIREMENTS.md).

**Current status: Milestone 0 (foundation).** The app launches, lets you pick an audio output
device (WASAPI or DirectSound), loads a local audio file (WAV, AIFF, FLAC, Ogg Vorbis, Opus, MP3)
and plays it with play/pause/stop/seek/gain through a real-time-safe engine. No AI features yet.

## Build on Windows

Requirements: Windows 10/11 x64, **Visual Studio 2022 or 2026** (or the free Build Tools) with the
"Desktop development with C++" workload, **CMake 3.22+** (the copy bundled with Visual Studio works),
Git, and an internet connection for the first configure (CMake downloads JUCE 9.0.7 and Catch2 v3.16.1).

From a "Developer PowerShell for VS" in the repository root (Visual Studio 2022 shown; for
Visual Studio 2026 use the presets `windows-vs2026` / `windows-vs2026-release`):

```powershell
cmake --preset windows-vs2022                 # configure (downloads JUCE + Catch2)
cmake --build --preset windows-release        # build Release
ctest --preset windows-release                # run all tests
```

Outputs:

| File | What it is |
|---|---|
| `build\windows\src\app\AiDjWorkstation_artefacts\Release\AiDjWorkstation.exe` | The desktop app |
| `build\windows\src\tools\Release\aidj_playcheck.exe` | Command-line device/playback check |

Without presets (equivalent):

```powershell
cmake -S . -B build\windows -G "Visual Studio 17 2022" -A x64   # or "Visual Studio 18 2026"
cmake --build build\windows --config Release --parallel
ctest --test-dir build\windows -C Release --output-on-failure
```

To use an existing JUCE checkout instead of downloading: add `-DFETCHCONTENT_SOURCE_DIR_JUCE=C:/path/to/JUCE`.

## Run

```powershell
.\build\windows\src\app\AiDjWorkstation_artefacts\Release\AiDjWorkstation.exe [optional-audio-file]
```

* **Audio settings** (top right) chooses the device type, output device, sample rate and buffer size.
  The choice is saved to `%APPDATA%\AI DJ Workstation\audio-device.xml`.
* **Load track...** or drag a file onto the window. **Space** toggles play/pause.

Check playback on your speakers from the command line:

```powershell
.\build\windows\src\tools\Release\aidj_playcheck.exe --list-devices
.\build\windows\src\tools\Release\aidj_playcheck.exe --play tests\fixtures\sine_440hz_1s.mp3 --seconds 3
.\build\windows\src\tools\Release\aidj_playcheck.exe --play "C:\Music\song.mp3" --seconds 10 --type "Windows Audio"
```

`RESULT: PASS` means the device opened, playback advanced and non-silent audio was produced.

## Continuous integration

`.github/workflows/windows.yml` builds and tests with both VS 2022 (`windows-2022`) and VS 2026 (`windows-latest`) for every push, runs a
GUI smoke test, and uploads `AiDjWorkstation-windows-x64` (the .exe files) as a build artifact.

## Repository layout

```
src/core     Pure C++20 logic, no JUCE or OS headers (commands, lock-free queue, formats, time)
src/audio    Real-time audio engine, track loading, device settings (JUCE)
src/app      Desktop GUI (presentation layer only)
src/tools    aidj_playcheck command-line verifier
tests        Catch2 unit/integration tests + fixtures
docs         Requirements, architecture, schema, roadmap, testing, licences, decisions, AI research
cmake        Dependency pinning and warning settings
```

## Licensing

JUCE is dual-licensed (AGPLv3 or a commercial JUCE licence). A closed-source commercial release of
this app needs a commercial JUCE licence. See [docs/DEPENDENCY_LICENCES.md](docs/DEPENDENCY_LICENCES.md).
