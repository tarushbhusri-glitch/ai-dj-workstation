#include "aidj/brain/Compatibility.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <sstream>

namespace aidj::brain
{

namespace
{
std::string lower (std::string s)
{
    for (auto& c : s)
        c = static_cast<char> (std::tolower (static_cast<unsigned char> (c)));
    return s;
}

/** Families of genres that mix well together. */
int genreFamily (const std::string& g)
{
    static const std::pair<const char*, int> families[] = {
        { "deep house", 1 }, { "tech house", 1 }, { "progressive house", 1 }, { "house", 1 }, { "disco", 1 },
        { "nu disco", 1 }, { "funky", 1 }, { "garage", 1 },
        { "techno", 2 }, { "minimal", 2 }, { "industrial", 2 }, { "hard techno", 2 },
        { "trance", 3 }, { "psytrance", 3 }, { "progressive", 3 },
        { "drum and bass", 4 }, { "drum & bass", 4 }, { "dnb", 4 }, { "jungle", 4 }, { "breakbeat", 4 }, { "breaks", 4 },
        { "dubstep", 5 }, { "bass", 5 }, { "trap", 5 },
        { "hip hop", 6 }, { "hip-hop", 6 }, { "rap", 6 }, { "r&b", 6 }, { "rnb", 6 },
        { "pop", 7 }, { "dance", 7 }, { "edm", 7 }, { "electro", 7 }, { "k-pop", 7 },
        { "bollywood", 8 }, { "bhangra", 8 }, { "desi", 8 }, { "punjabi", 8 }, { "filmi", 8 },
        { "latin", 9 }, { "reggaeton", 9 }, { "afrobeats", 9 }, { "amapiano", 9 }, { "dancehall", 9 },
    };
    for (const auto& [name, fam] : families)
        if (g.find (name) != std::string::npos)
            return fam;
    return 0;
}

double clamp01 (double v) { return std::clamp (v, 0.0, 1.0); }

const core::MixPoint* bestPoint (const core::TrackAnalysis& a, core::MixPointKind kind)
{
    const core::MixPoint* best = nullptr;
    for (const auto& p : a.mixPoints)
        if (p.kind == kind && (best == nullptr || p.score > best->score))
            best = &p;
    return best;
}
} // namespace

std::string Compatibility::summary() const
{
    std::ostringstream s;
    s << static_cast<int> (std::lround (score)) << "/100";
    for (std::size_t i = 0; i < reasons.size() && i < 3; ++i)
        s << (i == 0 ? ": " : "; ") << reasons[i];
    return s.str();
}

double matchingTempoRatio (double fromBpm, double toBpm) noexcept
{
    if (fromBpm <= 0.0 || toBpm <= 0.0)
        return 0.0;
    double best = fromBpm / toBpm;
    for (const double m : { 0.5, 2.0 })
    {
        const auto r = fromBpm / (toBpm * m);
        if (std::abs (std::log (r)) < std::abs (std::log (best)))
            best = r;
    }
    return best;
}

double genreSimilarity (const std::string& a, const std::string& b)
{
    const auto la = lower (a), lb = lower (b);
    if (la.empty() || lb.empty())
        return 0.5;
    if (la == lb)
        return 1.0;
    if (la.find (lb) != std::string::npos || lb.find (la) != std::string::npos)
        return 0.85;
    const auto fa = genreFamily (la), fb = genreFamily (lb);
    if (fa != 0 && fa == fb)
        return 0.7;
    if ((fa == 1 && fb == 2) || (fa == 2 && fb == 1) || (fa == 1 && fb == 7) || (fa == 7 && fb == 1)
        || (fa == 2 && fb == 3) || (fa == 3 && fb == 2) || (fa == 7 && fb == 8) || (fa == 8 && fb == 7)
        || (fa == 7 && fb == 9) || (fa == 9 && fb == 7))
        return 0.5;   // neighbouring families
    return 0.2;
}

Compatibility scoreCompatibility (const Candidate& from, const Candidate& to, const CompatibilityOptions& o)
{
    Compatibility c;
    std::vector<std::pair<double, std::string>> notes;   // (importance, text)
    const auto* fa = from.analysis.get();
    const auto* ta = to.analysis.get();

    //== Rhythm =================================================================
    c.tempoRatio = matchingTempoRatio (from.bpm() * o.fromPlaybackRatio, to.bpm());
    if (c.tempoRatio > 0.0)
    {
        const auto pct = std::abs (c.tempoRatio - 1.0) * 100.0;
        c.beatmatchable = pct <= o.maxTempoChangePct;
        c.rhythm = pct <= 2.0 ? 1.0 : clamp01 (1.0 - (pct - 2.0) / (o.maxTempoChangePct - 2.0 + 1.0e-9));
        const auto stability = std::min (fa->tempoStability, ta->tempoStability);
        c.rhythm *= 0.7 + 0.3 * clamp01 (stability);
        std::ostringstream s;
        s.precision (3);
        if (pct < 0.5)
            s << "same tempo (" << std::lround (to.bpm()) << " BPM)";
        else if (c.beatmatchable)
            s << "tempo within " << static_cast<double> (std::lround (pct * 10.0)) / 10.0 << "%";
        else
            s << "tempo too far apart (" << std::lround (pct) << "%), no beat-matching";
        notes.emplace_back (c.beatmatchable ? c.rhythm : 1.5, s.str());
    }
    else
    {
        c.rhythm = 0.2;
        notes.emplace_back (1.0, "tempo unknown");
    }

    //== Harmonic ===============================================================
    if (fa != nullptr && ta != nullptr && fa->key && ta->key)
    {
        const auto toKey = o.keyLock ? *ta->key : core::keyAtTempo (*ta->key, c.tempoRatio > 0.0 ? c.tempoRatio : 1.0);
        c.harmonic = core::harmonicCompatibility (*fa->key, toKey);
        const auto conf = std::min (fa->keyConfidence, ta->keyConfidence);
        c.harmonic = 0.5 + (c.harmonic - 0.5) * (0.5 + 0.5 * clamp01 (conf * 2.0));   // trust confident keys more
        const auto label = fa->key->camelot() + " -> " + toKey.camelot();
        notes.emplace_back (c.harmonic, c.harmonic >= 0.85 ? "keys match (" + label + ")"
                                        : c.harmonic >= 0.55 ? "keys compatible (" + label + ")"
                                                             : "keys clash (" + label + ")");
    }
    else
    {
        c.harmonic = 0.5;
    }

    //== Energy =================================================================
    {
        const auto delta = to.energy() - from.energy();
        c.energy = clamp01 (1.0 - std::abs (delta - o.desiredEnergyDelta) / 0.35);
        if (std::abs (delta) < 0.05)
            notes.emplace_back (c.energy, "similar energy");
        else
            notes.emplace_back (c.energy, delta > 0 ? "raises the energy" : "lowers the energy");
    }

    //== Structure ==============================================================
    if (fa != nullptr && ta != nullptr)
    {
        const auto* exitP = bestPoint (*fa, core::MixPointKind::exit);
        const auto* entryP = bestPoint (*ta, core::MixPointKind::entry);
        const auto exitScore = exitP != nullptr ? exitP->score : 0.3;
        const auto entryScore = entryP != nullptr ? entryP->score : 0.3;
        c.structure = clamp01 (0.5 * exitScore + 0.5 * entryScore);
        const bool hasIntro = ! ta->sections.empty() && ta->sections.front().label == core::SectionLabel::intro;
        const bool hasOutro = ! fa->sections.empty() && fa->sections.back().label == core::SectionLabel::outro;
        if (hasIntro && hasOutro)
            notes.emplace_back (c.structure, "outro meets a DJ-friendly intro");
        else if (! hasIntro)
            notes.emplace_back (c.structure * 0.8, "no clean intro on the next track");
    }

    //== Vocals =================================================================
    if (fa != nullptr && ta != nullptr)
    {
        const auto* exitP = bestPoint (*fa, core::MixPointKind::exit);
        const auto* entryP = bestPoint (*ta, core::MixPointKind::entry);
        const bool outV = exitP != nullptr && exitP->vocalsNearby;
        const bool inV = entryP != nullptr && entryP->vocalsNearby;
        c.vocal = (outV && inV) ? 0.2 : (outV || inV) ? 0.7 : 1.0;
        if (outV && inV)
            notes.emplace_back (0.2, "vocals may overlap during the mix");
    }
    else
    {
        c.vocal = 0.7;
    }

    //== Genre / mood ===========================================================
    {
        const auto g = genreSimilarity (from.genre, to.genre);
        const auto m = from.mood.empty() || to.mood.empty() ? 0.5 : (from.mood == to.mood ? 1.0 : 0.5);
        c.genreMood = 0.7 * g + 0.3 * m;
        if (g >= 0.85 && ! to.genre.empty())
            notes.emplace_back (g, "same genre (" + to.genre + ")");
        else if (g <= 0.2)
            notes.emplace_back (0.3, "different genre");
    }

    const auto& w = o.weights;
    const auto total = std::max (1.0e-9, w.total());
    c.score = 100.0 * (w.rhythm * c.rhythm + w.structure * c.structure + w.energy * c.energy + w.harmonic * c.harmonic
                       + w.vocal * c.vocal + w.genreMood * c.genreMood)
              / total;
    if (! c.beatmatchable)
        c.score *= 0.75;   // still playable (echo-out / cut), but a worse match

    std::stable_sort (notes.begin(), notes.end(), [] (const auto& a, const auto& b) { return a.first > b.first; });
    for (auto& n : notes)
        c.reasons.push_back (std::move (n.second));
    return c;
}

} // namespace aidj::brain
