#include "aidj/brain/TrackSelector.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <sstream>

namespace aidj::brain
{

namespace
{
double clamp01 (double v) { return std::clamp (v, 0.0, 1.0); }

/** Deterministic pseudo-random 0..1 from (seed, id, salt): stable for a given session. */
double jitter (std::uint64_t seed, std::int64_t id, std::uint64_t salt)
{
    auto x = seed ^ (static_cast<std::uint64_t> (id) * 0x9E3779B97F4A7C15ull) ^ (salt * 0xBF58476D1CE4E5B9ull);
    x ^= x >> 30;
    x *= 0xBF58476D1CE4E5B9ull;
    x ^= x >> 27;
    x *= 0x94D049BB133111EBull;
    x ^= x >> 31;
    return static_cast<double> (x >> 11) / static_cast<double> (1ull << 53);
}

bool bpmInRange (double bpm, const SessionRequest& r)
{
    if (! r.bpmMin && ! r.bpmMax)
        return true;
    if (bpm <= 0.0)
        return false;
    const auto lo = r.bpmMin.value_or (0.0) * 0.97;   // a few % of pitch adjustment is fine
    const auto hi = r.bpmMax.value_or (1000.0) * 1.03;
    for (const double m : { 1.0, 0.5, 2.0 })
        if (bpm * m >= lo && bpm * m <= hi)
            return true;
    return false;
}

std::string lower (std::string s)
{
    for (auto& ch : s)
        ch = static_cast<char> (std::tolower (static_cast<unsigned char> (ch)));
    return s;
}

template <typename T>
bool contains (const std::vector<T>& v, const T& x)
{
    return std::find (v.begin(), v.end(), x) != v.end();
}
} // namespace

std::string Choice::explanation() const
{
    std::ostringstream s;
    for (std::size_t i = 0; i < reasons.size() && i < 4; ++i)
        s << (i == 0 ? "" : "; ") << reasons[i];
    return s.str();
}

TrackSelector::TrackSelector (SessionRequest request, std::uint64_t seed, CompatibilityWeights weights)
    : request_ (std::move (request)), seed_ (seed), weights_ (weights)
{
}

bool TrackSelector::matchesRequest (const Candidate& c) const
{
    if (! bpmInRange (c.bpm(), request_))
        return false;
    if (! request_.genres.empty() && ! c.genre.empty())
    {
        double best = 0.0;
        for (const auto& g : request_.genres)
            best = std::max (best, genreSimilarity (g, c.genre));
        if (best < 0.6)
            return false;
    }
    if (request_.vocals == VocalPreference::none && c.analysis != nullptr && c.analysis->vocalRatio > 0.3)
        return false;
    return true;
}

bool TrackSelector::excluded (const Candidate& c) const
{
    if (contains (request_.excludedTrackIds, c.id))
        return true;
    if (! c.artist.empty())
        for (const auto& a : request_.excludedArtists)
            if (lower (a) == lower (c.artist))
                return true;
    if (! c.genre.empty())
        for (const auto& g : request_.excludedGenres)
            if (genreSimilarity (g, c.genre) >= 0.85)
                return true;
    return false;
}

bool TrackSelector::eligible (const Candidate& c, const SelectionContext& ctx, bool strict) const
{
    if (! c.analysed() || ! c.analysis->hasBeatgrid())
        return false;
    if (excluded (c))
        return false;
    if (c.durationSeconds > 0.0 && c.durationSeconds < 60.0)
        return false;   // jingles, loops and samples are not set material
    if (contains (ctx.played, c.id) || contains (ctx.skipped, c.id))
        return false;
    if (ctx.current != nullptr && ctx.current->id == c.id)
        return false;
    if (strict)
    {
        if (! c.artist.empty())
        {
            const auto n = ctx.recentArtists.size();
            for (std::size_t i = n > 3 ? n - 3 : 0; i < n; ++i)
                if (ctx.recentArtists[i] == c.artist)
                    return false;
        }
        if (! matchesRequest (c))
            return false;
    }
    return true;
}

Choice TrackSelector::evaluate (const Candidate& c, const SelectionContext& ctx) const
{
    Choice ch;
    ch.trackId = c.id;
    // Aim where the session should be roughly one track from now.
    const auto step = request_.durationMinutes > 0.0 ? std::min (0.2, 5.0 / request_.durationMinutes) : 0.05;
    ch.targetEnergy = request_.targetEnergy (ctx.sessionProgress + step);
    const auto energyFit = clamp01 (1.0 - std::abs (c.energy() - ch.targetEnergy) / 0.3);

    std::vector<std::pair<double, std::string>> extra;
    double requestFit = 1.0;
    if (! request_.genres.empty())
    {
        if (c.genre.empty())
        {
            requestFit -= 0.3;
        }
        else
        {
            double best = 0.0;
            for (const auto& g : request_.genres)
                best = std::max (best, genreSimilarity (g, c.genre));
            requestFit -= 0.5 * (1.0 - best);
            if (best >= 0.85)
                extra.emplace_back (0.9, "matches your " + c.genre + " request");
        }
    }
    if (c.analysis != nullptr)
    {
        const auto v = c.analysis->vocalRatio;
        if (request_.vocals == VocalPreference::fewer)
            requestFit -= 0.4 * v;
        else if (request_.vocals == VocalPreference::more)
            requestFit -= 0.4 * (1.0 - std::min (1.0, v * 2.0));
        if (! request_.moods.empty() && ! c.mood.empty() && contains (request_.moods, c.mood))
            extra.emplace_back (0.8, "fits the " + c.mood + " mood");
    }
    requestFit = clamp01 (requestFit);

    const auto rating = c.rating > 0 ? (c.rating - 1) / 4.0 : 0.5;
    if (c.rating >= 4)
        extra.emplace_back (0.7, "one of your favourites (" + std::to_string (c.rating) + " stars)");

    const auto variety = jitter (seed_, c.id, ctx.played.size());

    // Personal taste: favourites picked in the planner, familiar tracks early in the set,
    // and what the user's feedback taught the model. Added on top of the main score.
    double personal = 0.0;
    if (contains (request_.favouriteTrackIds, c.id))
    {
        personal += 8.0;
        extra.emplace_back (0.96, "on your favourites list");
    }
    else if (request_.preferFavourites && c.rating >= 4)
    {
        personal += 5.0;
    }
    const bool familiar = c.playCount >= 2 || c.rating >= 4;
    if (request_.familiarFirst && ctx.sessionProgress < 0.35)
    {
        if (familiar)
        {
            personal += 7.0;
            extra.emplace_back (0.94, "a familiar track for the start of the set");
        }
        else
        {
            personal -= 3.0;
        }
    }
    if (const auto a = prefs_.affinity (c); a.value != 0.0)
    {
        personal += 10.0 * a.value;
        if (! a.reason.empty())
            extra.emplace_back (a.value > 0 ? 0.93 : 0.4, a.reason);
    }

    if (ctx.current == nullptr)
    {
        // Opening track: energy fit to the start of the arc, request fit, rating.
        ch.score = 100.0 * (0.5 * energyFit + 0.25 * requestFit + 0.15 * rating + 0.1 * variety);
        extra.emplace_back (energyFit, energyFit > 0.7 ? "right energy to open the set"
                                       : c.energy() > ch.targetEnergy ? "the calmest good fit to open with"
                                                                      : "the liveliest good fit to open with");
        if (c.analysis != nullptr && c.analysis->hasBeatgrid())
            extra.emplace_back (0.5, "steady beat grid (" + std::to_string (static_cast<int> (std::lround (c.bpm()))) + " BPM)");
    }
    else
    {
        CompatibilityOptions opts;
        opts.weights = weights_;
        opts.fromPlaybackRatio = ctx.currentPlaybackRatio;
        opts.desiredEnergyDelta = std::clamp (ch.targetEnergy - ctx.current->energy(), -0.25, 0.25);
        if (! request_.harmonicMixing)
            opts.weights.harmonic = 0.0;
        ch.compatibility = scoreCompatibility (*ctx.current, c, opts);
        ch.score = 0.65 * ch.compatibility.score
                   + 100.0 * (0.15 * energyFit + 0.1 * requestFit + 0.05 * rating + 0.05 * variety);
        for (std::size_t i = 0; i < ch.compatibility.reasons.size(); ++i)
            extra.emplace_back (0.95 - 0.1 * static_cast<double> (i), ch.compatibility.reasons[i]);
        if (energyFit > 0.8 && std::abs (ch.targetEnergy - ctx.current->energy()) > 0.08)
            extra.emplace_back (0.92, ch.targetEnergy > ctx.current->energy() ? "takes the energy up as planned"
                                                                             : "brings the energy down as planned");
    }

    // Personal taste takes the top 20 points so it can decide between musically similar tracks
    // without overriding a clearly better mix.
    ch.score = 0.8 * std::clamp (ch.score, 0.0, 100.0) + 20.0 * clamp01 (0.5 + personal / 20.0);
    std::stable_sort (extra.begin(), extra.end(), [] (const auto& a, const auto& b) { return a.first > b.first; });
    for (auto& e : extra)
        if (! contains (ch.reasons, e.second))
            ch.reasons.push_back (std::move (e.second));
    return ch;
}

std::vector<Choice> TrackSelector::rank (const std::vector<Candidate>& library, const SelectionContext& ctx,
                                         std::size_t maxResults) const
{
    std::vector<Choice> out;
    for (const bool strict : { true, false })
    {
        for (const auto& c : library)
            if (eligible (c, ctx, strict))
            {
                auto ch = evaluate (c, ctx);
                if (! strict)
                {
                    ch.relaxed = true;
                    ch.score *= matchesRequest (c) ? 0.9 : 0.7;
                    ch.reasons.push_back ("nothing left that fits every part of the request");
                }
                out.push_back (std::move (ch));
            }
        if (! out.empty())
            break;
    }
    std::stable_sort (out.begin(), out.end(), [] (const Choice& a, const Choice& b) { return a.score > b.score; });
    if (out.size() > maxResults)
        out.resize (maxResults);
    return out;
}

} // namespace aidj::brain
