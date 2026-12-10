#pragma once
// Semantic version parsing and comparison (update checks, database / mapping formats).

#include <array>
#include <optional>
#include <string>

namespace aidj::core
{

struct Version
{
    std::array<int, 3> parts { 0, 0, 0 };
    std::string preRelease;   // "rc.1" in "1.2.0-rc.1"; a pre-release sorts before the release

    /** Parses "1.2", "v1.2.3", "1.2.3-beta.2". Returns nothing for anything else. */
    [[nodiscard]] static std::optional<Version> parse (const std::string& text);
    [[nodiscard]] std::string toString() const;
    [[nodiscard]] int compare (const Version& other) const noexcept;   // -1, 0, 1
    [[nodiscard]] bool operator< (const Version& o) const noexcept { return compare (o) < 0; }
    [[nodiscard]] bool operator== (const Version& o) const noexcept { return compare (o) == 0; }
};

} // namespace aidj::core
