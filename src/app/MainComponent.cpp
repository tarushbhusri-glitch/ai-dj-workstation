#include "MainComponent.h"

#include "OnlineServices.h"

namespace aidj::app
{

namespace
{
constexpr int kNavWidth = 196;
constexpr int kStatusHeight = 26;
} // namespace

MainComponent::MainComponent (control::AppPaths paths, bool openAudio)
{
    setLookAndFeel (&theme);
    juce::LookAndFeel::setDefaultLookAndFeel (&theme);
    setWantsKeyboardFocus (true);

    services = std::make_unique<AppServices> (std::move (paths), openAudio);

    home = std::make_unique<HomePage> (*services);
    library = std::make_unique<LibraryPage> (*services);
    decksPage = std::make_unique<DecksPage> (*services);
    settings = std::make_unique<SettingsPage> (*services);
    studio = std::make_unique<StudioPage> (*services);
    studio->onStatus = [this] (const juce::String& text, juce::Colour colour) { setStatus (text, colour); };
    planner = std::make_unique<SetPlannerPage> (*services);
    planner->onStatus = [this] (const juce::String& text, juce::Colour colour) { setStatus (text, colour); };
    planner->onPlayed = [this] { showPage (Page::studio); };
    history = std::make_unique<HistoryPage> (*services);
    onlineMusic = std::make_unique<OnlinePage> (*services);
    onlineMusic->onStatus = [this] (const juce::String& text, juce::Colour colour) { setStatus (text, colour); };
    onlineMusic->onLoadRequest = [this] (std::int64_t id, int deck) { loadToDeck (id, deck); };
    onlineMusic->onOpenSettings = [this] { showPage (Page::settings); settings->showMusicSources(); };
    history->onStatus = [this] (const juce::String& text, juce::Colour colour) { setStatus (text, colour); };
    history->onReuseRequest = [this] (const juce::String& request) {
        studio->setRequest (request);
        showPage (Page::studio);
        setStatus ("The request is in the AI DJ Studio: press Start to play it again", Colours::ai);
    };

    auto loadHandler = [this] (std::int64_t id, int deck) { loadToDeck (id, deck); };
    auto messageHandler = [this] (const juce::String& m) { setStatus (m); };
    library->onLoadRequest = loadHandler;
    library->onMessage = messageHandler;
    decksPage->onLoadRequest = loadHandler;
    decksPage->onMessage = messageHandler;
    decksPage->onFileDropped = [this] (const juce::File& f, int deck) { importAndLoad (f, deck); };
    settings->onMessage = messageHandler;
    home->onImport = [this] { showPage (Page::library); library->chooseFolderToImport(); };
    home->onOpenDecks = [this] { showPage (Page::decks); };
    home->onOpenLibrary = [this] { showPage (Page::library); };
    home->onOpenStudio = [this] { showPage (Page::studio); };
    home->onStartMixing = [this] (const juce::String& request) {
        showPage (Page::studio);
        const auto text = request.isNotEmpty() ? request
                        : services->lastRequest().isNotEmpty() ? services->lastRequest()
                                                               : juce::String ("1 hour, build to a peak and then ease off, long blends");
        const auto error = services->startAi (control::DjMode::autopilot, text);
        setStatus (error.isEmpty() ? juce::String ("Autopilot started: ") + text : error, error.isEmpty() ? Colours::ai : Colours::warning);
    };
    services->addChangeListener (this);
    applyInterfaceLevel();

    for (auto* c : std::initializer_list<juce::Component*> { home.get(), library.get(), decksPage.get(), settings.get(),
                                                              studio.get(), history.get(), planner.get(), onlineMusic.get() })
        addChildComponent (c);

    const std::pair<Page, const char*> items[] = { { Page::home, "Home" },
                                                   { Page::library, "Music Library" },
                                                   { Page::online, "Online Music" },
                                                   { Page::playlists, "Playlists and Sets" },
                                                   { Page::studio, "AI DJ Studio" },
                                                   { Page::decks, "Professional Decks" },
                                                   { Page::history, "Session History" },
                                                   { Page::settings, "Settings" } };
    int key = 1;
    for (const auto& [p, label] : items)
    {
        NavItem item { p, label, std::make_unique<juce::TextButton> (label) };
        item.button->setClickingTogglesState (false);
        item.button->setTooltip (juce::String (label) + " (F" + juce::String (key++) + ")");
        item.button->onClick = [this, p] { showPage (p); };
        item.button->setColour (juce::TextButton::buttonColourId, juce::Colours::transparentBlack);
        item.button->setColour (juce::TextButton::buttonOnColourId, Colours::accent.withAlpha (0.22f));
        item.button->setColour (juce::TextButton::textColourOnId, Colours::textPrimary);
        item.button->setColour (juce::TextButton::textColourOffId, Colours::textMuted);
        addAndMakeVisible (*item.button);
        nav.push_back (std::move (item));
    }

    styleValue (statusLabel, Fonts::small(), Colours::textMuted);
    styleValue (deviceLabel, Fonts::small(), Colours::textMuted, juce::Justification::centredRight);
    styleValue (cpuLabel, Fonts::small(), Colours::textMuted, juce::Justification::centredRight);
    addAndMakeVisible (statusLabel);
    addAndMakeVisible (deviceLabel);
    addAndMakeVisible (cpuLabel);
    styleValue (analysisLabel, Fonts::small(), Colours::ai, juce::Justification::centredRight);
    addAndMakeVisible (analysisLabel);
    styleValue (modeLabel, Fonts::label(), Colours::textMuted, juce::Justification::centredLeft);
    modeLabel.setTooltip ("AI mode. Switch on the Professional Decks or AI DJ Studio page. Shift+Esc = emergency stop.");
    addAndMakeVisible (modeLabel);

    if (services->audioError().isNotEmpty())
        setStatus ("Audio device problem: " + services->audioError() + ". Choose a device in Settings.", Colours::error);

    // Pick up new files in watched folders and notice moved / missing files.
    if (openAudio && ! services->db().watchFolders().empty())
        services->scanner().rescanAll();

    showPage (services->db().trackCount() == 0 ? Page::home : Page::decks);
    setSize (1440, 900);
    startTimerHz (2);
}

MainComponent::~MainComponent()
{
    stopTimer();
    services->removeChangeListener (this);
    home.reset();
    library.reset();
    decksPage.reset();
    settings.reset();
    studio.reset();
    history.reset();
    planner.reset();
    onlineMusic.reset();
    services.reset();
    juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    setLookAndFeel (nullptr);
}

void MainComponent::showPage (Page p)
{
    page = p;
    for (auto& item : nav)
        item.button->setToggleState (item.page == p, juce::dontSendNotification);
    home->setVisible (p == Page::home);
    library->setVisible (p == Page::library);
    planner->setVisible (p == Page::playlists);
    decksPage->setVisible (p == Page::decks);
    settings->setVisible (p == Page::settings);
    studio->setVisible (p == Page::studio);
    history->setVisible (p == Page::history);
    onlineMusic->setVisible (p == Page::online);
}

bool MainComponent::loadToDeck (std::int64_t trackId, int deck)
{
    auto& engine = services->engine();
    if (deck < 0)
    {
        const auto a = engine.snapshot (0), b = engine.snapshot (1);
        deck = ! a.playing ? (a.loaded && ! b.playing && ! b.loaded ? 1 : 0) : (! b.playing ? 1 : -1);
        if (deck < 0)
        {
            setStatus ("Both decks are playing. Pause one before loading a new track.", Colours::warning);
            return false;
        }
    }
    if (engine.snapshot (deck).playing)
    {
        setStatus (juce::String ("Deck ") + (deck == 0 ? "A" : "B") + " is playing. Pause it before loading a new track.",
                   Colours::warning);
        return false;
    }
    decksPage->deckPanel (deck).load (trackId);
    if (auto t = services->db().track (trackId))
        setStatus (juce::String ("Loading \"") + juce::String::fromUTF8 (t->displayTitle().c_str()) + "\" on deck "
                   + (deck == 0 ? "A" : "B"));
    return true;
}

bool MainComponent::importAndLoad (const juce::File& file, int deck)
{
    juce::String error;
    const auto id = services->importNow (file, &error);
    if (id == 0)
    {
        setStatus (error, Colours::error);
        return false;
    }
    return loadToDeck (id, deck);
}

void MainComponent::setStatus (const juce::String& text, juce::Colour colour)
{
    statusLabel.setText (text, juce::dontSendNotification);
    statusLabel.setColour (juce::Label::textColourId, colour);
    statusTime = juce::Time::getMillisecondCounter();
}

juce::String MainComponent::describeState()
{
    juce::String s;
    s << "device=" << (services->audioError().isNotEmpty() ? "ERROR " + services->audioError() : services->deviceSummary()) << "\n";
    s << "database=" << services->paths().databaseFile().getFullPathName() << " schema=" << services->db().currentVersion()
      << " tracks=" << services->db().trackCount() << "\n";
    for (int d = 0; d < 2; ++d)
    {
        const auto snap = services->engine().snapshot (d);
        s << "deck" << (d == 0 ? "A" : "B") << ": loaded=" << (snap.loaded ? "yes" : "no") << " playing=" << (snap.playing ? "yes" : "no")
          << " position=" << juce::String (snap.positionSeconds, 3) << " length=" << juce::String (snap.lengthSeconds, 3)
          << " track=" << snap.trackName;
        if (auto a = services->deck (d).analysis())
            s << " bpm=" << juce::String (a->bpm, 2) << " key=" << (a->key ? juce::String (a->key->camelot()) : juce::String ("none"))
              << " sections=" << static_cast<int> (a->sections.size()) << " mixpoints=" << static_cast<int> (a->mixPoints.size());
        s << "\n";
    }
    const auto& ai = services->autoDj().status();
    s << "autodj: phase=" << control::toString (ai.phase) << " current=" << juce::String::fromUTF8 (ai.currentTitle.c_str())
      << " next=" << juce::String::fromUTF8 (ai.nextTitle.c_str()) << " plan=" << juce::String::fromUTF8 (ai.transitionSummary.c_str())
      << " message=" << juce::String::fromUTF8 (ai.message.c_str()) << "\n";
    s << "status=" << statusLabel.getText();
    return s;
}

void MainComponent::paint (juce::Graphics& g)
{
    g.fillAll (Colours::background);
    auto navArea = getLocalBounds().removeFromLeft (kNavWidth);
    g.setColour (Colours::panel);
    g.fillRect (navArea);
    g.setColour (Colours::panelBorder);
    g.fillRect (navArea.getRight() - 1, 0, 1, getHeight());

    auto brand = navArea.removeFromTop (64).reduced (18, 0);
    g.setColour (Colours::accent);
    g.fillRoundedRectangle (brand.removeFromLeft (26).withSizeKeepingCentre (26, 26).toFloat(), 6.0f);
    g.setColour (Colours::textPrimary);
    g.setFont (Fonts::title());
    g.drawText ("AI DJ", brand.withTrimmedLeft (10), juce::Justification::centredLeft);

    auto status = getLocalBounds().withTrimmedLeft (kNavWidth).removeFromBottom (kStatusHeight);
    g.setColour (Colours::panel);
    g.fillRect (status);
    g.setColour (Colours::panelBorder);
    g.fillRect (status.removeFromTop (1));
}

void MainComponent::resized()
{
    auto area = getLocalBounds();
    auto navArea = area.removeFromLeft (kNavWidth);
    navArea.removeFromTop (72);
    for (auto& item : nav)
    {
        item.button->setBounds (navArea.removeFromTop (38).reduced (10, 3));
        if (item.page == Page::studio || item.page == Page::history)
            navArea.removeFromTop (0);
    }
    auto status = area.removeFromBottom (kStatusHeight).reduced (12, 0);
    cpuLabel.setBounds (status.removeFromRight (90));
    analysisLabel.setBounds (status.removeFromRight (std::min (360, status.getWidth() / 3)));
    modeLabel.setBounds (status.removeFromLeft (230));
    deviceLabel.setBounds (status.removeFromRight (std::min (440, status.getWidth() / 2)));
    statusLabel.setBounds (status);

    for (auto* c : std::initializer_list<juce::Component*> { home.get(), library.get(), decksPage.get(), settings.get(),
                                                              studio.get(), history.get(), planner.get(), onlineMusic.get() })
        c->setBounds (area);
}

bool MainComponent::keyPressed (const juce::KeyPress& key)
{
    const auto code = key.getKeyCode();
    if (code >= juce::KeyPress::F1Key && code <= juce::KeyPress::F8Key)
    {
        showPage (static_cast<Page> (code - juce::KeyPress::F1Key));
        return true;
    }
    if (code == juce::KeyPress::escapeKey && key.getModifiers().isShiftDown())
    {
        services->autoDj().emergencyStop();
        setStatus ("Emergency stop: master faded out", Colours::error);
        return true;
    }
    if (page == Page::decks)
    {
        if (code == juce::KeyPress::spaceKey) { services->deck (0).playPause(); return true; }
        if (code == juce::KeyPress::returnKey) { services->deck (1).playPause(); return true; }
    }
    return false;
}

bool MainComponent::isInterestedInFileDrag (const juce::StringArray&) { return true; }

void MainComponent::filesDropped (const juce::StringArray& files, int, int)
{
    juce::Array<juce::File> toImport;
    for (const auto& f : files)
    {
        juce::File file (f);
        if (file.isDirectory())
            services->scanner().importFolder (file, true, true);
        else
            toImport.add (file);
    }
    if (! toImport.isEmpty())
        services->scanner().importFiles (toImport);
    setStatus ("Importing " + juce::String (files.size()) + " item(s)...");
}

void MainComponent::changeListenerCallback (juce::ChangeBroadcaster*)
{
    applyInterfaceLevel();
}

void MainComponent::applyInterfaceLevel()
{
    const bool beginner = services->beginnerInterface();
    if (levelKnown && beginner == beginnerApplied)
        return;
    levelKnown = true;
    beginnerApplied = beginner;
    decksPage->setSimpleMode (beginner);
}

void MainComponent::timerCallback()
{
    {
        const auto& ai = services->autoDj().status();
        juce::String mode = "MANUAL";
        juce::Colour colour = Colours::textMuted;
        if (services->autoDj().active())
        {
            mode = ai.mode == control::DjMode::autopilot ? "AUTOPILOT" : "CO-PILOT";
            colour = Colours::ai;
            if (ai.phase == control::AutoDjStatus::Phase::mixing)
                mode << "  mixing";
            else if (ai.secondsUntilTransition >= 0.0)
                mode << "  next mix in " << juce::String (juce::roundToInt (ai.secondsUntilTransition) / 60) << ":"
                     << juce::String (juce::roundToInt (ai.secondsUntilTransition) % 60).paddedLeft ('0', 2);
        }
        modeLabel.setText (mode, juce::dontSendNotification);
        modeLabel.setColour (juce::Label::textColourId, colour);
    }
    auto& dm = services->devices();
    deviceLabel.setText (dm.getCurrentAudioDevice() != nullptr ? services->deviceSummary() : juce::String ("No audio device"),
                         juce::dontSendNotification);
    cpuLabel.setText ("CPU " + juce::String (dm.getCpuUsage() * 100.0, 0) + "%", juce::dontSendNotification);
    auto& analysis = services->analysis();
    juce::String analysing;
    if (const auto id = analysis.currentTrackId(); id != 0)
    {
        juce::String title = "track";
        if (auto t = services->db().track (id))
            title = juce::String::fromUTF8 (t->displayTitle().c_str());
        analysing << "Analysing " << title << "  " << juce::roundToInt (analysis.currentProgress() * 100.0) << "%";
        if (analysis.remaining() > 1)
            analysing << "  (" << analysis.remaining() - 1 << " more)";
    }
    if (analysing.isEmpty())
        analysing = services->online().activity();
    if (services->waitingForOnlineSongs())
        analysing = "AI DJ starts as soon as the first online songs are ready. " + analysing;
    analysisLabel.setText (analysing, juce::dontSendNotification);
    if (statusTime != 0 && juce::Time::getMillisecondCounter() - statusTime > 12000)
    {
        statusLabel.setText ({}, juce::dontSendNotification);
        statusTime = 0;
    }
}

} // namespace aidj::app
