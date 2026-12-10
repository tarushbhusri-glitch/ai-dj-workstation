#include "aidj/brain/Preferences.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <sstream>
#include <unordered_map>

namespace aidj::brain
{

namespace
{
std::string lower (std::string s)
{
    for (auto& ch : s)
        ch = static_cast<char> (std::tolower (static_cast<unsigned char> (ch)));
    return s;
}

double squash (double v) { return std::tanh (v); }

const char* niceTechnique (std::size_t i)
{
    static const char* names[] = { "bass-swap blends", "EQ band swaps", "filter fades", "vocal swaps", "build-to-drop mixes",
                                   "loop-outs", "echo-outs", "reverb-outs", "quick cuts" };
    return i < 9 ? names[i] : "transitions";
}
} // namespace

double feedbackWeight (const std::string& kind) noexcept
{
    if (kind == "like")
        return 1.0;
    if (kind == "dislike")
        return -1.0;
    if (kind == "skip")
        return -0.5;
    if (kind == "reject_suggestion")
        return -0.3;
    if (kind == "choose_alternative")
        return 0.4;
    if (kind == "manual_choice")
        return 0.3;
    return 0.0;
}

void PreferenceModel::learn (const std::vector<FeedbackEvent>& events, const std::vector<Candidate>& library)
{
    tracks.clear();
    artists.clear();
    genres.clear();
    technique.fill (0.0);
    eventsUsed = 0;

    std::unordered_map<std::int64_t, const Candidate*> byId;
    for (const auto& c : library)
        byId[c.id] = &c;

    std::array<double, 9> techRaw {};
    double age = 1.0;
    for (const auto& e : events)
    {
        if (e.targetType == "transition" || e.kind == "transition_good" || e.kind == "transition_bad")
        {
            const double w = e.kind == "transition_good" ? 1.0 : e.kind == "transition_bad" ? -1.0 : 0.0;
            if (w == 0.0)
                continue;
            for (std::size_t i = 0; i < 9; ++i)
                if (e.technique == toString (static_cast<TransitionTechnique> (i)))
                {
                    techRaw[i] += w * age;
                    ++eventsUsed;
                }
        }
        else
        {
            const auto w = feedbackWeight (e.kind);
            if (w == 0.0 || e.targetId == 0)
                continue;
            tracks[e.targetId] += w * age;
            if (const auto it = byId.find (e.targetId); it != byId.end())
            {
                if (! it->second->artist.empty())
                    artists[lower (it->second->artist)] += 0.5 * w * age;
                if (! it->second->genre.empty())
                    genres[lower (it->second->genre)] += 0.25 * w * age;
            }
            ++eventsUsed;
        }
        age *= 0.97;
    }
    for (std::size_t i = 0; i < 9; ++i)
        technique[i] = squash (0.6 * techRaw[i]);
}

Affinity PreferenceModel::affinity (const Candidate& c) const
{
    Affinity a;
    double t = 0.0, ar = 0.0, g = 0.0;
    if (const auto it = tracks.find (c.id); it != tracks.end())
        t = it->second;
    if (! c.artist.empty())
        if (const auto it = artists.find (lower (c.artist)); it != artists.end())
            ar = it->second;
    if (! c.genre.empty())
        if (const auto it = genres.find (lower (c.genre)); it != genres.end())
            g = it->second;
    a.value = squash (t + 0.6 * ar + 0.5 * g);
    if (a.value > 0.15)
    {
        if (t > 0.3)
            a.reason = "you liked this track before";
        else if (ar > 0.2)
            a.reason = "you like " + c.artist;
        else
            a.reason = "you tend to enjoy " + c.genre;
    }
    else if (a.value < -0.15)
    {
        a.reason = t < -0.2 ? "you skipped or disliked it before" : "less like what you usually keep";
    }
    return a;
}

std::string PreferenceModel::describe() const
{
    if (eventsUsed == 0)
        return "no feedback yet: the AI uses your ratings and the request only";
    std::ostringstream s;
    s << "learned from " << eventsUsed << (eventsUsed == 1 ? " reaction" : " reactions");
    auto best = [] (const std::map<std::string, double>& m, bool top) {
        const std::pair<const std::string, double>* b = nullptr;
        for (const auto& kv : m)
            if (b == nullptr || (top ? kv.second > b->second : kv.second < b->second))
                b = &kv;
        return b;
    };
    if (const auto* g = best (genres, true); g != nullptr && g->second > 0.2)
        s << ": likes " << g->first;
    if (const auto* g = best (genres, false); g != nullptr && g->second < -0.2)
        s << ", less " << g->first;
    std::size_t bt = 0;
    for (std::size_t i = 1; i < 9; ++i)
        if (technique[i] > technique[bt])
            bt = i;
    if (technique[bt] > 0.3)
        s << ", prefers " << niceTechnique (bt);
    return s.str();
}

} // namespace aidj::brain
