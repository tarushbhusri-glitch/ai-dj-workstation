#include "aidj/audio/AudioEngine.h"

#include <algorithm>
#include <cmath>

namespace aidj::audio
{

using core::CommandError;
using core::CommandType;

//==============================================================================
// A decoded, prepared track: reader -> (optional read-ahead buffer) -> resampler.
struct detail::EngineTrack
{
    EngineTrack (OpenedTrack&& opened, juce::TimeSliceThread* thread, int readAheadSamples)
        : info (opened.info)
    {
        readerSource = std::make_unique<juce::AudioFormatReaderSource> (opened.reader.release(), true);
        readerSource->setLooping (false);

        juce::PositionableAudioSource* input = readerSource.get();

        if (thread != nullptr)
        {
            buffered = std::make_unique<juce::BufferingAudioSource> (readerSource.get(), *thread, false,
                                                                     readAheadSamples, kChannels);
            input = buffered.get();
        }

        positionable = input;
        resampler = std::make_unique<juce::ResamplingAudioSource> (input, false, kChannels);
    }

    ~EngineTrack()
    {
        resampler.reset();   // must go before the sources it reads from
        buffered.reset();
        readerSource.reset();
    }

    void prepare (int blockSize, double deviceRate)
    {
        preparedRate = deviceRate;
        resampler->setResamplingRatio (info.sampleRate / deviceRate);
        resampler->prepareToPlay (blockSize, deviceRate);
    }

    [[nodiscard]] double positionSeconds() const noexcept
    {
        return static_cast<double> (positionable->getNextReadPosition()) / info.sampleRate;
    }

    [[nodiscard]] bool atEnd() const noexcept
    {
        return positionable->getNextReadPosition() >= info.lengthInSamples;
    }

    static constexpr int kChannels = 2;

    TrackInfo info;
    double preparedRate = 0.0;
    std::unique_ptr<juce::AudioFormatReaderSource> readerSource;
    std::unique_ptr<juce::BufferingAudioSource> buffered;
    std::unique_ptr<juce::ResamplingAudioSource> resampler;
    juce::PositionableAudioSource* positionable = nullptr;
};

//==============================================================================
struct AudioEngine::Deck
{
    enum class AfterFade { nothing, pause, stop };

    // Audio-thread state
    Track* track = nullptr;
    bool playing = false;
    AfterFade afterFade = AfterFade::nothing;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> fade;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> gain;
    float blockPeak = 0.0f;

    // Published for the control thread
    std::atomic<bool> loaded { false };
    std::atomic<bool> isPlaying { false };
    std::atomic<double> positionSeconds { 0.0 };
    std::atomic<double> lengthSeconds { 0.0 };
    std::atomic<float> peak { 0.0f };
};

//==============================================================================
AudioEngine::AudioEngine() : AudioEngine (Options {}) {}

AudioEngine::AudioEngine (Options opts)
    : options (opts),
      commands (static_cast<std::size_t> (std::max (8, opts.commandQueueCapacity))),
      // Each queued load can retire at most one track; collectGarbage() runs before every
      // load, so this capacity cannot be exceeded in normal operation.
      garbage (static_cast<std::size_t> (2 * std::max (8, opts.commandQueueCapacity) + std::max (1, opts.numDecks)))
{
    engineLimits.numDecks = std::max (1, opts.numDecks);

    for (int i = 0; i < engineLimits.numDecks; ++i)
    {
        auto deck = std::make_unique<Deck>();
        deck->fade.setCurrentAndTargetValue (0.0f);
        deck->gain.setCurrentAndTargetValue (1.0f);
        decks.push_back (std::move (deck));
    }

    mirrors.resize (decks.size());
    scratch.setSize (Track::kChannels, 1024);
}

AudioEngine::~AudioEngine()
{
    // The device callback must already be detached (AudioSourcePlayer::setSource(nullptr)).
    while (auto m = commands.pop())
        delete m->track;

    for (auto& deck : decks)
    {
        delete deck->track;
        deck->track = nullptr;
    }

    collectGarbage();
}

//==============================================================================
CommandError AudioEngine::loadTrack (int deckIndex, OpenedTrack&& opened)
{
    if (deckIndex < 0 || deckIndex >= numDecks())
        return CommandError::invalidDeck;

    if (! opened.ok())
        return CommandError::notLoaded;

    collectGarbage();

    auto track = std::make_unique<Track> (std::move (opened), options.readAheadThread, options.readAheadSamples);
    track->prepare (currentBlockSize.load(), currentSampleRate.load());

    const auto length = track->info.lengthSeconds();
    const auto name = track->info.file.getFileNameWithoutExtension();

    Message message;
    message.command = { CommandType::loadTrack, deckIndex, 0.0 };
    message.track = track.get();

    if (! commands.push (std::move (message)))
        return CommandError::queueFull;   // unique_ptr still owns the track

    track.release();   // now owned by the audio thread
    auto& mirror = mirrors[static_cast<size_t> (deckIndex)];
    mirror.loaded = true;
    mirror.lengthSeconds = length;
    mirror.trackName = name;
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
    message.command = command;

    if (! commands.push (std::move (message)))
        return CommandError::queueFull;

    if (command.type == CommandType::unloadTrack)
        mirrors[static_cast<size_t> (command.deck)] = {};

    return CommandError::none;
}

DeckSnapshot AudioEngine::snapshot (int deckIndex) const
{
    DeckSnapshot s;
    if (deckIndex < 0 || deckIndex >= numDecks())
        return s;

    const auto& deck = *decks[static_cast<size_t> (deckIndex)];
    const auto& mirror = mirrors[static_cast<size_t> (deckIndex)];

    // Track identity comes from the control-side record so the UI is correct even before the
    // audio thread has consumed the load (or when no audio device is running at all).
    s.loaded = mirror.loaded;
    s.lengthSeconds = mirror.lengthSeconds;
    s.trackName = mirror.trackName;

    // Live state comes from the audio thread. Only trust it once that thread has installed the track.
    if (deck.loaded.load (std::memory_order_relaxed) == mirror.loaded)
    {
        s.playing = deck.isPlaying.load (std::memory_order_relaxed);
        s.positionSeconds = deck.positionSeconds.load (std::memory_order_relaxed);
        s.peakLevel = deck.peak.load (std::memory_order_relaxed);
    }
    return s;
}

int AudioEngine::collectGarbage()
{
    int freed = 0;
    while (auto t = garbage.pop())
    {
        delete *t;
        ++freed;
    }
    return freed;
}

//==============================================================================
void AudioEngine::prepareToPlay (int samplesPerBlockExpected, double sampleRate)
{
    // Called while the device callback is stopped, so touching audio-thread state is safe.
    const auto block = std::max (1, samplesPerBlockExpected);
    currentSampleRate.store (sampleRate);
    currentBlockSize.store (block);

    scratch.setSize (Track::kChannels, std::max (block, 1024), false, true, false);

    for (auto& deck : decks)
    {
        deck->fade.reset (sampleRate, options.fadeSeconds);
        deck->gain.reset (sampleRate, 0.020);

        if (deck->track != nullptr && deck->track->preparedRate != sampleRate)
            deck->track->prepare (block, sampleRate);
    }
}

void AudioEngine::releaseResources()
{
    for (auto& deck : decks)
        if (deck->track != nullptr)
            deck->track->resampler->releaseResources();
}

void AudioEngine::getNextAudioBlock (const juce::AudioSourceChannelInfo& info)
{
    juce::ScopedNoDenormals noDenormals;
    info.clearActiveBufferRegion();

    while (auto message = commands.pop())
        applyMessage (*message);

    for (auto& deck : decks)
        deck->blockPeak = 0.0f;

    const auto chunkSize = scratch.getNumSamples();
    for (int done = 0; done < info.numSamples; done += chunkSize)
    {
        const auto n = std::min (chunkSize, info.numSamples - done);
        for (auto& deck : decks)
            renderDeck (*deck, *info.buffer, info.startSample + done, n);
    }

    float master = 0.0f;
    for (int ch = 0; ch < info.buffer->getNumChannels(); ++ch)
        master = std::max (master, info.buffer->getMagnitude (ch, info.startSample, info.numSamples));
    masterPeak.store (master, std::memory_order_relaxed);

    for (auto& deck : decks)
        publish (*deck);
}

//==============================================================================
void AudioEngine::applyMessage (Message& message) noexcept
{
    const auto& cmd = message.command;
    if (cmd.deck < 0 || cmd.deck >= numDecks())
    {
        retire (message.track);
        return;
    }

    auto& deck = *decks[static_cast<size_t> (cmd.deck)];

    switch (cmd.type)
    {
        case CommandType::loadTrack:
        {
            retire (deck.track);
            deck.track = message.track;
            message.track = nullptr;

            const auto rate = currentSampleRate.load (std::memory_order_relaxed);
            if (deck.track != nullptr && deck.track->preparedRate != rate)
                deck.track->resampler->setResamplingRatio (deck.track->info.sampleRate / rate);

            deck.playing = false;
            deck.afterFade = Deck::AfterFade::nothing;
            deck.fade.setCurrentAndTargetValue (0.0f);
            break;
        }

        case CommandType::unloadTrack:
            retire (deck.track);
            deck.track = nullptr;
            deck.playing = false;
            deck.fade.setCurrentAndTargetValue (0.0f);
            break;

        case CommandType::play:
            if (deck.track == nullptr)
                break;
            if (deck.track->atEnd())
                seekDeck (deck, 0.0);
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
            else if (after == Deck::AfterFade::stop && deck.track != nullptr)
            {
                seekDeck (deck, 0.0);
            }
            break;
        }

        case CommandType::seek:
            if (deck.track != nullptr)
                seekDeck (deck, cmd.value);
            break;

        case CommandType::setGain:
            deck.gain.setTargetValue (static_cast<float> (std::max (cmd.value, 1.0e-5)));
            break;
    }
}

void AudioEngine::retire (Track* track) noexcept
{
    if (track == nullptr)
        return;

    if (! garbage.push (std::move (track)))
    {
        // Should be unreachable (see capacity comment in the constructor). Leaking is
        // preferable to freeing memory on the audio thread.
        jassertfalse;
    }
}

void AudioEngine::seekDeck (Deck& deck, double seconds) noexcept
{
    auto& t = *deck.track;
    const auto target = juce::jlimit<juce::int64> (0, t.info.lengthInSamples,
                                                   static_cast<juce::int64> (seconds * t.info.sampleRate));
    t.positionable->setNextReadPosition (target);
    t.resampler->flushBuffers();
}

void AudioEngine::renderDeck (Deck& deck, juce::AudioBuffer<float>& out, int startSample, int numSamples) noexcept
{
    if (deck.track == nullptr || ! deck.playing)
        return;

    auto& t = *deck.track;
    juce::AudioSourceChannelInfo chunk (&scratch, 0, numSamples);
    t.resampler->getNextAudioBlock (chunk);

    auto* left = scratch.getWritePointer (0);
    auto* right = scratch.getWritePointer (1);

    for (int i = 0; i < numSamples; ++i)
    {
        const auto g = deck.fade.getNextValue() * deck.gain.getNextValue();
        left[i] *= g;
        right[i] *= g;
    }

    deck.blockPeak = std::max ({ deck.blockPeak,
                                 scratch.getMagnitude (0, 0, numSamples),
                                 scratch.getMagnitude (1, 0, numSamples) });

    const auto outChannels = out.getNumChannels();
    if (outChannels == 1)
    {
        out.addFrom (0, startSample, scratch, 0, 0, numSamples, 0.5f);
        out.addFrom (0, startSample, scratch, 1, 0, numSamples, 0.5f);
    }
    else if (outChannels >= 2)
    {
        out.addFrom (0, startSample, scratch, 0, 0, numSamples);
        out.addFrom (1, startSample, scratch, 1, 0, numSamples);
    }

    // Fade-out finished: complete the pending pause/stop.
    if (deck.afterFade != Deck::AfterFade::nothing && ! deck.fade.isSmoothing()
        && deck.fade.getCurrentValue() <= 0.0f)
    {
        deck.playing = false;
        if (deck.afterFade == Deck::AfterFade::stop)
            seekDeck (deck, 0.0);
        deck.afterFade = Deck::AfterFade::nothing;
    }

    if (t.atEnd())
    {
        deck.playing = false;
        deck.fade.setCurrentAndTargetValue (0.0f);
    }
}

void AudioEngine::publish (Deck& deck) noexcept
{
    const auto* t = deck.track;
    deck.loaded.store (t != nullptr, std::memory_order_relaxed);
    deck.isPlaying.store (deck.playing, std::memory_order_relaxed);
    deck.positionSeconds.store (t != nullptr ? std::min (t->positionSeconds(), t->info.lengthSeconds()) : 0.0,
                                std::memory_order_relaxed);
    deck.lengthSeconds.store (t != nullptr ? t->info.lengthSeconds() : 0.0, std::memory_order_relaxed);
    deck.peak.store (deck.blockPeak, std::memory_order_relaxed);
}

} // namespace aidj::audio
