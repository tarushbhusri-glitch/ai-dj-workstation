#include "AppServices.h"

namespace aidj::app
{

struct AppServices::ScannerListener final : juce::ChangeListener
{
    explicit ScannerListener (AppServices& s) : owner (s) {}
    void changeListenerCallback (juce::ChangeBroadcaster*) override
    {
        // The scanner broadcasts on progress and on completion; re-query either way (cheap),
        // and let the analysis queue pick up newly imported tracks.
        owner.libraryChanged();
        if (! owner.libraryScanner->isBusy())
            owner.analysisService->poke();
    }
    AppServices& owner;
};

AppServices::AppServices (control::AppPaths paths, bool openAudio)
    : appPaths (std::move (paths))
{
    database = std::make_unique<data::LibraryDatabase> (control::toStdPath (appPaths.databaseFile()));
    libraryScanner = std::make_unique<control::LibraryScanner> (appPaths);
    analysisService = std::make_unique<control::AnalysisService> (appPaths);
    analysisService->onTrackAnalysed = [this] (std::int64_t id)
    {
        for (auto& d : decks)
            if (d != nullptr && d->trackId() == id)
                d->refreshAnalysis();
        libraryChanged();
    };
    for (int i = 0; i < kNumDecks; ++i)
        decks[static_cast<std::size_t> (i)] = std::make_unique<control::DeckController> (i, audioEngine, *database, trackLoader);

    scannerListener = std::make_unique<ScannerListener> (*this);
    libraryScanner->addChangeListener (scannerListener.get());

    if (openAudio)
    {
        const auto saved = audio::loadDeviceState (appPaths.dataDir.getChildFile ("audio-device.xml"));
        deviceError = audio::initialiseAudioDevices (deviceManager, saved.get());
        player.setSource (&audioEngine);
        deviceManager.addAudioCallback (&player);
        audioOpen = true;
    }
    else
    {
        audioEngine.prepareToPlay (512, 44100.0);
    }

    startTimerHz (10);   // garbage collection of retired tracks / scripts
    analysisService->start();
}

AppServices::~AppServices()
{
    stopTimer();
    libraryScanner->removeChangeListener (scannerListener.get());
    if (audioOpen)
    {
        saveDeviceSettings();
        deviceManager.removeAudioCallback (&player);
        player.setSource (nullptr);
        deviceManager.closeAudioDevice();
    }
    analysisService.reset();
    for (auto& d : decks)
        d.reset();
    libraryScanner.reset();
    audioEngine.releaseResources();
    audioEngine.collectGarbage();
}

void AppServices::saveDeviceSettings()
{
    if (audioOpen)
        audio::saveDeviceState (deviceManager, appPaths.dataDir.getChildFile ("audio-device.xml"));
}

void AppServices::libraryChanged()
{
    ++generation;
    sendChangeMessage();
}

std::int64_t AppServices::importNow (const juce::File& file, juce::String* error)
{
    control::ScanReport report;
    const auto id = libraryScanner->importOne (*database, file, report);
    if (id == 0 && error != nullptr)
        *error = report.errors.isEmpty() ? juce::String ("Could not import " + file.getFileName()) : report.errors[0];
    if (id != 0)
    {
        libraryChanged();
        analysisService->analyseNow ({ id }, false);
    }
    return id;
}

void AppServices::timerCallback()
{
    audioEngine.collectGarbage();
}

} // namespace aidj::app
