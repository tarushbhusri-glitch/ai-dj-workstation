#pragma once
// Read-only audio metadata (tag) parsing: ID3v2.2/2.3/2.4, ID3v1, FLAC Vorbis comments and
// pictures, Ogg Vorbis/Opus comments, MP4/M4A iTunes atoms and RIFF/AIFF INFO + embedded ID3.
//
// Pure C++: no JUCE, no OS headers. Files are opened read-only and never modified (LIB rule:
// "original audio files must never be modified"). Every parser is defensive against
// truncated or malicious input: it bounds-checks every length and simply stops on bad data.

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

namespace aidj::core
{

struct TrackTags
{
    std::string title;
    std::string artist;
    std::string album;
    std::string albumArtist;
    std::string genre;
    std::string year;
    std::string comment;
    std::string key;        // as tagged (e.g. "8A", "Am", "A minor"); unverified
    double bpm = 0.0;       // as tagged; unverified
    int trackNumber = 0;

    std::vector<std::uint8_t> artwork;   // raw image bytes (JPEG/PNG)
    std::string artworkMime;

    std::string container;  // which parser produced the tags, e.g. "id3v2.4", "flac", "mp4"

    [[nodiscard]] bool empty() const noexcept
    {
        return title.empty() && artist.empty() && album.empty() && genre.empty() && artwork.empty();
    }
};

/** Reads tags from a file. Never throws; returns empty tags if nothing usable is found. */
[[nodiscard]] TrackTags readTags (const std::filesystem::path& file) noexcept;

/** Title/artist guess from a file name like "Artist - Title (Remix).mp3". */
void fillFromFileName (TrackTags& tags, const std::string& fileStem);

// Buffer parsers (exposed for unit tests). Each returns true if it recognised the data.
bool parseId3v2 (std::span<const std::uint8_t> data, TrackTags& out);
bool parseId3v1 (std::span<const std::uint8_t> last128Bytes, TrackTags& out);
bool parseVorbisComment (std::span<const std::uint8_t> data, TrackTags& out);   // without framing byte
bool parseFlac (std::span<const std::uint8_t> data, TrackTags& out);            // whole file or its head
bool parseOgg (std::span<const std::uint8_t> data, TrackTags& out);             // head of an Ogg file
bool parseMp4 (std::span<const std::uint8_t> data, TrackTags& out);             // whole file or its head
bool parseRiff (std::span<const std::uint8_t> data, TrackTags& out);            // WAV
bool parseAiff (std::span<const std::uint8_t> data, TrackTags& out);

/** Converts ISO-8859-1 bytes to UTF-8. */
[[nodiscard]] std::string latin1ToUtf8 (std::span<const std::uint8_t> bytes);
/** Converts UTF-16 (with optional BOM; `bigEndian` used when there is none) to UTF-8. */
[[nodiscard]] std::string utf16ToUtf8 (std::span<const std::uint8_t> bytes, bool bigEndian);

/** Maps an ID3v1 genre number (0..191) to its name, e.g. 17 -> "Rock". */
[[nodiscard]] std::string id3GenreName (int index);

} // namespace aidj::core
