#include "aidj/core/SupportedFormats.h"

#include <array>
#include <cctype>

namespace aidj::core
{

namespace
{
constexpr std::array<FormatInfo, 9> formats { {
    { ".wav",  "WAV (PCM)",            true,  false },
    { ".aif",  "AIFF",                 true,  false },
    { ".aiff", "AIFF",                 true,  false },
    { ".flac", "FLAC",                 true,  false },
    { ".ogg",  "Ogg Vorbis",           true,  false },
    { ".mp3",  "MP3",                  true,  false },
    { ".opus", "Opus",                 true,  false },
    { ".m4a",  "AAC / M4A",            false, true },   // Windows Media Foundation adapter
    { ".aac",  "AAC (ADTS)",           false, true },
} };
} // namespace

std::span<const FormatInfo> knownFormats() noexcept { return formats; }

std::string normaliseExtension (std::string_view extension)
{
    std::string result;
    result.reserve (extension.size() + 1);

    if (extension.empty() || extension.front() != '.')
        result.push_back ('.');

    for (const char c : extension)
        result.push_back (static_cast<char> (std::tolower (static_cast<unsigned char> (c))));

    return result;
}

bool isKnownExtension (std::string_view extension) noexcept
{
    try
    {
        const auto normalised = normaliseExtension (extension);
        for (const auto& f : formats)
            if (f.extension == normalised)
                return true;
    }
    catch (...)
    {
    }
    return false;
}

bool isSupportedExtension (std::string_view extension) noexcept
{
    try
    {
        const auto normalised = normaliseExtension (extension);
        for (const auto& f : formats)
            if (f.extension == normalised)
                return f.builtInDecoder;
    }
    catch (...)
    {
    }
    return false;
}

} // namespace aidj::core
