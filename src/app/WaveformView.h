#pragma once
// Waveform displays (spec 12.3): a whole-track overview with cue/loop markers (click to seek)
// and a zoomed scrolling waveform with a centred playhead and the beat grid.
// Colours encode frequency content: low = blue, mid = green, high = white.

#include "Theme.h"

#include "aidj/audio/AudioEngine.h"
#include "aidj/core/MusicProfile.h"

#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace aidj::app
{

struct WaveformMarkers
{
    double mainCue = 0.0;
    std::vector<std::pair<int, double>> hotCues;   // slot (1..8), time
    bool looping = false;
    double loopStart = 0.0, loopEnd = 0.0;
};

class WaveformBase : public juce::Component
{
public:
    void setTrack (std::shared_ptr<const audio::DecodedTrack> track, std::shared_ptr<const core::TrackAnalysis> analysis);
    void setDeckColour (juce::Colour c) { deckColour = c; }
    void setLabel (juce::String text) { label = std::move (text); }
    void setState (double positionSeconds, const WaveformMarkers& markers);

    std::function<void (double)> onSeek;

protected:
    /** Draws bins [b0, b1) of the waveform into `column` (one pixel wide). */
    void drawColumn (juce::Graphics& g, float x, float width, float top, float height, double b0, double b1) const;
    [[nodiscard]] double lengthSeconds() const noexcept { return track != nullptr ? track->lengthSeconds() : 0.0; }
    virtual void trackChanged() {}

    std::shared_ptr<const audio::DecodedTrack> track;
    std::shared_ptr<const core::TrackAnalysis> analysis;
    juce::Colour deckColour = Colours::deckA;
    juce::String label;
    double position = 0.0;
    WaveformMarkers markers;
};

class OverviewWaveform final : public WaveformBase
{
public:
    void paint (juce::Graphics& g) override;
    void resized() override { cache = {}; }
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;

private:
    void trackChanged() override { cache = {}; }
    juce::Image cache;
};

class ScrollingWaveform final : public WaveformBase
{
public:
    /** Visible window in seconds (zoom). */
    void setWindowSeconds (double seconds) { windowSeconds = juce::jlimit (2.0, 32.0, seconds); repaint(); }
    [[nodiscard]] double windowSecondsShown() const noexcept { return windowSeconds; }

    void paint (juce::Graphics& g) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& wheel) override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;

    /** Scrub callbacks: drag the waveform to move through the track. */
    std::function<void (double)> onScrub;

private:
    double windowSeconds = 8.0;
    double dragStartPosition = 0.0;
    bool dragging = false;
};

} // namespace aidj::app
