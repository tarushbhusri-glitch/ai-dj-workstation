#include "aidj/core/SupportedFormats.h"

#include <array>
#include <cctype>

namespace aidj::core
{

namespace
{
constexpr std::array<FormatInfo, 9> formats { {
    { ".wav",  "WAV (PCM)",            true  },
    { ".aif",  "AIFF",                 true  },
    { ".aiff", "AIFF",                 true  },
    { ".flac", "FLAC",                 true  },
    { ".ogg",  "Ogg Vorbis",           true  },
    { ".mp3",  "MP3",                  true  },
    { ".opus", "Opus",                 true  },
    { ".m4a",  "AAC / M4A",            false },  // needs a Media Foundation adapter (Milestone 1)
    { ".aac",  "AAC (ADTS)",           false },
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

bool isSupportedExtension (std::string_view extension) noexcept
{
    try
    {
        const auto normalised = normaliseExtension (extension);
        for (const auto& f : formats)
            if (f.extension == normalised)
                return f.supportedInMilestone0;
    }
    catch (...)
    {
    }
    return false;
}

} // namespace aidj::core
