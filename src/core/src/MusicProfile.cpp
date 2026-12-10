#include "aidj/core/MusicProfile.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string_view>

namespace aidj::core
{

namespace
{
struct LabelName
{
    SectionLabel label;
    const char* id;
    const char* display;
};
constexpr std::array<LabelName, 11> labelNames { {
    { SectionLabel::intro, "intro", "Intro" },
    { SectionLabel::verse, "verse", "Verse" },
    { SectionLabel::preChorus, "prechorus", "Pre-chorus" },
    { SectionLabel::chorus, "chorus", "Chorus" },
    { SectionLabel::bridge, "bridge", "Bridge" },
    { SectionLabel::breakdown, "breakdown", "Breakdown" },
    { SectionLabel::buildup, "buildup", "Build-up" },
    { SectionLabel::drop, "drop", "Drop" },
    { SectionLabel::outro, "outro", "Outro" },
    { SectionLabel::instrumental, "instrumental", "Instrumental" },
    { SectionLabel::other, "other", "Section" },
} };
} // namespace

const char* toString (SectionLabel label) noexcept
{
    for (const auto& l : labelNames)
        if (l.label == label)
            return l.id;
    return "other";
}

const char* displayName (SectionLabel label) noexcept
{
    for (const auto& l : labelNames)
        if (l.label == label)
            return l.display;
    return "Section";
}

SectionLabel sectionLabelFromString (std::string_view text) noexcept
{
    for (const auto& l : labelNames)
        if (text == l.id)
            return l.label;
    return SectionLabel::other;
}

const char* toString (AnalysisStatus status) noexcept
{
    switch (status)
    {
        case AnalysisStatus::none: return "none";
        case AnalysisStatus::pending: return "pending";
        case AnalysisStatus::running: return "running";
        case AnalysisStatus::done: return "done";
        case AnalysisStatus::failed: return "failed";
    }
    return "none";
}

AnalysisStatus analysisStatusFromString (std::string_view text) noexcept
{
    if (text == "pending") return AnalysisStatus::pending;
    if (text == "running") return AnalysisStatus::running;
    if (text == "done") return AnalysisStatus::done;
    if (text == "failed") return AnalysisStatus::failed;
    return AnalysisStatus::none;
}

const Section* TrackAnalysis::sectionAt (double time) const noexcept
{
    for (const auto& s : sections)
        if (time >= s.start && time < s.end)
            return &s;
    return nullptr;
}

double TrackAnalysis::energyAt (double time) const noexcept
{
    if (energyCurve.empty() || time < 0.0)
        return energy;
    const auto i = std::min (energyCurve.size() - 1, static_cast<std::size_t> (time));
    return energyCurve[i];
}

double TrackAnalysis::vocalsBetween (double from, double to) const noexcept
{
    if (vocalActivity.empty() || to <= from)
        return vocalRatio;
    const auto a = static_cast<std::size_t> (std::max (0.0, from));
    const auto b = std::min (vocalActivity.size(), static_cast<std::size_t> (std::ceil (std::max (0.0, to))));
    if (a >= b)
        return a < vocalActivity.size() ? vocalActivity[a] : 0.0;
    double sum = 0.0;
    for (auto i = a; i < b; ++i)
        sum += vocalActivity[i];
    return sum / static_cast<double> (b - a);
}

double TrackAnalysis::nearestBeat (double t) const noexcept
{
    if (beats.empty())
        return t;
    const auto it = std::lower_bound (beats.begin(), beats.end(), t);
    if (it == beats.begin())
        return *it;
    if (it == beats.end())
        return beats.back();
    return (t - *(it - 1) < *it - t) ? *(it - 1) : *it;
}

double TrackAnalysis::nextDownbeat (double t) const noexcept
{
    if (downbeats.empty())
        return t;
    const auto it = std::lower_bound (downbeats.begin(), downbeats.end(), t - 1.0e-6);
    return it == downbeats.end() ? downbeats.back() : *it;
}

double TrackAnalysis::barsAfter (double t, double bars) const noexcept
{
    if (bpm <= 0.0)
        return t;
    const auto beatsWanted = bars * beatsPerBar;
    if (! beats.empty())
    {
        auto it = std::lower_bound (beats.begin(), beats.end(), t - 1.0e-3);
        const auto idx = static_cast<double> (std::distance (beats.begin(), it)) + beatsWanted;
        if (idx >= 0.0 && idx < static_cast<double> (beats.size()) && std::floor (idx) == idx)
            return beats[static_cast<std::size_t> (idx)];
    }
    return t + beatsWanted * 60.0 / bpm;
}

std::vector<double> makeBeatGrid (double bpm, double anchor, double lengthSeconds)
{
    std::vector<double> grid;
    if (bpm <= 0.0 || lengthSeconds <= 0.0)
        return grid;
    const auto period = 60.0 / bpm;
    auto first = anchor - std::floor (anchor / period) * period;
    for (auto t = first; t < lengthSeconds; t += period)
        grid.push_back (t);
    return grid;
}

void applyCorrection (TrackAnalysis& a, const AnalysisCorrection& c, double length)
{
    if (c.bpm || c.firstDownbeat)
    {
        const auto bpm = c.bpm.value_or (a.bpm);
        const auto anchor = c.firstDownbeat.value_or (a.firstDownbeat);
        if (bpm > 0.0)
        {
            a.bpm = bpm;
            a.bpmConfidence = 1.0;
            a.firstDownbeat = anchor;
            a.beats = makeBeatGrid (bpm, anchor, length);
            a.downbeats.clear();
            const auto bar = 60.0 / bpm * a.beatsPerBar;
            auto first = anchor - std::floor (anchor / bar) * bar;
            for (auto t = first; t < length; t += bar)
                a.downbeats.push_back (t);
            a.tempoStability = 1.0;
        }
    }
    if (c.key)
    {
        a.key = c.key;
        a.keyConfidence = 1.0;
    }
    if (c.sections)
    {
        a.sections = *c.sections;
        for (auto& s : a.sections)
            s.userEdited = true;
    }
    if (c.genre)
    {
        a.genre = *c.genre;
        a.genreConfidence = 1.0;
    }
    if (c.mood)
    {
        a.mood = *c.mood;
        a.moodConfidence = 1.0;
    }
}

} // namespace aidj::core
