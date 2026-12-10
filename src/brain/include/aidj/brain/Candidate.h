#pragma once
// What the decision layer knows about a track: library metadata plus its analysis.

#include "aidj/core/MusicProfile.h"

#include <cstdint>
#include <memory>
#include <string>

namespace aidj::brain
{

struct Candidate
{
    std::int64_t id = 0;
    std::string title, artist, genre, mood;   // genre: corrected/predicted, else the tag
    double durationSeconds = 0.0;
    int rating = 0;                            // 0..5
    int playCount = 0;
    std::shared_ptr<const core::TrackAnalysis> analysis;   // must be status == done to be playable

    [[nodiscard]] bool analysed() const noexcept
    {
        return analysis != nullptr && analysis->status == core::AnalysisStatus::done;
    }
    [[nodiscard]] double bpm() const noexcept { return analysis != nullptr ? analysis->bpm : 0.0; }
    [[nodiscard]] double energy() const noexcept { return analysis != nullptr ? analysis->energy : 0.5; }
};

} // namespace aidj::brain
