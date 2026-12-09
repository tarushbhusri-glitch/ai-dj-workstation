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
