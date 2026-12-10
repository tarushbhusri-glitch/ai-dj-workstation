#include "AppServices.h"

#include "MidiController.h"
#include "OnlineServices.h"

#include "aidj/control/DemoLibrary.h"

#include <algorithm>
#include <cstdlib>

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
        if (autoDjController != nullptr)
            autoDjController->markLibraryChanged();
        libraryChanged();
        retryPendingStart();
    };
    for (int i = 0; i < kNumDecks; ++i)
        decks[static_cast<std::size_t> (i)] = std::make_unique<control::DeckController> (i, audioEngine, *database, trackLoader);

    autoDjController = std::make_unique<control::AutoDj> (audioEngine, *database, trackLoader,
                                                          std::array<control::DeckController*, 2> { decks[0].get(), decks[1].get() });

    autoDjController->setCopilotLevel (static_cast<control::CopilotLevel> (
        std::clamp (std::atoi (database->setting ("ai.copilotLevel", "2").c_str()), 0, 2)));

    {
        // Saved compatibility weights: "rhythm,structure,energy,harmonic,vocal,genreMood".
        const auto parts = juce::StringArray::fromTokens (juce::String (database->setting ("ai.weights", "")), ",", "");
        if (parts.size() == 6)
        {
            brain::CompatibilityWeights w;
            double* v[] = { &w.rhythm, &w.structure, &w.energy, &w.harmonic, &w.vocal, &w.genreMood };
            for (int i = 0; i < 6; ++i)
                *v[i] = juce::jlimit (0.0, 100.0, parts[i].getDoubleValue());
            if (w.total() > 0.0)
                autoDjController->setWeights (w);
        }
    }
    midiController = std::make_unique<MidiController> (*this);
    onlineServices = std::make_unique<OnlineServices> (*this);
    onlineServices->onTrackAdded = [this] (std::int64_t id)
    {
        libraryChanged();
        analysisService->analyseNow ({ id }, false);
        if (autoDjController != nullptr)
            autoDjController->markLibraryChanged();
    };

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

    startTimerHz (20);   // Autopilot bookkeeping, garbage collection of retired tracks / scripts
    analysisService->start();
}

AppServices::~AppServices()
{
    stopTimer();
    onlineServices.reset();
    midiController.reset();
    libraryScanner->removeChangeListener (scannerListener.get());
    if (audioOpen)
    {
        saveDeviceSettings();
        deviceManager.removeAudioCallback (&player);
        player.setSource (nullptr);
        deviceManager.closeAudioDevice();
    }
    analysisService.reset();
    autoDjController.reset();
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

juce::String AppServices::lastRequest()
{
    return juce::String::fromUTF8 (database->setting ("studio.lastRequest", "").c_str());
}

juce::String AppServices::startAi (control::DjMode mode, const juce::String& request, std::int64_t playlistId)
{
    const auto text = request.isNotEmpty() ? request : lastRequest();
    database->setSetting ("studio.lastRequest", text.toStdString());
    std::vector<std::int64_t> only;
    if (playlistId > 0)
        only = database->playlistTrackIds (playlistId);
    if (playlistId > 0 && only.empty())
        return "That playlist is empty";
    const auto parsed = brain::parseSessionRequest (text.toStdString());
    const bool useOnline = playlistId <= 0 && onlineServices->aiCrateEnabled() && onlineServices->audiusEnabled();
    if (useOnline)
        onlineServices->fillCrate (parsed);   // more choice for the AI: songs from Audius that fit the request
    const auto error = autoDjController->start (parsed, mode, 0, std::move (only));
    pendingStart = {};
    if (! error.empty() && useOnline)
    {
        // Nothing playable yet (empty library, or nothing that fits): start when the online songs are ready.
        pendingStart = { true, mode, text };
        sendChangeMessage();
        return {};
    }
    sendChangeMessage();
    return juce::String::fromUTF8 (error.c_str());
}

void AppServices::retryPendingStart()
{
    if (! pendingStart.active || autoDjController->active())
        return;
    const auto error = autoDjController->start (brain::parseSessionRequest (pendingStart.request.toStdString()), pendingStart.mode, 0, {});
    if (error.empty())
        pendingStart = {};
    else if (! onlineServices->crateBusy() && analysisService->remaining() == 0 && ! analysisService->isBusy())
        pendingStart = {};   // everything fetched and analysed and still nothing fits: give up quietly
    sendChangeMessage();
}

juce::String AppServices::playSet (const juce::String& request, std::vector<std::int64_t> trackIds)
{
    auto r = brain::parseSessionRequest (request.toStdString());
    const auto error = autoDjController->start (r, control::DjMode::autopilot, 0, {}, std::move (trackIds));
    sendChangeMessage();
    return juce::String::fromUTF8 (error.c_str());
}

void AppServices::setWeights (const brain::CompatibilityWeights& w)
{
    autoDjController->setWeights (w);
    const auto text = juce::String (w.rhythm) + "," + juce::String (w.structure) + "," + juce::String (w.energy) + ","
                      + juce::String (w.harmonic) + "," + juce::String (w.vocal) + "," + juce::String (w.genreMood);
    database->setSetting ("ai.weights", text.toStdString());
}

juce::String AppServices::switchMode (int mode)
{
    auto& dj = *autoDjController;
    if (mode == 0)
    {
        if (dj.active())
            dj.stop (false);
        return {};
    }
    const auto m = mode == 2 ? control::DjMode::autopilot : control::DjMode::copilot;
    if (dj.active())
    {
        dj.setMode (m);
        return {};
    }
    return startAi (m);
}

int AppServices::currentMode() const
{
    const auto& dj = *autoDjController;
    if (! dj.active())
        return 0;
    return dj.status().mode == control::DjMode::autopilot ? 2 : 1;
}

bool AppServices::beginnerInterface()
{
    return database->setting ("ui.level", "beginner") != "pro";
}

void AppServices::setBeginnerInterface (bool beginner)
{
    database->setSetting ("ui.level", beginner ? "beginner" : "pro");
    sendChangeMessage();
}

int AppServices::createDemoTracks (int count, bool shortTracks)
{
    const auto files = control::writeDemoLibrary (appPaths.dataDir.getChildFile ("Demo tracks"), count, shortTracks);
    int added = 0;
    for (const auto& f : files)
        if (importNow (f) != 0)
            ++added;
    return added;
}

void AppServices::timerCallback()
{
    autoDjController->tick();
    audioEngine.collectGarbage();
}

} // namespace aidj::app
