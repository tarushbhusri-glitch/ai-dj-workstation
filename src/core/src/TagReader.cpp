#include "aidj/core/TagReader.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <fstream>
#include <string_view>

namespace aidj::core
{

namespace
{
using Bytes = std::span<const std::uint8_t>;

constexpr std::size_t kMaxHeadBytes = 16u * 1024u * 1024u;   // tags (incl. artwork) are read from the first 16 MB
constexpr std::size_t kMaxArtworkBytes = 8u * 1024u * 1024u;

std::uint32_t be32 (Bytes d, std::size_t at) noexcept
{
    return (std::uint32_t (d[at]) << 24) | (std::uint32_t (d[at + 1]) << 16) | (std::uint32_t (d[at + 2]) << 8)
         | std::uint32_t (d[at + 3]);
}
std::uint32_t be24 (Bytes d, std::size_t at) noexcept
{
    return (std::uint32_t (d[at]) << 16) | (std::uint32_t (d[at + 1]) << 8) | std::uint32_t (d[at + 2]);
}
std::uint32_t le32 (Bytes d, std::size_t at) noexcept
{
    return std::uint32_t (d[at]) | (std::uint32_t (d[at + 1]) << 8) | (std::uint32_t (d[at + 2]) << 16)
         | (std::uint32_t (d[at + 3]) << 24);
}
std::uint64_t be64 (Bytes d, std::size_t at) noexcept
{
    return (std::uint64_t (be32 (d, at)) << 32) | be32 (d, at + 4);
}
std::uint32_t syncsafe (Bytes d, std::size_t at) noexcept
{
    return ((d[at] & 0x7fu) << 21) | ((d[at + 1] & 0x7fu) << 14) | ((d[at + 2] & 0x7fu) << 7) | (d[at + 3] & 0x7fu);
}

bool startsWith (Bytes d, std::size_t at, std::string_view magic) noexcept
{
    if (at + magic.size() > d.size())
        return false;
    return std::memcmp (d.data() + at, magic.data(), magic.size()) == 0;
}

void appendUtf8 (std::string& s, std::uint32_t cp)
{
    if (cp < 0x80)
        s.push_back (static_cast<char> (cp));
    else if (cp < 0x800)
    {
        s.push_back (static_cast<char> (0xc0 | (cp >> 6)));
        s.push_back (static_cast<char> (0x80 | (cp & 0x3f)));
    }
    else if (cp < 0x10000)
    {
        s.push_back (static_cast<char> (0xe0 | (cp >> 12)));
        s.push_back (static_cast<char> (0x80 | ((cp >> 6) & 0x3f)));
        s.push_back (static_cast<char> (0x80 | (cp & 0x3f)));
    }
    else
    {
        s.push_back (static_cast<char> (0xf0 | (cp >> 18)));
        s.push_back (static_cast<char> (0x80 | ((cp >> 12) & 0x3f)));
        s.push_back (static_cast<char> (0x80 | ((cp >> 6) & 0x3f)));
        s.push_back (static_cast<char> (0x80 | (cp & 0x3f)));
    }
}

std::string trim (std::string s)
{
    while (! s.empty() && (static_cast<unsigned char> (s.back()) <= 0x20 || s.back() == '\0'))
        s.pop_back();
    std::size_t i = 0;
    while (i < s.size() && static_cast<unsigned char> (s[i]) <= 0x20)
        ++i;
    return s.substr (i);
}

std::string lower (std::string s)
{
    for (auto& c : s)
        c = static_cast<char> (std::tolower (static_cast<unsigned char> (c)));
    return s;
}

/** Validates UTF-8; falls back to Latin-1 interpretation if invalid. */
std::string utf8OrLatin1 (Bytes b)
{
    std::size_t i = 0;
    bool valid = true;
    while (i < b.size())
    {
        const auto c = b[i];
        int extra = c < 0x80 ? 0 : (c >> 5) == 0x6 ? 1 : (c >> 4) == 0xe ? 2 : (c >> 3) == 0x1e ? 3 : -1;
        if (extra < 0 || i + static_cast<std::size_t> (extra) >= b.size() + (extra == 0 ? 1u : 0u))
        {
            valid = false;
            break;
        }
        for (int k = 1; k <= extra; ++k)
            if ((b[i + static_cast<std::size_t> (k)] & 0xc0) != 0x80)
                valid = false;
        if (! valid)
            break;
        i += static_cast<std::size_t> (extra) + 1;
    }
    if (valid)
        return std::string (reinterpret_cast<const char*> (b.data()), b.size());
    return latin1ToUtf8 (b);
}

void setIfEmpty (std::string& field, const std::string& value)
{
    if (field.empty())
        field = trim (value);
}

double parseBpm (const std::string& s)
{
    try
    {
        const auto v = std::stod (s);
        return (v > 20.0 && v < 400.0) ? v : 0.0;
    }
    catch (...)
    {
        return 0.0;
    }
}

int parseTrackNumber (const std::string& s)
{
    try
    {
        return std::max (0, std::stoi (s));
    }
    catch (...)
    {
        return 0;
    }
}

void setArtwork (TrackTags& out, Bytes image, std::string mime)
{
    if (! out.artwork.empty() || image.empty() || image.size() > kMaxArtworkBytes)
        return;
    out.artwork.assign (image.begin(), image.end());
    if (mime.empty() || mime == "image/jpg")
        mime = (image.size() > 3 && image[0] == 0x89 && image[1] == 'P') ? "image/png" : "image/jpeg";
    out.artworkMime = mime;
}

/** "(17)Rock" / "17" / "Rock" -> "Rock" */
std::string normaliseId3Genre (std::string g)
{
    g = trim (g);
    if (g.size() > 2 && g.front() == '(')
    {
        const auto close = g.find (')');
        if (close != std::string::npos)
        {
            const auto rest = trim (g.substr (close + 1));
            if (! rest.empty())
                return rest;
            g = g.substr (1, close - 1);
        }
    }
    if (! g.empty() && std::all_of (g.begin(), g.end(), [] (char c) { return std::isdigit (static_cast<unsigned char> (c)); }))
        return id3GenreName (parseTrackNumber (g));
    return g;
}

void applyField (TrackTags& out, std::string_view key, const std::string& value)
{
    if (value.empty())
        return;
    if (key == "title")
        setIfEmpty (out.title, value);
    else if (key == "artist")
        setIfEmpty (out.artist, value);
    else if (key == "album")
        setIfEmpty (out.album, value);
    else if (key == "albumartist")
        setIfEmpty (out.albumArtist, value);
    else if (key == "genre")
        setIfEmpty (out.genre, value);
    else if (key == "year")
        setIfEmpty (out.year, value);
    else if (key == "comment")
        setIfEmpty (out.comment, value);
    else if (key == "key")
        setIfEmpty (out.key, value);
    else if (key == "bpm")
    {
        if (out.bpm <= 0.0)
            out.bpm = parseBpm (value);
    }
    else if (key == "track")
    {
        if (out.trackNumber == 0)
            out.trackNumber = parseTrackNumber (value);
    }
}

//==============================================================================
// ID3v2
std::string decodeId3Text (Bytes b, std::uint8_t encoding)
{
    switch (encoding)
    {
        case 0: return latin1ToUtf8 (b);
        case 1: return utf16ToUtf8 (b, false);
        case 2: return utf16ToUtf8 (b, true);
        case 3: return utf8OrLatin1 (b);
        default: return {};
    }
}

/** Length of a terminated string in the given encoding, including the terminator. */
std::size_t terminatedLength (Bytes b, std::uint8_t encoding)
{
    const bool wide = encoding == 1 || encoding == 2;
    if (wide)
    {
        for (std::size_t i = 0; i + 1 < b.size(); i += 2)
            if (b[i] == 0 && b[i + 1] == 0)
                return i + 2;
        return b.size();
    }
    for (std::size_t i = 0; i < b.size(); ++i)
        if (b[i] == 0)
            return i + 1;
    return b.size();
}

std::vector<std::uint8_t> removeUnsync (Bytes b)
{
    std::vector<std::uint8_t> out;
    out.reserve (b.size());
    for (std::size_t i = 0; i < b.size(); ++i)
    {
        out.push_back (b[i]);
        if (b[i] == 0xff && i + 1 < b.size() && b[i + 1] == 0x00)
            ++i;
    }
    return out;
}

void handleId3Frame (std::string_view id, Bytes body, TrackTags& out, bool v22)
{
    if (body.empty())
        return;

    auto textFrame = [&] (std::string_view key)
    {
        auto text = decodeId3Text (body.subspan (1), body[0]);
        // v2.4 allows multiple NUL-separated values: keep the first.
        if (const auto nul = text.find ('\0'); nul != std::string::npos)
            text.resize (nul);
        if (key == "genre")
            text = normaliseId3Genre (text);
        applyField (out, key, text);
    };

    if (id == "TIT2" || id == "TT2") textFrame ("title");
    else if (id == "TPE1" || id == "TP1") textFrame ("artist");
    else if (id == "TALB" || id == "TAL") textFrame ("album");
    else if (id == "TPE2" || id == "TP2") textFrame ("albumartist");
    else if (id == "TCON" || id == "TCO") textFrame ("genre");
    else if (id == "TBPM" || id == "TBP") textFrame ("bpm");
    else if (id == "TKEY" || id == "TKE") textFrame ("key");
    else if (id == "TRCK" || id == "TRK") textFrame ("track");
    else if (id == "TDRC" || id == "TYER" || id == "TYE") textFrame ("year");
    else if (id == "COMM" || id == "COM")
    {
        // encoding(1) language(3) description(term) text
        if (body.size() < 5)
            return;
        const auto enc = body[0];
        auto rest = body.subspan (4);
        const auto descLen = terminatedLength (rest, enc);
        if (descLen <= rest.size())
            applyField (out, "comment", decodeId3Text (rest.subspan (descLen), enc));
    }
    else if (id == "APIC" || id == "PIC")
    {
        const auto enc = body[0];
        std::size_t pos = 1;
        std::string mime;
        if (v22)
        {
            if (body.size() < 5)
                return;
            const std::string fmt (reinterpret_cast<const char*> (body.data() + 1), 3);
            mime = lower (fmt) == "png" ? "image/png" : "image/jpeg";
            pos = 4;
        }
        else
        {
            const auto mimeLen = terminatedLength (body.subspan (1), 0);
            mime = lower (trim (latin1ToUtf8 (body.subspan (1, mimeLen))));
            pos = 1 + mimeLen;
        }
        if (pos + 1 > body.size())
            return;
        const auto pictureType = body[pos];
        ++pos;
        const auto descLen = terminatedLength (body.subspan (pos), enc);
        pos += descLen;
        if (pos >= body.size())
            return;
        // Prefer the front cover (type 3); otherwise take the first picture.
        if (pictureType == 3)
            out.artwork.clear();
        setArtwork (out, body.subspan (pos), mime);
    }
}

//==============================================================================
// MP4
struct Mp4Walker
{
    TrackTags& out;
    int depth = 0;

    void walk (Bytes d)
    {
        if (++depth > 12)
            return;
        std::size_t pos = 0;
        while (pos + 8 <= d.size())
        {
            std::uint64_t size = be32 (d, pos);
            std::size_t header = 8;
            if (size == 1)
            {
                if (pos + 16 > d.size())
                    break;
                size = be64 (d, pos + 8);
                header = 16;
            }
            else if (size == 0)
                size = d.size() - pos;
            if (size < header || pos + size > d.size())
                break;

            const std::string type (reinterpret_cast<const char*> (d.data() + pos + 4), 4);
            const auto body = d.subspan (pos + header, static_cast<std::size_t> (size) - header);

            if (type == "moov" || type == "udta" || type == "ilst" || type == "trak" || type == "mdia")
                walk (body);
            else if (type == "meta")
            {
                // "meta" is a full box (4 bytes version/flags) in ISO files; QuickTime omits them.
                if (body.size() >= 12 && startsWith (body, 8, "hdlr"))
                    walk (body);
                else if (body.size() > 4)
                    walk (body.subspan (4));
            }
            else
                handleItem (type, body);

            pos += static_cast<std::size_t> (size);
        }
        --depth;
    }

    void handleItem (const std::string& type, Bytes body)
    {
        // An ilst item contains a "data" box: size(4) 'data' type(4) locale(4) payload
        std::size_t pos = 0;
        while (pos + 16 <= body.size())
        {
            const auto size = be32 (body, pos);
            if (size < 16 || pos + size > body.size())
                return;
            if (startsWith (body, pos + 4, "data"))
            {
                const auto dataType = be32 (body, pos + 8) & 0x00ffffffu;
                const auto payload = body.subspan (pos + 16, size - 16);
                apply (type, dataType, payload);
                return;
            }
            pos += size;
        }
    }

    void apply (const std::string& type, std::uint32_t dataType, Bytes p)
    {
        const auto text = [&] { return utf8OrLatin1 (p); };
        const std::string_view t (type);
        if (t == "\xa9nam") applyField (out, "title", text());
        else if (t == "\xa9" "ART") applyField (out, "artist", text());
        else if (t == "aART") applyField (out, "albumartist", text());
        else if (t == "\xa9" "alb") applyField (out, "album", text());
        else if (t == "\xa9gen") applyField (out, "genre", text());
        else if (t == "\xa9" "day") applyField (out, "year", text());
        else if (t == "\xa9" "cmt") applyField (out, "comment", text());
        else if (t == "gnre" && p.size() >= 2)
            applyField (out, "genre", id3GenreName ((p[0] << 8 | p[1]) - 1));
        else if (t == "tmpo" && p.size() >= 2 && out.bpm <= 0.0)
            out.bpm = parseBpm (std::to_string (p[0] << 8 | p[1]));
        else if (t == "trkn" && p.size() >= 4 && out.trackNumber == 0)
            out.trackNumber = p[2] << 8 | p[3];
        else if (t == "covr")
            setArtwork (out, p, dataType == 14 ? "image/png" : "image/jpeg");
        else if (t == "----")
        {
            // freeform; ignored
        }
    }
};

std::vector<std::uint8_t> readRange (std::ifstream& in, std::uint64_t offset, std::size_t length)
{
    std::vector<std::uint8_t> buf (length);
    in.clear();
    in.seekg (static_cast<std::streamoff> (offset));
    in.read (reinterpret_cast<char*> (buf.data()), static_cast<std::streamsize> (length));
    buf.resize (static_cast<std::size_t> (std::max<std::streamsize> (0, in.gcount())));
    return buf;
}

} // namespace

//==============================================================================
std::string latin1ToUtf8 (std::span<const std::uint8_t> bytes)
{
    std::string s;
    s.reserve (bytes.size());
    for (const auto b : bytes)
    {
        if (b == 0)
            break;
        appendUtf8 (s, b);
    }
    return s;
}

std::string utf16ToUtf8 (std::span<const std::uint8_t> bytes, bool bigEndian)
{
    std::size_t i = 0;
    if (bytes.size() >= 2)
    {
        if (bytes[0] == 0xff && bytes[1] == 0xfe) { bigEndian = false; i = 2; }
        else if (bytes[0] == 0xfe && bytes[1] == 0xff) { bigEndian = true; i = 2; }
    }
    std::string s;
    while (i + 1 < bytes.size())
    {
        std::uint32_t u = bigEndian ? (std::uint32_t (bytes[i]) << 8 | bytes[i + 1])
                                    : (std::uint32_t (bytes[i + 1]) << 8 | bytes[i]);
        i += 2;
        if (u == 0)
            break;
        if (u >= 0xd800 && u < 0xdc00 && i + 1 < bytes.size())
        {
            const std::uint32_t lo = bigEndian ? (std::uint32_t (bytes[i]) << 8 | bytes[i + 1])
                                               : (std::uint32_t (bytes[i + 1]) << 8 | bytes[i]);
            if (lo >= 0xdc00 && lo < 0xe000)
            {
                u = 0x10000 + ((u - 0xd800) << 10) + (lo - 0xdc00);
                i += 2;
            }
        }
        appendUtf8 (s, u);
    }
    return s;
}

std::string id3GenreName (int index)
{
    static constexpr std::array<const char*, 192> names { {
        "Blues", "Classic Rock", "Country", "Dance", "Disco", "Funk", "Grunge", "Hip-Hop", "Jazz", "Metal",
        "New Age", "Oldies", "Other", "Pop", "R&B", "Rap", "Reggae", "Rock", "Techno", "Industrial",
        "Alternative", "Ska", "Death Metal", "Pranks", "Soundtrack", "Euro-Techno", "Ambient", "Trip-Hop", "Vocal",
        "Jazz+Funk", "Fusion", "Trance", "Classical", "Instrumental", "Acid", "House", "Game", "Sound Clip",
        "Gospel", "Noise", "Alternative Rock", "Bass", "Soul", "Punk", "Space", "Meditative", "Instrumental Pop",
        "Instrumental Rock", "Ethnic", "Gothic", "Darkwave", "Techno-Industrial", "Electronic", "Pop-Folk",
        "Eurodance", "Dream", "Southern Rock", "Comedy", "Cult", "Gangsta", "Top 40", "Christian Rap", "Pop/Funk",
        "Jungle", "Native American", "Cabaret", "New Wave", "Psychedelic", "Rave", "Showtunes", "Trailer", "Lo-Fi",
        "Tribal", "Acid Punk", "Acid Jazz", "Polka", "Retro", "Musical", "Rock & Roll", "Hard Rock", "Folk",
        "Folk-Rock", "National Folk", "Swing", "Fast Fusion", "Bebop", "Latin", "Revival", "Celtic", "Bluegrass",
        "Avantgarde", "Gothic Rock", "Progressive Rock", "Psychedelic Rock", "Symphonic Rock", "Slow Rock",
        "Big Band", "Chorus", "Easy Listening", "Acoustic", "Humour", "Speech", "Chanson", "Opera", "Chamber Music",
        "Sonata", "Symphony", "Booty Bass", "Primus", "Porn Groove", "Satire", "Slow Jam", "Club", "Tango", "Samba",
        "Folklore", "Ballad", "Power Ballad", "Rhythmic Soul", "Freestyle", "Duet", "Punk Rock", "Drum Solo",
        "A Cappella", "Euro-House", "Dance Hall", "Goa", "Drum & Bass", "Club-House", "Hardcore Techno", "Terror",
        "Indie", "BritPop", "Negerpunk", "Polsk Punk", "Beat", "Christian Gangsta Rap", "Heavy Metal", "Black Metal",
        "Crossover", "Contemporary Christian", "Christian Rock", "Merengue", "Salsa", "Thrash Metal", "Anime",
        "Jpop", "Synthpop", "Abstract", "Art Rock", "Baroque", "Bhangra", "Big Beat", "Breakbeat", "Chillout",
        "Downtempo", "Dub", "EBM", "Eclectic", "Electro", "Electroclash", "Emo", "Experimental", "Garage", "Global",
        "IDM", "Illbient", "Industro-Goth", "Jam Band", "Krautrock", "Leftfield", "Lounge", "Math Rock",
        "New Romantic", "Nu-Breakz", "Post-Punk", "Post-Rock", "Psytrance", "Shoegaze", "Space Rock", "Trop Rock",
        "World Music", "Neoclassical", "Audiobook", "Audio Theatre", "Neue Deutsche Welle", "Podcast", "Indie Rock",
        "G-Funk", "Dubstep", "Garage Rock", "Psybient" } };
    if (index < 0 || index >= static_cast<int> (names.size()))
        return {};
    return names[static_cast<std::size_t> (index)];
}

bool parseId3v2 (std::span<const std::uint8_t> d, TrackTags& out)
{
    if (d.size() < 10 || ! startsWith (d, 0, "ID3"))
        return false;
    const auto major = d[3];
    const auto flags = d[5];
    if (major < 2 || major > 4)
        return false;
    const auto tagSize = std::min<std::size_t> (syncsafe (d, 6), d.size() - 10);

    std::vector<std::uint8_t> unsynced;
    Bytes tag = d.subspan (10, tagSize);
    if ((flags & 0x80) && major < 4)
    {
        unsynced = removeUnsync (tag);
        tag = unsynced;
    }

    std::size_t pos = 0;
    if ((flags & 0x40) && major >= 3 && tag.size() >= 4)   // extended header
    {
        const auto ext = major == 4 ? syncsafe (tag, 0) : be32 (tag, 0) + 4;
        pos = std::min<std::size_t> (ext, tag.size());
    }

    const bool v22 = major == 2;
    const std::size_t headerSize = v22 ? 6 : 10;
    while (pos + headerSize <= tag.size())
    {
        if (tag[pos] == 0)
            break;   // padding
        const std::string id (reinterpret_cast<const char*> (tag.data() + pos), v22 ? 3 : 4);
        std::size_t frameSize = 0;
        std::uint16_t frameFlags = 0;
        if (v22)
            frameSize = be24 (tag, pos + 3);
        else
        {
            frameSize = major == 4 ? syncsafe (tag, pos + 4) : be32 (tag, pos + 4);
            frameFlags = static_cast<std::uint16_t> (tag[pos + 8] << 8 | tag[pos + 9]);
        }
        pos += headerSize;
        if (frameSize == 0 || pos + frameSize > tag.size())
            break;

        Bytes body = tag.subspan (pos, frameSize);
        std::vector<std::uint8_t> frameData;
        if (major == 4)
        {
            const bool compressed = frameFlags & 0x0008;
            const bool encrypted = frameFlags & 0x0004;
            const bool frameUnsync = frameFlags & 0x0002;
            const bool dataLength = frameFlags & 0x0001;
            if (compressed || encrypted)
            {
                pos += frameSize;
                continue;
            }
            if (dataLength && body.size() >= 4)
                body = body.subspan (4);
            if (frameUnsync)
            {
                frameData = removeUnsync (body);
                body = frameData;
            }
        }
        else if (major == 3 && (frameFlags & 0x00c0))   // compressed / encrypted
        {
            pos += frameSize;
            continue;
        }

        handleId3Frame (id, body, out, v22);
        pos += frameSize;
    }

    if (out.container.empty())
        out.container = "id3v2." + std::to_string (major);
    return true;
}

bool parseId3v1 (std::span<const std::uint8_t> d, TrackTags& out)
{
    if (d.size() != 128 || ! startsWith (d, 0, "TAG"))
        return false;
    applyField (out, "title", latin1ToUtf8 (d.subspan (3, 30)));
    applyField (out, "artist", latin1ToUtf8 (d.subspan (33, 30)));
    applyField (out, "album", latin1ToUtf8 (d.subspan (63, 30)));
    applyField (out, "year", latin1ToUtf8 (d.subspan (93, 4)));
    if (d[125] == 0 && d[126] != 0)
        applyField (out, "track", std::to_string (d[126]));
    applyField (out, "genre", id3GenreName (d[127]));
    if (out.container.empty())
        out.container = "id3v1";
    return true;
}

bool parseVorbisComment (std::span<const std::uint8_t> d, TrackTags& out)
{
    if (d.size() < 8)
        return false;
    std::size_t pos = 0;
    const auto vendorLen = le32 (d, pos);
    pos += 4;
    if (vendorLen > d.size() - pos)
        return false;
    pos += vendorLen;
    if (pos + 4 > d.size())
        return false;
    const auto count = le32 (d, pos);
    pos += 4;
    for (std::uint32_t i = 0; i < count && pos + 4 <= d.size(); ++i)
    {
        const auto len = le32 (d, pos);
        pos += 4;
        if (len > d.size() - pos)
            break;
        const std::string entry = utf8OrLatin1 (d.subspan (pos, len));
        pos += len;
        const auto eq = entry.find ('=');
        if (eq == std::string::npos)
            continue;
        const auto key = lower (entry.substr (0, eq));
        const auto value = entry.substr (eq + 1);
        if (key == "title") applyField (out, "title", value);
        else if (key == "artist") applyField (out, "artist", value);
        else if (key == "album") applyField (out, "album", value);
        else if (key == "albumartist" || key == "album artist") applyField (out, "albumartist", value);
        else if (key == "genre") applyField (out, "genre", value);
        else if (key == "date" || key == "year") applyField (out, "year", value);
        else if (key == "comment" || key == "description") applyField (out, "comment", value);
        else if (key == "bpm" || key == "tempo") applyField (out, "bpm", value);
        else if (key == "initialkey" || key == "key") applyField (out, "key", value);
        else if (key == "tracknumber") applyField (out, "track", value);
    }
    return true;
}

namespace
{
bool parseFlacPicture (Bytes b, TrackTags& out)
{
    std::size_t pos = 0;
    if (b.size() < 32)
        return false;
    const auto type = be32 (b, pos);
    pos += 4;
    const auto mimeLen = be32 (b, pos);
    pos += 4;
    if (mimeLen > b.size() - pos)
        return false;
    const auto mime = lower (latin1ToUtf8 (b.subspan (pos, mimeLen)));
    pos += mimeLen;
    if (pos + 4 > b.size())
        return false;
    const auto descLen = be32 (b, pos);
    pos += 4;
    if (descLen > b.size() - pos)
        return false;
    pos += descLen + 16;   // description + width/height/depth/colours
    if (pos + 4 > b.size())
        return false;
    const auto dataLen = be32 (b, pos);
    pos += 4;
    if (dataLen > b.size() - pos)
        return false;
    if (type == 3)
        out.artwork.clear();
    setArtwork (out, b.subspan (pos, dataLen), mime);
    return true;
}
} // namespace

bool parseFlac (std::span<const std::uint8_t> d, TrackTags& out)
{
    std::size_t pos = 0;
    // FLAC files may start with an ID3v2 tag.
    if (startsWith (d, 0, "ID3") && d.size() >= 10)
    {
        parseId3v2 (d, out);
        pos = 10 + syncsafe (d, 6);
    }
    if (! startsWith (d, pos, "fLaC"))
        return false;
    pos += 4;
    bool last = false;
    while (! last && pos + 4 <= d.size())
    {
        const auto header = d[pos];
        last = (header & 0x80) != 0;
        const auto type = header & 0x7f;
        const auto len = be24 (d, pos + 1);
        pos += 4;
        if (len > d.size() - pos)
            break;
        const auto block = d.subspan (pos, len);
        if (type == 4)
            parseVorbisComment (block, out);
        else if (type == 6)
            parseFlacPicture (block, out);
        pos += len;
    }
    out.container = "flac";
    return true;
}

bool parseOgg (std::span<const std::uint8_t> d, TrackTags& out)
{
    if (! startsWith (d, 0, "OggS"))
        return false;

    // Reassemble the first few logical packets of the first stream.
    std::vector<std::vector<std::uint8_t>> packets (1);
    std::size_t pos = 0;
    while (pos + 27 <= d.size() && packets.size() <= 3 && startsWith (d, pos, "OggS"))
    {
        const auto segments = d[pos + 26];
        if (pos + 27 + segments > d.size())
            break;
        const auto table = d.subspan (pos + 27, segments);
        std::size_t dataPos = pos + 27 + segments;
        for (const auto seg : table)
        {
            if (dataPos + seg > d.size())
                return false;
            auto& p = packets.back();
            if (p.size() + seg > kMaxHeadBytes)
                return false;
            p.insert (p.end(), d.begin() + static_cast<std::ptrdiff_t> (dataPos),
                      d.begin() + static_cast<std::ptrdiff_t> (dataPos + seg));
            dataPos += seg;
            if (seg < 255)
                packets.emplace_back();
        }
        pos = dataPos;
    }

    for (const auto& p : packets)
    {
        const Bytes pb (p);
        if (pb.size() > 7 && pb[0] == 3 && startsWith (pb, 1, "vorbis"))
        {
            parseVorbisComment (pb.subspan (7), out);
            out.container = "ogg-vorbis";
            return true;
        }
        if (pb.size() > 8 && startsWith (pb, 0, "OpusTags"))
        {
            parseVorbisComment (pb.subspan (8), out);
            out.container = "ogg-opus";
            return true;
        }
    }
    return true;
}

bool parseMp4 (std::span<const std::uint8_t> d, TrackTags& out)
{
    if (d.size() < 12 || ! startsWith (d, 4, "ftyp"))
        return false;
    Mp4Walker walker { out };
    walker.walk (d);
    out.container = "mp4";
    return true;
}

bool parseRiff (std::span<const std::uint8_t> d, TrackTags& out)
{
    if (d.size() < 12 || ! startsWith (d, 0, "RIFF") || ! startsWith (d, 8, "WAVE"))
        return false;
    std::size_t pos = 12;
    while (pos + 8 <= d.size())
    {
        const std::string id (reinterpret_cast<const char*> (d.data() + pos), 4);
        const auto len = le32 (d, pos + 4);
        const auto bodyStart = pos + 8;
        const auto available = std::min<std::size_t> (len, d.size() - bodyStart);
        const auto body = d.subspan (bodyStart, available);

        if ((id == "id3 " || id == "ID3 ") && ! body.empty())
            parseId3v2 (body, out);
        else if (id == "LIST" && body.size() >= 4 && startsWith (body, 0, "INFO"))
        {
            std::size_t p = 4;
            while (p + 8 <= body.size())
            {
                const std::string sub (reinterpret_cast<const char*> (body.data() + p), 4);
                const auto sl = le32 (body, p + 4);
                if (sl > body.size() - p - 8)
                    break;
                const auto text = utf8OrLatin1 (body.subspan (p + 8, sl));
                if (sub == "INAM") applyField (out, "title", text);
                else if (sub == "IART") applyField (out, "artist", text);
                else if (sub == "IPRD") applyField (out, "album", text);
                else if (sub == "IGNR") applyField (out, "genre", text);
                else if (sub == "ICRD") applyField (out, "year", text);
                else if (sub == "ICMT") applyField (out, "comment", text);
                p += 8 + sl + (sl & 1u);
            }
        }
        if (len > d.size())
            break;
        pos = bodyStart + len + (len & 1u);
    }
    out.container = "riff";
    return true;
}

bool parseAiff (std::span<const std::uint8_t> d, TrackTags& out)
{
    if (d.size() < 12 || ! startsWith (d, 0, "FORM") || ! (startsWith (d, 8, "AIFF") || startsWith (d, 8, "AIFC")))
        return false;
    std::size_t pos = 12;
    while (pos + 8 <= d.size())
    {
        const std::string id (reinterpret_cast<const char*> (d.data() + pos), 4);
        const auto len = be32 (d, pos + 4);
        const auto bodyStart = pos + 8;
        const auto available = std::min<std::size_t> (len, d.size() - bodyStart);
        const auto body = d.subspan (bodyStart, available);
        if (id == "ID3 " || id == "id3 ")
            parseId3v2 (body, out);
        else if (id == "NAME")
            applyField (out, "title", utf8OrLatin1 (body));
        else if (id == "AUTH")
            applyField (out, "artist", utf8OrLatin1 (body));
        if (len > d.size())
            break;
        pos = bodyStart + len + (len & 1u);
    }
    out.container = "aiff";
    return true;
}

void fillFromFileName (TrackTags& tags, const std::string& stem)
{
    if (! tags.title.empty() && ! tags.artist.empty())
        return;
    auto s = stem;
    for (auto& c : s)
        if (c == '_')
            c = ' ';
    // Strip a leading track number like "01 - " or "01. "
    std::size_t i = 0;
    while (i < s.size() && std::isdigit (static_cast<unsigned char> (s[i])))
        ++i;
    if (i > 0 && i <= 3 && i < s.size() && (s[i] == ' ' || s[i] == '.' || s[i] == '-'))
    {
        auto j = i;
        while (j < s.size() && (s[j] == ' ' || s[j] == '.' || s[j] == '-'))
            ++j;
        if (j < s.size())
            s = s.substr (j);
    }
    const auto dash = s.find (" - ");
    if (dash != std::string::npos)
    {
        setIfEmpty (tags.artist, s.substr (0, dash));
        setIfEmpty (tags.title, s.substr (dash + 3));
    }
    else
        setIfEmpty (tags.title, s);
}

TrackTags readTags (const std::filesystem::path& file) noexcept
{
    TrackTags tags;
    try
    {
        std::ifstream in (file, std::ios::binary);
        if (! in)
            return tags;
        in.seekg (0, std::ios::end);
        const auto fileSize = static_cast<std::uint64_t> (std::max<std::streamoff> (0, in.tellg()));
        if (fileSize < 4)
            return tags;

        auto head = readRange (in, 0, static_cast<std::size_t> (std::min<std::uint64_t> (fileSize, 64 * 1024)));
        const Bytes h (head);

        auto needWholeHead = [&]
        {
            if (head.size() < std::min<std::uint64_t> (fileSize, kMaxHeadBytes))
                head = readRange (in, 0, static_cast<std::size_t> (std::min<std::uint64_t> (fileSize, kMaxHeadBytes)));
        };

        if (startsWith (h, 0, "ID3"))
        {
            const auto total = 10u + syncsafe (h, 6);
            if (total > head.size())
                head = readRange (in, 0, static_cast<std::size_t> (std::min<std::uint64_t> ({ fileSize, total, kMaxHeadBytes })));
            if (startsWith (Bytes (head), total, "fLaC") || total + 4 >= head.size())
            {
                needWholeHead();
                if (! parseFlac (head, tags))
                    parseId3v2 (head, tags);
            }
            else
                parseId3v2 (head, tags);
        }
        else if (startsWith (h, 0, "fLaC"))
        {
            needWholeHead();
            parseFlac (head, tags);
        }
        else if (startsWith (h, 0, "OggS"))
            parseOgg (head, tags);
        else if (startsWith (h, 4, "ftyp"))
        {
            // The moov atom may sit at the end of the file: walk top-level atoms by offset.
            std::uint64_t pos = 0;
            while (pos + 8 <= fileSize)
            {
                auto hdr = readRange (in, pos, 16);
                if (hdr.size() < 8)
                    break;
                const Bytes hb (hdr);
                std::uint64_t size = be32 (hb, 0);
                if (size == 1 && hdr.size() >= 16)
                    size = be64 (hb, 8);
                else if (size == 0)
                    size = fileSize - pos;
                if (size < 8)
                    break;
                if (startsWith (hb, 4, "moov") && size <= kMaxHeadBytes)
                {
                    auto moov = readRange (in, pos, static_cast<std::size_t> (size));
                    // Wrap in a fake ftyp header so parseMp4 accepts it.
                    std::vector<std::uint8_t> wrapped { 0, 0, 0, 12, 'f', 't', 'y', 'p', 'M', '4', 'A', ' ' };
                    wrapped.insert (wrapped.end(), moov.begin(), moov.end());
                    parseMp4 (wrapped, tags);
                    break;
                }
                pos += size;
            }
            tags.container = "mp4";
        }
        else if (startsWith (h, 0, "RIFF"))
        {
            needWholeHead();
            parseRiff (head, tags);
        }
        else if (startsWith (h, 0, "FORM"))
        {
            needWholeHead();
            parseAiff (head, tags);
        }

        if ((tags.title.empty() || tags.artist.empty()) && fileSize >= 128)
        {
            const auto tail = readRange (in, fileSize - 128, 128);
            if (tail.size() == 128)
                parseId3v1 (tail, tags);
        }
    }
    catch (...)
    {
    }
    return tags;
}

} // namespace aidj::core
