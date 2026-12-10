#include "aidj/control/SessionReport.h"

#include <iomanip>
#include <sstream>

namespace aidj::control
{

namespace
{
std::string csvField (std::string s)
{
    // Spreadsheet formula injection: a cell starting with = + - @ (or a tab / CR) would be run as
    // a formula when the CSV is opened in Excel. Prefix it with an apostrophe (OWASP advice).
    if (! s.empty() && std::string ("=+-@\t\r").find (s.front()) != std::string::npos)
        s.insert (s.begin(), '\'');
    if (s.find_first_of (",\"\n\r") == std::string::npos)
        return s;
    std::string out = "\"";
    for (const char c : s)
        out += c == '"' ? std::string ("\"\"") : std::string (1, c);
    return out + "\"";
}

const data::TransitionRecord* into (const std::vector<data::TransitionRecord>& ts, std::int64_t trackId)
{
    const data::TransitionRecord* best = nullptr;
    for (const auto& t : ts)
        if (t.incomingTrackId == trackId && (t.status == "done" || best == nullptr))
            best = &t;
    return best;
}

std::string timeOfDay (const std::string& iso)
{
    // "2026-12-10T21:04:05Z" -> "21:04"
    const auto t = iso.find ('T');
    return t != std::string::npos && iso.size() >= t + 6 ? iso.substr (t + 1, 5) : iso;
}
} // namespace

std::string sessionTitle (const data::SessionRecord& s)
{
    const auto nl = s.config.find ('\n');
    auto first = s.config.substr (0, nl);
    if (first.empty() && nl != std::string::npos)
        first = s.config.substr (nl + 1);
    return first;
}

std::string sessionReport (data::LibraryDatabase& db, std::int64_t sessionId)
{
    std::ostringstream out;
    const auto sessions = db.sessions (100000);
    const data::SessionRecord* session = nullptr;
    for (const auto& s : sessions)
        if (s.id == sessionId)
            session = &s;
    if (session == nullptr)
        return "Session not found\n";
    out << "AI DJ Workstation session " << session->id << "\n";
    out << "Mode: " << session->mode << "\n";
    if (! session->config.empty())
    {
        const auto nl = session->config.find ('\n');
        out << "Request: " << session->config.substr (0, nl) << "\n";
        if (nl != std::string::npos)
            out << "Understood: " << session->config.substr (nl + 1) << "\n";
    }
    out << "Started: " << session->startedAt << (session->endedAt.empty() ? "" : "  Ended: " + session->endedAt) << "\n";
    out << "Your overrides: " << session->userOverrides << "\n\n";

    const auto tracks = db.sessionTracks (sessionId);
    const auto transitions = db.transitions (sessionId);
    int done = 0, liked = 0, disliked = 0;
    for (const auto& t : transitions)
    {
        done += t.status == "done" ? 1 : 0;
        liked += t.rating && *t.rating > 0 ? 1 : 0;
        disliked += t.rating && *t.rating < 0 ? 1 : 0;
    }
    out << "Tracks (" << tracks.size() << ")\n";
    for (const auto& t : tracks)
    {
        out << std::setw (3) << t.position << ". " << timeOfDay (t.startedAt) << "  "
            << (t.artist.empty() ? t.title : t.artist + " - " + t.title) << (t.chosenBy == "user" ? "  [your choice]" : "")
            << (t.skipped ? "  [skipped]" : "") << "\n";
        if (const auto* tr = into (transitions, t.trackId))
        {
            out << "       mixed in with: " << tr->technique;
            if (tr->score > 0.0)
                out << ", score " << static_cast<int> (tr->score + 0.5);
            if (tr->status != "done")
                out << " (" << tr->status << ")";
            if (tr->rating)
                out << (*tr->rating > 0 ? ", you rated it good" : ", you rated it bad");
            out << "\n";
            if (! tr->explanation.empty())
                out << "       why: " << tr->explanation << "\n";
        }
    }
    out << "\nTransitions: " << done << " done";
    if (liked + disliked > 0)
        out << ", rated " << liked << " good / " << disliked << " bad";
    out << "\n";
    return out.str();
}

std::string sessionCsv (data::LibraryDatabase& db, std::int64_t sessionId)
{
    std::ostringstream out;
    out << "position,started,artist,title,chosen_by,skipped,transition,score,rating\n";
    const auto transitions = db.transitions (sessionId);
    for (const auto& t : db.sessionTracks (sessionId))
    {
        const auto* tr = into (transitions, t.trackId);
        out << t.position << "," << csvField (t.startedAt) << "," << csvField (t.artist) << "," << csvField (t.title) << ","
            << t.chosenBy << "," << (t.skipped ? "yes" : "no") << "," << csvField (tr ? tr->technique : std::string {}) << ","
            << (tr ? std::to_string (static_cast<int> (tr->score + 0.5)) : std::string {}) << ","
            << (tr && tr->rating ? std::to_string (*tr->rating) : std::string {}) << "\n";
    }
    return out.str();
}

} // namespace aidj::control
