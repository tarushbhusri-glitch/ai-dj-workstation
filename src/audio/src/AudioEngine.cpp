#include "aidj/audio/AudioEngine.h"

#include "aidj/audio/DeckPlayer.h"
#include "aidj/audio/MixerDsp.h"

#include <algorithm>
#include <cmath>

namespace aidj::audio
{

using core::CommandError;
using core::CommandType;

//==============================================================================
struct detail::TrackHolder
{
    std::shared_ptr<const DecodedTrack> track;
};

struct detail::ScriptHolder
{
    core::AutomationScript script;
    std::vector<std::uint8_t> commandDone;   // 0 pending, 1 fired, 2 skipped
    std::vector<std::uint8_t> rampState;     // 0 pending, 1 running, 2 done, 3 overridden
};

//==============================================================================
struct AudioEngine::MasterLimiter
{
    void prepare (double sampleRate)
    {
        release = static_cast<float> (std::exp (-1.0 / (0.15 * sampleRate)));
        envelope = 0.0f;
    }

    void process (float* left, float* right, int n) noexcept
    {
        for (int i = 0; i < n; ++i)
        {
            const auto level = std::max (std::abs (left[i]), std::abs (right[i]));
            envelope = level > envelope ? level : envelope * release + level * (1.0f - release);
            const auto gain = envelope > threshold ? threshold / envelope : 1.0f;
            left[i] = std::clamp (left[i] * gain, -1.0f, 1.0f);
            right[i] = std::clamp (right[i] * gain, -1.0f, 1.0f);
        }
    }

    static constexpr float threshold = 0.966f;   // -0.3 dBFS
    float release = 0.999f;
    float envelope = 0.0f;
};

//==============================================================================
struct AudioEngine::Deck
{
    enum class AfterFade { nothing, pause, stop };

    // Audio-thread state
    detail::TrackHolder* holder = nullptr;
    DeckPlayer player;
    ChannelStrip strip;
    DeckEffects fx;

    bool playing = false;
    AfterFade afterFade = AfterFade::nothing;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> fade;      // play / pause ramp
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> declick;   // seek ramp
    juce::SmoothedValue<float> volume { 1.0f };
    juce::SmoothedValue<float> xfGain { 1.0f };
    double pendingSeek = -1.0;
    int startDelay = 0;
    bool alignOnStart = false;

    bool cue = false;
    core::CrossfaderAssign assign = core::CrossfaderAssign::thru;
    float trimValue = 1.0f;

    double gridBpm = 0.0;
    double gridDownbeat = 0.0;
    int syncTarget = -1;
    bool syncLock = false;

    float blockPeak = 0.0f;
    double blockStartPos = 0.0;

    // Published for the control thread
    std::atomic<bool> pubLoaded { false }, pubPlaying { false }, pubKeyLock { false }, pubLooping { false }, pubCue { false };
    std::atomic<double> pubPosition { 0.0 }, pubLength { 0.0 }, pubTempo { 1.0 }, pubRate { 1.0 }, pubKeyShift { 0.0 };
    std::atomic<double> pubGridBpm { 0.0 }, pubBeatPhase { 0.0 }, pubLoopStart { 0.0 }, pubLoopEnd { 0.0 }, pubFxBeats { 0.5 };
    std::atomic<float> pubPeak { 0.0f }, pubVolume { 1.0f }, pubTrim { 1.0f }, pubFilter { 0.0f }, pubFxAmount { 0.0f };
    std::atomic<float> pubEq[3] { { 1.0f }, { 1.0f }, { 1.0f } };
    std::atomic<int> pubSync { -1 }, pubAssign { 2 }, pubFxType { 0 };

    [[nodiscard]] const DecodedTrack* track() const noexcept { return holder != nullptr ? holder->track.get() : nullptr; }
};

//==============================================================================
AudioEngine::AudioEngine() : AudioEngine (Options {}) {}

AudioEngine::AudioEngine (Options opts)
    : options (opts),
      commands (static_cast<std::size_t> (std::max (16, opts.commandQueueCapacity))),
      // Every queued message can retire at most one track and one script.
      garbage (static_cast<std::size_t> (2 * std::max (16, opts.commandQueueCapacity) + 4 * std::max (1, opts.numDecks)))
{
    engineLimits.numDecks = std::max (1, opts.numDecks);
    for (int i = 0; i < engineLimits.numDecks; ++i)
    {
        auto deck = std::make_unique<Deck>();
        // Two-deck default: A on the left of the crossfader, B on the right, others thru.
        deck->assign = i == 0 ? core::CrossfaderAssign::a : i == 1 ? core::CrossfaderAssign::b : core::CrossfaderAssign::thru;
        decks.push_back (std::move (deck));
    }
    mirrors.resize (decks.size());
    limiter = std::make_unique<MasterLimiter>();
    prepareDecks (512, 44100.0);
}

AudioEngine::~AudioEngine()
{
    // The device callback must already be detached (AudioSourcePlayer::setSource(nullptr)).
    while (auto m = commands.pop())
    {
        delete m->track;
        delete m->script;
    }
    for (auto& deck : decks)
    {
        delete deck->holder;
        deck->holder = nullptr;
    }
    delete script;
    script = nullptr;
    collectGarbage();
}

//==============================================================================
CommandError AudioEngine::loadTrack (int deckIndex, std::shared_ptr<const DecodedTrack> track)
{
    if (deckIndex < 0 || deckIndex >= numDecks())
        return CommandError::invalidDeck;
    if (track == nullptr || track->numFrames == 0)
        return CommandError::notLoaded;

    collectGarbage();

    auto holder = std::make_unique<detail::TrackHolder>();
    holder->track = track;

    Message message;
    message.kind = Message::Kind::track;
    message.command = { CommandType::loadTrack, deckIndex, 0.0, 0.0 };
    message.track = holder.get();

    if (! commands.push (std::move (message)))
        return CommandError::queueFull;

    holder.release();   // now owned by the audio thread
    auto& mirror = mirrors[static_cast<size_t> (deckIndex)];
    mirror.loaded = true;
    mirror.lengthSeconds = track->lengthSeconds();
    mirror.trackName = track->info.file.getFileNameWithoutExtension();
    mirror.track = std::move (track);
    return CommandError::none;
}

CommandError AudioEngine::post (const core::EngineCommand& command)
{
    if (command.type == CommandType::loadTrack)
        return CommandError::notLoaded;   // must go through loadTrack()

    core::DeckValidationState state;
    if (command.deck >= 0 && command.deck < numDecks())
    {
        const auto& mirror = mirrors[static_cast<size_t> (command.deck)];
        state.loaded = mirror.loaded;
        state.lengthSeconds = mirror.lengthSeconds;
    }

    if (const auto error = core::validateCommand (command, engineLimits, state); error != CommandError::none)
        return error;

    Message message;
    message.kind = Message::Kind::command;
    message.command = command;

    if (! commands.push (std::move (message)))
        return CommandError::queueFull;

    if (command.type == CommandType::unloadTrack)
        mirrors[static_cast<size_t> (command.deck)] = {};

    return CommandError::none;
}

std::string AudioEngine::submitScript (core::AutomationScript s)
{
    if (auto error = core::validateScript (s, engineLimits); ! error.empty())
        return error;

    collectGarbage();
    auto holder = std::make_unique<detail::ScriptHolder>();
    if (s.id == 0)
        s.id = nextScriptId++;
    else
        nextScriptId = std::max (nextScriptId, s.id + 1);
    holder->commandDone.assign (s.commands.size(), 0);
    holder->rampState.assign (s.ramps.size(), 0);
    holder->script = std::move (s);

    Message message;
    message.kind = Message::Kind::script;
    message.script = holder.get();
    if (! commands.push (std::move (message)))
        return "Audio engine command queue is full";
    holder.release();
    return {};
}

void AudioEngine::cancelScript()
{
    Message message;
    message.kind = Message::Kind::cancelScript;
    (void) commands.push (std::move (message));
}

std::shared_ptr<const DecodedTrack> AudioEngine::trackOnDeck (int deck) const
{
    if (deck < 0 || deck >= numDecks())
        return nullptr;
    return mirrors[static_cast<size_t> (deck)].track;
}

DeckSnapshot AudioEngine::snapshot (int deckIndex) const
{
    DeckSnapshot s;
    if (deckIndex < 0 || deckIndex >= numDecks())
        return s;

    const auto& d = *decks[static_cast<size_t> (deckIndex)];
    const auto& mirror = mirrors[static_cast<size_t> (deckIndex)];
    constexpr auto r = std::memory_order_relaxed;

    // Track identity comes from the control-side record so the UI is correct even before the
    // audio thread has consumed the load (or when no audio device is running at all).
    s.loaded = mirror.loaded;
    s.lengthSeconds = mirror.lengthSeconds;
    s.trackName = mirror.trackName;

    if (d.pubLoaded.load (r) == mirror.loaded)
    {
        s.playing = d.pubPlaying.load (r);
        s.positionSeconds = d.pubPosition.load (r);
        s.peakLevel = d.pubPeak.load (r);
        s.looping = d.pubLooping.load (r);
        s.loopStart = d.pubLoopStart.load (r);
        s.loopEnd = d.pubLoopEnd.load (r);
    }
    s.tempoRatio = d.pubTempo.load (r);
    s.effectiveRate = d.pubRate.load (r);
    s.keyLock = d.pubKeyLock.load (r);
    s.keyShift = d.pubKeyShift.load (r);
    s.gridBpm = d.pubGridBpm.load (r);
    s.effectiveBpm = s.gridBpm * s.effectiveRate;
    s.beatPhase = d.pubBeatPhase.load (r);
    s.syncLockedTo = d.pubSync.load (r);
    s.volume = d.pubVolume.load (r);
    s.trim = d.pubTrim.load (r);
    for (int b = 0; b < 3; ++b)
        s.eq[b] = d.pubEq[b].load (r);
    s.filter = d.pubFilter.load (r);
    s.cue = d.pubCue.load (r);
    s.crossfaderAssign = d.pubAssign.load (r);
    s.fxType = d.pubFxType.load (r);
    s.fxAmount = d.pubFxAmount.load (r);
    s.fxBeats = d.pubFxBeats.load (r);
    return s;
}

MasterSnapshot AudioEngine::masterSnapshot() const
{
    constexpr auto r = std::memory_order_relaxed;
    MasterSnapshot m;
    m.crossfader = pubCrossfader.load (r);
    m.crossfaderCurve = pubCurve.load (r);
    m.masterGain = pubMasterGain.load (r);
    m.peakLeft = pubPeakL.load (r);
    m.peakRight = pubPeakR.load (r);
    m.emergencyFadeActive = pubEmergency.load (r);
    m.framesRendered = pubFrames.load (r);
    m.sampleRate = currentSampleRate.load (r);
    m.activeScriptId = pubScriptId.load (r);
    m.scriptStepsDone = pubScriptDone.load (r);
    m.scriptStepsTotal = pubScriptTotal.load (r);
    m.scriptStepsOverridden = pubScriptOverridden.load (r);
    m.scriptFinished = pubScriptFinished.load (r);
    m.lastFinishedScriptId = pubLastFinishedScript.load (r);
    return m;
}

float AudioEngine::masterPeakLevel() const noexcept
{
    return std::max (pubPeakL.load (std::memory_order_relaxed), pubPeakR.load (std::memory_order_relaxed));
}

int AudioEngine::collectGarbage()
{
    int freed = 0;
    while (auto g = garbage.pop())
    {
        delete g->track;
        delete g->script;
        ++freed;
    }
    return freed;
}

//==============================================================================
void AudioEngine::prepareDecks (int blockSize, double sampleRate)
{
    const auto block = std::max (1, blockSize);
    currentSampleRate.store (sampleRate);
    currentBlockSize.store (block);

    constexpr int chunk = 128;
    deckScratch.setSize (2, chunk, false, true, false);
    masterBus.setSize (2, std::max (block, 1024), false, true, false);
    cueBus.setSize (2, std::max (block, 1024), false, true, false);

    for (auto& deck : decks)
    {
        deck->player.prepare (sampleRate, chunk);
        deck->strip.prepare (sampleRate, chunk);
        deck->fx.prepare (sampleRate, chunk);
        deck->fade.reset (sampleRate, options.fadeSeconds);
        deck->declick.reset (sampleRate, options.declickSeconds);
        deck->declick.setCurrentAndTargetValue (1.0f);
        deck->volume.reset (sampleRate, 0.02);
        deck->xfGain.reset (sampleRate, 0.01);
        if (! deck->playing)
            deck->fade.setCurrentAndTargetValue (0.0f);
    }

    crossfader.reset (sampleRate, 0.01);
    masterGain.reset (sampleRate, 0.03);
    headphoneMix.reset (sampleRate, 0.03);
    if (! emergencyStopPending)
    {
        emergency.reset (sampleRate, 2.0);
        emergency.setCurrentAndTargetValue (1.0f);
    }
    limiter->prepare (sampleRate);
}

void AudioEngine::prepareToPlay (int samplesPerBlockExpected, double sampleRate)
{
    // Called while the device callback is stopped, so touching audio-thread state is safe.
    prepareDecks (samplesPerBlockExpected, sampleRate);
    prepared.store (true);
}

void AudioEngine::releaseResources()
{
    prepared.store (false);
}

//==============================================================================
double AudioEngine::beatPhaseOf (const Deck& deck) const noexcept
{
    if (deck.gridBpm <= 0.0 || deck.track() == nullptr)
        return 0.0;
    const auto beats = (deck.player.positionSeconds() - deck.gridDownbeat) * deck.gridBpm / 60.0;
    auto phase = beats - std::floor (beats);
    if (phase < 0.0)
        phase += 1.0;
    return phase;
}

void AudioEngine::alignPhaseForStart (Deck& deck) noexcept
{
    deck.alignOnStart = false;
    if (deck.syncTarget < 0 || deck.gridBpm <= 0.0)
        return;
    const auto& master = *decks[static_cast<size_t> (deck.syncTarget)];
    if (master.gridBpm <= 0.0 || ! master.playing || master.track() == nullptr)
        return;

    // Master position at the moment this deck actually starts (after its start delay).
    const auto sr = currentSampleRate.load (std::memory_order_relaxed);
    const auto masterPosAtStart = master.player.positionSeconds()
                                + static_cast<double> (deck.startDelay) / sr * master.player.effectiveRate();
    auto masterBeats = (masterPosAtStart - master.gridDownbeat) * master.gridBpm / 60.0;
    auto selfBeats = (deck.player.positionSeconds() - deck.gridDownbeat) * deck.gridBpm / 60.0;
    auto diff = (selfBeats - std::floor (selfBeats)) - (masterBeats - std::floor (masterBeats));
    diff -= std::round (diff);   // nearest beat, -0.5 .. 0.5
    const auto target = deck.player.positionSeconds() - diff * 60.0 / deck.gridBpm;
    if (std::abs (diff) > 1.0e-4 && target >= 0.0)
        deck.player.seek (target);
}

void AudioEngine::updateSyncCorrection (Deck& deck) noexcept
{
    if (deck.syncTarget < 0 || ! deck.syncLock || deck.gridBpm <= 0.0)
    {
        deck.player.setRateCorrection (0.0);
        return;
    }
    const auto& master = *decks[static_cast<size_t> (deck.syncTarget)];
    if (master.gridBpm <= 0.0 || master.track() == nullptr)
    {
        deck.player.setRateCorrection (0.0);
        return;
    }

    // Follow the master's tempo fader.
    const auto wanted = std::clamp (master.gridBpm * master.player.tempoRatio() / deck.gridBpm,
                                    core::EngineLimits::kMinTempo, core::EngineLimits::kMaxTempo);
    deck.player.setTempo (wanted);

    if (! deck.playing || ! master.playing)
    {
        deck.player.setRateCorrection (0.0);
        return;
    }

    // Proportional phase-locked loop on the beat phase.
    auto diff = beatPhaseOf (deck) - beatPhaseOf (master);
    diff -= std::round (diff);
    const auto correction = std::clamp (-0.25 * diff, -0.03, 0.03);
    deck.player.setRateCorrection (std::abs (diff) < 0.002 ? 0.0 : correction);
}

//==============================================================================
void AudioEngine::getNextAudioBlock (const juce::AudioSourceChannelInfo& info)
{
    juce::ScopedNoDenormals noDenormals;
    info.clearActiveBufferRegion();

    while (auto message = commands.pop())
        applyMessage (*message);

    const auto n = info.numSamples;
    if (n <= 0)
        return;

    // Hosts may deliver larger blocks than announced: never resize here, just process in pieces.
    const auto capacity = masterBus.getNumSamples();
    for (int offset = 0; offset < n; offset += capacity)
    {
        const auto len = std::min (capacity, n - offset);

        for (auto& deck : decks)
        {
            deck->blockPeak = 0.0f;
            deck->blockStartPos = deck->player.positionSeconds();
        }

        runScript (len);

        for (auto& deck : decks)
            updateSyncCorrection (*deck);

        masterBus.clear (0, len);
        cueBus.clear (0, len);

        const auto xfTarget = crossfader.getTargetValue();
        for (auto& deck : decks)
            deck->xfGain.setTargetValue (static_cast<float> (core::crossfaderGainFor (deck->assign, xfTarget, curve)));
        crossfader.skip (len);

        constexpr int chunk = 128;
        for (int done = 0; done < len; done += chunk)
        {
            const auto c = std::min (chunk, len - done);
            for (auto& deck : decks)
                renderDeck (*deck, done, c);
        }

        // Master section
        auto* L = masterBus.getWritePointer (0);
        auto* R = masterBus.getWritePointer (1);
        for (int i = 0; i < len; ++i)
        {
            const auto g = masterGain.getNextValue() * emergency.getNextValue();
            L[i] *= g;
            R[i] *= g;
        }
        limiter->process (L, R, len);

        if (emergencyStopPending && ! emergency.isSmoothing() && emergency.getCurrentValue() <= 0.0f)
        {
            for (auto& deck : decks)
            {
                deck->playing = false;
                deck->fade.setCurrentAndTargetValue (0.0f);
            }
            if (script != nullptr)
            {
                retire (script);
                script = nullptr;
            }
            emergencyStopPending = false;
        }

        // Outputs
        auto* out = info.buffer;
        const auto outChannels = out->getNumChannels();
        const auto start = info.startSample + offset;
        if (outChannels == 1)
        {
            out->addFrom (0, start, masterBus, 0, 0, len, 0.5f);
            out->addFrom (0, start, masterBus, 1, 0, len, 0.5f);
        }
        else if (outChannels >= 2)
        {
            out->copyFrom (0, start, masterBus, 0, 0, len);
            out->copyFrom (1, start, masterBus, 1, 0, len);
        }
        if (outChannels >= 4)
        {
            auto* hl = out->getWritePointer (2, start);
            auto* hr = out->getWritePointer (3, start);
            const auto* cl = cueBus.getReadPointer (0);
            const auto* cr = cueBus.getReadPointer (1);
            for (int i = 0; i < len; ++i)
            {
                const auto m = headphoneMix.getNextValue();
                hl[i] = std::clamp ((1.0f - m) * cl[i] + m * L[i], -1.0f, 1.0f);
                hr[i] = std::clamp ((1.0f - m) * cr[i] + m * R[i], -1.0f, 1.0f);
            }
        }
        else
            headphoneMix.skip (len);

        pubPeakL.store (masterBus.getMagnitude (0, 0, len), std::memory_order_relaxed);
        pubPeakR.store (masterBus.getMagnitude (1, 0, len), std::memory_order_relaxed);
        framesRendered += static_cast<std::uint64_t> (len);
    }

    for (auto& deck : decks)
        publish (*deck);

    constexpr auto r = std::memory_order_relaxed;
    pubCrossfader.store (crossfader.getTargetValue(), r);
    pubCurve.store (static_cast<int> (curve), r);
    pubMasterGain.store (masterGain.getTargetValue(), r);
    pubEmergency.store (emergency.getTargetValue() < 1.0f, r);
    pubFrames.store (framesRendered, r);
}

//==============================================================================
void AudioEngine::runScript (int blockSamples) noexcept
{
    if (script == nullptr)
        return;

    auto& s = script->script;
    const auto sr = currentSampleRate.load (std::memory_order_relaxed);
    int done = 0, overridden = 0;

    for (std::size_t i = 0; i < s.commands.size(); ++i)
    {
        auto& state = script->commandDone[i];
        if (state != 0)
        {
            ++done;
            continue;
        }
        const auto& tc = s.commands[i];
        const auto& anchor = *decks[static_cast<size_t> (tc.anchorDeck)];
        if (! anchor.playing || anchor.track() == nullptr)
            continue;

        const auto pos = anchor.blockStartPos;
        const auto rate = anchor.player.effectiveRate();
        const auto blockAdvance = static_cast<double> (blockSamples) / sr * rate;
        if (pos + blockAdvance < tc.anchorPos)
            continue;

        if (pos > tc.anchorPos + 4.0)
        {
            state = 2;   // the playhead jumped far past this step (e.g. a manual seek): don't fire it late
            ++done;
            continue;
        }

        auto cmd = tc.command;
        if (cmd.type == CommandType::play && cmd.deck >= 0 && cmd.deck < numDecks())
        {
            auto& target = *decks[static_cast<size_t> (cmd.deck)];
            const auto delaySeconds = std::max (0.0, (tc.anchorPos - pos) / std::max (rate, 1.0e-3));
            target.startDelay = std::clamp (static_cast<int> (delaySeconds * sr), 0, blockSamples - 1);
        }
        applyCommand (cmd, true);
        state = 1;
        ++done;
    }

    for (std::size_t i = 0; i < s.ramps.size(); ++i)
    {
        auto& state = script->rampState[i];
        if (state >= 2)
        {
            ++done;
            overridden += state == 3 ? 1 : 0;
            continue;
        }
        const auto& ramp = s.ramps[i];
        const auto& anchor = *decks[static_cast<size_t> (ramp.anchorDeck)];
        if (anchor.track() == nullptr)
            continue;
        const auto pos = anchor.blockStartPos;
        if (pos < ramp.startPos)
            continue;
        if (pos > ramp.endPos + 4.0 && state == 0)
        {
            state = 2;   // jumped over entirely: apply nothing
            ++done;
            continue;
        }
        applyRampValue (ramp, core::evaluateRamp (ramp, pos));
        state = pos >= ramp.endPos ? 2 : 1;
        if (state == 2)
            ++done;
    }

    const auto total = static_cast<int> (s.commands.size() + s.ramps.size());
    constexpr auto r = std::memory_order_relaxed;
    pubScriptId.store (s.id, r);
    pubScriptDone.store (done, r);
    pubScriptTotal.store (total, r);
    pubScriptOverridden.store (overridden, r);

    if (done >= total)
    {
        pubScriptFinished.store (true, r);
        pubLastFinishedScript.store (s.id, r);
        pubScriptId.store (0, r);
        retire (script);
        script = nullptr;
    }
}

void AudioEngine::applyRampValue (const core::Ramp& ramp, double value) noexcept
{
    using T = core::RampTarget;
    core::EngineCommand c;
    c.deck = ramp.deck;
    c.value = value;
    switch (ramp.target)
    {
        case T::volume: c.type = CommandType::setVolume; break;
        case T::eqLow: c.type = CommandType::setEqBand; c.value2 = 0.0; break;
        case T::eqMid: c.type = CommandType::setEqBand; c.value2 = 1.0; break;
        case T::eqHigh: c.type = CommandType::setEqBand; c.value2 = 2.0; break;
        case T::filter: c.type = CommandType::setFilter; break;
        case T::crossfader: c.type = CommandType::setCrossfader; break;
        case T::trim: c.type = CommandType::setGain; break;
        case T::fxAmount: c.type = CommandType::setFxAmount; break;
        case T::tempo: c.type = CommandType::setTempo; break;
    }
    applyCommand (c, true);
}

//==============================================================================
void AudioEngine::applyMessage (Message& message) noexcept
{
    switch (message.kind)
    {
        case Message::Kind::script:
            if (script != nullptr)
                retire (script);
            script = message.script;
            message.script = nullptr;
            pubScriptFinished.store (false, std::memory_order_relaxed);
            return;

        case Message::Kind::cancelScript:
            if (script != nullptr)
            {
                retire (script);
                script = nullptr;
                pubScriptId.store (0, std::memory_order_relaxed);
            }
            return;

        case Message::Kind::track:
        {
            const auto& cmd = message.command;
            if (cmd.deck < 0 || cmd.deck >= numDecks())
            {
                retire (message.track);
                return;
            }
            auto& deck = *decks[static_cast<size_t> (cmd.deck)];
            retire (deck.holder);
            deck.holder = message.track;
            message.track = nullptr;
            deck.player.setTrack (deck.track());
            deck.playing = false;
            deck.afterFade = Deck::AfterFade::nothing;
            deck.fade.setCurrentAndTargetValue (0.0f);
            deck.pendingSeek = -1.0;
            deck.declick.setCurrentAndTargetValue (1.0f);
            deck.gridBpm = 0.0;
            deck.syncTarget = -1;
            deck.syncLock = false;
            deck.player.setRateCorrection (0.0);
            deck.fx.reset();
            deck.strip.reset();
            return;
        }

        case Message::Kind::command:
            applyCommand (message.command, false);
            return;
    }
}

void AudioEngine::applyCommand (const core::EngineCommand& cmd, bool fromScript) noexcept
{
    // Manual takeover: a direct command on a parameter that a script ramp is moving cancels that ramp.
    if (! fromScript && script != nullptr)
        for (std::size_t i = 0; i < script->script.ramps.size(); ++i)
            if (script->rampState[i] < 2 && core::commandOverridesRamp (cmd, script->script.ramps[i]))
                script->rampState[i] = 3;

    switch (cmd.type)
    {
        case CommandType::setCrossfader: crossfader.setTargetValue (static_cast<float> (cmd.value)); return;
        case CommandType::setCrossfaderCurve:
            curve = static_cast<core::CrossfaderCurve> (std::clamp (static_cast<int> (cmd.value), 0, 2));
            return;
        case CommandType::setMasterGain: masterGain.setTargetValue (static_cast<float> (cmd.value)); return;
        case CommandType::setHeadphoneMix: headphoneMix.setTargetValue (static_cast<float> (cmd.value)); return;
        case CommandType::emergencyFade:
            if (cmd.value < 0.0)
            {
                emergencyStopPending = false;
                emergency.reset (currentSampleRate.load (std::memory_order_relaxed), 0.05);
                emergency.setTargetValue (1.0f);
            }
            else
            {
                emergency.reset (currentSampleRate.load (std::memory_order_relaxed), std::max (0.01, cmd.value));
                emergency.setTargetValue (0.0f);
                emergencyStopPending = true;
            }
            return;
        default:
            break;
    }

    if (cmd.deck < 0 || cmd.deck >= numDecks())
        return;
    auto& deck = *decks[static_cast<size_t> (cmd.deck)];
    const auto hasTrack = deck.track() != nullptr;

    switch (cmd.type)
    {
        case CommandType::unloadTrack:
            retire (deck.holder);
            deck.holder = nullptr;
            deck.player.setTrack (nullptr);
            deck.playing = false;
            deck.fade.setCurrentAndTargetValue (0.0f);
            deck.gridBpm = 0.0;
            deck.syncTarget = -1;
            break;

        case CommandType::play:
            if (! hasTrack)
                break;
            if (deck.player.atEnd())
                deck.player.seek (0.0);
            if (! deck.playing && deck.syncTarget >= 0)
                alignPhaseForStart (deck);
            if (! deck.playing && ! fromScript)
                deck.startDelay = 0;
            deck.playing = true;
            deck.afterFade = Deck::AfterFade::nothing;
            deck.fade.setTargetValue (1.0f);
            break;

        case CommandType::pause:
        case CommandType::stop:
        {
            const auto after = cmd.type == CommandType::stop ? Deck::AfterFade::stop : Deck::AfterFade::pause;
            if (deck.playing)
            {
                deck.afterFade = after;
                deck.fade.setTargetValue (0.0f);
            }
            else if (after == Deck::AfterFade::stop && hasTrack)
                deck.player.seek (0.0);
            break;
        }

        case CommandType::seek:
            if (! hasTrack)
                break;
            if (deck.playing && deck.afterFade != Deck::AfterFade::nothing)
                deck.pendingSeek = cmd.value;   // pausing: jump once the fade-out has finished
            else if (deck.playing)
            {
                deck.pendingSeek = cmd.value;
                deck.declick.setTargetValue (0.0f);
            }
            else
                deck.player.seek (cmd.value);
            break;

        case CommandType::setGain:
            deck.trimValue = static_cast<float> (cmd.value);
            deck.strip.setTrim (deck.trimValue);
            break;
        case CommandType::setTempo:
            deck.player.setTempo (cmd.value);
            if (! fromScript)
                deck.syncLock = false;   // moving the tempo fader by hand releases sync
            break;
        case CommandType::setKeyLock: deck.player.setKeyLock (cmd.value != 0.0); break;
        case CommandType::setKeyShift: deck.player.setKeyShift (cmd.value); break;
        case CommandType::setEqBand: deck.strip.setEqGain (static_cast<int> (cmd.value2), static_cast<float> (cmd.value)); break;
        case CommandType::setFilter: deck.strip.setFilter (static_cast<float> (cmd.value)); break;
        case CommandType::setVolume: deck.volume.setTargetValue (static_cast<float> (cmd.value)); break;
        case CommandType::setCueMonitor: deck.cue = cmd.value != 0.0; break;
        case CommandType::setCrossfaderAssign:
            deck.assign = static_cast<core::CrossfaderAssign> (std::clamp (static_cast<int> (cmd.value), 0, 2));
            break;
        case CommandType::setLoop:
            if (hasTrack)
                deck.player.setLoop (cmd.value, cmd.value2);
            break;
        case CommandType::clearLoop: deck.player.clearLoop(); break;
        case CommandType::nudge: deck.player.setNudge (cmd.value); break;
        case CommandType::setBeatgrid:
            deck.gridBpm = cmd.value;
            deck.gridDownbeat = cmd.value2;
            break;

        case CommandType::syncTo:
        {
            const auto other = static_cast<int> (cmd.value);
            if (other < 0 || other >= numDecks() || other == cmd.deck)
                break;
            auto& master = *decks[static_cast<size_t> (other)];
            if (deck.gridBpm <= 0.0 || master.gridBpm <= 0.0)
                break;   // no beat information: nothing to sync to
            deck.syncTarget = other;
            deck.syncLock = cmd.value2 != 0.0;
            if (master.syncTarget == cmd.deck)
                master.syncTarget = -1;   // never lock two decks to each other
            deck.player.setTempo (std::clamp (master.gridBpm * master.player.tempoRatio() / deck.gridBpm,
                                              core::EngineLimits::kMinTempo, core::EngineLimits::kMaxTempo));
            if (deck.playing && master.playing)
            {
                auto diff = beatPhaseOf (deck) - beatPhaseOf (master);
                diff -= std::round (diff);
                if (std::abs (diff) > 0.01)
                {
                    deck.pendingSeek = std::max (0.0, deck.player.positionSeconds() - diff * 60.0 / deck.gridBpm);
                    deck.declick.setTargetValue (0.0f);
                }
            }
            else if (! deck.playing)
                deck.alignOnStart = true;
            if (! deck.syncLock)
                deck.syncTarget = deck.playing ? -1 : other;   // one-shot sync still aligns at the next play
            break;
        }

        case CommandType::syncOff:
            deck.syncTarget = -1;
            deck.syncLock = false;
            deck.player.setRateCorrection (0.0);
            break;

        case CommandType::setFxType: deck.fx.setType (static_cast<FxType> (static_cast<int> (cmd.value))); break;
        case CommandType::setFxAmount: deck.fx.setAmount (static_cast<float> (cmd.value)); break;
        case CommandType::setFxBeats: deck.fx.setBeats (cmd.value); break;

        default:
            break;
    }
}

void AudioEngine::retire (detail::TrackHolder* track) noexcept
{
    if (track == nullptr)
        return;
    detail::Garbage g;
    g.track = track;
    if (! garbage.push (std::move (g)))
        jassertfalse;   // unreachable by construction; leaking beats freeing memory on the audio thread
}

void AudioEngine::retire (detail::ScriptHolder* s) noexcept
{
    if (s == nullptr)
        return;
    detail::Garbage g;
    g.script = s;
    if (! garbage.push (std::move (g)))
        jassertfalse;
}

//==============================================================================
void AudioEngine::renderDeck (Deck& deck, int startSample, int numSamples) noexcept
{
    const auto fxTail = deck.fx.hasTail();
    if (deck.track() == nullptr || (! deck.playing && ! fxTail))
    {
        deck.volume.skip (numSamples);
        deck.xfGain.skip (numSamples);
        return;
    }

    auto* L = deckScratch.getWritePointer (0);
    auto* R = deckScratch.getWritePointer (1);

    int silentLead = 0;
    if (deck.playing)
    {
        if (deck.startDelay > 0)
        {
            silentLead = std::min (deck.startDelay, numSamples);
            deck.startDelay -= silentLead;
            std::fill_n (L, silentLead, 0.0f);
            std::fill_n (R, silentLead, 0.0f);
            if (silentLead < numSamples && deck.alignOnStart)
                alignPhaseForStart (deck);
        }
        if (silentLead < numSamples)
            deck.player.render (L + silentLead, R + silentLead, numSamples - silentLead);
    }
    else
    {
        std::fill_n (L, numSamples, 0.0f);
        std::fill_n (R, numSamples, 0.0f);
    }

    deck.strip.process (L, R, numSamples);

    // Cue bus (pre-fader, pre-FX)
    if (deck.cue && deck.playing)
    {
        cueBus.addFrom (0, startSample, deckScratch, 0, 0, numSamples);
        cueBus.addFrom (1, startSample, deckScratch, 1, 0, numSamples);
    }

    for (int i = 0; i < numSamples; ++i)
    {
        const auto transport = i < silentLead ? 0.0f : deck.fade.getNextValue() * deck.declick.getNextValue();
        const auto g = transport * deck.volume.getNextValue() * deck.xfGain.getNextValue();
        L[i] *= g;
        R[i] *= g;
    }

    const auto bpm = deck.gridBpm * deck.player.effectiveRate();
    deck.fx.process (L, R, numSamples, bpm, beatPhaseOf (deck));

    deck.blockPeak = std::max ({ deck.blockPeak, deckScratch.getMagnitude (0, 0, numSamples),
                                 deckScratch.getMagnitude (1, 0, numSamples) });
    masterBus.addFrom (0, startSample, deckScratch, 0, 0, numSamples);
    masterBus.addFrom (1, startSample, deckScratch, 1, 0, numSamples);

    // Seek fade-out finished: jump, then fade back in.
    if (deck.pendingSeek >= 0.0 && deck.afterFade == Deck::AfterFade::nothing && ! deck.declick.isSmoothing()
        && deck.declick.getCurrentValue() <= 0.0f)
    {
        deck.player.seek (deck.pendingSeek);
        deck.pendingSeek = -1.0;
        deck.declick.setTargetValue (1.0f);
    }

    // Transport fade-out finished: complete the pending pause/stop.
    if (deck.afterFade != Deck::AfterFade::nothing && ! deck.fade.isSmoothing() && deck.fade.getCurrentValue() <= 0.0f)
    {
        deck.playing = false;
        if (deck.afterFade == Deck::AfterFade::stop)
            deck.player.seek (0.0);
        if (deck.pendingSeek >= 0.0)
        {
            deck.player.seek (deck.pendingSeek);
            deck.pendingSeek = -1.0;
        }
        deck.declick.setCurrentAndTargetValue (1.0f);
        deck.afterFade = Deck::AfterFade::nothing;
    }

    if (deck.playing && deck.player.atEnd())
    {
        deck.playing = false;
        deck.fade.setCurrentAndTargetValue (0.0f);
    }
}

void AudioEngine::publish (Deck& deck) noexcept
{
    constexpr auto r = std::memory_order_relaxed;
    const auto* t = deck.track();
    deck.pubLoaded.store (t != nullptr, r);
    deck.pubPlaying.store (deck.playing, r);
    deck.pubPosition.store (t != nullptr ? deck.player.positionSeconds() : 0.0, r);
    deck.pubLength.store (t != nullptr ? t->lengthSeconds() : 0.0, r);
    deck.pubPeak.store (deck.blockPeak, r);
    deck.pubTempo.store (deck.player.tempoRatio(), r);
    deck.pubRate.store (deck.player.effectiveRate(), r);
    deck.pubKeyLock.store (deck.player.keyLockEnabled(), r);
    deck.pubKeyShift.store (deck.player.keyShift(), r);
    deck.pubGridBpm.store (deck.gridBpm, r);
    deck.pubBeatPhase.store (beatPhaseOf (deck), r);
    deck.pubSync.store (deck.syncLock ? deck.syncTarget : -1, r);
    deck.pubLooping.store (deck.player.isLooping(), r);
    deck.pubLoopStart.store (deck.player.loopStartSeconds(), r);
    deck.pubLoopEnd.store (deck.player.loopEndSeconds(), r);
    deck.pubVolume.store (deck.volume.getTargetValue(), r);
    deck.pubTrim.store (deck.trimValue, r);
    for (int b = 0; b < 3; ++b)
        deck.pubEq[b].store (deck.strip.eqGain (b), r);
    deck.pubFilter.store (deck.strip.filterTarget(), r);
    deck.pubCue.store (deck.cue, r);
    deck.pubAssign.store (static_cast<int> (deck.assign), r);
    deck.pubFxType.store (static_cast<int> (deck.fx.type()), r);
    deck.pubFxAmount.store (deck.fx.amount(), r);
    deck.pubFxBeats.store (deck.fx.beats(), r);
}

} // namespace aidj::audio
