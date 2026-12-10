#include "aidj/core/FileFingerprint.h"
#include "aidj/core/TagReader.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdio>
#include <filesystem>
#include <fstream>

using namespace aidj::core;

namespace
{
using Bytes = std::vector<std::uint8_t>;

void put (Bytes& b, std::string_view s) { b.insert (b.end(), s.begin(), s.end()); }
void be32 (Bytes& b, std::uint32_t v) { for (int i = 3; i >= 0; --i) b.push_back (static_cast<std::uint8_t> (v >> (8 * i))); }
void le32 (Bytes& b, std::uint32_t v) { for (int i = 0; i < 4; ++i) b.push_back (static_cast<std::uint8_t> (v >> (8 * i))); }
void syncsafe (Bytes& b, std::uint32_t v)
{
    b.push_back (static_cast<std::uint8_t> ((v >> 21) & 0x7f));
    b.push_back (static_cast<std::uint8_t> ((v >> 14) & 0x7f));
    b.push_back (static_cast<std::uint8_t> ((v >> 7) & 0x7f));
    b.push_back (static_cast<std::uint8_t> (v & 0x7f));
}

Bytes id3Frame24 (std::string_view id, const Bytes& body)
{
    Bytes f;
    put (f, id);
    syncsafe (f, static_cast<std::uint32_t> (body.size()));
    f.push_back (0);
    f.push_back (0);
    f.insert (f.end(), body.begin(), body.end());
    return f;
}

Bytes textBody (std::string_view text, std::uint8_t encoding = 3)
{
    Bytes b { encoding };
    put (b, text);
    return b;
}

Bytes makeId3v24()
{
    Bytes frames;
    for (auto f : { id3Frame24 ("TIT2", textBody ("Café del Mar")), id3Frame24 ("TPE1", textBody ("Energy 52")),
                    id3Frame24 ("TALB", textBody ("Classics")), id3Frame24 ("TCON", textBody ("(31)")),
                    id3Frame24 ("TBPM", textBody ("132")), id3Frame24 ("TKEY", textBody ("Am")) })
        frames.insert (frames.end(), f.begin(), f.end());

    // APIC: enc, mime, type 3 (front cover), description, data
    Bytes apic { 0 };
    put (apic, "image/png");
    apic.push_back (0);
    apic.push_back (3);
    apic.push_back (0);
    for (std::uint8_t v : std::initializer_list<std::uint8_t> { 0x89, 'P', 'N', 'G', 1, 2, 3 })
        apic.push_back (v);
    auto af = id3Frame24 ("APIC", apic);
    frames.insert (frames.end(), af.begin(), af.end());

    Bytes tag;
    put (tag, "ID3");
    tag.push_back (4);
    tag.push_back (0);
    tag.push_back (0);
    syncsafe (tag, static_cast<std::uint32_t> (frames.size() + 32));
    tag.insert (tag.end(), frames.begin(), frames.end());
    tag.resize (tag.size() + 32, 0);   // padding
    return tag;
}

Bytes vorbisComment (std::initializer_list<std::string_view> entries)
{
    Bytes b;
    le32 (b, 6);
    put (b, "vendor");
    le32 (b, static_cast<std::uint32_t> (entries.size()));
    for (auto e : entries)
    {
        le32 (b, static_cast<std::uint32_t> (e.size()));
        put (b, e);
    }
    return b;
}
} // namespace

TEST_CASE ("ID3v2.4 tags: text, genre number, BPM, key and front cover", "[core][tags]")
{
    TrackTags t;
    REQUIRE (parseId3v2 (makeId3v24(), t));
    REQUIRE (t.title == "Café del Mar");
    REQUIRE (t.artist == "Energy 52");
    REQUIRE (t.album == "Classics");
    REQUIRE (t.genre == "Trance");
    REQUIRE (t.bpm == 132.0);
    REQUIRE (t.key == "Am");
    REQUIRE (t.artworkMime == "image/png");
    REQUIRE (t.artwork.size() == 7);
    REQUIRE (t.container == "id3v2.4");
}

TEST_CASE ("ID3v2.3 UTF-16 text frames", "[core][tags]")
{
    Bytes body { 1, 0xff, 0xfe };
    for (char c : std::string ("Héllo"))
    {
        body.push_back (static_cast<std::uint8_t> (c == '\xc3' ? 0 : c));
    }
    // Build proper UTF-16LE for "Hé"
    body = { 1, 0xff, 0xfe, 'H', 0, 0xe9, 0 };
    Bytes frame;
    put (frame, "TIT2");
    be32 (frame, static_cast<std::uint32_t> (body.size()));
    frame.push_back (0);
    frame.push_back (0);
    frame.insert (frame.end(), body.begin(), body.end());
    Bytes tag;
    put (tag, "ID3");
    tag.push_back (3);
    tag.push_back (0);
    tag.push_back (0);
    syncsafe (tag, static_cast<std::uint32_t> (frame.size()));
    tag.insert (tag.end(), frame.begin(), frame.end());

    TrackTags t;
    REQUIRE (parseId3v2 (tag, t));
    REQUIRE (t.title == "H\xc3\xa9");
}

TEST_CASE ("ID3v1 fallback", "[core][tags]")
{
    Bytes b (128, 0);
    std::copy_n ("TAG", 3, b.begin());
    std::copy_n ("Song", 4, b.begin() + 3);
    std::copy_n ("Band", 4, b.begin() + 33);
    b[127] = 7;   // Hip-Hop
    TrackTags t;
    REQUIRE (parseId3v1 (b, t));
    REQUIRE (t.title == "Song");
    REQUIRE (t.artist == "Band");
    REQUIRE (t.genre == "Hip-Hop");
}

TEST_CASE ("FLAC Vorbis comments", "[core][tags]")
{
    Bytes f;
    put (f, "fLaC");
    // STREAMINFO (34 bytes) not last
    f.push_back (0);
    f.push_back (0);
    f.push_back (0);
    f.push_back (34);
    f.resize (f.size() + 34, 0);
    const auto vc = vorbisComment ({ "TITLE=Dawn", "ARTIST=Someone", "GENRE=House", "BPM=124", "INITIALKEY=8A" });
    f.push_back (0x80 | 4);
    f.push_back (static_cast<std::uint8_t> (vc.size() >> 16));
    f.push_back (static_cast<std::uint8_t> (vc.size() >> 8));
    f.push_back (static_cast<std::uint8_t> (vc.size()));
    f.insert (f.end(), vc.begin(), vc.end());

    TrackTags t;
    REQUIRE (parseFlac (f, t));
    REQUIRE (t.title == "Dawn");
    REQUIRE (t.artist == "Someone");
    REQUIRE (t.genre == "House");
    REQUIRE (t.bpm == 124.0);
    REQUIRE (t.key == "8A");
}

TEST_CASE ("MP4 / M4A iTunes atoms", "[core][tags]")
{
    auto atom = [] (std::string_view type, const Bytes& body)
    {
        Bytes a;
        be32 (a, static_cast<std::uint32_t> (body.size() + 8));
        put (a, type);
        a.insert (a.end(), body.begin(), body.end());
        return a;
    };
    auto dataAtom = [&] (std::uint32_t type, const Bytes& payload)
    {
        Bytes body;
        be32 (body, type);
        be32 (body, 0);
        body.insert (body.end(), payload.begin(), payload.end());
        return atom ("data", body);
    };
    auto text = [] (std::string_view s) { return Bytes (s.begin(), s.end()); };

    Bytes ilst;
    for (auto a : { atom ("\xa9nam", dataAtom (1, text ("Night Drive"))), atom ("\xa9" "ART", dataAtom (1, text ("Synth Act"))),
                    atom ("\xa9gen", dataAtom (1, text ("Synthwave"))), atom ("tmpo", dataAtom (21, { 0, 100 })) })
        ilst.insert (ilst.end(), a.begin(), a.end());
    Bytes metaBody { 0, 0, 0, 0 };
    auto il = atom ("ilst", ilst);
    metaBody.insert (metaBody.end(), il.begin(), il.end());
    const auto file = [&]
    {
        Bytes f = atom ("ftyp", text ("M4A \x00\x00\x00\x00"));
        auto moov = atom ("moov", atom ("udta", atom ("meta", metaBody)));
        f.insert (f.end(), moov.begin(), moov.end());
        return f;
    }();

    TrackTags t;
    REQUIRE (parseMp4 (file, t));
    REQUIRE (t.title == "Night Drive");
    REQUIRE (t.artist == "Synth Act");
    REQUIRE (t.genre == "Synthwave");
    REQUIRE (t.bpm == 100.0);
}

TEST_CASE ("Malformed and truncated tags never crash", "[core][tags]")
{
    auto tag = makeId3v24();
    for (std::size_t cut = 0; cut < tag.size(); cut += 7)
    {
        TrackTags t;
        parseId3v2 (std::span (tag.data(), cut), t);
    }
    Bytes garbage (4096);
    for (std::size_t i = 0; i < garbage.size(); ++i)
        garbage[i] = static_cast<std::uint8_t> ((i * 2654435761u) >> 13);
    garbage[0] = 'I'; garbage[1] = 'D'; garbage[2] = '3'; garbage[3] = 3;
    TrackTags t;
    parseId3v2 (garbage, t);
    parseFlac (garbage, t);
    parseMp4 (garbage, t);
    parseOgg (garbage, t);
    parseRiff (garbage, t);
    SUCCEED();
}

TEST_CASE ("readTags on files; file name fallback; fingerprints", "[core][tags]")
{
    const auto dir = std::filesystem::temp_directory_path() / "aidj_tag_test";
    std::filesystem::create_directories (dir);
    const auto mp3 = dir / "tagged.mp3";
    {
        std::ofstream out (mp3, std::ios::binary);
        const auto tag = makeId3v24();
        out.write (reinterpret_cast<const char*> (tag.data()), static_cast<std::streamsize> (tag.size()));
        const std::string audio (5000, '\x55');
        out.write (audio.data(), static_cast<std::streamsize> (audio.size()));
    }
    const auto t = readTags (mp3);
    REQUIRE (t.title == "Café del Mar");
    REQUIRE (t.genre == "Trance");

    TrackTags fromName;
    fillFromFileName (fromName, "03 - Daft Band - One More Thing");
    REQUIRE (fromName.artist == "Daft Band");
    REQUIRE (fromName.title == "One More Thing");

    const auto fp1 = contentFingerprint (mp3);
    REQUIRE (fp1.size() == 16);
    const auto copy = dir / "copy.mp3";
    std::filesystem::copy_file (mp3, copy, std::filesystem::copy_options::overwrite_existing);
    REQUIRE (contentFingerprint (copy) == fp1);
    {
        std::ofstream out (copy, std::ios::binary | std::ios::app);
        out << "x";
    }
    REQUIRE (contentFingerprint (copy) != fp1);
    REQUIRE (contentFingerprint (dir / "missing.mp3").empty());
    REQUIRE (readTags (dir / "missing.mp3").empty());
    std::filesystem::remove_all (dir);
}
