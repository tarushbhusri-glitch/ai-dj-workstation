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
    bool builtInDecoder;          // true = decoded by bundled code on every platform
    bool platformDecoder;         // true = needs an OS decoder (Media Foundation on Windows)
};

/** All formats named in the product spec (Part 3.3), with current support status. */
[[nodiscard]] std::span<const FormatInfo> knownFormats() noexcept;

/** True if the extension (with or without leading dot, any case) is in the spec's format list.
    Whether a platform decoder is actually present is decided by the audio layer. */
[[nodiscard]] bool isKnownExtension (std::string_view extension) noexcept;

/** True if the extension is decoded by bundled code on every platform (no OS decoder needed). */
[[nodiscard]] bool isSupportedExtension (std::string_view extension) noexcept;

/** Lower-cases and adds a leading dot: "MP3" -> ".mp3". */
[[nodiscard]] std::string normaliseExtension (std::string_view extension);

} // namespace aidj::core
