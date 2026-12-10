# Security audit (Milestone 7)

Date: 2026-12-10. Scope: the Windows desktop app, its tools and installer as built from this
repository. Method: review of every place external data enters the program, automated tests with
random and mutated input (`tests/robustness`), AddressSanitizer + UndefinedBehaviourSanitizer runs
of the non-GUI test suites on Linux, and the CI installer test.

## Attack surface

| Input | Where | Protection |
|---|---|---|
| Audio files (any user folder) | JUCE decoders, Media Foundation (AAC) | Files are only read, never written. Decoding happens in worker threads; a failed decode marks the track as unreadable. |
| Tags and artwork in audio files | `core::TagReader` (own parser: ID3v1/v2, Vorbis comments, FLAC, MP4, RIFF, AIFF) | Every length is bounds-checked against the buffer; malformed / truncated tags test plus 2,000 random and mutated files per run (`robustness`). |
| Plain-English set requests | `brain::parseSessionRequest` | 3,000 random requests per run; durations clamped to 24 h, energy to 0..1, 200 kB input handled. |
| Library database | SQLite 3.55.0 (vendored, verified against sqlite.org in CI) | All SQL uses prepared statements with bound parameters; search text is escaped for LIKE. The database lives in the user's profile. |
| MIDI messages | `control::MidiMap` | Channel / note / value ranges validated; saved mappings with bad lines are skipped and counted; fuzzed. MIDI is processed on the message thread, never the audio thread. |
| Saved settings | SQLite `setting` table | Parsed defensively (weights clamped to 0..100, copilot level clamped, unknown values fall back to defaults). |
| Update manifest (optional) | `control::evaluateUpdateManifest` | Off unless configured; HTTPS only; download link must be HTTPS without credentials or spaces; 64 kB size limit; no automatic download or installation (the user opens the page). Fuzzed. |
| Exported files (M3U, CSV, text) | `brain::toM3u`, `control::sessionCsv` | Paths containing line breaks are skipped and labels are flattened (no playlist line injection). CSV cells that start with `= + - @` are prefixed with `'` (spreadsheet formula injection). |
| Credentials (future services) | `control::CredentialStore` | Windows Credential Manager only; nothing is stored in plain text; no streaming service asks for passwords (none is integrated). |

## Findings and fixes

| # | Severity | Finding | Fix |
|---|---|---|---|
| S-1 | High (memory safety) | `genreFamily` iterated over a 34-slot table holding 33 entries; an unknown genre read a null pointer (crash found while planning Bollywood sets). | Table sized by its initialiser; robustness and planner tests cover unknown genres. |
| S-2 | Medium | Session CSV export allowed spreadsheet formula injection through track titles / artists from tags. | Formula-leading characters are escaped. |
| S-3 | Low | M3U export copied paths and labels verbatim; a crafted file name with a line break could add playlist entries. | Such entries are skipped; labels flattened. |
| S-4 | Low | Re-arming the AI's transition right after cancelling a script could silently fail, leaving the next mix unplanned (reliability, not security). | The cancelled script is ignored; pending "Mix now" requests are kept. |
| S-5 | Info | The privacy text said "no network connections"; the optional update check is the one exception. | Text updated; the check is manual and off in builds without a feed. |

## Not in scope / residual risks

* **Unsigned binaries**: Windows SmartScreen warns until the installer and program are code-signed
  (see `docs/RELEASE.md`).
* **Decoder vulnerabilities** in JUCE's bundled codecs or Windows Media Foundation are inherited;
  keep JUCE and Windows updated.
* **Local attacker with access to the user profile** can edit the database or settings; this is
  outside the threat model of a single-user desktop app.
* No telemetry, no accounts, no network services are run by the app.

## How to repeat

```bash
# Linux, sanitizers (non-GUI suites)
cmake -S . -B build/asan -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DAIDJ_ENABLE_LTO=OFF \
  -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer" \
  -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=address,undefined"
cmake --build build/asan --target aidj_core_tests aidj_brain_tests aidj_data_tests aidj_robustness_tests
for t in core brain data robustness; do build/asan/tests/aidj_${t}_tests; done
```
