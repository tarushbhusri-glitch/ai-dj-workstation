#pragma once
// Plays one in-memory DecodedTrack at a variable rate (spec MIX-07/08/09/15).
//
//  * Key lock off: varispeed (pitch follows tempo) with 4-point Hermite interpolation.
//  * Key lock on, or a key shift set: pitch-preserving time-stretching through
//    Signalsmith Stretch (MIT), configured once in prepare().
//  * Loops wrap sample-accurately inside the read loop.
//
// Audio-thread object: every method except prepare() is real-time safe (no allocation,
// no locks, no file access). prepare() must run while the audio callback is stopped.

#include "aidj/audio/DecodedTrack.h"

#include <memory>
#include <vector>

namespace aidj::audio
{

class DeckPlayer
{
public:
    DeckPlayer();
    ~DeckPlayer();
    DeckPlayer (const DeckPlayer&) = delete;
    DeckPlayer& operator= (const DeckPlayer&) = delete;

    /** Allocates processing buffers for the device rate / block size. Not real-time safe. */
    void prepare (double deviceSampleRate, int maxBlockSize);

    /** Installs a track (or nullptr) and rewinds. The pointer must outlive its use here. */
    void setTrack (const DecodedTrack* track) noexcept;
    [[nodiscard]] const DecodedTrack* track() const noexcept { return current; }

    /** Renders `numSamples` frames (device rate) into left/right and advances. Writes silence without a track. */
    void render (float* left, float* right, int numSamples) noexcept;

    void seek (double seconds) noexcept;

    /** Position of the audio currently being heard (seconds of the original track). */
    [[nodiscard]] double positionSeconds() const noexcept;
    [[nodiscard]] double lengthSeconds() const noexcept;
    [[nodiscard]] bool atEnd() const noexcept;

    void setTempo (double ratio) noexcept { tempo = ratio; }
    void setKeyLock (bool on) noexcept { keyLock = on; }
    void setKeyShift (double semitones) noexcept;
    void setNudge (double offset) noexcept { nudge = offset; }
    void setRateCorrection (double offset) noexcept { correction = offset; }

    [[nodiscard]] double tempoRatio() const noexcept { return tempo; }
    [[nodiscard]] bool keyLockEnabled() const noexcept { return keyLock; }
    [[nodiscard]] double keyShift() const noexcept { return keyShiftSemitones; }
    /** Overall playback rate including nudge and sync correction. */
    [[nodiscard]] double effectiveRate() const noexcept { return tempo * (1.0 + nudge + correction); }
    [[nodiscard]] bool isStretching() const noexcept { return stretchActive; }

    /** Loop in seconds of the original track. setLoop jumps to `start` if the playhead is past `end`. */
    void setLoop (double startSeconds, double endSeconds) noexcept;
    void clearLoop() noexcept { loopActive = false; }
    [[nodiscard]] bool isLooping() const noexcept { return loopActive; }
    [[nodiscard]] double loopStartSeconds() const noexcept;
    [[nodiscard]] double loopEndSeconds() const noexcept;

    /** Rate headroom covered by the pre-allocated buffers. */
    static constexpr double kMaxSupportedRate = 2.6;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;

    double readFrames (double from, double step, float* left, float* right, int n) const noexcept;
    double wrap (double p) const noexcept;
    void enterStretch (double heardFrame) noexcept;
    double stretchLatencyFrames (double rate) const noexcept;

    const DecodedTrack* current = nullptr;
    double deviceRate = 44100.0;
    int maxBlock = 0;

    double pos = 0.0;            // read position in source frames
    double inputCarry = 0.0;     // fractional input frames owed to the stretcher
    double tempo = 1.0, nudge = 0.0, correction = 0.0;
    double keyShiftSemitones = 0.0;
    bool keyLock = false;
    bool stretchActive = false;

    bool loopActive = false;
    double loopStart = 0.0, loopEnd = 0.0;   // source frames
};

} // namespace aidj::audio
