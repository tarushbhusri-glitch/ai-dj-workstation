#pragma once
// Owns the long-lived application services and wires them together:
//   audio device -> AudioEngine (real-time)        [audio layer]
//   LibraryDatabase (UI-thread connection)          [data layer]
//   LibraryScanner, TrackLoadService, DeckControllers [DJ control layer]
// The UI components receive a reference to this object and talk to the services; they never
// touch audio buffers or the database from the audio thread.

#include "aidj/audio/AudioEngine.h"
#include "aidj/audio/DeviceSettings.h"
#include "aidj/control/AnalysisService.h"
#include "aidj/control/AppPaths.h"
#include "aidj/control/AutoDj.h"
#include "aidj/control/DeckController.h"
#include "aidj/control/LibraryScanner.h"
#include "aidj/control/TrackLoadService.h"
#include "aidj/data/LibraryDatabase.h"

#include <juce_audio_utils/juce_audio_utils.h>

#include <array>
#include <memory>

namespace aidj::app
{

class MidiController;
class OnlineServices;

class AppServices final : private juce::Timer, public juce::ChangeBroadcaster
{
public:
    static constexpr int kNumDecks = 2;

    /** Opens the database and audio device. `openAudio` = false keeps the engine without a device (tests). */
    explicit AppServices (control::AppPaths paths, bool openAudio = true);
    ~AppServices() override;

    [[nodiscard]] const control::AppPaths& paths() const noexcept { return appPaths; }
    [[nodiscard]] juce::AudioDeviceManager& devices() noexcept { return deviceManager; }
    [[nodiscard]] audio::AudioEngine& engine() noexcept { return audioEngine; }
    [[nodiscard]] data::LibraryDatabase& db() noexcept { return *database; }
    [[nodiscard]] control::LibraryScanner& scanner() noexcept { return *libraryScanner; }
    [[nodiscard]] control::TrackLoadService& loader() noexcept { return trackLoader; }
    [[nodiscard]] control::AnalysisService& analysis() noexcept { return *analysisService; }
    [[nodiscard]] control::DeckController& deck (int index) noexcept { return *decks[static_cast<std::size_t> (index)]; }
    [[nodiscard]] control::AutoDj& autoDj() noexcept { return *autoDjController; }
    [[nodiscard]] MidiController& midi() noexcept { return *midiController; }
    [[nodiscard]] OnlineServices& online() noexcept { return *onlineServices; }

    [[nodiscard]] const juce::String& audioError() const noexcept { return deviceError; }
    [[nodiscard]] juce::String deviceSummary() { return audio::describeCurrentDevice (deviceManager); }
    void saveDeviceSettings();

    /** Bumped whenever the library content changes (scanner finished, edits); views re-query on change. */
    [[nodiscard]] int libraryGeneration() const noexcept { return generation; }
    void libraryChanged();

    /** Imports a file synchronously on the calling (message) thread. Returns the track id or 0. */
    std::int64_t importNow (const juce::File& file, juce::String* error = nullptr);

    //== AI DJ =================================================================
    /** The last set request the user typed (kept between runs). */
    [[nodiscard]] juce::String lastRequest();
    /** Starts Autopilot / Co-pilot with `request` (or the last request), optionally limited to a
        playlist (0 = whole library). Returns an error text, empty on success. */
    juce::String startAi (control::DjMode mode, const juce::String& request = {}, std::int64_t playlistId = 0);
    /** True while Autopilot waits for online songs to be ready (see startAi). */
    [[nodiscard]] bool waitingForOnlineSongs() const noexcept { return pendingStart.active; }
    /** Manual mode: the AI lets go; the music keeps playing. */
    void stopAi() { pendingStart = {}; autoDjController->stop (false); }
    /** Autopilot plays a planned set in order (Set Planner). */
    juce::String playSet (const juce::String& request, std::vector<std::int64_t> trackIds);
    /** Switches mode from anywhere (decks page, studio, shortcuts) without interrupting audio. */
    juce::String switchMode (int mode);   // 0 manual, 1 co-pilot, 2 autopilot
    [[nodiscard]] int currentMode() const;   // same numbering

    /** AI DJ compatibility weights (Settings), saved and applied from the next choice. */
    void setWeights (const brain::CompatibilityWeights& w);

    //== Interface level (spec 12.2 / 12.3) =======================================
    [[nodiscard]] bool beginnerInterface();
    void setBeginnerInterface (bool beginner);

    /** Writes synthetic demo tracks into the data folder, imports them and queues their analysis.
        Returns the number of tracks added. */
    int createDemoTracks (int count = 4, bool shortTracks = false);

private:
    void timerCallback() override;

    control::AppPaths appPaths;
    juce::AudioDeviceManager deviceManager;
    audio::AudioEngine audioEngine;
    juce::AudioSourcePlayer player;
    juce::String deviceError;

    std::unique_ptr<data::LibraryDatabase> database;
    control::TrackLoadService trackLoader;
    std::unique_ptr<control::LibraryScanner> libraryScanner;
    std::unique_ptr<control::AnalysisService> analysisService;
    std::array<std::unique_ptr<control::DeckController>, kNumDecks> decks;
    std::unique_ptr<control::AutoDj> autoDjController;
    std::unique_ptr<MidiController> midiController;
    std::unique_ptr<OnlineServices> onlineServices;

    /** Autopilot asked for while the library had nothing that fits yet: started as soon as the
        AI DJ's online songs are analysed. */
    struct PendingStart
    {
        bool active = false;
        control::DjMode mode = control::DjMode::autopilot;
        juce::String request;
    } pendingStart;
    void retryPendingStart();

    struct ScannerListener;
    std::unique_ptr<ScannerListener> scannerListener;
    int generation = 0;
    bool audioOpen = false;
};

} // namespace aidj::app
