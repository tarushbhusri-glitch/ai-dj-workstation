#include "aidj/core/FileFingerprint.h"

#include <cstdio>
#include <fstream>
#include <vector>

namespace aidj::core
{

std::uint64_t fnv1a64 (std::span<const std::uint8_t> data, std::uint64_t seed) noexcept
{
    auto h = seed;
    for (const auto b : data)
    {
        h ^= b;
        h *= 0x100000001b3ull;
    }
    return h;
}

std::string contentFingerprint (const std::filesystem::path& file) noexcept
{
    try
    {
        std::ifstream in (file, std::ios::binary);
        if (! in)
            return {};
        in.seekg (0, std::ios::end);
        const auto size = static_cast<std::uint64_t> (in.tellg());
        constexpr std::uint64_t chunk = 256 * 1024;

        std::uint8_t sizeBytes[8];
        for (int i = 0; i < 8; ++i)
            sizeBytes[i] = static_cast<std::uint8_t> (size >> (8 * i));
        auto h = fnv1a64 (sizeBytes);

        std::vector<std::uint8_t> buf (static_cast<std::size_t> (std::min (size, chunk)));
        in.seekg (0);
        in.read (reinterpret_cast<char*> (buf.data()), static_cast<std::streamsize> (buf.size()));
        h = fnv1a64 (buf, h);

        if (size > chunk)
        {
            const auto tailStart = size > 2 * chunk ? size - chunk : chunk;
            buf.resize (static_cast<std::size_t> (size - tailStart));
            in.seekg (static_cast<std::streamoff> (tailStart));
            in.read (reinterpret_cast<char*> (buf.data()), static_cast<std::streamsize> (buf.size()));
            h = fnv1a64 (buf, h);
        }
        if (! in && ! in.eof())
            return {};

        char hex[17];
        std::snprintf (hex, sizeof (hex), "%016llx", static_cast<unsigned long long> (h));
        return hex;
    }
    catch (...)
    {
        return {};
    }
}

} // namespace aidj::core
