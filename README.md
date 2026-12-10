# AI DJ Workstation

An AI-powered DJ workstation for Windows (C++20, JUCE 9, CMake). The long-term goal is a DJ that
understands music: it analyses tracks, plans transitions and mixes autonomously, while a human can
take over at any time. See [docs/PRODUCT_REQUIREMENTS.md](docs/PRODUCT_REQUIREMENTS.md).

**Current status: version 1.1.0, Milestones 0-7 complete plus online music** (public release waits on the licensing
decisions in [docs/LICENSING.md](docs/LICENSING.md)). User guide: [docs/USER_GUIDE.md](docs/USER_GUIDE.md).
What works today:

* **Online music (no downloading by hand)**: search Audius (free, no key) or SoundCloud (your own
  API keys) on the Online Music page and play a song straight on a deck; it streams into the app,
  is analysed and can be mixed by the AI DJ, which also fetches fitting Audius songs by itself.
  Spotify playlists and Liked Songs are imported as song lists and matched to playable copies
  (Spotify audio itself is DRM-protected and never used).
* **Music library**: import folders or files (WAV, AIFF, FLAC, Ogg, Opus, MP3, M4A/AAC), tags,
  playlists, ratings, search, missing-file relinking, duplicate detection. Files are never modified.
* **Two professional decks**: scrolling and overview waveforms, beat grid, hot cues, loops, beat
  jump, sync with phase lock, tempo, key lock, key shift, 3-band EQ, filter, FX, crossfader.
* **Music analysis**: BPM, beat grid, downbeats, key (Camelot), energy, sections (intro, build-up,
  drop, breakdown, outro) and the best places to mix in and out, all with confidences you can correct.
* **AI DJ (AI DJ Studio page)**: describe a set in plain English ("90 minutes of deep house around
  122 BPM, start chill and build up, no vocals"). Autopilot picks every track, explains why, plans
  each transition (bass swap, EQ band swap, filter fade, vocal swap, build-up into the drop,
  loop-out, echo or reverb out, quick cut, mid-song mixes) and performs it beat-matched. Co-pilot
  suggests and waits for your approval. Pick another, Mix now, Play longer, Update plan, Stop and
  Emergency stop are always available, and you can grab any control at any time.
* **Manual, Co-pilot and Autopilot** modes, switchable mid-set without interrupting the music;
  beginner (default) and professional interfaces.
* **Learns your taste** from likes, skips, the alternatives you pick and thumbs on transitions,
  and understands requests such as "start with familiar songs", "no techno", "increase the energy
  gradually".
* **Set planner** (Playlists and Sets): plan a whole set, see its energy curve and why each track
  is there, edit / lock / re-plan, save as playlist, export M3U, play it with Autopilot.
* **Session History** with every track and transition, ratings afterwards, text / CSV export.
* **MIDI controllers** with MIDI learn. **Windows installer** and opt-in update check.
* **Try it without music**: AI DJ Studio > *Add demo tracks* creates synthetic dance tracks.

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
| `build\windows\src\tools\Release\aidj_automix.exe`, `aidj_analyze.exe` | Offline AI DJ set / analysis of one file |

Installer (needs Inno Setup 6): run the *Package* commands from the CI workflow to fill `dist\`,
then `ISCC /DAppVersion=1.0.0 installer\AiDjWorkstation.iss` (writes `installer-output\`).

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

* **Settings** chooses the audio device, sample rate and buffer size, and the watched music folders.
* **Music Library**: *Import* a folder, or drag files onto the window. Analysis runs in the background.
* **Professional Decks**: drag a track onto a deck; **Space** / **Enter** play deck A / B; F1-F7 switch pages.
* **AI DJ Studio**: type what you want (or press a preset), choose Autopilot or Co-pilot, press Start.

Hear the AI DJ without opening the app: this renders a 14-minute Autopilot set of demo tracks to a
WAV file and prints every decision with its reasons:

```powershell
.\build\windows\src\tools\Release\aidj_automix.exe --demo 4 --minutes 14 --request "house, build up" --out mix.wav
.\build\windows\src\tools\Release\aidj_automix.exe "C:\Music\House" --minutes 30 --out my-set.wav   # your own music
.\build\windows\src\tools\Release\aidj_analyze.exe "C:\Music\song.mp3"                             # analysis of one file
```

Check playback on your speakers from the command line:

```powershell
.\build\windows\src\tools\Release\aidj_playcheck.exe --list-devices
.\build\windows\src\tools\Release\aidj_playcheck.exe --play tests\fixtures\sine_440hz_1s.mp3 --seconds 3
.\build\windows\src\tools\Release\aidj_playcheck.exe --play "C:\Music\song.mp3" --seconds 10 --type "Windows Audio"
```

`RESULT: PASS` means the device opened, playback advanced and non-silent audio was produced.

## Continuous integration

`.github/workflows/windows.yml` builds and tests with both VS 2022 (`windows-2022`) and VS 2026
(`windows-latest`) for every push, runs a GUI smoke test (import, analyse, play, start Autopilot,
screenshot every page) and an offline Autopilot set that fails if any blend drifts off the beat.
It also builds the Windows installer and tests it (silent install, run, uninstall).
Artifacts: `AiDjWorkstation-setup` (the installer), `AiDjWorkstation-windows-x64` (portable .exe
files), `-screenshots`, and `AiDjWorkstation-autopilot-demo-mix` (the rendered demo set and its
decision report). Releasing: [docs/RELEASE.md](docs/RELEASE.md).

## Repository layout

```
src/core     Pure C++20 logic, no JUCE or OS headers (commands, scripts, keys, track profile types)
src/data     SQLite library: tracks, analysis, playlists, sessions, transitions, feedback
src/analysis Music intelligence (pure C++ DSP): tempo, grid, key, energy, sections, mix points
src/brain    AI DJ decisions (pure C++): requests, compatibility, track selection, transition plans
src/audio    Real-time audio engine, track loading, device settings (JUCE)
src/control  DJ control: decks, scanner, analysis service, Autopilot (AutoDj), MIDI mapping,
             session reports, music services, update check
src/app      Desktop GUI (presentation layer only)
src/tools    aidj_playcheck, aidj_analyze, aidj_automix command-line tools
tests        Catch2 unit/integration tests + fixtures
docs         User guide, requirements, architecture, schema, roadmap, testing, security audit,
             licensing, release process, licences, decisions, AI research
installer    Inno Setup script and licence notice
resources    App icon
cmake        Dependency pinning and warning settings
```

## Licensing

JUCE is dual-licensed (AGPLv3 or a commercial JUCE licence). A closed-source commercial release of
this app needs a commercial JUCE licence. See [docs/LICENSING.md](docs/LICENSING.md) and
[docs/DEPENDENCY_LICENCES.md](docs/DEPENDENCY_LICENCES.md).
