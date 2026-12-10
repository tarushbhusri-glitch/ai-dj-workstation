# Decision Log

Format: ID, date, decision, why, trade-offs / alternatives.

**D-001 (2026-12-09) - Environment and where things are verified.**
Development happens in a cloud Linux container (Ubuntu 24.04, GCC 13.3, Clang 18, CMake 3.28, Ninja)
plus GitHub Actions Windows runners (VS 2022 on `windows-2022`, VS 2026 on `windows-latest`, CMake
4.5). The user's Windows PC was not used for this milestone. Linux is a dev/CI target only; the
product target is Windows.

**D-002 (2026-12-09) - JUCE 9.0.7 via FetchContent, pinned tag.**
Latest JUCE release on 2026-12-09. Requires CMake >= 3.22, C++17 minimum (we use C++20), Windows 10
1607+, VS 2019+. Pinned tag for reproducible builds; `FETCHCONTENT_SOURCE_DIR_JUCE` allows a local
checkout. Alternative (git submodule) rejected to keep the repo small.

**D-003 (2026-12-09) - No MinGW, no Windows cross-compile from Linux.**
JUCE removed MinGW support. Cross-compiling with clang-cl needs the MSVC CRT/Windows SDK, which
means accepting Microsoft's licence on the user's behalf in the cloud box; declined. Windows binaries
come from GitHub Actions instead (user chose this option).

**D-004 (2026-12-09) - Three layers now: core (pure C++), audio (JUCE), app (GUI).**
Enforces spec Rules 6 and Part 3.2: business logic stays framework/OS independent and testable.
JUCE modules are built once into `aidj_juce` to avoid compiling JUCE per target.

**D-005 (2026-12-09) - Command-queue engine instead of driving AudioTransportSource from the UI.**
`AudioTransportSource` start/stop broadcast change messages and take locks from the caller's thread.
Our engine accepts validated `EngineCommand`s through a lock-free SPSC queue, retires objects via a
second queue, publishes state through atomics, and fades transport changes. This is the same channel
the AI layer will use later, so "AI never touches audio buffers" is enforced by design.
Trade-off: more code than JUCE's transport; justified by the spec's real-time requirements.

**D-006 (2026-12-09) - Catch2 v3 for tests.**
Mature, BSL-1.0, CTest integration, good matchers/generators. GoogleTest (BSD-3) would also work;
Catch2 chosen for lighter syntax. JUCE's UnitTest framework rejected (weaker tooling).

**D-007 (2026-12-09) - Static MSVC runtime.**
`CMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded` so the .exe runs without installing the VC++
redistributable. Revisit if we ship DLL plug-ins or ONNX Runtime DLLs that require /MD.

**D-008 (2026-12-09) - Decoders in M0: WAV, AIFF, FLAC, Ogg Vorbis, Opus, MP3. AAC/M4A deferred.**
JUCE's Windows media decoder covers MP3/WMA but not M4A. AAC needs a Media Foundation adapter
(planned M1, Windows-only code behind an adapter). ASIO disabled pending Steinberg SDK licence.

**D-009 (2026-12-09) - Read-ahead thread for disk I/O.**
`BufferingAudioSource` on a `TimeSliceThread` keeps file reads off the audio thread. Its brief
internal lock is accepted for M0 (standard JUCE practice); replace with a lock-free ring buffer if
profiling shows priority inversion.

**D-010 (2026-12-09) - Snapshot reports control-side track identity.**
`DeckSnapshot.loaded/length/name` come from the control thread's record; live values (playing,
position, level) come from the audio thread once it has installed the track. Found when the GUI
smoke test ran with no audio device: the UI showed "not loaded" because no callback had consumed
the load command.

**D-011 (2026-12-09) - AI models: licence-first selection.**
See AI_RESEARCH.md. Prefer MIT/BSD/Apache code *and* weights (Beat This!, Spleeter, Signalsmith).
Non-commercial weights (madmom, Essentia, likely Demucs) are reference-only until licensed.

**D-012 (2026-12-09) - JUCE licence decision is open.**
Development under AGPLv3 terms is fine while the repo is private. Before distributing a closed-source
build, buy the appropriate JUCE licence (or release under AGPLv3). Owner: product owner.

**D-013 (2026-12-10) - Tracks are decoded fully into memory (supersedes D-009).**
A DJ deck needs instant random access (hot cues, loops, scratch-like seeks, beat jump) and the
analysis needs the whole signal anyway. Decoding happens on a `TrackLoadService` thread pool; the
immutable `DecodedTrack` is shared by the engine, waveforms and analysis. Cost: ~10 MB per minute
of stereo float audio; capped at 30 minutes per track. Removes the read-ahead lock from D-009.

**D-014 (2026-12-10) - Signalsmith Stretch for key lock and key shift.**
MIT, header-only, good quality at DJ ratios, cheap enough for two decks on an i3. Rubber Band
rejected (GPL/commercial). Plain varispeed (Hermite) is used when key lock is off, which is what
DJs expect and costs nothing.

**D-015 (2026-12-10) - SQLite amalgamation vendored, not fetched.**
One C file, no configure-time network access, exact bytes pinned in git. CI compares it with the
official release. WAL mode so the UI, scanner and analysis threads each use their own connection.

**D-016 (2026-12-10) - Automation scripts run on the audio thread.**
The AI DJ (M3+) will submit a validated `AutomationScript` (timed commands + parameter ramps,
anchored to deck positions). The engine executes it sample-accurately, so a stalled AI thread can
never stall a transition. Touching a control the script is ramping cancels that ramp (manual
takeover, spec 10.4).

**D-017 (2026-12-10) - Own tag reader instead of TagLib.**
ID3v1/v2.2-2.4, Vorbis comments (FLAC/Ogg/Opus), MP4 atoms, RIFF INFO and AIFF cover the import
needs (title, artist, album, genre, BPM, key, artwork). Avoids an LGPL dependency. Files are opened
read-only; tags are never written back (user edits live in the database).

**D-018 (2026-12-10) - Windows Media Foundation for AAC/M4A.**
Uses the decoder that ships with Windows, behind `audio::PlatformFormats`, so no AAC licence or
extra DLL is needed. Non-Windows builds simply do not list .m4a/.aac as importable.

**D-019 (2026-12-10) - UI pages and deck layout.**
Left navigation with the seven pages from spec 12.2. Professional Decks: two scrolling waveforms
on top, deck A | mixer | deck B, compact library underneath (the layout DJs know from Serato /
rekordbox / Traktor, without copying any of them). Pages whose milestone is not built show an
honest placeholder (spec Rule 8). Deck A teal, deck B amber everywhere.

**D-020 (2026-12-10) - Milestone 2 analysis is classical DSP; neural models later behind the same API.**
Tempo, grid, key, energy and structure are well served by DSP for electronic and pop music, run in
~2 s per 4-minute track on a laptop CPU, are deterministic and need no model files. Beat This!
(MIT) via ONNX Runtime remains the planned upgrade for difficult material (live drums, swing).
Vocal detection and genre are where DSP is weakest: vocals are reported as a low-confidence estimate
and genre is left empty rather than guessed (spec Rule 8).

**D-021 (2026-12-10) - Tempo grid fitted on the eighth-note comb.**
Fitting the beat-rate comb was biased when off-beat bass and hats partly cancel the kick in some
sections but not others (found on the demo tracks: 126 BPM read as 125.44). The eighth-note comb
adds all of them in phase; the beat phase is then chosen from kick-band onsets.

**D-022 (2026-12-10) - Session requests are parsed by rules, not an LLM.**
The spec asks for natural-language requests without depending on a cloud model. A small
deterministic parser (duration, genres, BPM, energy arc, vocals, mood, mixing style) covers the
requests DJs actually type, works offline, and always echoes back what it understood so the user
can correct it before starting.

**D-023 (2026-12-10) - Transitions are engine scripts anchored to deck positions.**
The planner never drives the mixer in real time. It emits deck preparation commands and one
validated script; the audio thread executes it against the outgoing (or, for loops, the incoming)
deck's playhead. A late or crashed AI cannot spoil a mix, and the plan is recorded exactly as run.

**D-024 (2026-12-10) - Tempo glide after every beat-matched mix.**
Matching each incoming track to the outgoing one makes the set's tempo drift (seen in the demo
set: -1.6 %, -2.4 %, -3.2 %). After the outgoing track stops, the incoming eases back to its own
tempo over 32 bars (about 0.1 % per bar, inaudible with key lock).

**D-025 (2026-12-10) - Transition choice by scoring options, genre styles as habits.**
Rather than one fixed technique, the planner scores (exit point, entry point, technique) options:
phrase-point quality, how much of each track is heard, vocal overlap, key clash, room left before
the end, and genre habits (drum and bass favours drop-to-drop, hip hop / pop quick swaps, ambient
long washes, progressive 32-bar blends). The weights are hypotheses to be tuned with listening
tests and user feedback (spec 8.7).

**D-026 (2026-12-10) - No stem-separation model bundled; EQ band swaps instead.**
Open stem models' weights are trained on MUSDB18 (non-commercial terms). Until a commercially
usable model is chosen, "stem-style" transitions swap EQ bands (highs, mids, bass) and are named
"EQ band swap" in the UI and history, never "stems" (spec Rule 8).

**D-027 (2026-12-10) - Demo tracks are synthesised in code.**
New users (and CI) need music to try the AI DJ. The app writes clearly named synthetic WAVs with
known tempo, key and structure instead of shipping or downloading any third-party audio.

**D-028 (2026-12-10) - One AutoDj controller for every mode.**
Manual is "AutoDj not active", Co-pilot and Autopilot differ only in who approves and who performs
the transition. Mode changes therefore never reload a deck or restart playback; a transition that
is already running is an engine script and finishes even if the AI is switched off mid-mix.

**D-029 (2026-12-10) - Beginner interface is the default.**
Spec 12.2 says not to expose complicated controls by default. Beginner hides hot cues, loops, beat
jump, grid editing, key shift and nudge; Settings > Interface switches to Professional. The engine
and data are the same in both.

**D-030 (2026-12-10) - Transparent preference model instead of a trained recommender.**
Feedback is sparse (tens of signals) and must be explainable. A recency-weighted, bounded bias
per track / artist / genre / technique learns from the first click, can be shown in words and
deleted, and never filters music out. A learned model can replace it once there is enough data.

**D-031 (2026-12-10) - The set planner reuses the live selector.**
Planning ahead and choosing live use one scoring function, so a planned set and an improvised one
follow the same rules (energy arc, exclusions, familiar-first). Autopilot plays a plan as a queue
and falls back to choosing by itself, so an edited or short plan never stops the music.

**D-032 (2026-12-10) - No vendor MIDI presets; learn only.**
Shipping mappings for named controllers would claim support we cannot test on the hardware.
MIDI learn works with any class-compliant controller; mappings are plain text in the settings.

**D-033 (2026-12-10) - Streaming services are shown as not available.**
Spec Rule 8 forbids fabricated integrations. None of the services has an agreement with this
app, so the Settings page lists them as not available, explains why, and the app never asks
for their passwords. A Windows Credential Manager store is ready for a permitted integration.

**D-034 (2026-12-10) - Inno Setup installer, manual update check.**
Inno Setup is free for commercial use, builds in CI and supports per-user installs without admin
rights. Updates are announced, not applied: the app reads an HTTPS manifest only when asked and
opens the download page, so a compromised server cannot push code to users.

**D-035 (2026-12-10) - Version 1.0.0, distribution gated on licensing.**
All milestones of the master spec are implemented; the version is 1.0.0. Public distribution
waits for the owner's JUCE licence decision (AGPLv3 or commercial), so the installer's licence
page says "pre-release for private testing" until then.

**D-036 (2026-12-10) - Online music: Audius and SoundCloud streaming, Spotify as a song list.**
The owner wants songs without downloading files by hand (personal, in-house use). Audius has a
public API with full-length streams that artists make streamable; SoundCloud's official API
streams "playable" tracks with the user's own app keys. Spotify, Apple Music, TIDAL, Amazon and
YouTube Music audio is DRM-protected or forbidden in DJ apps, so it is never played, recorded or
ripped; Spotify is used only to read song lists (official Web API, PKCE, user's own Client ID)
which are matched to playable copies. D-033 is replaced by this decision.

**D-037 (2026-12-10) - Streams are cached, imported and analysed like files.**
Beat-matched mixing needs the whole track decoded and analysed (BPM, grid, key, sections) before
it plays, so a chosen online track is streamed into the app's private cache and imported as a
normal library track with an `online_source` row (schema v2). The cache has a size limit; a
removed file is streamed again on demand by a resolver hook used by the decoder, the analyser and
the decks, so streamed tracks never show as "missing". SoundCloud HLS (fMP4 / MPEG-TS AAC) is
assembled into one .m4a / .aac file and decoded by Media Foundation.

**D-038 (2026-12-10) - The AI DJ's online crate.**
Starting Autopilot / Co-pilot on the whole library also fetches about 12 Audius tracks that fit
the request (genre mapped to Audius genres, mood search, popularity, 1.5-15 minutes, exclusions
respected). They join the candidates once analysed; with an empty library Autopilot starts when
the first ones are ready. It can be switched off; the CI smoke test switches it off so tests never
depend on the internet (a separate, informational CI step checks the live service).
