#pragma once
// Real-time audio engine (spec Part 5.5 / Part 9).
//
// Signal flow per deck:
//   DeckPlayer (memory -> varispeed / time-stretch, loops)
//   -> ChannelStrip (trim, 3-band isolator EQ, DJ filter)      -> [cue bus tap, pre-fader]
//   -> channel fader x crossfader gain
//   -> DeckEffects (echo / reverb / flanger / gate, tails continue after the fader closes)
//   -> master bus -> master gain -> emergency fade -> limiter -> outputs 1/2
// Headphones (outputs 3/4, when the device has them): cue bus blended with master.
//
// Threading contract
// ------------------
//  * Control thread (JUCE message thread, the DJ control layer, the AI DJ service): loadTrack(),
//    post(), submitScript(), snapshot(), collectGarbage(). These may allocate and block briefly.
//    Only ONE control thread may call the mutating methods (single-producer queue); other
//    threads must marshal through it.
//  * Audio thread: getNextAudioBlock(). It never allocates, never opens files, never waits on
//    locks and never frees memory. Requests reach it only through a lock-free SPSC queue of
//    validated messages; retired payloads (tracks, scripts) travel back through a second
//    SPSC queue and are freed by collectGarbage() on the control thread.
//  * The engine never waits for the AI, the database, the network or the file system. A
//    submitted automation script executes on the audio thread against deck positions, so
//    playback and transitions continue even if the AI thread stalls or dies.

#include "aidj/audio/DecodedTrack.h"
#include "aidj/core/Automation.h"
#include "aidj/core/EngineCommand.h"
#include "aidj/core/MixerMath.h"
#include "aidj/core/SpscQueue.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <atomic>
#include <memory>
#include <vector>

namespace aidj::audio
{

namespace detail
{
struct TrackHolder;    // keeps a DecodedTrack alive while the audio thread uses it
struct ScriptHolder;   // an AutomationScript plus its execution state

struct EngineMessage
{
    enum class Kind : std::uint8_t { command, track, script, cancelScript };
    Kind kind = Kind::command;
    core::EngineCommand command;
    TrackHolder* track = nullptr;     // ownership transfers with the message
    ScriptHolder* script = nullptr;   // ownership transfers with the message
};

struct Garbage
{
    TrackHolder* track = nullptr;
    ScriptHolder* script = nullptr;
};
} // namespace detail

struct DeckSnapshot
{
    bool loaded = false;
    bool playing = false;
    double positionSeconds = 0.0;
    double lengthSeconds = 0.0;
    float peakLevel = 0.0f;          // linear peak of the last block, post-fader
    juce::String trackName;

    double tempoRatio = 1.0;         // fader setting
    double effectiveRate = 1.0;      // including nudge / sync correction
    bool keyLock = false;
    double keyShift = 0.0;
    double gridBpm = 0.0;            // BPM of the original audio, 0 if unknown
    double effectiveBpm = 0.0;       // gridBpm x effective rate
    double beatPhase = 0.0;          // 0..1 position within the current beat (valid when gridBpm > 0)
    int syncLockedTo = -1;           // deck index, -1 = free running

    bool looping = false;
    double loopStart = 0.0, loopEnd = 0.0;

    float volume = 1.0f;
    float trim = 1.0f;
    float eq[3] { 1.0f, 1.0f, 1.0f };
    float filter = 0.0f;
    bool cue = false;
    int crossfaderAssign = 0;
    int fxType = 0;
    float fxAmount = 0.0f;
    double fxBeats = 0.5;
};

struct MasterSnapshot
{
    double crossfader = 0.0;
    int crossfaderCurve = 0;
    float masterGain = 1.0f;
    float peakLeft = 0.0f, peakRight = 0.0f;
    bool emergencyFadeActive = false;
    std::uint64_t framesRendered = 0;
    double sampleRate = 0.0;
    std::uint64_t activeScriptId = 0;      // 0 = none
    int scriptStepsDone = 0;
    int scriptStepsTotal = 0;
    int scriptStepsOverridden = 0;         // ramps cancelled by manual takeover
    bool scriptFinished = false;
    std::uint64_t lastFinishedScriptId = 0;
};

class AudioEngine final : public juce::AudioSource
{
public:
    struct Options
    {
        int numDecks = 2;   // the engine is N-deck; the UI currently exposes two (spec 12.3: four-deck ready)
        int commandQueueCapacity = 1024;
        double fadeSeconds = 0.010;     // click-free start/pause/stop ramp
        double declickSeconds = 0.004;  // fade around seeks / loop sets
    };

    AudioEngine();
    explicit AudioEngine (Options options);
    ~AudioEngine() override;

    //== Control-thread API =====================================================
    /** Hands a decoded track to `deck` (replacing what is there, stopping playback). */
    core::CommandError loadTrack (int deck, std::shared_ptr<const DecodedTrack> track);

    /** Validates and queues a command for the audio thread. */
    core::CommandError post (const core::EngineCommand& command);

    /** Validates and starts an automation script, replacing any running one. Returns an error text or empty. */
    std::string submitScript (core::AutomationScript script);

    /** Stops the running script; parameters keep their current values. */
    void cancelScript();

    [[nodiscard]] DeckSnapshot snapshot (int deck) const;
    [[nodiscard]] MasterSnapshot masterSnapshot() const;
    [[nodiscard]] float masterPeakLevel() const noexcept;
    [[nodiscard]] int numDecks() const noexcept { return static_cast<int> (decks.size()); }
    [[nodiscard]] const core::EngineLimits& limits() const noexcept { return engineLimits; }

    /** The track a deck holds (control-thread view), or null. */
    [[nodiscard]] std::shared_ptr<const DecodedTrack> trackOnDeck (int deck) const;

    /** Frees payloads the audio thread has finished with. Call periodically (e.g. from a UI timer). */
    int collectGarbage();

    //== juce::AudioSource (audio thread / device lifecycle) ====================
    void prepareToPlay (int samplesPerBlockExpected, double sampleRate) override;
    void releaseResources() override;
    void getNextAudioBlock (const juce::AudioSourceChannelInfo& bufferToFill) override;

private:
    struct Deck;
    using Message = detail::EngineMessage;

    // Control-thread view of each deck, used to validate commands before queuing.
    struct ControlMirror
    {
        bool loaded = false;
        double lengthSeconds = 0.0;
        juce::String trackName;
        std::shared_ptr<const DecodedTrack> track;
    };

    void prepareDecks (int blockSize, double sampleRate);
    void applyMessage (Message& message) noexcept;
    void applyCommand (const core::EngineCommand& command, bool fromScript) noexcept;
    void applyRampValue (const core::Ramp& ramp, double value) noexcept;
    void runScript (int blockSamples) noexcept;
    void retire (detail::TrackHolder* track) noexcept;
    void retire (detail::ScriptHolder* script) noexcept;
    void renderDeck (Deck& deck, int startSample, int numSamples) noexcept;
    void updateSyncCorrection (Deck& deck) noexcept;
    void alignPhaseForStart (Deck& deck) noexcept;
    [[nodiscard]] double beatPhaseOf (const Deck& deck) const noexcept;
    void publish (Deck& deck) noexcept;

    Options options;
    core::EngineLimits engineLimits;

    std::vector<std::unique_ptr<Deck>> decks;
    std::vector<ControlMirror> mirrors;

    core::SpscQueue<Message> commands;
    core::SpscQueue<detail::Garbage> garbage;

    std::atomic<double> currentSampleRate { 44100.0 };
    std::atomic<int> currentBlockSize { 512 };
    std::atomic<bool> prepared { false };

    // Master section (audio thread)
    juce::SmoothedValue<float> crossfader { 0.0f };
    core::CrossfaderCurve curve = core::CrossfaderCurve::dipless;   // both decks at full level in the centre
    juce::SmoothedValue<float> masterGain { 1.0f };
    juce::SmoothedValue<float> headphoneMix { 0.5f };
    juce::SmoothedValue<float> emergency { 1.0f };
    bool emergencyStopPending = false;
    detail::ScriptHolder* script = nullptr;
    std::uint64_t framesRendered = 0;

    struct MasterLimiter;
    std::unique_ptr<MasterLimiter> limiter;

    juce::AudioBuffer<float> deckScratch;   // per-deck render buffer
    juce::AudioBuffer<float> masterBus, cueBus;

    // Published for the control thread
    std::atomic<float> pubPeakL { 0.0f }, pubPeakR { 0.0f };
    std::atomic<float> pubCrossfader { 0.0f }, pubMasterGain { 1.0f };
    std::atomic<int> pubCurve { 0 };
    std::atomic<bool> pubEmergency { false };
    std::atomic<std::uint64_t> pubFrames { 0 };
    std::atomic<std::uint64_t> pubScriptId { 0 }, pubLastFinishedScript { 0 };
    std::atomic<int> pubScriptDone { 0 }, pubScriptTotal { 0 }, pubScriptOverridden { 0 };
    std::atomic<bool> pubScriptFinished { false };

    std::uint64_t nextScriptId = 1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AudioEngine)
};

} // namespace aidj::audio
