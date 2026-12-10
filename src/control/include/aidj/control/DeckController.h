#pragma once
// DJ control layer for one deck (spec 5.4): turns DJ intentions (cue, hot cue, beat loop,
// beat jump, sync, tempo fader) into validated engine commands, using the track's analysis
// (beat grid) and its stored cue points. Message-thread object.

#include "aidj/audio/AudioEngine.h"
#include "aidj/control/TrackLoadService.h"
#include "aidj/data/LibraryDatabase.h"

#include <array>
#include <functional>
#include <memory>
#include <optional>

namespace aidj::control
{

class DeckController
{
public:
    DeckController (int deckIndex, audio::AudioEngine& engine, data::LibraryDatabase& db, TrackLoadService& loader);

    [[nodiscard]] int index() const noexcept { return deck; }

    //== Loading ================================================================
    /** Loads a library track asynchronously; `onDone(error)` runs on the message thread (empty = OK). */
    void loadTrack (std::int64_t trackId, std::function<void (const juce::String&)> onDone = {});
    /** Installs an already decoded track (Autopilot preloading). */
    juce::String loadDecoded (std::int64_t trackId, std::shared_ptr<const audio::DecodedTrack> decoded);
    void eject();

    [[nodiscard]] bool isLoading() const noexcept { return loadingId != 0; }
    [[nodiscard]] std::int64_t trackId() const noexcept { return currentId; }
    [[nodiscard]] const std::optional<data::TrackRecord>& track() const noexcept { return record; }
    [[nodiscard]] std::shared_ptr<const core::TrackAnalysis> analysis() const noexcept { return trackAnalysis; }
    [[nodiscard]] std::shared_ptr<const audio::DecodedTrack> decoded() const noexcept { return engine.trackOnDeck (deck); }
    /** Re-reads analysis and cues from the database (after analysis finishes or the user edits the grid). */
    void refreshAnalysis();

    //== Beat-grid corrections (spec 7.7: users can correct the analysis) ========
    /** Multiplies the BPM (0.5 = halve, 2 = double) keeping the first downbeat. */
    void scaleBpm (double factor);
    /** Makes the beat nearest the playhead (or `time`) the first beat of a bar. */
    void setDownbeatAt (double time);
    /** Shifts the whole grid by `seconds`. */
    void shiftGrid (double seconds);
    /** Removes the user's grid correction (back to the analysed grid). */
    void resetGrid();

    //== Transport ==============================================================
    void playPause();
    void play();
    void pause();
    /** CDJ-style cue: playing -> return to cue point and pause; paused -> set the cue point here. */
    void cue();
    void seek (double seconds);
    [[nodiscard]] double cuePoint() const noexcept { return mainCue; }

    //== Hot cues (MIX-14) ======================================================
    static constexpr int kNumHotCues = 8;
    void triggerHotCue (int slot);   // set if empty, else jump
    void deleteHotCue (int slot);
    [[nodiscard]] std::optional<double> hotCue (int slot) const;

    //== Loops (MIX-15) =========================================================
    /** Loop of `beats` beats from the current beat (quantised to the grid when available). */
    void beatLoop (double beats);
    void loopIn();
    void loopOut();
    void exitLoop();
    void halveLoop();
    void doubleLoop();
    void beatJump (double beats);

    //== Tempo / sync (MIX-04..09) ==============================================
    void setTempoPercent (double percent);     // fader value, e.g. -8 .. +8
    [[nodiscard]] double tempoPercent() const noexcept { return tempoPct; }
    void setTempoRange (double percent) noexcept { tempoRangePct = percent; }
    [[nodiscard]] double tempoRange() const noexcept { return tempoRangePct; }
    void setKeyLock (bool on);
    void sync (int masterDeck, bool lock = true);
    void syncOff();

    //== Mixer shortcuts =========================================================
    void setEq (int band, double gain);
    void setFilter (double value);
    void setVolume (double value);
    void setTrim (double gain);
    void setCue (bool on);

    /** Original BPM (corrected if the user fixed it), 0 if unknown. */
    [[nodiscard]] double bpm() const noexcept;
    /** Beat length in seconds of the original audio (0.5 s if unknown). */
    [[nodiscard]] double beatSeconds() const noexcept;

    core::CommandError post (core::CommandType type, double value = 0.0, double value2 = 0.0);

private:
    void applyTrack (std::int64_t id, std::shared_ptr<const audio::DecodedTrack> decoded);
    void sendBeatgrid();
    [[nodiscard]] double quantise (double t) const;

    int deck;
    audio::AudioEngine& engine;
    data::LibraryDatabase& db;
    TrackLoadService& loader;

    std::int64_t currentId = 0;
    std::int64_t loadingId = 0;
    std::optional<data::TrackRecord> record;
    std::shared_ptr<const core::TrackAnalysis> trackAnalysis;
    double mainCue = 0.0;
    std::array<std::optional<double>, kNumHotCues> hotCues {};
    double pendingLoopIn = -1.0;
    double tempoPct = 0.0;
    double tempoRangePct = 8.0;
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);
};

} // namespace aidj::control
