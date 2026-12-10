# Writes THIRD_PARTY_NOTICES.txt from the licence files of the dependencies that are compiled
# into the shipped program. Usage (after configuring, so _deps exists):
#   cmake -DDEPS=<build>/_deps -DSOURCE=<repo> -DOUT=<file> -P cmake/ThirdPartyNotices.cmake
if(NOT DEPS OR NOT OUT OR NOT SOURCE)
    message(FATAL_ERROR "DEPS, SOURCE and OUT are required")
endif()

set(entries
    "JUCE 9 (AGPLv3 / commercial)|${DEPS}/juce-src/LICENSE.md"
    "Signalsmith Stretch (MIT)|${DEPS}/signalsmith_stretch-src/LICENSE.txt"
    "Signalsmith Linear (MIT)|${DEPS}/signalsmith_linear-src/LICENSE.txt"
    "FLAC (BSD-3-Clause, bundled in JUCE)|${DEPS}/juce-src/modules/juce_audio_formats/codecs/flac/Flac Licence.txt"
    "Ogg (BSD-3-Clause, bundled in JUCE)|${DEPS}/juce-src/modules/juce_audio_formats/codecs/ogg/COPYING"
    "Vorbis (BSD-3-Clause, bundled in JUCE)|${DEPS}/juce-src/modules/juce_audio_formats/codecs/vorbis/COPYING"
    "Opus (BSD-3-Clause, bundled in JUCE)|${DEPS}/juce-src/modules/juce_audio_formats/codecs/opus/opus/COPYING"
    "Opusfile (BSD-3-Clause, bundled in JUCE)|${DEPS}/juce-src/modules/juce_audio_formats/codecs/opus/opusfile/COPYING"
    "HarfBuzz (MIT, bundled in JUCE)|${DEPS}/juce-src/modules/juce_graphics/fonts/harfbuzz/COPYING")

set(text "AI DJ Workstation - third-party notices\n=======================================\n\n")
string(APPEND text "SQLite is in the public domain (https://sqlite.org/copyright.html).\n")
string(APPEND text "Windows Media Foundation and other Windows components are part of Windows.\n")
string(APPEND text "Other code bundled inside JUCE is listed in JUCE.spdx.json in the JUCE source.\n\n")
foreach(entry IN LISTS entries)
    string(REPLACE "|" ";" parts "${entry}")
    list(GET parts 0 name)
    list(GET parts 1 file)
    if(NOT EXISTS "${file}")
        message(FATAL_ERROR "Licence file missing: ${file}")
    endif()
    file(READ "${file}" body)
    string(APPEND text "------------------------------------------------------------------------\n${name}\n")
    string(APPEND text "------------------------------------------------------------------------\n${body}\n\n")
endforeach()
file(WRITE "${OUT}" "${text}")
message(STATUS "Wrote ${OUT}")
