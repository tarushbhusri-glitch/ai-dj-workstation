#include "aidj/analysis/Analyzer.h"

#include "aidj/analysis/KeyDetector.h"
#include "aidj/analysis/StructureAnalyzer.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>

namespace aidj::analysis
{

namespace
{
std::string utcNow()
{
    const auto now = std::chrono::system_clock::to_time_t (std::chrono::system_clock::now());
    std::tm tm {};
#if defined(_WIN32)
    gmtime_s (&tm, &now);
#else
    gmtime_r (&now, &tm);
#endif
    char buf[32];
    std::strftime (buf, sizeof (buf), "%Y-%m-%dT%H:%M:%SZ", &tm);
    return buf;
}
} // namespace

void estimateMood (core::TrackAnalysis& a, double brightness)
{
    const auto modeSign = a.key ? (a.key->minor ? -1.0 : 1.0) : 0.0;
    a.valence = std::clamp (0.5 + 0.25 * modeSign * std::max (0.3, a.keyConfidence) + 0.3 * (brightness - 0.35), 0.0, 1.0);
    const auto e = a.energy;
    if (e >= 0.72)
        a.mood = a.valence >= 0.5 ? "uplifting" : (brightness > 0.45 ? "aggressive" : "dark");
    else if (e >= 0.45)
        a.mood = a.valence >= 0.5 ? "happy" : "dark";
    else
        a.mood = a.valence >= 0.45 ? "chill" : "melancholic";
    a.moodConfidence = 0.3;
}

core::TrackAnalysis analyseAudio (const float* left, const float* right, std::size_t frames, double sampleRate,
                                  const AnalysisOptions& options, const AnalysisProgress& progress)
{
    core::TrackAnalysis a;
    a.modelVersions = kModelVersions;
    a.analysedAt = utcNow();
    auto report = [&] (double p)
    {
        if (progress.onProgress)
            progress.onProgress (std::clamp (p, 0.0, 1.0));
    };
    auto fail = [&] (const std::string& why)
    {
        a.status = core::AnalysisStatus::failed;
        a.error = why;
        return a;
    };

    if (left == nullptr || sampleRate <= 0.0)
        return fail ("no audio");
    frames = std::min (frames, static_cast<std::size_t> (options.maxSeconds * sampleRate));
    if (static_cast<double> (frames) / sampleRate < 5.0)
        return fail ("track is shorter than 5 seconds");

    FeatureOptions fo;
    const auto mono = toMono (left, right, frames, sampleRate, fo.targetRate);
    report (0.05);
    Features features;
    if (! computeFeatures (mono, fo, features, progress.cancel, [&] (double p) { report (0.05 + 0.6 * p); }))
        return fail ("cancelled");
    const auto maxRms = features.rms.empty() ? 0.0f : *std::max_element (features.rms.begin(), features.rms.end());
    if (maxRms < 1.0e-4f)
        return fail ("track is silent");

    const auto rhythm = analyseRhythm (features, options.rhythm);
    report (0.8);
    if (progress.cancel != nullptr && progress.cancel->load())
        return fail ("cancelled");
    a.bpm = rhythm.bpm;
    a.bpmConfidence = rhythm.confidence;
    a.bpmAlternatives = rhythm.alternatives;
    a.beats = rhythm.beats;
    a.downbeats = rhythm.downbeats;
    a.firstDownbeat = rhythm.firstDownbeat;
    a.beatsPerBar = rhythm.beatsPerBar;
    a.tempoStability = rhythm.stability;
    a.tempoChanges = rhythm.tempoChanges;

    const auto key = detectKey (features);
    a.key = key.key;
    a.keyConfidence = key.confidence;
    a.keyChanges = key.changes;
    report (0.85);

    const auto structure = analyseStructure (features, rhythm);
    a.energy = structure.energy;
    a.energyCurve = structure.energyCurve;
    a.loudnessDb = structure.loudnessDb;
    a.dynamics = structure.dynamics;
    a.danceability = std::clamp (rhythm.beatStrength * (0.5 + 0.5 * rhythm.stability) * 1.3, 0.0, 1.0);
    a.vocalRatio = structure.vocalRatio;
    a.vocalActivity = structure.vocalActivity;
    a.vocalConfidence = structure.vocalConfidence;
    a.sections = structure.sections;
    a.mixPoints = structure.mixPoints;
    estimateMood (a, structure.brightness);
    // Genre needs a trained classifier; none with a commercial-friendly licence is integrated yet,
    // so the genre stays empty and the library falls back to the file's genre tag (spec Rule 8).
    a.status = core::AnalysisStatus::done;
    report (1.0);
    return a;
}

} // namespace aidj::analysis
