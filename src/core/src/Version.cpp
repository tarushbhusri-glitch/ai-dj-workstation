#include "aidj/core/Version.h"

#include <cctype>

namespace aidj::core
{

std::optional<Version> Version::parse (const std::string& text)
{
    std::size_t i = 0;
    while (i < text.size() && std::isspace (static_cast<unsigned char> (text[i])))
        ++i;
    if (i < text.size() && (text[i] == 'v' || text[i] == 'V'))
        ++i;
    Version v;
    int n = 0;
    for (; n < 3; ++n)
    {
        if (i >= text.size() || ! std::isdigit (static_cast<unsigned char> (text[i])))
            break;
        long value = 0;
        while (i < text.size() && std::isdigit (static_cast<unsigned char> (text[i])))
        {
            value = value * 10 + (text[i++] - '0');
            if (value > 1000000)
                return std::nullopt;
        }
        v.parts[static_cast<std::size_t> (n)] = static_cast<int> (value);
        if (i < text.size() && text[i] == '.' && n < 2)
            ++i;
        else
        {
            ++n;
            break;
        }
    }
    if (n < 2)
        return std::nullopt;
    if (i < text.size() && text[i] == '-')
    {
        ++i;
        while (i < text.size() && (std::isalnum (static_cast<unsigned char> (text[i])) || text[i] == '.'))
            v.preRelease += text[i++];
        if (v.preRelease.empty())
            return std::nullopt;
    }
    while (i < text.size() && std::isspace (static_cast<unsigned char> (text[i])))
        ++i;
    if (i != text.size())
        return std::nullopt;
    return v;
}

std::string Version::toString() const
{
    auto s = std::to_string (parts[0]) + "." + std::to_string (parts[1]) + "." + std::to_string (parts[2]);
    return preRelease.empty() ? s : s + "-" + preRelease;
}

int Version::compare (const Version& o) const noexcept
{
    for (std::size_t i = 0; i < 3; ++i)
        if (parts[i] != o.parts[i])
            return parts[i] < o.parts[i] ? -1 : 1;
    if (preRelease == o.preRelease)
        return 0;
    if (preRelease.empty())
        return 1;
    if (o.preRelease.empty())
        return -1;
    return preRelease < o.preRelease ? -1 : 1;
}

} // namespace aidj::core
