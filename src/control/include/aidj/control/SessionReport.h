#pragma once
// Session history reports (spec 13): a played session as a readable track list with every
// transition, or as CSV, for the Session History page's export and for sharing a set.

#include "aidj/data/LibraryDatabase.h"

#include <string>

namespace aidj::control
{

/** Plain-text report: request, mode, times, numbered tracks, transitions with technique,
    score, status, the user's rating and the AI's explanation. */
[[nodiscard]] std::string sessionReport (data::LibraryDatabase& db, std::int64_t sessionId);

/** CSV, one row per track: position, start time, artist, title, chosen by, skipped, and the
    transition into it (technique, score, rating). */
[[nodiscard]] std::string sessionCsv (data::LibraryDatabase& db, std::int64_t sessionId);

/** First line of the request a session was started with ("" if none). */
[[nodiscard]] std::string sessionTitle (const data::SessionRecord& session);

} // namespace aidj::control
