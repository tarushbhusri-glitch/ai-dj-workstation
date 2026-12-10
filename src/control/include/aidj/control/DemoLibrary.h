#pragma once
// Writes a small set of synthetic demo tracks (WAV, known tempo / key / structure) so a new
// user can try the AI DJ straight away, and so tools and CI can verify Autopilot end to end
// without copyrighted music. The files are clearly named "AI DJ Demo ...".

#include <juce_audio_formats/juce_audio_formats.h>

namespace aidj::control
{

/** Writes `count` (1..8) demo tracks into `folder`. `shortTracks` = ~1:45 each instead of ~4 min.
    Returns the files written (existing files with the same name are replaced). */
juce::Array<juce::File> writeDemoLibrary (const juce::File& folder, int count = 4, bool shortTracks = false);

} // namespace aidj::control
