// Tests for the AI DJ decision layer: session requests, compatibility, track selection and
// transition plans. Tracks are built from hand-written analyses so the expectations are exact.

#include "aidj/brain/SessionRequest.h"
#include "aidj/brain/SetPlanner.h"
#include "aidj/brain/TrackSelector.h"
#include "aidj/brain/TransitionPlanner.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <memory>

using namespace aidj;
using namespace aidj::brain;
using Catch::Approx;

namespace
{
core::MusicalKey key (int pitchClass, bool minor)
{
    core::MusicalKey k;
    k.tonic = pitchClass;
    k.minor = minor;
    return k;
}

/** A DJ-friendly track: 16-bar intro, 32-bar drop, 16 breakdown, 32 drop, 16-bar outro. */
Candidate makeTrack (std::int64_t id, double bpm, std::optional<core::MusicalKey> k, double energy,
                     std::string genre = "house", std::string artist = {}, double vocals = 0.0)
{
    auto a = std::make_shared<core::TrackAnalysis>();
    a->status = core::AnalysisStatus::done;
    a->bpm = bpm;
    a->bpmConfidence = 0.9;
    a->tempoStability = 0.95;
    a->key = k;
    a->keyConfidence = k ? 0.6 : 0.0;
    a->energy = energy;
    a->vocalRatio = vocals;
    const auto bar = 4 * 60.0 / bpm;
    const int bars[] = { 16, 32, 16, 32, 16 };
    const core::SectionLabel labels[] = { core::SectionLabel::intro, core::SectionLabel::drop, core::SectionLabel::breakdown,
                                          core::SectionLabel::drop, core::SectionLabel::outro };
    double t = 0.0;
    for (int i = 0; i < 5; ++i)
    {
        core::Section s;
        s.start = t;
        s.end = t + bars[i] * bar;
        s.label = labels[i];
        s.bars = bars[i];
        s.confidence = 0.8;
        a->sections.push_back (s);
        t = s.end;
    }
    const auto length = t;
    a->beats = core::makeBeatGrid (bpm, 0.0, length);
    for (std::size_t i = 0; i < a->beats.size(); i += 4)
        a->downbeats.push_back (a->beats[i]);
    a->energyCurve.assign (static_cast<std::size_t> (length), static_cast<float> (energy));
    core::MixPoint in;
    in.time = 0.0;
    in.kind = core::MixPointKind::entry;
    in.section = core::SectionLabel::intro;
    in.score = 0.9;
    in.reason = "Start of the intro";
    core::MixPoint out;
    out.time = a->sections.back().start;
    out.kind = core::MixPointKind::exit;
    out.section = core::SectionLabel::outro;
    out.score = 0.9;
    out.reason = "Start of the outro: begin the next track here";
    a->mixPoints = { in, out };

    Candidate c;
    c.id = id;
    c.title = "Track " + std::to_string (id);
    c.artist = artist.empty() ? "Artist " + std::to_string (id) : artist;
    c.genre = std::move (genre);
    c.durationSeconds = length;
    c.analysis = a;
    return c;
}
} // namespace

TEST_CASE ("session requests are parsed from plain English", "[brain]")
{
    auto r = parseSessionRequest ("90 minutes of deep house around 122 bpm, start chill and build up, no vocals");
    CHECK (r.durationMinutes == Approx (90.0));
    REQUIRE (r.genres.size() == 1);
    CHECK (r.genres[0] == "deep house");
    REQUIRE (r.bpmMin);
    REQUIRE (r.bpmMax);
    CHECK (*r.bpmMin == Approx (119.0));
    CHECK (*r.bpmMax == Approx (125.0));
    CHECK (r.arc == EnergyArc::buildUp);
    CHECK (r.vocals == VocalPreference::none);
    CHECK (r.targetEnergy (0.0) < r.targetEnergy (1.0));
    CHECK (r.describe().find ("deep house") != std::string::npos);

    auto p = parseSessionRequest ("2 hour peak time techno set 128-132 bpm, quick mixes");
    CHECK (p.durationMinutes == Approx (120.0));
    CHECK (p.genres == std::vector<std::string> { "techno" });
    CHECK (*p.bpmMin == Approx (128.0));
    CHECK (*p.bpmMax == Approx (132.0));
    CHECK (p.arc == EnergyArc::peakTime);
    CHECK_FALSE (p.longBlends);

    auto q = parseSessionRequest ("1h 30m of drum and bass and dubstep, wind down at the end");
    CHECK (q.durationMinutes == Approx (90.0));
    CHECK (q.genres.size() == 2);
    CHECK (q.arc == EnergyArc::windDown);
    CHECK (q.targetEnergy (0.0) > q.targetEnergy (1.0));

    auto empty = parseSessionRequest ("");
    CHECK (empty.durationMinutes == Approx (60.0));
    CHECK (empty.genres.empty());
    CHECK (empty.arc == EnergyArc::journey);
    CHECK (empty.targetEnergy (0.7) > empty.targetEnergy (0.0));
    CHECK (empty.targetEnergy (0.7) > empty.targetEnergy (1.0));
}

TEST_CASE ("compatibility prefers matching tempo, key and energy", "[brain]")
{
    const auto a = makeTrack (1, 124.0, key (9, true), 0.6);          // 8A
    const auto good = makeTrack (2, 125.0, key (0, false), 0.62);     // 8B relative major
    const auto clash = makeTrack (3, 125.0, key (3, true), 0.62);     // 2A, far away
    const auto fast = makeTrack (4, 174.0, key (9, true), 0.62);      // dnb
    const auto halfTime = makeTrack (5, 63.0, key (9, true), 0.6);    // ~126 at double time

    const auto cg = scoreCompatibility (a, good);
    const auto cc = scoreCompatibility (a, clash);
    const auto cf = scoreCompatibility (a, fast);
    CHECK (cg.beatmatchable);
    CHECK (cg.score > cc.score);
    CHECK (cg.harmonic > cc.harmonic);
    CHECK_FALSE (cf.beatmatchable);
    CHECK (cf.score < cg.score);
    CHECK (cg.tempoRatio == Approx (124.0 / 125.0));
    CHECK (scoreCompatibility (a, halfTime).beatmatchable);
    CHECK (matchingTempoRatio (124.0, 62.0) == Approx (1.0));
    CHECK_FALSE (cg.reasons.empty());
    CHECK (cg.summary().find ("/100") != std::string::npos);

    // The tempo the outgoing deck is actually playing at counts.
    CompatibilityOptions o;
    o.fromPlaybackRatio = 125.0 / 124.0;
    CHECK (scoreCompatibility (a, good, o).tempoRatio == Approx (1.0));

    CHECK (genreSimilarity ("Deep House", "deep house") == Approx (1.0));
    CHECK (genreSimilarity ("tech house", "house") > genreSimilarity ("house", "drum and bass"));
}

TEST_CASE ("track selector follows the request and never repeats", "[brain]")
{
    std::vector<Candidate> lib {
        makeTrack (1, 122.0, key (9, true), 0.4, "deep house"),
        makeTrack (2, 123.0, key (4, true), 0.45, "deep house"),
        makeTrack (3, 122.0, key (0, false), 0.7, "deep house"),
        makeTrack (4, 174.0, key (2, true), 0.8, "drum and bass"),
        makeTrack (5, 121.0, key (7, false), 0.5, "deep house", {}, 0.8),   // vocal
        makeTrack (6, 140.0, key (9, true), 0.9, "techno"),
    };
    lib.push_back (makeTrack (7, 122.0, key (9, true), 0.5, "deep house"));
    lib.back().analysis = nullptr;   // not analysed: never chosen

    TrackSelector sel (parseSessionRequest ("1 hour deep house 120-124 bpm, start chill and build, no vocals"), 42);
    SelectionContext ctx;
    auto opening = sel.rank (lib, ctx);
    REQUIRE_FALSE (opening.empty());
    for (const auto& ch : opening)
    {
        CHECK (ch.trackId != 4);   // wrong genre / tempo
        CHECK (ch.trackId != 5);   // vocals
        CHECK (ch.trackId != 6);
        CHECK (ch.trackId != 7);   // not analysed
        CHECK_FALSE (ch.relaxed);
    }
    CHECK ((opening[0].trackId == 1 || opening[0].trackId == 2));   // low energy opener

    ctx.current = &lib[0];
    ctx.played = { 1 };
    ctx.sessionProgress = 0.8;
    auto next = sel.rank (lib, ctx);
    REQUIRE_FALSE (next.empty());
    CHECK (next[0].trackId == 3);   // late in a build-up: the high-energy compatible track
    CHECK_FALSE (next[0].explanation().empty());
    for (const auto& ch : next)
        CHECK (ch.trackId != 1);

    // Same seed, same answer; artists are not repeated back to back.
    CHECK (sel.rank (lib, ctx)[0].trackId == next[0].trackId);
    lib[2].artist = "Same Artist";
    ctx.recentArtists = { "Same Artist" };
    for (const auto& ch : sel.rank (lib, ctx))
        CHECK (ch.trackId != 3);

    // When nothing fits strictly, the selector relaxes instead of stopping the music.
    ctx.played = { 1, 2, 3, 5 };
    auto relaxed = sel.rank (lib, ctx);
    REQUIRE_FALSE (relaxed.empty());
    CHECK (relaxed[0].relaxed);
}

TEST_CASE ("transition planner builds a valid beat-matched bass swap at the outro", "[brain]")
{
    const auto a = makeTrack (1, 124.0, key (9, true), 0.6);
    const auto b = makeTrack (2, 126.0, key (0, false), 0.65);
    TransitionRequest req;
    req.from = &a;
    req.to = &b;
    req.fromDeck = 0;
    req.toDeck = 1;
    req.fromPosition = 30.0;
    const auto plan = planTransition (req);
    REQUIRE (plan.ok());
    CHECK (plan.technique == TransitionTechnique::bassSwapBlend);
    CHECK (plan.beatmatched);
    const auto outroStart = a.analysis->sections.back().start;
    CHECK (plan.startPos == Approx (outroStart));
    CHECK (plan.bars == 16);
    CHECK (plan.endPos == Approx (outroStart + 16 * 4 * 60.0 / 124.0).margin (0.06));
    CHECK (plan.endPos <= a.durationSeconds);
    CHECK (plan.entryPos == Approx (0.0));
    CHECK (plan.incomingRatio == Approx (124.0 / 126.0));
    CHECK (plan.incomingKeyLock);
    CHECK (plan.glidesBack);
    CHECK (core::validateScript (plan.script, {}).empty());
    CHECK (plan.secondsUntilStart (30.0, 1.0) == Approx (outroStart - 30.0));

    // The incoming deck starts at the start position and the outgoing one stops at the end.
    bool plays = false, pauses = false;
    for (const auto& c : plan.script.commands)
    {
        CHECK (c.anchorDeck == 0);   // every command waits for the outgoing track's position
        if (c.command.type == core::CommandType::play && c.command.deck == 1)
            plays = c.anchorPos == Approx (plan.startPos);
        if (c.command.type == core::CommandType::pause && c.command.deck == 0)
            pauses = c.anchorPos == Approx (plan.endPos);
    }
    CHECK (plays);
    CHECK (pauses);
    // Every ramp lies inside the transition window.
    for (const auto& r : plan.script.ramps)
    {
        if (r.anchorDeck == 1)
        {
            // The tempo glide back to the incoming track's own tempo runs after the mix.
            CHECK (r.target == core::RampTarget::tempo);
            CHECK (r.from == Approx (124.0 / 126.0));
            CHECK (r.to == Approx (1.0));
            continue;
        }
        CHECK (r.startPos >= plan.startPos - 1.0e-9);
        CHECK (r.endPos <= plan.endPos + 1.0e-9);
    }
    // Setup syncs the incoming deck to the outgoing one and kills its bass.
    CHECK (std::any_of (plan.setup.begin(), plan.setup.end(), [] (const core::EngineCommand& c) {
        return c.type == core::CommandType::syncTo && c.deck == 1 && c.value == 0.0;
    }));
    CHECK (std::any_of (plan.setup.begin(), plan.setup.end(), [] (const core::EngineCommand& c) {
        return c.type == core::CommandType::setEqBand && c.deck == 1 && c.value2 == 0.0 && c.value == 0.0;
    }));
    CHECK (plan.summary.find ("16-bar") != std::string::npos);
}

TEST_CASE ("transition planner adapts to clashes, tempo gaps and little time", "[brain]")
{
    const auto a = makeTrack (1, 124.0, key (9, true), 0.6);
    const auto clash = makeTrack (2, 124.0, key (3, true), 0.6);
    const auto dnb = makeTrack (3, 174.0, key (9, true), 0.8, "drum and bass");

    TransitionRequest req;
    req.from = &a;
    req.fromPosition = 10.0;
    req.to = &clash;
    auto p1 = planTransition (req);
    REQUIRE (p1.ok());
    CHECK (p1.technique == TransitionTechnique::filterFade);
    CHECK (p1.bars == 8);

    req.to = &dnb;
    auto p2 = planTransition (req);
    REQUIRE (p2.ok());
    CHECK (p2.technique == TransitionTechnique::echoOut);
    CHECK_FALSE (p2.beatmatched);
    CHECK (p2.incomingRatio == Approx (1.0));

    // Mix now: next bar after the lead time, not the outro.
    req.to = &clash;
    req.mixNow = true;
    req.force = TransitionTechnique::bassSwapBlend;
    auto p3 = planTransition (req);
    REQUIRE (p3.ok());
    CHECK (p3.startPos < 20.0);
    CHECK (p3.startPos >= 14.0);
    const auto bar = 4 * 60.0 / 124.0;
    CHECK (std::fmod (p3.startPos, bar) == Approx (0.0).margin (1.0e-6));

    // Almost at the end of the track: a quick cut that never runs past the end.
    req.mixNow = false;
    req.force.reset();
    req.fromPosition = a.durationSeconds - 3.0;
    auto p4 = planTransition (req);
    REQUIRE (p4.ok());
    CHECK (p4.technique == TransitionTechnique::quickCut);
    CHECK (p4.endPos <= a.durationSeconds);

    // Unanalysed tracks are refused rather than guessed.
    Candidate unknown;
    req.to = &unknown;
    CHECK_FALSE (planTransition (req).ok());
}

namespace
{
/** A track built from an explicit list of (label, bars), with the usual mix points. */
Candidate makeStructured (std::int64_t id, double bpm, std::optional<core::MusicalKey> k, const std::string& genre,
                          std::vector<std::pair<core::SectionLabel, int>> layout, double vocals = 0.0)
{
    auto a = std::make_shared<core::TrackAnalysis>();
    a->status = core::AnalysisStatus::done;
    a->bpm = bpm;
    a->tempoStability = 0.95;
    a->key = k;
    a->keyConfidence = k ? 0.6 : 0.0;
    a->energy = 0.7;
    const auto bar = 4 * 60.0 / bpm;
    double t = 0.0;
    for (const auto& [label, bars] : layout)
    {
        core::Section s;
        s.start = t;
        s.end = t + bars * bar;
        s.label = label;
        s.bars = bars;
        s.confidence = 0.8;
        a->sections.push_back (s);
        t = s.end;
    }
    a->beats = core::makeBeatGrid (bpm, 0.0, t);
    for (std::size_t i = 0; i < a->beats.size(); i += 4)
        a->downbeats.push_back (a->beats[i]);
    a->energyCurve.assign (static_cast<std::size_t> (t), 0.7f);
    a->vocalActivity.assign (static_cast<std::size_t> (t) + 1, static_cast<float> (vocals));
    a->vocalRatio = vocals;
    core::MixPoint in;
    in.kind = core::MixPointKind::entry;
    in.section = a->sections.front().label;
    in.score = a->sections.front().label == core::SectionLabel::intro ? 0.9 : 0.6;
    in.reason = "Start of the intro";
    a->mixPoints.push_back (in);
    const auto& last = a->sections.back();
    core::MixPoint out;
    out.kind = core::MixPointKind::exit;
    out.time = last.start;
    out.section = last.label;
    out.score = 0.9;
    out.reason = "Start of the outro: begin the next track here";
    a->mixPoints.push_back (out);
    Candidate c;
    c.id = id;
    c.title = "Track " + std::to_string (id);
    c.artist = "Artist " + std::to_string (id);
    c.genre = genre;
    c.durationSeconds = t;
    c.analysis = a;
    return c;
}

using L = core::SectionLabel;
const std::vector<std::pair<L, int>> kClubLayout { { L::intro, 16 }, { L::buildup, 8 }, { L::drop, 32 }, { L::breakdown, 16 },
                                                   { L::buildup, 8 }, { L::drop, 32 }, { L::outro, 16 } };

bool hasCommand (const TransitionPlan& p, core::CommandType type, int deck)
{
    return std::any_of (p.script.commands.begin(), p.script.commands.end(),
                        [&] (const core::TimedCommand& c) { return c.command.type == type && c.command.deck == deck; });
}
} // namespace

TEST_CASE ("advanced transitions: drop-to-drop for drum and bass", "[brain][advanced]")
{
    const auto a = makeStructured (1, 174.0, key (9, true), "drum and bass", kClubLayout);
    const auto b = makeStructured (2, 172.0, key (0, false), "drum and bass", kClubLayout);
    TransitionRequest req;
    req.from = &a;
    req.to = &b;
    req.fromPosition = 20.0;
    const auto plan = planTransition (req);
    REQUIRE (plan.ok());
    CHECK (plan.technique == TransitionTechnique::buildToDrop);
    const auto barA = 4 * 60.0 / 174.0, barB = 4 * 60.0 / 172.0;
    // The incoming starts at its build-up and its drop lands where the outgoing drop ends.
    const auto& bBuild = b.analysis->sections[1];
    const auto& aDropEnd = a.analysis->sections[5].end;
    CHECK (plan.entryPos == Approx (bBuild.start));
    CHECK (plan.endPos == Approx (aDropEnd));
    CHECK (plan.startPos == Approx (aDropEnd - 8 * barA));
    // Bars of incoming between entry and its drop == bars of outgoing between start and end.
    CHECK ((b.analysis->sections[2].start - plan.entryPos) / barB == Approx ((plan.endPos - plan.startPos) / barA).margin (0.01));
    CHECK (core::validateScript (plan.script, {}).empty());
    CHECK (plan.summary.find ("drop") != std::string::npos);
}

TEST_CASE ("advanced transitions: vocal-aware, genre-adaptive, mid-song and loops", "[brain][advanced]")
{
    SECTION ("two vocal tracks: the outgoing vocals are pulled out first")
    {
        const auto a = makeStructured (1, 124.0, key (9, true), "house", kClubLayout, 0.8);
        const auto b = makeStructured (2, 124.0, key (9, true), "house", kClubLayout, 0.8);
        TransitionRequest req;
        req.from = &a;
        req.to = &b;
        req.fromPosition = 20.0;
        const auto plan = planTransition (req);
        REQUIRE (plan.ok());
        CHECK (plan.technique == TransitionTechnique::vocalSwap);
        CHECK (plan.bars <= 8);
        CHECK (std::any_of (plan.script.ramps.begin(), plan.script.ramps.end(), [] (const core::Ramp& r) {
            return r.deck == 0 && r.target == core::RampTarget::eqMid && r.to < 0.5;
        }));
    }
    SECTION ("hip hop: a quick swap on the phrase")
    {
        const auto a = makeStructured (1, 95.0, key (9, true), "hip hop", kClubLayout);
        const auto b = makeStructured (2, 96.0, key (9, true), "hip hop", kClubLayout);
        TransitionRequest req;
        req.from = &a;
        req.to = &b;
        req.fromPosition = 20.0;
        const auto plan = planTransition (req);
        REQUIRE (plan.ok());
        CHECK (plan.technique == TransitionTechnique::quickCut);
        CHECK (plan.endPos - plan.startPos < 60.0 / 95.0 + 1e-6);
        CHECK (genreStyle ("", "hip hop").cuts);
    }
    SECTION ("progressive with long intros: 32-bar EQ band swap")
    {
        const std::vector<std::pair<L, int>> longLayout { { L::intro, 32 }, { L::drop, 32 }, { L::breakdown, 16 }, { L::drop, 32 }, { L::outro, 32 } };
        const auto a = makeStructured (1, 122.0, key (9, true), "progressive house", longLayout);
        const auto b = makeStructured (2, 122.0, key (9, true), "progressive house", longLayout);
        TransitionRequest req;
        req.from = &a;
        req.to = &b;
        req.fromPosition = 20.0;
        const auto plan = planTransition (req);
        REQUIRE (plan.ok());
        CHECK (plan.technique == TransitionTechnique::eqBandSwap);
        CHECK (plan.bars == 32);
    }
    SECTION ("mid-song mixing leaves before the outro")
    {
        const auto a = makeStructured (1, 124.0, key (9, true), "house", kClubLayout);
        const auto b = makeStructured (2, 124.0, key (9, true), "house", kClubLayout);
        TransitionRequest req;
        req.from = &a;
        req.to = &b;
        req.fromPosition = 20.0;
        const auto normal = planTransition (req);
        req.midSong = true;
        const auto mid = planTransition (req);
        REQUIRE (normal.ok());
        REQUIRE (mid.ok());
        CHECK (mid.startPos < normal.startPos);
        CHECK (mid.startPos < a.analysis->sections.back().start - 1.0);
        CHECK (mid.exitLabel.find ("drop") != std::string::npos);
        CHECK (parseSessionRequest ("festival set, mid-song mixing").midSong);
    }
    SECTION ("a track that ends abruptly is looped so the blend still fits")
    {
        const std::vector<std::pair<L, int>> abrupt { { L::intro, 16 }, { L::drop, 32 }, { L::breakdown, 16 }, { L::drop, 32 }, { L::outro, 2 } };
        const auto a = makeStructured (1, 124.0, key (9, true), "house", abrupt);
        // No build-up on the incoming track, so a drop-to-drop is not an option here.
        const auto b = makeStructured (2, 124.0, key (9, true), "house",
                                       { { L::intro, 16 }, { L::drop, 32 }, { L::breakdown, 16 }, { L::drop, 32 }, { L::outro, 16 } });
        TransitionRequest req;
        req.from = &a;
        req.to = &b;
        req.fromPosition = a.durationSeconds - 30.0;
        const auto plan = planTransition (req);
        REQUIRE (plan.ok());
        CHECK (plan.technique == TransitionTechnique::loopOut);
        CHECK (plan.looped);
        CHECK (hasCommand (plan, core::CommandType::setLoop, 0));
        CHECK (hasCommand (plan, core::CommandType::pause, 0));
        // After the incoming starts, the blend is timed on the incoming deck (the outgoing loops).
        CHECK (std::any_of (plan.script.ramps.begin(), plan.script.ramps.end(), [] (const core::Ramp& r) {
            return r.anchorDeck == 1 && r.deck == 0 && r.target == core::RampTarget::volume && r.to == 0.0;
        }));
        CHECK (plan.endPos <= a.durationSeconds);
    }
}

TEST_CASE ("the spec's house party request is understood", "[brain][prefs]")
{
    const auto r = parseSessionRequest ("Create a 90-minute Bollywood and commercial music set for a house party. Start with familiar "
                                        "songs, increase the energy gradually and finish with high-energy dance tracks.");
    CHECK (r.durationMinutes == Approx (90.0));
    CHECK (std::find (r.genres.begin(), r.genres.end(), "bollywood") != r.genres.end());
    CHECK (std::find (r.genres.begin(), r.genres.end(), "pop") != r.genres.end());
    CHECK (std::find (r.genres.begin(), r.genres.end(), "house") == r.genres.end());   // "house party" is not a genre
    CHECK (r.arc == EnergyArc::buildUp);
    CHECK (r.familiarFirst);
    CHECK (r.targetEnergy (0.05) < r.targetEnergy (0.5));
    CHECK (r.targetEnergy (0.5) < r.targetEnergy (0.98));
    CHECK (r.targetEnergy (0.98) > 0.75);

    const auto x = parseSessionRequest ("an hour of house, no techno and without dubstep");
    CHECK (x.genres == std::vector<std::string> { "house" });
    CHECK (std::find (x.excludedGenres.begin(), x.excludedGenres.end(), "techno") != x.excludedGenres.end());
    CHECK (std::find (x.excludedGenres.begin(), x.excludedGenres.end(), "dubstep") != x.excludedGenres.end());
    CHECK (x.describe().find ("no ") != std::string::npos);
}

TEST_CASE ("exclusions, favourites and familiar tracks shape the choice", "[brain][prefs]")
{
    std::vector<Candidate> lib;
    for (int i = 1; i <= 8; ++i)
        lib.push_back (makeTrack (i, 124.0, key (9, true), 0.5, i <= 4 ? "house" : "techno", "Artist " + std::to_string (i)));

    SessionRequest r;
    r.excludedGenres = { "techno" };
    r.excludedArtists = { "artist 2" };
    r.excludedTrackIds = { 3 };
    TrackSelector sel (r, 7);
    SelectionContext ctx;
    const auto all = sel.rank (lib, ctx, 10);
    REQUIRE_FALSE (all.empty());
    for (const auto& c : all)
    {
        CHECK (c.trackId != 2);
        CHECK (c.trackId != 3);
        CHECK (c.trackId <= 4);   // no techno, even when relaxing
    }
    // Exclusions also hold when only excluded tracks are left.
    ctx.played = { 1, 4 };
    CHECK (sel.rank (lib, ctx, 10).empty());

    // Favourites and "familiar first".
    SessionRequest f;
    f.favouriteTrackIds = { 6 };
    TrackSelector fav (f, 7);
    const auto favChoice = fav.rank (lib, SelectionContext {}, 1);
    REQUIRE (favChoice.size() == 1);
    CHECK (favChoice[0].trackId == 6);
    CHECK (favChoice[0].explanation().find ("favourites") != std::string::npos);

    lib[6].playCount = 12;   // track 7 is a crowd favourite
    SessionRequest fam;
    fam.familiarFirst = true;
    TrackSelector familiar (fam, 7);
    const auto famChoice = familiar.rank (lib, SelectionContext {}, 1);
    REQUIRE (famChoice.size() == 1);
    CHECK (famChoice[0].trackId == 7);
}

TEST_CASE ("feedback teaches the AI the user's taste", "[brain][prefs]")
{
    std::vector<Candidate> lib;
    lib.push_back (makeTrack (1, 124.0, key (9, true), 0.5, "house", "Sunny"));
    lib.push_back (makeTrack (2, 124.0, key (9, true), 0.5, "house", "Sunny"));
    lib.push_back (makeTrack (3, 124.0, key (9, true), 0.5, "house", "Gloomy"));
    lib.push_back (makeTrack (4, 124.0, key (9, true), 0.5, "house", "Gloomy"));

    PreferenceModel m;
    CHECK (m.empty());
    m.learn ({ { "like", "track", 1, {} }, { "skip", "track", 3, {} }, { "dislike", "track", 3, {} },
               { "transition_good", "transition", 10, toString (TransitionTechnique::filterFade) },
               { "transition_good", "transition", 11, toString (TransitionTechnique::filterFade) },
               { "transition_bad", "transition", 12, toString (TransitionTechnique::quickCut) } },
             lib);
    CHECK (m.signals() == 6);
    CHECK (m.affinity (lib[0]).value > 0.5);
    CHECK (m.affinity (lib[1]).value > 0.1);    // same artist as a liked track
    CHECK (m.affinity (lib[2]).value < -0.5);
    CHECK (m.affinity (lib[3]).value < 0.0);    // same artist as a disliked track
    CHECK (m.affinity (lib[1]).value > m.affinity (lib[3]).value);
    CHECK (m.techniqueBias (TransitionTechnique::filterFade) > 0.5);
    CHECK (m.techniqueBias (TransitionTechnique::quickCut) < 0.0);
    CHECK (m.describe().find ("filter fades") != std::string::npos);

    // The selector now prefers the liked artist's other track over the disliked artist's.
    SelectionContext ctx;
    ctx.played = { 1, 3 };
    TrackSelector sel (SessionRequest {}, 3);
    sel.setPreferences (m);
    const auto choice = sel.rank (lib, ctx, 2);
    REQUIRE (choice.size() == 2);
    CHECK (choice[0].trackId == 2);
    CHECK (choice[0].explanation().find ("Sunny") != std::string::npos);

    // Liked techniques win close calls in the planner.
    const auto a = makeTrack (20, 124.0, key (9, true), 0.6);
    const auto b = makeTrack (21, 124.0, key (2, false), 0.6);   // key clash: filter fade vs blend is close
    TransitionRequest req;
    req.from = &a;
    req.to = &b;
    req.fromPosition = 30.0;
    const auto plain = planTransition (req);
    req.techniqueBias[static_cast<std::size_t> (plain.technique)] = -1.0;
    const auto nudged = planTransition (req);
    REQUIRE (plain.ok());
    REQUIRE (nudged.ok());
    CHECK (nudged.score <= plain.score);
}

TEST_CASE ("the set planner plans, edits, re-plans and exports a whole set", "[brain][planner]")
{
    std::vector<Candidate> lib;
    for (int i = 1; i <= 45; ++i)
    {
        auto c = makeTrack (i, 120.0 + (i % 5), key (i % 12, i % 2 == 0), 0.2 + 0.016 * i, i % 3 == 0 ? "pop" : "bollywood",
                            "Artist " + std::to_string (i % 9));
        c.playCount = (i >= 10 && i <= 13) || i == 19 ? 10 : 0;   // a few well-known tracks
        lib.push_back (std::move (c));
    }
    lib.push_back (makeTrack (99, 124.0, key (9, true), 0.6, "techno"));

    const auto request = parseSessionRequest ("Create a 90-minute Bollywood and commercial music set for a house party. Start with "
                                              "familiar songs, increase the energy gradually and finish with high-energy dance tracks.");
    SetPlanner planner (request, 11);
    auto plan = planner.plan (lib);
    REQUIRE (plan.entries.size() >= 10);
    CHECK (plan.totalMinutes == Approx (90.0).margin (6.0));
    CHECK (plan.targetMinutes == Approx (90.0));
    // No repeats, no techno, energy rises from start to finish, familiar tracks open.
    auto ids = plan.trackIds();
    auto sorted = ids;
    std::sort (sorted.begin(), sorted.end());
    CHECK (std::adjacent_find (sorted.begin(), sorted.end()) == sorted.end());
    CHECK (std::find (ids.begin(), ids.end(), 99) == ids.end());
    const auto n = plan.entries.size();
    double early = 0.0, late = 0.0;
    for (std::size_t i = 0; i < 3; ++i)
    {
        early += plan.entries[i].energy;
        late += plan.entries[n - 1 - i].energy;
    }
    CHECK (late > early + 0.3);
    CHECK (plan.entries[0].startMinutes == Approx (0.0));
    CHECK (plan.entries[1].startMinutes > 0.0);
    int familiarEarly = 0;
    for (std::size_t i = 0; i < 3; ++i)
        familiarEarly += lib[static_cast<std::size_t> (plan.entries[i].trackId - 1)].playCount > 0 ? 1 : 0;
    CHECK (familiarEarly >= 2);
    CHECK_FALSE (plan.entries[0].reason.empty());

    // Lock the 6th track, remove the 3rd, re-plan everything after the first 2.
    plan.entries[5].locked = true;
    const auto lockedId = plan.entries[5].trackId;
    const auto removedId = plan.entries[2].trackId;
    const auto replanned = planner.replan (plan, 2, lib, { removedId });
    REQUIRE (replanned.entries.size() >= 10);
    CHECK (replanned.entries[0].trackId == plan.entries[0].trackId);
    CHECK (replanned.entries[1].trackId == plan.entries[1].trackId);
    const auto rids = replanned.trackIds();
    CHECK (std::find (rids.begin(), rids.end(), removedId) == rids.end());
    const auto lockedAt = std::find (rids.begin(), rids.end(), lockedId);
    REQUIRE (lockedAt != rids.end());
    CHECK (std::abs (std::distance (rids.begin(), lockedAt) - 5) <= 2);

    // Manual edits and retiming.
    auto edited = replanned;
    const auto firstId = edited.entries[0].trackId;
    moveEntry (edited, 0, 3);
    CHECK (edited.entries[3].trackId == firstId);
    removeEntry (edited, 3);
    planner.retime (edited, lib);
    CHECK (edited.entries[0].startMinutes == Approx (0.0));
    CHECK (edited.totalMinutes < replanned.totalMinutes);

    // Export.
    const auto m3u = toM3u (plan, [] (std::int64_t id) { return "C:\\Music\\track" + std::to_string (id) + ".mp3"; },
                            [] (std::int64_t id) { return "Artist - Track " + std::to_string (id); });
    CHECK (m3u.rfind ("#EXTM3U\n", 0) == 0);
    CHECK (std::count (m3u.begin(), m3u.end(), '\n') == static_cast<std::ptrdiff_t> (1 + 2 * plan.entries.size()));
    const auto text = toText (plan, {});
    CHECK (text.find ("Total") != std::string::npos);

    // A request the library cannot fill explains itself.
    SetPlanner tiny (parseSessionRequest ("3 hours of techno"), 2);
    const auto small = tiny.plan (lib);
    REQUIRE_FALSE (small.notes.empty());
    CHECK (small.totalMinutes < 180.0);
}

TEST_CASE ("performance: choosing and planning stay fast with a large library", "[brain][perf]")
{
    // A large library: 3000 analysed tracks sharing a few analyses (memory stays small).
    std::vector<Candidate> templates;
    for (int i = 0; i < 24; ++i)
        templates.push_back (makeTrack (i + 1, 118.0 + i % 12, key (i % 12, i % 2 == 0), 0.3 + 0.025 * i,
                                        i % 3 == 0 ? "house" : i % 3 == 1 ? "techno" : "pop"));
    std::vector<Candidate> lib;
    for (int i = 0; i < 3000; ++i)
    {
        auto c = templates[static_cast<std::size_t> (i % 24)];
        c.id = i + 1;
        c.artist = "Artist " + std::to_string (i % 400);
        lib.push_back (std::move (c));
    }
    TrackSelector sel (parseSessionRequest ("2 hours of house and techno, build up"), 5);
    SelectionContext ctx;
    ctx.current = &lib[0];
    ctx.sessionProgress = 0.4;
    const auto t0 = std::chrono::steady_clock::now();
    const auto choices = sel.rank (lib, ctx, 6);
    const auto rankMs = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count();
    REQUIRE (choices.size() == 6);

    SetPlanner planner (parseSessionRequest ("2 hours of house and techno, build up"), 5);
    const auto t1 = std::chrono::steady_clock::now();
    const auto plan = planner.plan (std::vector<Candidate> (lib.begin(), lib.begin() + 1500));
    const auto planMs = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t1).count();
    REQUIRE (plan.entries.size() > 20);
    WARN ("rank 3000 tracks: " << rankMs << " ms; plan a 2-hour set from 1500 tracks: " << planMs << " ms");
    // Generous limits so slow CI machines and debug builds pass; real numbers are printed above.
    CHECK (rankMs < 1500.0);
    CHECK (planMs < 30000.0);
}
