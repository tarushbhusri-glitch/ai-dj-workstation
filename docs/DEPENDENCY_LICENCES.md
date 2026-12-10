# Dependency and Licence Register

Last verified: 2026-12-10. Every dependency added to the build must be listed here first, with why
it is needed (spec Rule 7).

## In the build now

| Dependency | Version | Licence | Why | Linked how | Commercial notes |
|---|---|---|---|---|---|
| JUCE | 9.0.7 (git tag) | **AGPLv3 or commercial JUCE 9 licence** | GUI, audio devices (WASAPI/DirectSound), decoders, DSP | Static, compiled from source | **A closed-source commercial release needs a paid JUCE licence** (or the whole app must be AGPLv3). Decide before any public distribution. See https://juce.com/legal/juce-9-licence/ |
| - FLAC (bundled in JUCE) | bundled | BSD-3-Clause | FLAC decoding | inside JUCE | attribution in About/licence screen |
| - libvorbis / libogg (bundled) | bundled | BSD-3-Clause | Ogg Vorbis decoding | inside JUCE | attribution |
| - Opus (bundled) | bundled | BSD-3-Clause | Opus decoding | inside JUCE | attribution |
| - JUCE MP3AudioFormat | bundled | JUCE licence | MP3 decoding | inside JUCE | MP3 patents have expired worldwide (2017) |
| - HarfBuzz, other JUCE third-party code | bundled | MIT / various permissive | text rendering etc. | inside JUCE | see JUCE's `modules/*/` licence headers and `JUCE.spdx.json` |
| Signalsmith Stretch | 1.4.0 (git tag) | MIT | Key lock / key shift (pitch-preserving time-stretch) | header-only, compiled in | keep MIT notice in the licence screen / installer |
| Signalsmith Linear | 0.6.4 (git tag) | MIT | FFT used by Signalsmith Stretch | header-only, compiled in | keep MIT notice |
| SQLite | 3.55.0 amalgamation, vendored in `third_party/sqlite` | Public domain | Music library database | static, compiled from source | none; CI compares the files with the official release |
| Windows Media Foundation | OS component | Windows | AAC / M4A decoding (`MediaFoundationFormat`) | OS DLLs (mfplat, mfreadwrite) | none; uses the decoders shipped with Windows |
| Catch2 | v3.16.1 | BSL-1.0 | Unit tests | test executables only, not shipped | none |
| Windows Media Format SDK | OS component | Windows | WMA/MP3 via `JUCE_USE_WINDOWS_MEDIA_FORMAT` | OS DLL | none |

Build tools (not shipped): Inno Setup 6 (Inno Setup licence, free for commercial use; builds the
installer), CMake (BSD-3), MSVC (Visual Studio licence; Community edition has
organisation-size limits for commercial use, Build Tools likewise), GitHub Actions.

Disabled on purpose: **ASIO** (needs Steinberg ASIO SDK licence agreement; can be added later,
JUCE supports it), **LAME encoder** (not needed), JUCE web browser and CURL (not needed).

## Planned (not yet integrated)

| Candidate | Licence | Use | Verdict |
|---|---|---|---|
| TagLib | LGPL-2.1 / MPL-1.1 | Tag + artwork reading | Not needed: our own `core::TagReader` (ID3v1/v2, Vorbis comments, FLAC, MP4, RIFF, AIFF) covers M1 |
| Rubber Band | GPL-2.0 or commercial | Time-stretch alternative | Only with a purchased commercial licence |
| SoundTouch | LGPL-2.1 | Time-stretch fallback | OK if dynamically linked; lower quality |
| ONNX Runtime | MIT | AI inference (M2) | Approved |
| AI models | various | see AI_RESEARCH.md | weights licences checked individually; several popular ones are non-commercial |
