#pragma once
// Update mechanism (spec Milestone 7). Deliberately simple and safe:
//   - off unless the build was given an update feed (CMake AIDJ_UPDATE_FEED_URL) or the user
//     sets one; the app never contacts anything on its own;
//   - the user presses "Check for updates"; the app downloads a small JSON manifest over HTTPS:
//       { "version": "1.1.0", "url": "https://.../AiDjWorkstation-1.1.0-setup.exe",
//         "sha256": "<hex>", "notes": "What changed" }
//   - if it is newer, the app shows the notes and opens the download page in the browser;
//     the user runs the signed installer. Nothing is downloaded or installed silently.

#include "aidj/core/Version.h"

#include <string>

namespace aidj::control
{

struct UpdateInfo
{
    core::Version version;
    std::string url, sha256, notes;
};

struct UpdateCheckResult
{
    enum class Kind { upToDate, updateAvailable, error };
    Kind kind = Kind::error;
    UpdateInfo info;
    std::string message;   // plain English for the user
};

/** Interprets a downloaded manifest against the running version. Rejects non-HTTPS download
    links and malformed versions. */
[[nodiscard]] UpdateCheckResult evaluateUpdateManifest (const std::string& json, const core::Version& current);

/** True if `url` is an https:// URL with a host (no credentials, no spaces). */
[[nodiscard]] bool isSafeHttpsUrl (const std::string& url);

} // namespace aidj::control
