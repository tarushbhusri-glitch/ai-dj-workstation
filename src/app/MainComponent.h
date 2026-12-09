#pragma once
// Milestone 0 main screen: audio device selection + single-deck playback proof of concept.
// This is the presentation layer: it sends commands to the AudioEngine and renders the
// engine's published snapshots. It never touches audio buffers.

#include "Theme.h"

#include "aidj/audio/AudioEngine.h"
#include "aidj/audio/DeviceSettings.h"
#include "aidj/audio/TrackLoader.h"

#include <juce_audio_utils/juce_audio_utils.h>

namespace aidj::app
{

class LevelMeter final : public juce::Component
{
public:
    void setLevel (float linearPeak);
    void paint (juce::Graphics& g) override;

private:
    float displayed = 0.0f;
};

class MainComponent final : public juce::Component,
                            public juce::FileDragAndDropTarget,
                            private juce::Timer,
                            private juce::ChangeListener
{
public:
    MainComponent();
    ~MainComponent() override;

    /** Loads a file onto deck A. Returns true on success; errors are shown in the status line. */
    bool loadFile (const juce::File& file);

    /** Text summary used by --smoke-test. */
    [[nodiscard]] juce::String describeState();

    void paint (juce::Graphics& g) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress& key) override;

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;

private:
    void timerCallback() override;
    void changeListenerCallback (juce::ChangeBroadcaster* source) override;

    void chooseFile();
    void togglePlay();
    void sendCommand (core::CommandType type, double value = 0.0);
    void showAudioSettings();
    void setStatus (const juce::String& text, juce::Colour colour);
    void updateDeviceLabel();

    static constexpr int deckIndex = 0;

    Theme theme;

    // Declaration order matters for destruction: the read-ahead thread must outlive the
    // engine, and the engine must outlive the player/device callback (removed in the destructor).
    juce::AudioDeviceManager deviceManager;
    juce::TimeSliceThread readAheadThread { "Audio read-ahead" };
    audio::TrackLoader loader;
    audio::AudioEngine engine;
    juce::AudioSourcePlayer player;

    juce::Label titleLabel, deviceLabel, trackLabel, trackDetailsLabel, timeLabel, gainLabel, statusLabel;
    juce::TextButton loadButton { "Load track..." }, playButton { "Play" }, stopButton { "Stop" },
                     settingsButton { "Audio settings" };
    juce::Slider positionSlider, gainSlider;
    LevelMeter meter;

    std::unique_ptr<juce::FileChooser> chooser;
    juce::Component::SafePointer<juce::DialogWindow> settingsWindow;
    bool userIsDraggingPosition = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};

} // namespace aidj::app
