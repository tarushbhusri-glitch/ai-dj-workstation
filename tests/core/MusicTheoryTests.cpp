#include "aidj/core/Automation.h"
#include "aidj/core/MixerMath.h"
#include "aidj/core/MusicProfile.h"
#include "aidj/core/MusicalKey.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

using namespace aidj::core;
using Catch::Matchers::WithinAbs;

TEST_CASE ("Camelot notation round-trips for all 24 keys", "[core][key]")
{
    for (int i = 0; i < 24; ++i)
    {
        const auto k = MusicalKey::fromIndex (i);
        const auto parsed = parseKey (k.camelot());
        REQUIRE (parsed.has_value());
        REQUIRE (*parsed == k);
        REQUIRE (parseKey (k.name()) == k);
        REQUIRE (parseKey (k.shortName()) == k);
    }
    REQUIRE (MusicalKey { 9, true }.camelot() == "8A");   // A minor
    REQUIRE (MusicalKey { 0, false }.camelot() == "8B");  // C major
    REQUIRE (MusicalKey { 6, false }.name() == "F# major");
    REQUIRE (MusicalKey { 10, true }.name() == "Bb minor");
}

TEST_CASE ("Key parsing accepts common tag spellings", "[core][key]")
{
    REQUIRE (parseKey ("Am") == MusicalKey { 9, true });
    REQUIRE (parseKey ("a minor") == MusicalKey { 9, true });
    REQUIRE (parseKey ("F#m") == MusicalKey { 6, true });
    REQUIRE (parseKey ("Gbm") == MusicalKey { 6, true });
    REQUIRE (parseKey ("Bbmaj") == MusicalKey { 10, false });
    REQUIRE (parseKey ("12b") == MusicalKey { 4, false });   // E major
    REQUIRE (parseKey ("1m") == MusicalKey::fromCamelot (8, true));   // Open Key 1m = A minor
    REQUIRE_FALSE (parseKey ("").has_value());
    REQUIRE_FALSE (parseKey ("H").has_value());
    REQUIRE_FALSE (parseKey ("13A").has_value());
}

TEST_CASE ("Harmonic compatibility follows the Camelot wheel", "[core][key]")
{
    const auto am = MusicalKey { 9, true };    // 8A
    REQUIRE (harmonicCompatibility (am, am) == 1.0);
    REQUIRE (harmonicCompatibility (am, MusicalKey::fromCamelot (9, true)) == 0.9);
    REQUIRE (harmonicCompatibility (am, MusicalKey::fromCamelot (7, true)) == 0.9);
    REQUIRE (harmonicCompatibility (am, MusicalKey::fromCamelot (8, false)) == 0.9);   // relative major (C)
    REQUIRE (harmonicCompatibility (am, MusicalKey::fromCamelot (10, true)) == 0.6);
    REQUIRE (harmonicCompatibility (am, MusicalKey::fromCamelot (2, true)) < 0.2);     // opposite side
    REQUIRE (harmonicCompatibility (MusicalKey::fromCamelot (12, true), MusicalKey::fromCamelot (1, true)) == 0.9);   // wraps
    // Pitch moves with tempo when key lock is off: +6 % is about one semitone.
    REQUIRE (keyAtTempo (am, 1.06) == MusicalKey { 10, true });
    REQUIRE (keyAtTempo (am, 1.02) == am);
}

TEST_CASE ("EQ knob law and filter law", "[core][mixer]")
{
    REQUIRE (eqKnobToGain (0.0) == 0.0);
    REQUIRE_THAT (eqKnobToGain (0.5), WithinAbs (1.0, 1e-12));
    REQUIRE_THAT (eqKnobToGain (1.0), WithinAbs (1.9953, 1e-3));
    for (double k : { 0.1, 0.3, 0.5, 0.7, 0.9, 1.0 })
        REQUIRE_THAT (eqGainToKnob (eqKnobToGain (k)), WithinAbs (k, 1e-9));
    const auto hp = filterKnobToCutoffs (1.0, 44100.0);
    REQUIRE (hp.highPassActive);
    REQUIRE_THAT (hp.highPassHz, WithinAbs (10000.0, 1.0));
    REQUIRE (tempoRatioFromPercent (8.0) == 1.08);
}

TEST_CASE ("Ramps interpolate with shapes and clamp at the ends", "[core][automation]")
{
    Ramp r { 0, 10.0, 20.0, 0, RampTarget::volume, 1.0, 0.0, RampShape::linear };
    REQUIRE (evaluateRamp (r, 5.0) == 1.0);
    REQUIRE_THAT (evaluateRamp (r, 15.0), WithinAbs (0.5, 1e-12));
    REQUIRE (evaluateRamp (r, 25.0) == 0.0);
    r.shape = RampShape::sCurve;
    REQUIRE_THAT (evaluateRamp (r, 15.0), WithinAbs (0.5, 1e-12));
    REQUIRE (evaluateRamp (r, 12.0) > 0.85);
    r.shape = RampShape::easeIn;
    REQUIRE_THAT (evaluateRamp (r, 15.0), WithinAbs (0.75, 1e-12));

    REQUIRE (commandOverridesRamp ({ CommandType::setVolume, 0, 0.5 }, { 0, 0, 1, 0, RampTarget::volume, 0, 1 }));
    REQUIRE_FALSE (commandOverridesRamp ({ CommandType::setVolume, 1, 0.5 }, { 0, 0, 1, 0, RampTarget::volume, 0, 1 }));
    REQUIRE (commandOverridesRamp ({ CommandType::setEqBand, 1, 0.5, 2.0 }, { 0, 0, 1, 1, RampTarget::eqHigh, 0, 1 }));
    REQUIRE_FALSE (commandOverridesRamp ({ CommandType::setEqBand, 1, 0.5, 0.0 }, { 0, 0, 1, 1, RampTarget::eqHigh, 0, 1 }));
    REQUIRE (commandOverridesRamp ({ CommandType::setCrossfader, -1, 0.5 }, { 0, 0, 1, 0, RampTarget::crossfader, 0, 1 }));
}

TEST_CASE ("Script validation", "[core][automation]")
{
    const EngineLimits limits;
    AutomationScript ok;
    ok.commands.push_back ({ 0, 10.0, { CommandType::play, 1 } });
    ok.ramps.push_back ({ 0, 10.0, 20.0, 1, RampTarget::eqLow, 0.0, 1.0 });
    REQUIRE (validateScript (ok, limits).empty());

    AutomationScript load;
    load.commands.push_back ({ 0, 1.0, { CommandType::loadTrack, 1 } });
    REQUIRE_FALSE (validateScript (load, limits).empty());

    AutomationScript badValue;
    badValue.commands.push_back ({ 0, 1.0, { CommandType::setTempo, 1, 5.0 } });
    REQUIRE_FALSE (validateScript (badValue, limits).empty());
}

TEST_CASE ("Beat grid helpers and corrections", "[core][profile]")
{
    const auto grid = makeBeatGrid (120.0, 0.25, 10.0);
    REQUIRE (grid.front() == 0.25);
    REQUIRE (grid.size() == 20);

    TrackAnalysis a;
    a.bpm = 119.0;
    a.beats = makeBeatGrid (119.0, 0.0, 60.0);
    a.sections.push_back ({ 0.0, 30.0, SectionLabel::intro, 0.6 });
    a.sections.push_back ({ 30.0, 60.0, SectionLabel::drop, 0.6 });
    a.energyCurve.assign (60, 0.2f);
    a.energyCurve[45] = 0.9f;
    REQUIRE (a.sectionAt (45.0)->label == SectionLabel::drop);
    REQUIRE_THAT (a.energyAt (45.5), WithinAbs (0.9, 1e-6));

    AnalysisCorrection c;
    c.bpm = 120.0;
    c.firstDownbeat = 0.5;
    c.key = MusicalKey { 2, true };
    applyCorrection (a, c, 60.0);
    REQUIRE (a.bpm == 120.0);
    REQUIRE (a.bpmConfidence == 1.0);
    REQUIRE (a.beats.size() == 120);
    REQUIRE_THAT (a.downbeats[1] - a.downbeats[0], WithinAbs (2.0, 1e-9));
    REQUIRE (a.key == MusicalKey { 2, true });
    REQUIRE_THAT (a.barsAfter (a.downbeats[0], 4), WithinAbs (a.downbeats[0] + 8.0, 1e-9));
    REQUIRE (sectionLabelFromString (toString (SectionLabel::buildup)) == SectionLabel::buildup);
}
