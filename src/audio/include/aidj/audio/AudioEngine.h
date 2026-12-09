#pragma once
// Real-time audio engine (spec Part 5.5 / Part 9).
//
// Threading contract
// ------------------
//  * "Control" thread (normally the JUCE message thread; later also the AI DJ
//    decision layer via the same API): loadTrack(), post(), snapshot(),
//    collectGarbage(). These may allocate, open files and block briefly.
//  * Audio thread: getNextAudioBlock(). It never allocates, never opens files, never
//    waits on locks held by the control thread, and never deletes objects. Control
//    requests reach it only through a lock-free SPSC queue of validated commands.
//    Retired tracks travel back through a second SPSC queue and are freed by
//    collectGarbage() on the control thread.
//  * Disk reads happen on an optional background TimeSliceThread (read-ahead
//    buffering), so the audio thread only copies from memory.
//
// Milestone 0 renders up to `numDecks` decks summed to stereo. The UI exposes one
// deck; two-deck mixing, EQ and crossfader arrive in Milestone 1.

#include "aidj/audio/TrackLoader.h"
#include "aidj/core/EngineCommand.h"
#include "aidj/core/SpscQueue.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <atomic>
#include <memory>
#include <vector>

namespace aidj::audio
{

namespace detail
{
struct EngineTrack;   // defined in AudioEngine.cpp

/** One entry in the control -> audio command queue. */
struct EngineMessage
{
    core::EngineCommand command;
    EngineTrack* track = nullptr;   // ownership transfers with the message (loadTrack only)
};
} // namespace detail

struct DeckSnapshot
{
    bool loaded = false;
    bool playing = false;
    double positionSeconds = 0.0;
    double lengthSeconds = 0.0;
    float peakLevel = 0.0f;       // linear peak of the last rendered block, post-gain
    juce::String trackName;
};

class AudioEngine final : public juce::AudioSource
{
public:
    struct Options
    {
        int numDecks = 2;
        /** Background thread for disk read-ahead. nullptr = decode inline (offline rendering/tests only). */
        juce::TimeSliceThread* readAheadThread = nullptr;
        int readAheadSamples = 65536;
        int commandQueueCapacity = 256;
        double fadeSeconds = 0.010;   // click-free start/pause/stop ramp
    };

    AudioEngine();
    explicit AudioEngine (Options options);
    ~AudioEngine() override;

    //== Control-thread API =====================================================
    /** Prepares an opened track and hands it to `deck`. Consumes `track` on success. */
    core::CommandError loadTrack (int deck, OpenedTrack&& track);

    /** Validates and queues a command for the audio thread. */
    core::CommandError post (const core::EngineCommand& command);

    [[nodiscard]] DeckSnapshot snapshot (int deck) const;
    [[nodiscard]] float masterPeakLevel() const noexcept { return masterPeak.load (std::memory_order_relaxed); }
    [[nodiscard]] int numDecks() const noexcept { return static_cast<int> (decks.size()); }
    [[nodiscard]] const core::EngineLimits& limits() const noexcept { return engineLimits; }

    /** Frees tracks the audio thread has finished with. Call periodically (e.g. from a UI timer). */
    int collectGarbage();

    //== juce::AudioSource (audio thread / device lifecycle) ====================
    void prepareToPlay (int samplesPerBlockExpected, double sampleRate) override;
    void releaseResources() override;
    void getNextAudioBlock (const juce::AudioSourceChannelInfo& bufferToFill) override;

private:
    using Track = detail::EngineTrack;
    using Message = detail::EngineMessage;
    struct Deck;

    // Control-thread view of each deck, used to validate commands before queuing.
    struct ControlMirror
    {
        bool loaded = false;
        double lengthSeconds = 0.0;
        juce::String trackName;
    };

    void applyMessage (Message& message) noexcept;
    void retire (Track* track) noexcept;
    void renderDeck (Deck& deck, juce::AudioBuffer<float>& out, int startSample, int numSamples) noexcept;
    void seekDeck (Deck& deck, double seconds) noexcept;
    void publish (Deck& deck) noexcept;

    Options options;
    core::EngineLimits engineLimits;

    std::vector<std::unique_ptr<Deck>> decks;
    std::vector<ControlMirror> mirrors;

    core::SpscQueue<Message> commands;
    core::SpscQueue<Track*> garbage;

    std::atomic<double> currentSampleRate { 44100.0 };
    std::atomic<int> currentBlockSize { 512 };
    std::atomic<float> masterPeak { 0.0f };

    juce::AudioBuffer<float> scratch;   // sized in prepareToPlay, used only on the audio thread

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AudioEngine)
};

} // namespace aidj::audio
