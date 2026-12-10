#include "aidj/control/AutoDj.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <sstream>

namespace aidj::control
{

using core::CommandType;
using Phase = AutoDjStatus::Phase;

const char* toString (Phase phase) noexcept
{
    switch (phase)
    {
        case Phase::idle: return "idle";
        case Phase::starting: return "starting";
        case Phase::playing: return "playing";
        case Phase::awaitingApproval: return "waiting for your approval";
        case Phase::armed: return "transition planned";
        case Phase::mixing: return "mixing";
        case Phase::finishing: return "finishing";
        case Phase::stopped: return "stopped";
        case Phase::error: return "error";
    }
    return "idle";
}

const char* toString (DjMode mode) noexcept
{
    return mode == DjMode::autopilot ? "Autopilot" : "Co-pilot";
}

const char* toString (CopilotLevel level) noexcept
{
    switch (level)
    {
        case CopilotLevel::suggest: return "suggest only";
        case CopilotLevel::prepare: return "suggest and prepare the deck";
        case CopilotLevel::mixOnApproval: return "mix when I approve";
    }
    return "mix when I approve";
}

struct AutoDj::Planned
{
    brain::TransitionPlan plan;
    std::uint64_t scriptId = 0;
    std::int64_t transitionId = 0;
    int fromDeck = 0, toDeck = 1;
    bool started = false;
};

namespace
{
std::string chosenTitle (const data::TrackRecord& r)
{
    return r.artist.empty() ? r.displayTitle() : r.artist + " - " + r.displayTitle();
}

double steadySeconds()
{
    using namespace std::chrono;
    return duration<double> (steady_clock::now().time_since_epoch()).count();
}
} // namespace

AutoDj::AutoDj (audio::AudioEngine& e, data::LibraryDatabase& d, TrackLoadService& l, std::array<DeckController*, 2> dk)
    : engine (e), db (d), loader (l), decks (dk)
{
}

AutoDj::~AutoDj() = default;

bool AutoDj::active() const noexcept
{
    return state.phase != Phase::idle && state.phase != Phase::stopped && state.phase != Phase::error;
}

void AutoDj::refreshLibrary()
{
    libraryDirty = false;
    library = loadCandidates (db, sourceIds);
}

std::vector<brain::Candidate> loadCandidates (data::LibraryDatabase& db, const std::vector<std::int64_t>& onlyTracks)
{
    auto ids = onlyTracks;
    std::sort (ids.begin(), ids.end());
    std::vector<brain::Candidate> out;
    for (const auto& r : db.tracks())
    {
        if (r.status != data::TrackStatus::ok || r.analysisStatus != core::AnalysisStatus::done)
            continue;
        if (! ids.empty() && ! std::binary_search (ids.begin(), ids.end(), r.id))
            continue;
        auto a = db.analysis (r.id);
        if (! a)
            continue;
        brain::Candidate c;
        c.id = r.id;
        c.title = r.displayTitle();
        c.artist = r.artist;
        c.genre = r.effectiveGenre();
        c.mood = r.mood;
        c.durationSeconds = r.durationSeconds;
        c.rating = r.rating;
        c.playCount = r.playCount;
        c.analysis = std::make_shared<const core::TrackAnalysis> (std::move (*a));
        out.push_back (std::move (c));
    }
    return out;
}

brain::PreferenceModel learnPreferences (data::LibraryDatabase& db, const std::vector<brain::Candidate>& library)
{
    std::vector<brain::FeedbackEvent> events;
    for (const auto& f : db.feedback (2000))
        if (f.targetType == "track")
            events.push_back ({ f.kind, f.targetType, f.targetId, {} });
    for (const auto& t : db.ratedTransitions (500))
        if (t.rating && t.technique != "manual")
            events.push_back ({ *t.rating > 0 ? "transition_good" : "transition_bad", "transition", t.id, t.technique });
    brain::PreferenceModel m;
    m.learn (events, library);
    return m;
}

void AutoDj::relearn()
{
    prefs = learnPreferences (db, library);
    state.learning = prefs.describe();
    if (selector)
        selector->setPreferences (prefs);
}

void AutoDj::setQueue (std::vector<std::int64_t> trackIds)
{
    queue_ = std::move (trackIds);
    state.queued = static_cast<int> (queue_.size());
    if (active() && ! (plan && plan->started) && state.currentDeck >= 0 && state.phase != Phase::starting)
    {
        // Follow the new plan from the next track on.
        cancelTransition ("replanned");
        next.reset();
        nextLoaded = nextLoading = false;
        chooseNext();
    }
    changed();
}

std::optional<brain::Choice> AutoDj::takeFromQueue (const brain::SelectionContext& ctx)
{
    while (! queue_.empty())
    {
        const auto id = queue_.front();
        queue_.erase (queue_.begin());
        state.queued = static_cast<int> (queue_.size());
        const auto* c = candidate (id);
        if (c == nullptr || ! c->analysed() || std::find (played.begin(), played.end(), id) != played.end()
            || std::find (rejected.begin(), rejected.end(), id) != rejected.end() || id == state.currentId)
            continue;
        auto choice = selector->evaluateTrack (*c, ctx);
        choice.reasons.insert (choice.reasons.begin(), "next in your planned set");
        return choice;
    }
    return std::nullopt;
}

void AutoDj::makeSelector (std::uint64_t seed)
{
    selector.emplace (request, seed, weights_);
    selector->setPreferences (prefs);
}

void AutoDj::setWeights (const brain::CompatibilityWeights& w)
{
    weights_ = w;
    if (selector)
        makeSelector (static_cast<std::uint64_t> (state.sessionId) * 7919u + played.size());
}

void AutoDj::rateCurrent (bool like)
{
    if (state.currentId == 0)
        return;
    db.addFeedback (like ? "like" : "dislike", "track", state.currentId);
    relearn();
    setMessage (like ? "Noted: more like this" : "Noted: less like this");
    changed();
}

void AutoDj::skipCurrent()
{
    if (! active() || state.currentId == 0)
        return;
    db.addFeedback ("skip", "track", state.currentId);
    relearn();
    if (plan && plan->started)
        return;   // already mixing out of it
    if (next)
        mixNow();
}

void AutoDj::rateLastTransition (bool good)
{
    if (lastTransitionId == 0)
        return;
    db.rateTransition (lastTransitionId, good ? 1 : -1);
    relearn();
    setMessage (good ? "Noted: good transition" : "Noted: that transition did not work");
    changed();
}

const brain::Candidate* AutoDj::candidate (std::int64_t id) const
{
    for (const auto& c : library)
        if (c.id == id)
            return &c;
    return nullptr;
}

double AutoDj::sessionSeconds() const
{
    if (sampleRate > 0.0)
    {
        const auto m = engine.masterSnapshot();
        return static_cast<double> (m.framesRendered - startFrame) / sampleRate;
    }
    return steadySeconds() - static_cast<double> (startFrame) / 1000.0;
}

void AutoDj::setMessage (std::string text)
{
    state.message = std::move (text);
}

void AutoDj::changed()
{
    if (onChange)
        onChange();
}

bool AutoDj::aiMixes() const noexcept
{
    return state.mode == DjMode::autopilot || state.copilotLevel == CopilotLevel::mixOnApproval;
}

bool AutoDj::aiLoads() const noexcept
{
    return state.mode == DjMode::autopilot || state.copilotLevel != CopilotLevel::suggest;
}

std::string AutoDj::start (const brain::SessionRequest& req, DjMode mode, std::uint64_t seed, std::vector<std::int64_t> onlyTracks,
                           std::vector<std::int64_t> plannedOrder)
{
    if (active())
        stop (false);
    queue_ = std::move (plannedOrder);
    if (! queue_.empty() && ! onlyTracks.empty())
        onlyTracks.insert (onlyTracks.end(), queue_.begin(), queue_.end());
    sourceIds = std::move (onlyTracks);
    std::sort (sourceIds.begin(), sourceIds.end());
    refreshLibrary();
    if (library.empty())
        return sourceIds.empty() ? "No analysed tracks yet. Add music to the library and wait for the analysis to finish."
                                 : "None of the tracks in this playlist has been analysed yet.";

    request = req;
    if (seed == 0)
        seed = static_cast<std::uint64_t> (std::chrono::system_clock::now().time_since_epoch().count());
    relearn();
    makeSelector (seed);
    played.clear();
    rejected.clear();
    recentArtists.clear();
    next.reset();
    plan.reset();
    nextLoaded = nextLoading = approved = false;
    loadFailures = 0;
    const auto level = state.copilotLevel;
    state = {};
    state.mode = mode;
    state.copilotLevel = level;
    state.request = request.describe();
    state.sessionTargetSeconds = request.durationMinutes * 60.0;
    state.queued = static_cast<int> (queue_.size());

    const auto m = engine.masterSnapshot();
    sampleRate = m.sampleRate;
    startFrame = sampleRate > 0.0 ? m.framesRendered : static_cast<std::uint64_t> (steadySeconds() * 1000.0);
    engine.post ({ CommandType::emergencyFade, 0, -1.0, 0.0 });   // undo an earlier emergency stop

    state.sessionId = db.startSession (mode == DjMode::autopilot ? "autopilot" : "copilot",
                                       request.originalText + "\n" + state.request);

    // Take over a deck that is already playing (hand-off from manual mixing).
    for (int d = 0; d < 2; ++d)
    {
        const auto snap = engine.snapshot (d);
        if (snap.playing && decks[static_cast<std::size_t> (d)]->trackId() != 0)
        {
            const auto id = decks[static_cast<std::size_t> (d)]->trackId();
            state.currentDeck = d;
            state.currentId = id;
            if (const auto r = db.track (id))
                state.currentTitle = chosenTitle (*r);
            played.push_back (id);
            if (const auto* c = candidate (id))
                recentArtists.push_back (c->artist);
            currentSessionTrack = db.addSessionTrack (state.sessionId, id, "user");
            state.tracksPlayed = 1;
            state.phase = Phase::playing;
            setMessage ("Taking over from the track that is playing");
            chooseNext();
            changed();
            return {};
        }
    }

    // Choose and start the opening track.
    brain::SelectionContext ctx;
    auto choices = selector->rank (library, ctx, 6);
    if (auto q = takeFromQueue (ctx))
        choices.insert (choices.begin(), *q);
    if (choices.empty())
        return "None of the analysed tracks can be played (too short or missing a beat grid).";
    const auto opener = choices.front();
    state.phase = Phase::starting;
    state.currentDeck = 0;
    setMessage ("Opening with the track that best fits the start of the set");
    const auto openerId = opener.trackId;
    loadOnto (0, openerId, [this, openerId, reason = opener.explanation(), alive = std::weak_ptr<bool> (alive)] (const std::string& error) {
        if (alive.expired() || state.phase != Phase::starting)
            return;
        if (! error.empty())
        {
            state.phase = Phase::error;
            setMessage ("Could not load the opening track: " + error);
            changed();
            return;
        }
        state.currentId = openerId;
        if (const auto r = db.track (openerId))
            state.currentTitle = chosenTitle (*r);
        played.push_back (openerId);
        if (const auto* c = candidate (openerId))
            recentArtists.push_back (c->artist);
        startOnDeck (0, true);
        db.markPlayed (openerId);
        currentSessionTrack = db.addSessionTrack (state.sessionId, openerId, "ai");
        state.tracksPlayed = 1;
        state.phase = Phase::playing;
        setMessage ("Opening track: " + reason);
        chooseNext();
        changed();
    });
    changed();
    return {};
}

void AutoDj::loadOnto (int deck, std::int64_t id, std::function<void (const std::string&)> done)
{
    auto& dc = *decks[static_cast<std::size_t> (deck)];
    if (synchronous)
    {
        const auto rec = db.track (id);
        if (! rec)
        {
            done ("track not found");
            return;
        }
        const auto r = loader.decodeNow (juce::File (juce::String (rec->filePath)));
        if (! r.ok())
        {
            done (r.error.toStdString());
            return;
        }
        const auto e = dc.loadDecoded (id, r.track);
        done (e.toStdString());
        return;
    }
    dc.loadTrack (id, [done] (const juce::String& e) { done (e.toStdString()); });
}

void AutoDj::resetDeckMixer (int deck)
{
    for (const auto& c : std::vector<core::EngineCommand> {
             { CommandType::setVolume, deck, 1.0, 0.0 },
             { CommandType::setEqBand, deck, 1.0, 0.0 },
             { CommandType::setEqBand, deck, 1.0, 1.0 },
             { CommandType::setEqBand, deck, 1.0, 2.0 },
             { CommandType::setFilter, deck, 0.0, 0.0 },
             { CommandType::setFxType, deck, 0.0, 0.0 },
             { CommandType::setFxAmount, deck, 0.0, 0.0 },
             { CommandType::setCrossfaderAssign, deck, 2.0, 0.0 } })
        (void) engine.post (c);
}

void AutoDj::startOnDeck (int deck, bool immediate)
{
    resetDeckMixer (deck);
    auto& dc = *decks[static_cast<std::size_t> (deck)];
    dc.syncOff();
    if (immediate)
    {
        // Start from the first downbeat so the set begins on the beat.
        if (const auto a = dc.analysis(); a != nullptr && ! a->downbeats.empty())
            dc.seek (a->downbeats.front());
    }
    dc.play();
}

void AutoDj::chooseNext()
{
    if (! selector || state.currentDeck < 0)
        return;
    if (libraryDirty)
        refreshLibrary();
    const auto cur = engine.snapshot (state.currentDeck);
    const auto ratio = cur.tempoRatio > 0.0 ? cur.tempoRatio : 1.0;
    const auto remaining = cur.lengthSeconds > 0.0 ? (cur.lengthSeconds - cur.positionSeconds) / ratio : 0.0;
    state.sessionSeconds = sessionSeconds();
    if (queue_.empty() && state.sessionSeconds + remaining >= state.sessionTargetSeconds)
    {
        state.phase = Phase::finishing;
        state.nextId = 0;
        state.nextTitle.clear();
        setMessage ("Session time is up: this is the last track");
        return;
    }

    brain::SelectionContext ctx;
    ctx.current = candidate (state.currentId);
    ctx.currentPlaybackRatio = ratio;
    ctx.sessionProgress = std::clamp ((state.sessionSeconds + remaining) / std::max (1.0, state.sessionTargetSeconds), 0.0, 1.0);
    ctx.played = played;
    ctx.recentArtists = recentArtists;
    ctx.skipped = rejected;
    if (ctx.current == nullptr)
    {
        // The playing track is not analysed (manual hand-off): pick as if opening.
        ctx.sessionProgress = std::clamp (state.sessionSeconds / std::max (1.0, state.sessionTargetSeconds), 0.0, 1.0);
    }
    auto choices = selector->rank (library, ctx, 6);
    if (auto q = takeFromQueue (ctx))
    {
        choices.erase (std::remove_if (choices.begin(), choices.end(), [&] (const brain::Choice& c) { return c.trackId == q->trackId; }),
                       choices.end());
        choices.insert (choices.begin(), *q);
        if (choices.size() > 6)
            choices.resize (6);
    }
    if (choices.empty())
    {
        state.phase = Phase::finishing;
        setMessage ("No more playable tracks: the current track will play out");
        return;
    }
    next = choices.front();
    state.alternatives.assign (choices.begin() + 1, choices.end());
    state.nextId = next->trackId;
    state.nextScore = next->score;
    state.nextReason = next->explanation();
    state.nextTitle.clear();
    if (const auto r = db.track (next->trackId))
        state.nextTitle = chosenTitle (*r);
    nextLoaded = false;
    approved = state.mode == DjMode::autopilot;
    state.phase = approved ? Phase::playing : Phase::awaitingApproval;
    state.transitionSummary.clear();
    state.transitionReasons.clear();
    state.secondsUntilTransition = -1.0;
    if (aiLoads())
        loadNext();
}

void AutoDj::loadNext()
{
    if (! next || state.currentDeck < 0)
        return;
    const int other = 1 - state.currentDeck;
    if (engine.snapshot (other).playing)
        return;   // still finishing the previous mix; tick() retries
    nextLoading = true;
    const auto id = next->trackId;
    loadOnto (other, id, [this, id, alive = std::weak_ptr<bool> (alive)] (const std::string& error) {
        if (alive.expired() || ! next || next->trackId != id || ! active())
            return;
        nextLoading = false;
        if (! error.empty())
        {
            rejected.push_back (id);
            if (++loadFailures > 5)
            {
                setMessage ("Several tracks failed to load: the current track will play out");
                state.phase = Phase::finishing;
                changed();
                return;
            }
            setMessage ("Skipped a track that could not be loaded (" + error + ")");
            chooseNext();
            changed();
            return;
        }
        nextLoaded = true;
        if (approved || ! aiMixes())
            armTransition (false);   // in "prepare" Co-pilot this only cues the deck and shows the plan
        changed();
    });
}

void AutoDj::armTransition (bool mixNowRequested, double notBefore, bool perform)
{
    if (! next || ! nextLoaded || state.currentDeck < 0)
        return;
    if (const auto m = engine.masterSnapshot(); m.activeScriptId != 0 && ! m.scriptFinished && m.activeScriptId != cancelledScriptId)
    {
        // The previous script (tempo glide) is still running; tick() arms once it ends and
        // remembers that the user asked for the mix now.
        pendingMixNow = pendingMixNow || mixNowRequested;
        pendingPerform = pendingPerform || perform;
        return;
    }
    mixNowRequested = mixNowRequested || pendingMixNow;
    perform = perform || pendingPerform;
    pendingMixNow = pendingPerform = false;
    const int from = state.currentDeck, to = 1 - from;
    const auto& fromDeck = *decks[static_cast<std::size_t> (from)];
    const auto& toDeck = *decks[static_cast<std::size_t> (to)];
    const auto snap = engine.snapshot (from);

    // Use the decks' own analyses: they include the user's grid corrections.
    brain::Candidate fromC, toC;
    if (const auto* c = candidate (state.currentId))
        fromC = *c;
    if (const auto* c = candidate (next->trackId))
        toC = *c;
    fromC.id = state.currentId;
    toC.id = next->trackId;
    if (fromDeck.analysis() != nullptr)
        fromC.analysis = fromDeck.analysis();
    if (toDeck.analysis() != nullptr)
        toC.analysis = toDeck.analysis();
    fromC.durationSeconds = snap.lengthSeconds > 0.0 ? snap.lengthSeconds : fromC.durationSeconds;
    toC.durationSeconds = engine.snapshot (to).lengthSeconds > 0.0 ? engine.snapshot (to).lengthSeconds : toC.durationSeconds;

    brain::TransitionRequest req;
    req.from = &fromC;
    req.to = &toC;
    req.fromDeck = from;
    req.toDeck = to;
    req.fromRatio = snap.tempoRatio > 0.0 ? snap.tempoRatio : 1.0;
    req.fromPosition = std::max (snap.positionSeconds, notBefore);
    req.longBlends = request.longBlends;
    req.midSong = request.midSong;
    req.mixNow = mixNowRequested;
    req.techniqueBias = prefs.techniqueBiases();
    auto p = brain::planTransition (req, engine.limits());
    if (! p.ok())
    {
        setMessage (p.error + ". The next track will start when this one ends.");
        return;
    }

    if ((! aiMixes() || ! approved) && ! perform)
    {
        // Co-pilot "prepare", or "mix on approval" before the user approved: cue the incoming deck at the entry point, tempo-matched, at full
        // volume and flat EQ; show the plan; the user performs the mix.
        for (const auto& c : p.setup)
            if (c.type == CommandType::seek || c.type == CommandType::setTempo || c.type == CommandType::setKeyLock
                || c.type == CommandType::syncOff)
                (void) engine.post (c);
        resetDeckMixer (to);
        state.transitionSummary = "Suggested: " + p.summary;
        state.transitionReasons = p.reasons;
        state.secondsUntilTransition = p.secondsUntilStart (snap.positionSeconds, req.fromRatio);
        state.phase = approved ? Phase::playing : Phase::awaitingApproval;
        if (approved)
            setMessage (std::string ("Ready on deck ") + (to == 0 ? "A" : "B") + ": mix it in when you like (or press Mix now)");
        return;
    }
    for (const auto& c : p.setup)
        (void) engine.post (c);
    auto pl = std::make_unique<Planned>();
    pl->scriptId = nextScriptId++;
    p.script.id = pl->scriptId;
    if (const auto e = engine.submitScript (p.script); ! e.empty())
    {
        setMessage ("The audio engine refused the transition (" + e + ")");
        return;
    }
    pl->fromDeck = from;
    pl->toDeck = to;

    data::TransitionRecord rec;
    rec.sessionId = state.sessionId;
    rec.outgoingTrackId = state.currentId;
    rec.incomingTrackId = next->trackId;
    rec.exitSeconds = p.startPos;
    rec.entrySeconds = p.entryPos;
    rec.durationSeconds = (p.endPos - p.startPos) / req.fromRatio;
    rec.technique = brain::toString (p.technique);
    {
        std::ostringstream t;
        t << "incoming x" << p.incomingRatio << (p.incomingKeyLock ? ", key lock" : "") << (p.beatmatched ? ", synced" : "");
        rec.tempoSettings = t.str();
        std::ostringstream b;
        const auto& c = next->compatibility;
        b << "rhythm=" << c.rhythm << ";structure=" << c.structure << ";energy=" << c.energy << ";harmonic=" << c.harmonic
          << ";vocal=" << c.vocal << ";genreMood=" << c.genreMood;
        rec.scoreBreakdown = b.str();
    }
    rec.score = next->score;
    rec.status = "planned";
    rec.explanation = next->explanation();
    pl->transitionId = db.addTransition (rec);

    state.transitionSummary = p.summary;
    state.transitionReasons = p.reasons;
    state.secondsUntilTransition = p.secondsUntilStart (snap.positionSeconds, req.fromRatio);
    pl->plan = std::move (p);
    plan = std::move (pl);
    plannedFromRatio = req.fromRatio;
    takeoverNoticed = false;
    state.phase = Phase::armed;
}

void AutoDj::cancelTransition (const char* status)
{
    if (! plan)
        return;
    engine.cancelScript();
    cancelledScriptId = plan->scriptId;   // still published until the audio thread drops it
    if (! plan->started)
    {
        auto& toDeck = *decks[static_cast<std::size_t> (plan->toDeck)];
        toDeck.syncOff();
        resetDeckMixer (plan->toDeck);
    }
    db.setTransitionStatus (plan->transitionId, status);
    plan.reset();
    state.transitionSummary.clear();
    state.secondsUntilTransition = -1.0;
}

void AutoDj::finishTransition()
{
    const int from = state.currentDeck, to = 1 - from;
    if (engine.snapshot (from).playing)
        decks[static_cast<std::size_t> (from)]->pause();
    resetDeckMixer (from);
    decks[static_cast<std::size_t> (to)]->syncOff();   // the old master stopped; keep the tempo, drop the lock
    if (plan)
    {
        db.setTransitionStatus (plan->transitionId, "done");
        lastTransitionId = plan->transitionId;
    }
    plan.reset();

    if (currentSessionTrack != 0)
        db.endSessionTrack (currentSessionTrack, false);
    const auto id = next ? next->trackId : decks[static_cast<std::size_t> (to)]->trackId();
    currentSessionTrack = db.addSessionTrack (state.sessionId, id, "ai");
    db.markPlayed (id);
    played.push_back (id);
    if (const auto* c = candidate (id))
        recentArtists.push_back (c->artist);

    state.currentDeck = to;
    state.currentId = id;
    state.currentTitle = state.nextTitle;
    state.transitionsDone++;
    state.tracksPlayed++;
    next.reset();
    nextLoaded = false;
    state.nextId = 0;
    state.nextTitle.clear();
    state.transitionSummary.clear();
    state.secondsUntilTransition = -1.0;
    state.phase = Phase::playing;
    setMessage ("Now playing: " + state.currentTitle);
    chooseNext();
}

void AutoDj::tick()
{
    if (! active() || state.phase == Phase::starting)
        return;
    state.sessionSeconds = sessionSeconds();
    const auto master = engine.masterSnapshot();
    const int cur = state.currentDeck;
    if (cur < 0)
        return;
    const auto curSnap = engine.snapshot (cur);
    bool dirty = false;

    if (plan)
    {
        const auto toSnap = engine.snapshot (plan->toDeck);
        const auto ratio = curSnap.tempoRatio > 0.0 ? curSnap.tempoRatio : 1.0;
        state.secondsUntilTransition = plan->plan.secondsUntilStart (curSnap.positionSeconds, ratio);
        if (! plan->started && toSnap.playing)
        {
            plan->started = true;
            state.phase = Phase::mixing;
            setMessage ("Mixing: " + plan->plan.summary);
            dirty = true;
        }
        if (plan->started && ! takeoverNoticed && master.activeScriptId == plan->scriptId && master.scriptStepsOverridden > 0)
        {
            // The user grabbed a control the transition was moving: those moves are theirs now.
            takeoverNoticed = true;
            db.addSessionOverride (state.sessionId);
            setMessage ("You took over part of the mix; the AI keeps the rest of the transition running");
            dirty = true;
        }
        if (! plan->started && curSnap.playing
            && (curSnap.positionSeconds > plan->plan.startPos + 2.0 * curSnap.tempoRatio
                || std::abs (curSnap.tempoRatio - plannedFromRatio) > 0.002))
        {
            // The outgoing track was moved past the transition point or its tempo changed: re-plan.
            cancelTransition ("replanned");
            armTransition (false);
            if (plan)
                setMessage ("Re-planned the transition: " + plan->plan.summary);
            changed();
            return;
        }
        const bool scriptDone = master.lastFinishedScriptId == plan->scriptId;
        if ((plan->started && (scriptDone || ! curSnap.playing)) || (scriptDone && toSnap.playing))
        {
            finishTransition();
            changed();
            return;
        }
        if (! plan->started && ! curSnap.playing && curSnap.positionSeconds >= curSnap.lengthSeconds - 0.25)
        {
            // The outgoing track ended before the transition point (e.g. it was seeked forward): start now.
            cancelTransition ("cancelled");
            startOnDeck (1 - cur, false);
            plan.reset();
            finishTransition();
            changed();
            return;
        }
    }
    else if (const auto other = engine.snapshot (1 - cur); other.playing && ! curSnap.playing && other.loaded)
    {
        // The user mixed into the other deck themselves (Co-pilot suggest / prepare, or a manual
        // override): follow them.
        adoptManualTransition (1 - cur);
        changed();
        return;
    }
    else if (! curSnap.playing && curSnap.loaded && curSnap.positionSeconds >= curSnap.lengthSeconds - 0.25
             && (aiMixes() || state.phase == Phase::finishing))
    {
        // Safety net: the track ended and no transition is armed.
        if (next && nextLoaded)
        {
            startOnDeck (1 - cur, true);
            setMessage ("The track ended before a mix was planned: started the next one straight away");
            finishTransition();
        }
        else if (state.phase == Phase::finishing)
        {
            db.endSessionTrack (currentSessionTrack, false);
            db.endSession (state.sessionId);
            state.phase = Phase::idle;
            setMessage ("Session complete: " + std::to_string (state.tracksPlayed) + " tracks, "
                        + std::to_string (state.transitionsDone) + " transitions");
        }
        else if (! nextLoading)
        {
            chooseNext();
        }
        changed();
        return;
    }
    else if (next && nextLoaded && approved && aiMixes() && ! plan && state.phase != Phase::finishing)
    {
        armTransition (false);
        dirty = true;
    }
    else if (next && ! nextLoaded && ! nextLoading && aiLoads())
    {
        loadNext();   // the other deck was still busy earlier
    }

    if (dirty)
        changed();
}

void AutoDj::skipNext()
{
    if (! next || ! active())
        return;
    if (plan && plan->started)
    {
        setMessage ("The mix has already started");
        changed();
        return;
    }
    db.addFeedback ("reject_suggestion", "track", next->trackId);
    db.addSessionOverride (state.sessionId);
    rejected.push_back (next->trackId);
    cancelTransition ("overridden");
    next.reset();
    setMessage ("Choosing a different next track");
    chooseNext();
    changed();
}

void AutoDj::adoptManualTransition (int newDeck)
{
    const auto newId = decks[static_cast<std::size_t> (newDeck)]->trackId();
    data::TransitionRecord rec;
    rec.sessionId = state.sessionId;
    rec.outgoingTrackId = state.currentId;
    rec.incomingTrackId = newId;
    rec.technique = "manual";
    rec.status = "done";
    rec.userOverride = true;
    rec.explanation = next && next->trackId == newId ? "you mixed in the AI's suggestion" : "you chose and mixed this track";
    lastTransitionId = db.addTransition (rec);
    db.addSessionOverride (state.sessionId);
    if (! next || next->trackId != newId)
        db.addFeedback ("manual_choice", "track", newId);
    if (currentSessionTrack != 0)
        db.endSessionTrack (currentSessionTrack, false);
    currentSessionTrack = db.addSessionTrack (state.sessionId, newId, next && next->trackId == newId ? "ai" : "user");
    db.markPlayed (newId);
    played.push_back (newId);
    if (const auto* c = candidate (newId))
        recentArtists.push_back (c->artist);
    state.currentDeck = newDeck;
    state.currentId = newId;
    state.currentTitle.clear();
    if (const auto r = db.track (newId))
        state.currentTitle = chosenTitle (*r);
    state.transitionsDone++;
    state.tracksPlayed++;
    next.reset();
    nextLoaded = false;
    state.nextId = 0;
    state.nextTitle.clear();
    state.phase = Phase::playing;
    setMessage ("Following your mix: now playing " + state.currentTitle);
    chooseNext();
}

void AutoDj::setMode (DjMode mode)
{
    if (! active() || state.mode == mode)
    {
        state.mode = mode;
        changed();
        return;
    }
    state.mode = mode;
    if (mode == DjMode::autopilot)
    {
        approved = true;
        if (state.phase == Phase::awaitingApproval)
            state.phase = Phase::playing;
        if (next && ! nextLoaded && ! nextLoading)
            loadNext();
        else if (next && nextLoaded && ! plan)
            armTransition (false);
        setMessage ("Autopilot: the AI is mixing");
    }
    else
    {
        if (plan && ! plan->started)
        {
            cancelTransition ("cancelled");
            approved = false;
            if (next && nextLoaded)
                armTransition (false);   // re-shows the suggestion (and cues it in "prepare")
        }
        approved = plan != nullptr;   // a mix already running finishes on its own
        if (next && ! plan)
            state.phase = Phase::awaitingApproval;
        setMessage ("Co-pilot: the AI suggests, you decide");
    }
    changed();
}

void AutoDj::setCopilotLevel (CopilotLevel level)
{
    state.copilotLevel = level;
    if (active() && state.mode == DjMode::copilot && ! (plan && plan->started))
    {
        cancelTransition ("cancelled");
        if (next && aiLoads() && ! nextLoaded && ! nextLoading)
            loadNext();
        else if (next && nextLoaded)
            armTransition (false);
    }
    changed();
}

void AutoDj::updateRequest (const brain::SessionRequest& r)
{
    if (! active())
        return;
    request = r;
    state.request = request.describe();
    state.sessionTargetSeconds = request.durationMinutes * 60.0;
    makeSelector (static_cast<std::uint64_t> (state.sessionId) * 7919u + played.size());
    if (plan && plan->started)
    {
        setMessage ("Plan updated; it applies from the next track");
        changed();
        return;
    }
    cancelTransition ("replanned");
    next.reset();
    nextLoaded = false;
    setMessage ("Plan updated: " + state.request);
    if (state.phase != Phase::starting)
    {
        state.phase = Phase::playing;
        chooseNext();
    }
    changed();
}

void AutoDj::approveNext (std::int64_t trackId)
{
    if (! active() || ! next)
        return;
    if (trackId != 0 && trackId != next->trackId)
    {
        const auto it = std::find_if (state.alternatives.begin(), state.alternatives.end(),
                                      [trackId] (const brain::Choice& c) { return c.trackId == trackId; });
        if (it == state.alternatives.end())
            return;
        cancelTransition ("overridden");
        db.addSessionOverride (state.sessionId);
        db.addFeedback ("choose_alternative", "track", trackId);
        next = *it;
        state.nextId = next->trackId;
        state.nextScore = next->score;
        state.nextReason = next->explanation();
        if (const auto r = db.track (trackId))
            state.nextTitle = chosenTitle (*r);
        nextLoaded = false;
        approved = true;
        state.phase = Phase::playing;
        loadNext();
        changed();
        return;
    }
    approved = true;
    if (state.phase == Phase::awaitingApproval)
        state.phase = Phase::playing;
    if (! nextLoaded && ! nextLoading)
        loadNext();   // "suggest only": approving loads it for you
    else if (nextLoaded && ! plan)
        armTransition (false);
    changed();
}

void AutoDj::mixNow()
{
    if (! active() || ! next)
        return;
    if (! nextLoaded)
    {
        setMessage ("The next track is still loading");
        changed();
        return;
    }
    if (plan && plan->started)
        return;
    approved = true;
    cancelTransition ("overridden");
    db.addSessionOverride (state.sessionId);
    armTransition (true, -1.0, true);   // the user asked the AI to perform this mix, whatever the level
    changed();
}

void AutoDj::extend()
{
    if (! active() || ! plan || plan->started)
        return;
    const auto snap = engine.snapshot (state.currentDeck);
    const auto a = decks[static_cast<std::size_t> (state.currentDeck)]->analysis();
    const auto bar = a != nullptr && a->bpm > 0.0 ? 4.0 * 60.0 / a->bpm : 2.0;
    const auto notBefore = std::max (snap.positionSeconds, plan->plan.startPos) + 32.0 * bar - 4.0;
    cancelTransition ("overridden");
    db.addSessionOverride (state.sessionId);
    armTransition (false, notBefore);
    setMessage ("Playing this track for longer");
    changed();
}

void AutoDj::stop (bool stopMusic)
{
    if (state.phase == Phase::idle)
        return;
    if (plan && ! plan->started)
        cancelTransition ("cancelled");
    if (stopMusic)
        for (auto* d : decks)
            d->pause();
    if (currentSessionTrack != 0)
        db.endSessionTrack (currentSessionTrack, false);
    currentSessionTrack = 0;
    db.endSession (state.sessionId);
    next.reset();
    plan.reset();
    state.phase = Phase::stopped;
    state.nextId = 0;
    state.nextTitle.clear();
    state.secondsUntilTransition = -1.0;
    setMessage (stopMusic ? "Session stopped" : "Autopilot off: you are in control");
    changed();
}

void AutoDj::emergencyStop()
{
    engine.cancelScript();
    (void) engine.post ({ CommandType::emergencyFade, 0, 1.0, 0.0 });
    if (active())
    {
        if (currentSessionTrack != 0)
            db.endSessionTrack (currentSessionTrack, true);
        currentSessionTrack = 0;
        db.endSession (state.sessionId);
    }
    if (plan)
        db.setTransitionStatus (plan->transitionId, "cancelled");
    plan.reset();
    next.reset();
    state.phase = Phase::stopped;
    state.secondsUntilTransition = -1.0;
    setMessage ("Emergency stop: master faded out");
    changed();
}

} // namespace aidj::control
