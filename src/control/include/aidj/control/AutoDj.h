#pragma once
// The Autopilot / Co-pilot controller (spec Part 10): runs a DJ session on two decks.
//
//   choose next track (brain::TrackSelector) -> preload it on the free deck
//   -> plan the transition (brain::TransitionPlanner) -> hand the engine a validated script
//   -> the engine performs the mix on its own -> tidy up, record history, repeat.
//
// The audio engine never waits for this class: scripts are anchored to deck positions, so a
// late tick() only delays bookkeeping, never the music. Safety nets: if a track ends with no
// transition armed the next one starts immediately; Emergency stop fades the master out.
// Message-thread object; call tick() regularly (the app does so ~20 times a second).

#include "aidj/brain/TrackSelector.h"
#include "aidj/brain/TransitionPlanner.h"
#include "aidj/control/DeckController.h"

#include <array>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace aidj::control
{

enum class DjMode { autopilot, copilot };

/** How much the AI does in Co-pilot (spec 10.2 "configurable levels of automation"). */
enum class CopilotLevel
{
    suggest,          // recommends the next track and the transition; you load and mix
    prepare,          // also loads it on the free deck, cued at the entry point and tempo-matched; you mix
    mixOnApproval     // also performs the planned transition once you approve it
};

[[nodiscard]] const char* toString (DjMode mode) noexcept;

/** Analysed, playable library tracks as the AI sees them (`onlyTracks` empty = all). */
[[nodiscard]] std::vector<brain::Candidate> loadCandidates (data::LibraryDatabase& db, const std::vector<std::int64_t>& onlyTracks = {});
/** The feedback model built from everything stored in the database. */
[[nodiscard]] brain::PreferenceModel learnPreferences (data::LibraryDatabase& db, const std::vector<brain::Candidate>& library);
[[nodiscard]] const char* toString (CopilotLevel level) noexcept;

struct AutoDjStatus
{
    enum class Phase
    {
        idle,              // no session
        starting,          // loading the opening track
        playing,           // current track playing, next not yet ready
        awaitingApproval,  // co-pilot: next track suggested, waiting for the user
        armed,             // next track loaded and the transition handed to the engine
        mixing,            // transition in progress
        finishing,         // session time is up: last track playing out
        stopped,           // stopped by the user / emergency stop
        error
    };

    Phase phase = Phase::idle;
    DjMode mode = DjMode::autopilot;
    CopilotLevel copilotLevel = CopilotLevel::mixOnApproval;
    std::string message;               // last notable event, plain English
    std::string request;               // parsed request summary
    double sessionSeconds = 0.0;       // time since the session started
    double sessionTargetSeconds = 0.0;
    int currentDeck = -1;
    std::int64_t currentId = 0;
    std::string currentTitle;
    std::int64_t nextId = 0;
    std::string nextTitle;
    std::string nextReason;            // why the AI picked it
    double nextScore = 0.0;
    std::vector<brain::Choice> alternatives;   // other candidates (co-pilot / swap)
    std::string transitionSummary;     // e.g. "16-bar bass-swap blend at 5:12"
    std::vector<std::string> transitionReasons;
    double secondsUntilTransition = -1.0;   // < 0 = not planned
    int tracksPlayed = 0;
    int transitionsDone = 0;
    std::int64_t sessionId = 0;
    std::string learning;              // what the feedback model has learned, plain English
    int queued = 0;                    // tracks left in the planned set
};

[[nodiscard]] const char* toString (AutoDjStatus::Phase phase) noexcept;

class AutoDj
{
public:
    AutoDj (audio::AudioEngine& engine, data::LibraryDatabase& db, TrackLoadService& loader,
            std::array<DeckController*, 2> decks);
    ~AutoDj();

    /** Starts a session. `onlyTracks` limits the AI to those tracks (a playlist); empty = whole
        library. A deck that is already playing is taken over without interrupting it.
        Returns an error text (empty = started). */
    std::string start (const brain::SessionRequest& request, DjMode mode = DjMode::autopilot, std::uint64_t seed = 0,
                       std::vector<std::int64_t> onlyTracks = {}, std::vector<std::int64_t> plannedOrder = {});
    /** The planned order to follow (a set from the Set Planner). The AI plays these in order,
        skipping any that cannot be played, and chooses by itself once the queue is empty
        (a "dynamic queue": it can be edited at any time during the session). */
    void setQueue (std::vector<std::int64_t> trackIds);
    [[nodiscard]] const std::vector<std::int64_t>& queue() const noexcept { return queue_; }
    /** Switches between Autopilot and Co-pilot during a session without touching the audio
        (spec 10: "switch modes without restarting the session"). */
    void setMode (DjMode mode);
    void setCopilotLevel (CopilotLevel level);
    /** Ends the session; the current track keeps playing unless `stopMusic`. */
    void stop (bool stopMusic = false);
    /** Cancels any transition and fades the master out within a second (spec: emergency stop). */
    void emergencyStop();

    /** Pick a different next track (the AI's choice is rejected and remembered as feedback). */
    void skipNext();
    /** Mix into the next track at the next bar. */
    void mixNow();
    /** Keep the current track longer: postpone the transition by 32 bars where possible. */
    void extend();
    /** Changes the session request mid-set (e.g. "more energy"); the next choice and its
        transition are re-planned unless the mix has already started. */
    void updateRequest (const brain::SessionRequest& request);
    /** Co-pilot: accept the suggestion (0) or choose one of the alternatives by track id. */
    void approveNext (std::int64_t trackId = 0);
    /** Thumbs up / down for the track that is playing now (spec Part 9 feedback). */
    void rateCurrent (bool like);
    /** "Not this one": records a skip for the current track and mixes into the next now. */
    void skipCurrent();
    /** Thumbs up / down for the last finished transition (its technique is learned). */
    void rateLastTransition (bool good);
    /** Scoring weights for compatibility (Settings > AI DJ). Applies from the next choice. */
    void setWeights (const brain::CompatibilityWeights& w);
    [[nodiscard]] const brain::CompatibilityWeights& weights() const noexcept { return weights_; }
    /** Re-reads feedback from the database and rebuilds the preference model. */
    void relearn();
    [[nodiscard]] const brain::PreferenceModel& preferences() const noexcept { return prefs; }

    /** Re-reads the library (after a scan / analysis). */
    void refreshLibrary();
    /** Marks the library as changed; it is re-read before the next choice. Cheap. */
    void markLibraryChanged() noexcept { libraryDirty = true; }

    /** Advances the state machine. Call from the message thread every ~50 ms. */
    void tick();

    [[nodiscard]] const AutoDjStatus& status() const noexcept { return state; }
    [[nodiscard]] bool active() const noexcept;

    /** Decode synchronously (tools / tests). The app uses background decoding. */
    void setSynchronousLoading (bool on) noexcept { synchronous = on; }

    std::function<void()> onChange;    // status changed (message thread)

private:
    struct Planned;
    [[nodiscard]] const brain::Candidate* candidate (std::int64_t id) const;
    [[nodiscard]] double sessionSeconds() const;
    void chooseNext();
    void loadNext();
    void adoptManualTransition (int newDeck);
    [[nodiscard]] bool aiMixes() const noexcept;
    [[nodiscard]] bool aiLoads() const noexcept;
    void armTransition (bool mixNowRequested, double notBefore = -1.0, bool perform = false);
    void cancelTransition (const char* status);
    void finishTransition();
    void startOnDeck (int deck, bool immediate);
    void resetDeckMixer (int deck);
    void loadOnto (int deck, std::int64_t id, std::function<void (const std::string&)> done);
    void setMessage (std::string text);
    void changed();
    void makeSelector (std::uint64_t seed);
    [[nodiscard]] std::optional<brain::Choice> takeFromQueue (const brain::SelectionContext& ctx);

    audio::AudioEngine& engine;
    data::LibraryDatabase& db;
    TrackLoadService& loader;
    std::array<DeckController*, 2> decks;

    AutoDjStatus state;
    std::optional<brain::TrackSelector> selector;
    brain::PreferenceModel prefs;
    brain::CompatibilityWeights weights_;
    std::int64_t lastTransitionId = 0;
    std::uint64_t cancelledScriptId = 0;
    std::vector<std::int64_t> queue_;
    bool pendingMixNow = false, pendingPerform = false;
    brain::SessionRequest request;
    std::vector<brain::Candidate> library;
    std::vector<std::int64_t> played, rejected, sourceIds;
    std::vector<std::string> recentArtists;
    std::optional<brain::Choice> next;
    bool nextLoaded = false, nextLoading = false, approved = false;
    std::unique_ptr<Planned> plan;
    std::uint64_t startFrame = 0;
    double sampleRate = 0.0;
    std::uint64_t nextScriptId = 1000;
    std::int64_t currentSessionTrack = 0;
    int loadFailures = 0;
    double plannedFromRatio = 1.0;
    bool takeoverNoticed = false;
    bool synchronous = false;
    bool libraryDirty = false;
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);
};

} // namespace aidj::control
