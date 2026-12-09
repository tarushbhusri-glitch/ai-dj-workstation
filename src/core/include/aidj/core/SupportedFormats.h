#pragma once
// Audio file formats the application accepts for import, independent of the decoder backend.

#include <span>
#include <string>
#include <string_view>

namespace aidj::core
{

struct FormatInfo
{
    std::string_view extension;   // lower case, with leading dot
    std::string_view description;
    bool supportedInMilestone0;   // false = planned, decoder not yet wired up
};

/** All formats named in the product spec (Part 3.3), with current support status. */
[[nodiscard]] std::span<const FormatInfo> knownFormats() noexcept;

/** True if the extension (with or without leading dot, any case) is playable today. */
[[nodiscard]] bool isSupportedExtension (std::string_view extension) noexcept;

/** Lower-cases and adds a leading dot: "MP3" -> ".mp3". */
[[nodiscard]] std::string normaliseExtension (std::string_view extension);

} // namespace aidj::core
