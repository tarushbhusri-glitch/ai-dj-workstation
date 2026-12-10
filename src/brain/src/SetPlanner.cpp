#include "aidj/brain/SetPlanner.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>
#include <unordered_map>

namespace aidj::brain
{

namespace
{
const Candidate* find (const std::vector<Candidate>& library, std::int64_t id)
{
    for (const auto& c : library)
        if (c.id == id)
            return &c;
    return nullptr;
}

std::string clock (double minutes)
{
    const auto total = static_cast<int> (std::lround (minutes * 60.0));
    std::ostringstream s;
    if (total >= 3600)
        s << total / 3600 << ":" << std::setw (2) << std::setfill ('0') << (total / 60) % 60;
    else
        s << total / 60;
    s << ":" << std::setw (2) << std::setfill ('0') << total % 60;
    return s.str();
}
} // namespace

std::vector<std::int64_t> SetPlan::trackIds() const
{
    std::vector<std::int64_t> ids;
    ids.reserve (entries.size());
    for (const auto& e : entries)
        ids.push_back (e.trackId);
    return ids;
}

SetPlanner::SetPlanner (SessionRequest request, std::uint64_t s, CompatibilityWeights w)
    : req (std::move (request)), seed (s), weights (w)
{
}

double SetPlanner::playMinutes (const Candidate& c) const
{
    // A track is heard from its entry to its exit; the blend into the next one overlaps.
    const auto length = c.durationSeconds > 0.0 ? c.durationSeconds : 240.0;
    const auto share = req.midSong ? 0.6 : (req.longBlends ? 0.8 : 0.88);
    return std::max (1.0, length * share / 60.0);
}

void SetPlanner::fill (SetPlan& plan, const std::vector<Candidate>& library, std::vector<std::int64_t> avoid,
                       std::size_t fixedCount) const
{
    TrackSelector selector (req, seed, weights);
    selector.setPreferences (prefs);

    // Entries before `fixedCount` stay as they are; locked entries after it are re-inserted
    // near their old start times; everything else is planned again.
    std::vector<SetEntry> locked;
    for (std::size_t i = fixedCount; i < plan.entries.size(); ++i)
        if (plan.entries[i].locked && std::find (avoid.begin(), avoid.end(), plan.entries[i].trackId) == avoid.end())
            locked.push_back (plan.entries[i]);

    std::vector<SetEntry> out;
    std::vector<std::string> artists;
    double clockMin = 0.0;
    auto append = [&] (SetEntry e) {
        const auto* c = find (library, e.trackId);
        if (c == nullptr)
            return;
        e.startMinutes = clockMin;
        e.playMinutes = playMinutes (*c);
        artists.push_back (c->artist);
        clockMin += e.playMinutes;
        out.push_back (std::move (e));
    };
    for (std::size_t i = 0; i < fixedCount && i < plan.entries.size(); ++i)
        if (std::find (avoid.begin(), avoid.end(), plan.entries[i].trackId) == avoid.end())
            append (plan.entries[i]);

    std::size_t nextLocked = 0;
    const auto target = req.durationMinutes;
    for (int guard = 0; guard < 1000; ++guard)
    {
        if (nextLocked < locked.size() && clockMin + 1.0 >= locked[nextLocked].startMinutes)
        {
            append (locked[nextLocked++]);   // a locked track is due
            continue;
        }
        if (clockMin >= target - 1.0)
        {
            while (nextLocked < locked.size())
                append (locked[nextLocked++]);
            break;
        }
        SelectionContext ctx;
        ctx.current = out.empty() ? nullptr : find (library, out.back().trackId);
        ctx.sessionProgress = std::clamp (clockMin / std::max (1.0, target), 0.0, 1.0);
        for (const auto& e : out)
            ctx.played.push_back (e.trackId);
        for (const auto& l : locked)
            ctx.played.push_back (l.trackId);   // reserved for later
        ctx.recentArtists = artists;
        ctx.skipped = avoid;
        const auto choices = selector.rank (library, ctx, 1);
        if (choices.empty())
        {
            if (nextLocked < locked.size())
            {
                append (locked[nextLocked++]);
                continue;
            }
            break;
        }
        SetEntry e;
        e.trackId = choices.front().trackId;
        e.score = choices.front().score;
        e.reason = choices.front().explanation();
        e.relaxed = choices.front().relaxed;
        append (std::move (e));
    }
    plan.entries = std::move (out);
    retime (plan, library);
}

SetPlan SetPlanner::plan (const std::vector<Candidate>& library) const
{
    SetPlan p;
    fill (p, library, {}, 0);
    return p;
}

SetPlan SetPlanner::replan (const SetPlan& current, std::size_t keepFirst, const std::vector<Candidate>& library,
                            const std::vector<std::int64_t>& avoid) const
{
    SetPlan p = current;
    fill (p, library, avoid, keepFirst);
    return p;
}

void SetPlanner::retime (SetPlan& plan, const std::vector<Candidate>& library) const
{
    double clockMin = 0.0;
    for (auto& e : plan.entries)
    {
        e.startMinutes = clockMin;
        if (const auto* c = find (library, e.trackId))
        {
            e.playMinutes = playMinutes (*c);
            e.energy = c->energy();
            e.bpm = c->bpm();
            e.key = c->analysis != nullptr && c->analysis->key ? c->analysis->key->camelot() : std::string {};
        }
        e.targetEnergy = req.targetEnergy (std::clamp ((clockMin + 0.5 * e.playMinutes) / std::max (1.0, req.durationMinutes), 0.0, 1.0));
        clockMin += e.playMinutes;
    }
    plan.totalMinutes = clockMin;
    plan.targetMinutes = req.durationMinutes;
    plan.notes.clear();
    if (plan.entries.empty())
    {
        plan.notes.emplace_back ("No analysed track fits this request yet.");
        return;
    }
    if (clockMin < req.durationMinutes - 3.0)
        plan.notes.push_back ("Only " + std::to_string (plan.entries.size()) + " tracks fit, so the set runs about "
                              + std::to_string (static_cast<int> (std::lround (clockMin))) + " of the "
                              + std::to_string (static_cast<int> (std::lround (req.durationMinutes))) + " minutes; add music or loosen the request.");
    const auto relaxed = std::count_if (plan.entries.begin(), plan.entries.end(), [] (const SetEntry& e) { return e.relaxed; });
    if (relaxed > 0)
        plan.notes.push_back (std::to_string (relaxed) + (relaxed == 1 ? " track does" : " tracks do")
                              + " not match every part of the request (marked *).");
    double off = 0.0;
    for (const auto& e : plan.entries)
        off += std::abs (e.energy - e.targetEnergy);
    if (off / static_cast<double> (plan.entries.size()) > 0.2)
        plan.notes.emplace_back ("The library cannot follow the requested energy curve closely; the closest tracks were used.");
}

void moveEntry (SetPlan& plan, std::size_t from, std::size_t to)
{
    if (from >= plan.entries.size() || to >= plan.entries.size() || from == to)
        return;
    auto e = plan.entries[from];
    plan.entries.erase (plan.entries.begin() + static_cast<std::ptrdiff_t> (from));
    plan.entries.insert (plan.entries.begin() + static_cast<std::ptrdiff_t> (to), std::move (e));
}

void removeEntry (SetPlan& plan, std::size_t index)
{
    if (index < plan.entries.size())
        plan.entries.erase (plan.entries.begin() + static_cast<std::ptrdiff_t> (index));
}

std::string toM3u (const SetPlan& plan, const std::function<std::string (std::int64_t)>& pathOf,
                   const std::function<std::string (std::int64_t)>& labelOf)
{
    std::ostringstream s;
    s << "#EXTM3U\n";
    for (const auto& e : plan.entries)
    {
        const auto path = pathOf ? pathOf (e.trackId) : std::string {};
        if (path.empty() || path.find_first_of ("\r\n") != std::string::npos)
            continue;   // a line break in a path would inject extra playlist lines
        auto label = labelOf ? labelOf (e.trackId) : std::string {};
        std::replace_if (label.begin(), label.end(), [] (char c) { return c == '\r' || c == '\n'; }, ' ');
        s << "#EXTINF:" << static_cast<int> (std::lround (e.playMinutes * 60.0)) << "," << label << "\n" << path << "\n";
    }
    return s.str();
}

std::string toText (const SetPlan& plan, const std::function<std::string (std::int64_t)>& labelOf)
{
    std::ostringstream s;
    s << "#\tStart\tTrack\tBPM\tKey\tEnergy\tWhy\n";
    int n = 1;
    for (const auto& e : plan.entries)
        s << n++ << "\t" << clock (e.startMinutes) << "\t" << (labelOf ? labelOf (e.trackId) : std::to_string (e.trackId))
          << (e.relaxed ? " *" : "") << "\t" << static_cast<int> (std::lround (e.bpm)) << "\t" << e.key << "\t"
          << static_cast<int> (std::lround (e.energy * 100.0)) << "%\t" << e.reason << "\n";
    s << "\nTotal " << clock (plan.totalMinutes) << " of " << clock (plan.targetMinutes) << "\n";
    for (const auto& note : plan.notes)
        s << note << "\n";
    return s.str();
}

} // namespace aidj::brain
