#include "aidj/brain/SessionRequest.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <regex>
#include <sstream>

namespace aidj::brain
{

const char* toString (EnergyArc arc) noexcept
{
    switch (arc)
    {
        case EnergyArc::steady: return "steady energy";
        case EnergyArc::warmUp: return "warm-up";
        case EnergyArc::buildUp: return "building energy";
        case EnergyArc::peakTime: return "peak-time energy";
        case EnergyArc::journey: return "build to a peak, then ease off";
        case EnergyArc::windDown: return "winding down";
        case EnergyArc::chill: return "chilled";
    }
    return "steady energy";
}

double SessionRequest::targetEnergy (double p) const noexcept
{
    p = std::clamp (p, 0.0, 1.0);
    auto lerp = [] (double a, double b, double t) { return a + (b - a) * t; };
    switch (arc)
    {
        case EnergyArc::steady: return 0.6;
        case EnergyArc::warmUp: return lerp (0.35, 0.65, p);
        case EnergyArc::buildUp: return lerp (0.4, 0.92, p);
        case EnergyArc::peakTime: return lerp (0.8, 0.92, std::min (1.0, p * 3.0));
        case EnergyArc::journey: return p < 0.7 ? lerp (0.45, 0.9, p / 0.7) : lerp (0.9, 0.6, (p - 0.7) / 0.3);
        case EnergyArc::windDown: return lerp (0.85, 0.35, p);
        case EnergyArc::chill: return lerp (0.3, 0.42, p);
    }
    return 0.6;
}

std::string SessionRequest::describe() const
{
    std::ostringstream s;
    const auto mins = static_cast<int> (std::lround (durationMinutes));
    if (mins % 60 == 0 && mins >= 60)
        s << mins / 60 << (mins == 60 ? " hour" : " hours");
    else
        s << mins << " min";
    s << " \xc2\xb7 ";
    if (genres.empty())
        s << "any genre";
    else
        for (std::size_t i = 0; i < genres.size(); ++i)
            s << (i == 0 ? "" : i + 1 == genres.size() ? " and " : ", ") << genres[i];
    if (bpmMin && bpmMax)
        s << " \xc2\xb7 " << std::lround (*bpmMin) << "-" << std::lround (*bpmMax) << " BPM";
    else if (bpmMin)
        s << " \xc2\xb7 from " << std::lround (*bpmMin) << " BPM";
    else if (bpmMax)
        s << " \xc2\xb7 up to " << std::lround (*bpmMax) << " BPM";
    s << " \xc2\xb7 " << toString (arc);
    switch (vocals)
    {
        case VocalPreference::none: s << " \xc2\xb7 instrumentals only"; break;
        case VocalPreference::fewer: s << " \xc2\xb7 fewer vocals"; break;
        case VocalPreference::more: s << " \xc2\xb7 more vocals"; break;
        case VocalPreference::any: break;
    }
    for (const auto& m : moods)
        s << " \xc2\xb7 " << m;
    if (familiarFirst)
        s << " \xc2\xb7 familiar tracks first";
    if (preferFavourites)
        s << " \xc2\xb7 favourites";
    if (! excludedGenres.empty())
    {
        s << " \xc2\xb7 no ";
        for (std::size_t i = 0; i < excludedGenres.size(); ++i)
            s << (i == 0 ? "" : ", ") << excludedGenres[i];
    }
    if (! longBlends)
        s << " \xc2\xb7 quick mixes";
    if (midSong)
        s << " \xc2\xb7 mid-song mixing";
    if (! harmonicMixing)
        s << " \xc2\xb7 keys not enforced";
    return s.str();
}

namespace
{
std::string lower (std::string s)
{
    for (auto& c : s)
        c = static_cast<char> (std::tolower (static_cast<unsigned char> (c)));
    return s;
}

bool has (const std::string& text, const char* word)
{
    // Whole-word / phrase match.
    const std::string w (word);
    std::size_t pos = 0;
    while ((pos = text.find (w, pos)) != std::string::npos)
    {
        const bool startOk = pos == 0 || ! std::isalnum (static_cast<unsigned char> (text[pos - 1]));
        const auto end = pos + w.size();
        const bool endOk = end >= text.size() || ! std::isalnum (static_cast<unsigned char> (text[end]));
        if (startOk && endOk)
            return true;
        pos = end;
    }
    return false;
}
} // namespace

SessionRequest parseSessionRequest (const std::string& input)
{
    SessionRequest r;
    r.originalText = input;
    const auto t = lower (input);
    std::smatch m;

    //== Duration ===============================================================
    {
        static const std::regex hoursMins (R"((\d+(?:\.\d+)?)[\s-]*(?:h|hr|hrs|hour|hours)\s*(?:and\s*)?(\d+)\s*(?:m|min|mins|minutes)\b)");
        static const std::regex hours (R"((\d+(?:\.\d+)?)[\s-]*(?:h|hr|hrs|hour|hours)\b)");
        static const std::regex mins (R"((\d+)[\s-]*(?:m|min|mins|minute|minutes)\b)");
        if (std::regex_search (t, m, hoursMins))
            r.durationMinutes = std::stod (m[1]) * 60.0 + std::stod (m[2]);
        else if (std::regex_search (t, m, hours))
            r.durationMinutes = std::stod (m[1]) * 60.0;
        else if (std::regex_search (t, m, mins))
            r.durationMinutes = std::stod (m[1]);
        else if (has (t, "an hour") || has (t, "one hour"))
            r.durationMinutes = 60.0;
        else if (has (t, "half an hour") || has (t, "half hour"))
            r.durationMinutes = 30.0;
        r.durationMinutes = std::clamp (r.durationMinutes, 5.0, 12.0 * 60.0);
    }

    //== Tempo ==================================================================
    {
        static const std::regex range (R"((\d{2,3})\s*(?:-|to|–)\s*(\d{2,3})\s*(?:bpm)?)");
        static const std::regex around (R"((?:around|about|at|~)\s*(\d{2,3})\s*bpm|(\d{2,3})\s*bpm)");
        static const std::regex above (R"((?:over|above|faster than|at least)\s*(\d{2,3})\s*(?:bpm)?)");
        static const std::regex below (R"((?:under|below|slower than|at most)\s*(\d{2,3})\s*(?:bpm)?)");
        if (std::regex_search (t, m, range) && std::stod (m[1]) >= 50 && std::stod (m[2]) <= 220)
        {
            r.bpmMin = std::min (std::stod (m[1]), std::stod (m[2]));
            r.bpmMax = std::max (std::stod (m[1]), std::stod (m[2]));
        }
        else if (std::regex_search (t, m, above))
            r.bpmMin = std::stod (m[1]);
        else if (std::regex_search (t, m, below))
            r.bpmMax = std::stod (m[1]);
        else if (std::regex_search (t, m, around))
        {
            const auto bpm = std::stod (m[1].matched ? m[1].str() : m[2].str());
            r.bpmMin = bpm - 3.0;
            r.bpmMax = bpm + 3.0;
        }
    }

    //== Genres (longest names first so "deep house" wins over "house") =============
    {
        static const std::vector<std::pair<const char*, const char*>> genres {
            { "progressive house", "progressive house" }, { "tech house", "tech house" }, { "deep house", "deep house" },
            { "afro house", "afro house" }, { "melodic techno", "melodic techno" }, { "hard techno", "hard techno" },
            { "drum and bass", "drum and bass" }, { "drum & bass", "drum and bass" }, { "dnb", "drum and bass" },
            { "d&b", "drum and bass" }, { "hip hop", "hip hop" }, { "hip-hop", "hip hop" }, { "r&b", "r&b" },
            { "nu disco", "nu disco" }, { "uk garage", "uk garage" }, { "psytrance", "psytrance" },
            { "house", "house" }, { "techno", "techno" }, { "trance", "trance" }, { "disco", "disco" },
            { "dubstep", "dubstep" }, { "garage", "garage" }, { "breakbeat", "breakbeat" }, { "breaks", "breakbeat" },
            { "jungle", "jungle" }, { "pop", "pop" }, { "edm", "edm" }, { "electro", "electro" }, { "funk", "funk" },
            { "soul", "soul" }, { "rap", "hip hop" }, { "trap", "trap" }, { "ambient", "ambient" },
            { "downtempo", "downtempo" }, { "lofi", "lo-fi" }, { "lo-fi", "lo-fi" }, { "reggaeton", "reggaeton" },
            { "afrobeats", "afrobeats" }, { "amapiano", "amapiano" }, { "minimal", "minimal" }, { "bollywood", "bollywood" },
            { "commercial", "pop" }, { "chart", "pop" }, { "top 40", "pop" }, { "mainstream", "pop" }, { "latin", "latin" },
            { "punjabi", "bhangra" }, { "bhangra", "bhangra" }, { "k-pop", "k-pop" }, { "rock", "rock" }, { "indie", "indie" },
        };
        std::string rest = t;
        // Phrases that contain a genre word but are not a genre request.
        for (const char* notGenre : { "house party", "house music party", "in-house", "trap door", "pop up", "pop-up" })
            for (auto pos = rest.find (notGenre); pos != std::string::npos; pos = rest.find (notGenre))
                rest.replace (pos, std::string (notGenre).size(), std::string (std::string (notGenre).size(), ' '));
        for (const auto& [word, name] : genres)
        {
            while (has (rest, word))
            {
                // Find the whole-word occurrence.
                std::size_t pos = 0;
                const std::string w (word);
                for (;; pos += w.size())
                {
                    pos = rest.find (w, pos);
                    const bool startOk = pos == 0 || ! std::isalnum (static_cast<unsigned char> (rest[pos - 1]));
                    const auto end = pos + w.size();
                    const bool endOk = end >= rest.size() || ! std::isalnum (static_cast<unsigned char> (rest[end]));
                    if (startOk && endOk)
                        break;
                }
                // "no techno", "without dubstep", "not trap", "except pop" -> exclusion.
                const auto before = rest.substr (pos >= 14 ? pos - 14 : 0, pos >= 14 ? 14 : pos);
                const bool negated = before.find ("no ") != std::string::npos || before.find ("without ") != std::string::npos
                                     || before.find ("not ") != std::string::npos || before.find ("except ") != std::string::npos
                                     || before.find ("avoid ") != std::string::npos;
                auto& list = negated ? r.excludedGenres : r.genres;
                if (std::find (list.begin(), list.end(), name) == list.end())
                    list.emplace_back (name);
                // Remove the phrase so "deep house" does not also add "house".
                rest.replace (pos, w.size(), std::string (w.size(), ' '));
            }
        }
    }

    //== Energy arc =============================================================
    if (has (t, "wind down") || has (t, "winding down") || has (t, "cool down") || has (t, "end of the night")
        || has (t, "closing"))
        r.arc = EnergyArc::windDown;
    else if (has (t, "peak time") || has (t, "peak-time") || has (t, "banging") || has (t, "high energy")
             || has (t, "party") || has (t, "hard"))
        r.arc = EnergyArc::peakTime;
    else if (has (t, "warm up") || has (t, "warm-up") || has (t, "warmup") || has (t, "opening"))
        r.arc = EnergyArc::warmUp;
    else if (has (t, "build") || has (t, "building") || has (t, "build up") || has (t, "ramp up") || has (t, "get busier"))
        r.arc = EnergyArc::buildUp;
    else if (has (t, "chill") || has (t, "relaxed") || has (t, "relaxing") || has (t, "background") || has (t, "dinner")
             || has (t, "study") || has (t, "focus") || has (t, "sunday"))
        r.arc = EnergyArc::chill;
    else if (has (t, "steady") || has (t, "consistent") || has (t, "keep it"))
        r.arc = EnergyArc::steady;
    else if (has (t, "journey") || has (t, "peak and") || has (t, "up and down"))
        r.arc = EnergyArc::journey;
    // Explicit progressions win over mood words: "start chill and build up", "increase the
    // energy gradually and finish with high-energy dance tracks".
    if (((has (t, "start") || has (t, "begin")) && (has (t, "build") || has (t, "build up") || has (t, "end high")))
        || has (t, "increase the energy") || has (t, "increase energy") || has (t, "energy gradually")
        || has (t, "gradually") || has (t, "finish with high") || has (t, "end with high") || has (t, "finish high"))
        r.arc = EnergyArc::buildUp;
    if (has (t, "end on a high") && r.arc == EnergyArc::journey)
        r.arc = EnergyArc::buildUp;

    //== Familiarity and favourites ===============================================
    if (has (t, "familiar") || has (t, "well known") || has (t, "well-known") || has (t, "crowd pleasers") || has (t, "hits")
        || has (t, "classics"))
        r.familiarFirst = true;
    if (has (t, "favourites") || has (t, "favorites") || has (t, "my favourite") || has (t, "my favorite") || has (t, "top rated"))
        r.preferFavourites = true;

    //== Vocals ================================================================
    if (has (t, "no vocals") || has (t, "instrumental") || has (t, "instrumentals") || has (t, "without vocals"))
        r.vocals = VocalPreference::none;
    else if (has (t, "fewer vocals") || has (t, "less vocals") || has (t, "not too many vocals") || has (t, "mostly instrumental"))
        r.vocals = VocalPreference::fewer;
    else if (has (t, "vocals") || has (t, "vocal") || has (t, "singalong") || has (t, "sing-along") || has (t, "sing along"))
        r.vocals = VocalPreference::more;

    //== Mood ==================================================================
    for (const char* mood : { "uplifting", "dark", "happy", "melancholic", "aggressive", "chill", "euphoric", "groovy" })
        if (has (t, mood))
            r.moods.emplace_back (mood == std::string ("euphoric") ? "uplifting" : mood);

    //== Mixing style ===========================================================
    if (has (t, "quick mixes") || has (t, "fast mixes") || has (t, "short mixes") || has (t, "quick cuts") || has (t, "cuts"))
        r.longBlends = false;
    if (has (t, "long blends") || has (t, "smooth") || has (t, "long mixes"))
        r.longBlends = true;
    if (has (t, "mid-song") || has (t, "mid song") || has (t, "midsong") || has (t, "short plays") || has (t, "fast paced")
        || has (t, "fast-paced") || has (t, "festival") || has (t, "mashup") || has (t, "play less of each")
        || has (t, "don't play full tracks") || has (t, "shorter tracks"))
        r.midSong = true;
    if (has (t, "ignore key") || has (t, "any key") || has (t, "don't care about key"))
        r.harmonicMixing = false;

    return r;
}

} // namespace aidj::brain
