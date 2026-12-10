#include "aidj/control/DeckController.h"

#include "aidj/control/StreamCache.h"

#include "aidj/core/MixerMath.h"

#include <algorithm>
#include <cmath>

namespace aidj::control
{

using core::CommandType;

DeckController::DeckController (int deckIndex, audio::AudioEngine& e, data::LibraryDatabase& database, TrackLoadService& l)
    : deck (deckIndex), engine (e), db (database), loader (l)
{
}

core::CommandError DeckController::post (CommandType type, double value, double value2)
{
    return engine.post ({ type, deck, value, value2 });
}

void DeckController::loadTrack (std::int64_t trackId, std::function<void (const juce::String&)> onDone)
{
    const auto rec = db.track (trackId);
    if (! rec)
    {
        if (onDone)
            onDone ("Track not found in the library");
        return;
    }
    if (engine.snapshot (deck).playing)
    {
        if (onDone)
            onDone ("Deck is playing: stop it before loading another track");
        return;
    }
    loadingId = trackId;
    const juce::File file (juce::String (rec->filePath));
    loader.decodeAsync (file, [this, trackId, file, onDone, alive = std::weak_ptr<bool> (alive)] (const audio::DecodeResult& r)
    {
        if (alive.expired() || loadingId != trackId)
            return;   // controller gone or another load superseded this one
        loadingId = 0;
        if (! r.ok())
        {
            if (! isStreamCacheFile (file) || file.existsAsFile())
                db.setStatus (trackId, file.existsAsFile() ? data::TrackStatus::unreadable : data::TrackStatus::missing);
            if (onDone)
                onDone (r.error);
            return;
        }
        applyTrack (trackId, r.track);
        if (onDone)
            onDone ({});
    });
}

juce::String DeckController::loadDecoded (std::int64_t trackId, std::shared_ptr<const audio::DecodedTrack> decoded)
{
    if (decoded == nullptr)
        return "Track is not decoded";
    loadingId = 0;
    applyTrack (trackId, std::move (decoded));
    return {};
}

void DeckController::applyTrack (std::int64_t id, std::shared_ptr<const audio::DecodedTrack> decoded)
{
    if (const auto err = engine.loadTrack (deck, std::move (decoded)); err != core::CommandError::none)
        return;
    currentId = id;
    record = db.track (id);
    pendingLoopIn = -1.0;
    refreshAnalysis();
    post (CommandType::setTempo, core::tempoRatioFromPercent (tempoPct));
    if (mainCue > 0.0)
        post (CommandType::seek, mainCue);
}

void DeckController::refreshAnalysis()
{
    if (currentId == 0)
        return;
    record = db.track (currentId);
    if (auto a = db.analysis (currentId); a && a->status == core::AnalysisStatus::done)
        trackAnalysis = std::make_shared<const core::TrackAnalysis> (std::move (*a));
    else
        trackAnalysis.reset();

    mainCue = 0.0;
    hotCues.fill (std::nullopt);
    for (const auto& c : db.cuePoints (currentId))
    {
        if (c.slot == 0)
            mainCue = c.time;
        else if (c.slot >= 1 && c.slot <= kNumHotCues)
            hotCues[static_cast<std::size_t> (c.slot - 1)] = c.time;
    }
    // Default cue: first downbeat (the first real beat), so "play" starts on the music.
    if (mainCue == 0.0 && trackAnalysis && trackAnalysis->hasBeatgrid())
        mainCue = std::max (0.0, trackAnalysis->firstDownbeat);
    sendBeatgrid();
}

void DeckController::scaleBpm (double factor)
{
    if (currentId == 0 || trackAnalysis == nullptr || trackAnalysis->bpm <= 0.0 || factor <= 0.0)
        return;
    auto c = db.correction (currentId);
    c.bpm = trackAnalysis->bpm * factor;
    c.firstDownbeat = trackAnalysis->firstDownbeat;
    db.saveCorrection (currentId, c);
    refreshAnalysis();
}

void DeckController::setDownbeatAt (double time)
{
    if (currentId == 0 || trackAnalysis == nullptr || trackAnalysis->bpm <= 0.0)
        return;
    auto c = db.correction (currentId);
    c.bpm = trackAnalysis->bpm;
    c.firstDownbeat = std::max (0.0, trackAnalysis->nearestBeat (time));
    db.saveCorrection (currentId, c);
    refreshAnalysis();
}

void DeckController::shiftGrid (double seconds)
{
    if (currentId == 0 || trackAnalysis == nullptr || trackAnalysis->bpm <= 0.0)
        return;
    auto c = db.correction (currentId);
    c.bpm = trackAnalysis->bpm;
    const auto bar = 60.0 / trackAnalysis->bpm * std::max (1, trackAnalysis->beatsPerBar);
    auto anchor = trackAnalysis->firstDownbeat + seconds;
    if (anchor < 0.0)
        anchor += bar;
    c.firstDownbeat = anchor;
    db.saveCorrection (currentId, c);
    refreshAnalysis();
}

void DeckController::resetGrid()
{
    if (currentId == 0)
        return;
    auto c = db.correction (currentId);
    c.bpm.reset();
    c.firstDownbeat.reset();
    if (c.empty())
        db.clearCorrection (currentId);
    else
        db.saveCorrection (currentId, c);
    refreshAnalysis();
}

void DeckController::sendBeatgrid()
{
    if (trackAnalysis && trackAnalysis->bpm > 0.0)
        post (CommandType::setBeatgrid, trackAnalysis->bpm, trackAnalysis->firstDownbeat);
    else
        post (CommandType::setBeatgrid, 0.0, 0.0);
}

void DeckController::eject()
{
    if (engine.snapshot (deck).playing)
        return;
    post (CommandType::unloadTrack);
    currentId = 0;
    record.reset();
    trackAnalysis.reset();
}

double DeckController::bpm() const noexcept
{
    return trackAnalysis ? trackAnalysis->bpm : 0.0;
}

double DeckController::beatSeconds() const noexcept
{
    const auto b = bpm();
    return b > 0.0 ? 60.0 / b : 0.5;
}

double DeckController::quantise (double t) const
{
    return trackAnalysis && trackAnalysis->hasBeatgrid() ? trackAnalysis->nearestBeat (t) : t;
}

void DeckController::playPause()
{
    if (engine.snapshot (deck).playing)
        pause();
    else
        play();
}

void DeckController::play()
{
    if (post (CommandType::play) == core::CommandError::none && currentId != 0)
    {
        // Count a play once per load, when playback actually starts.
        if (record && record->id == currentId && engine.snapshot (deck).positionSeconds < 1.0)
            db.markPlayed (currentId);
    }
}

void DeckController::pause() { post (CommandType::pause); }

void DeckController::cue()
{
    const auto s = engine.snapshot (deck);
    if (! s.loaded)
        return;
    if (s.playing)
    {
        post (CommandType::pause);
        post (CommandType::seek, mainCue);
    }
    else
    {
        mainCue = quantise (s.positionSeconds);
        if (currentId != 0)
            db.setCuePoint (currentId, { 0, mainCue, "" });
        post (CommandType::seek, mainCue);
    }
}

void DeckController::seek (double seconds)
{
    const auto s = engine.snapshot (deck);
    post (CommandType::seek, std::clamp (seconds, 0.0, s.lengthSeconds));
}

void DeckController::triggerHotCue (int slot)
{
    if (slot < 1 || slot > kNumHotCues || currentId == 0)
        return;
    auto& cueSlot = hotCues[static_cast<std::size_t> (slot - 1)];
    if (! cueSlot)
    {
        cueSlot = quantise (engine.snapshot (deck).positionSeconds);
        db.setCuePoint (currentId, { slot, *cueSlot, "" });
    }
    else
        post (CommandType::seek, *cueSlot);
}

void DeckController::deleteHotCue (int slot)
{
    if (slot < 1 || slot > kNumHotCues || currentId == 0)
        return;
    hotCues[static_cast<std::size_t> (slot - 1)].reset();
    db.removeCuePoint (currentId, slot);
}

std::optional<double> DeckController::hotCue (int slot) const
{
    if (slot < 1 || slot > kNumHotCues)
        return std::nullopt;
    return hotCues[static_cast<std::size_t> (slot - 1)];
}

void DeckController::beatLoop (double beats)
{
    const auto s = engine.snapshot (deck);
    if (! s.loaded)
        return;
    double start = s.positionSeconds;
    if (trackAnalysis && trackAnalysis->hasBeatgrid())
    {
        // Start on the beat we are in (not the nearest, which may be ahead).
        const auto& b = trackAnalysis->beats;
        auto it = std::upper_bound (b.begin(), b.end(), start + 0.02);
        if (it != b.begin())
            start = *(it - 1);
    }
    const auto end = std::min (s.lengthSeconds, start + beats * beatSeconds());
    post (CommandType::setLoop, start, end);
}

void DeckController::loopIn()
{
    pendingLoopIn = quantise (engine.snapshot (deck).positionSeconds);
}

void DeckController::loopOut()
{
    const auto s = engine.snapshot (deck);
    if (pendingLoopIn < 0.0)
        return;
    const auto out = quantise (s.positionSeconds);
    if (out > pendingLoopIn + 0.05)
        post (CommandType::setLoop, pendingLoopIn, out);
    pendingLoopIn = -1.0;
}

void DeckController::exitLoop() { post (CommandType::clearLoop); }

void DeckController::halveLoop()
{
    const auto s = engine.snapshot (deck);
    if (s.looping && s.loopEnd - s.loopStart > 0.02)
        post (CommandType::setLoop, s.loopStart, s.loopStart + 0.5 * (s.loopEnd - s.loopStart));
}

void DeckController::doubleLoop()
{
    const auto s = engine.snapshot (deck);
    if (s.looping)
        post (CommandType::setLoop, s.loopStart, std::min (s.lengthSeconds, s.loopStart + 2.0 * (s.loopEnd - s.loopStart)));
}

void DeckController::beatJump (double beats)
{
    const auto s = engine.snapshot (deck);
    if (s.loaded)
        seek (s.positionSeconds + beats * beatSeconds());
}

void DeckController::setTempoPercent (double percent)
{
    tempoPct = std::clamp (percent, -50.0, 100.0);
    post (CommandType::setTempo, std::clamp (core::tempoRatioFromPercent (tempoPct), core::EngineLimits::kMinTempo,
                                             core::EngineLimits::kMaxTempo));
}

void DeckController::setKeyLock (bool on) { post (CommandType::setKeyLock, on ? 1.0 : 0.0); }

void DeckController::sync (int masterDeck, bool lock)
{
    post (CommandType::syncTo, masterDeck, lock ? 1.0 : 0.0);
}

void DeckController::syncOff() { post (CommandType::syncOff); }
void DeckController::setEq (int band, double gain) { post (CommandType::setEqBand, gain, band); }
void DeckController::setFilter (double value) { post (CommandType::setFilter, value); }
void DeckController::setVolume (double value) { post (CommandType::setVolume, value); }
void DeckController::setTrim (double gain) { post (CommandType::setGain, gain); }
void DeckController::setCue (bool on) { post (CommandType::setCueMonitor, on ? 1.0 : 0.0); }

} // namespace aidj::control
