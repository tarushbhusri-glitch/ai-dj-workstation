#include "MainComponent.h"

#include "aidj/core/TimeFormat.h"

namespace aidj::app
{

namespace
{
audio::AudioEngine::Options makeEngineOptions (juce::TimeSliceThread& thread)
{
    audio::AudioEngine::Options options;
    options.numDecks = 2;               // engine is two-deck ready; UI shows deck A in Milestone 0
    options.readAheadThread = &thread;  // disk I/O happens here, never on the audio thread
    options.readAheadSamples = 48000 * 4;
    return options;
}

void styleLabel (juce::Label& label, float size, juce::Colour colour, bool bold = false)
{
    label.setFont (juce::FontOptions (size, bold ? juce::Font::bold : juce::Font::plain));
    label.setColour (juce::Label::textColourId, colour);
    label.setMinimumHorizontalScale (0.7f);
}
} // namespace

//==============================================================================
void LevelMeter::setLevel (float linearPeak)
{
    // Instant attack, ~300 ms release at 30 fps.
    displayed = std::max (linearPeak, displayed * 0.85f);
    repaint();
}

void LevelMeter::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    g.setColour (Colours::panelBorder);
    g.fillRoundedRectangle (bounds, 3.0f);

    // Map -60..0 dBFS to the meter width.
    const auto db = core::gainToDecibels (displayed, -60.0);
    const auto proportion = static_cast<float> ((db + 60.0) / 60.0);
    const auto fill = bounds.withWidth (bounds.getWidth() * juce::jlimit (0.0f, 1.0f, proportion));

    g.setColour (displayed >= 0.99f ? Colours::error : Colours::accent);
    g.fillRoundedRectangle (fill, 3.0f);
}

//==============================================================================
MainComponent::MainComponent()
    : engine (makeEngineOptions (readAheadThread))
{
    setLookAndFeel (&theme);
    setWantsKeyboardFocus (true);

    readAheadThread.startThread (juce::Thread::Priority::high);

    styleLabel (titleLabel, 20.0f, Colours::textPrimary, true);
    titleLabel.setText ("AI DJ Workstation", juce::dontSendNotification);
    styleLabel (deviceLabel, 13.0f, Colours::textMuted);
    deviceLabel.setJustificationType (juce::Justification::centredRight);
    styleLabel (trackLabel, 18.0f, Colours::textPrimary, true);
    trackLabel.setText ("No track loaded", juce::dontSendNotification);
    styleLabel (trackDetailsLabel, 13.0f, Colours::textMuted);
    trackDetailsLabel.setText ("Drop an audio file here or choose \"Load track...\"", juce::dontSendNotification);
    styleLabel (timeLabel, 15.0f, Colours::textPrimary);
    timeLabel.setJustificationType (juce::Justification::centredRight);
    styleLabel (gainLabel, 13.0f, Colours::textMuted);
    gainLabel.setText ("Gain", juce::dontSendNotification);
    styleLabel (statusLabel, 13.0f, Colours::textMuted);

    for (auto* c : std::initializer_list<juce::Component*> { &titleLabel, &deviceLabel, &trackLabel, &trackDetailsLabel,
                                                              &timeLabel, &gainLabel, &statusLabel, &loadButton,
                                                              &playButton, &stopButton, &settingsButton,
                                                              &positionSlider, &gainSlider, &meter })
        addAndMakeVisible (c);

    loadButton.onClick = [this] { chooseFile(); };
    playButton.onClick = [this] { togglePlay(); };
    stopButton.onClick = [this] { sendCommand (core::CommandType::stop); };
    settingsButton.onClick = [this] { showAudioSettings(); };
    playButton.setColour (juce::TextButton::buttonColourId, Colours::accent.darker (0.4f));

    positionSlider.setSliderStyle (juce::Slider::LinearBar);
    positionSlider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    positionSlider.setRange (0.0, 1.0);
    positionSlider.setEnabled (false);
    positionSlider.onDragStart = [this] { userIsDraggingPosition = true; };
    positionSlider.onDragEnd = [this]
    {
        userIsDraggingPosition = false;
        sendCommand (core::CommandType::seek, positionSlider.getValue());
    };

    gainSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    gainSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 64, 20);
    gainSlider.setRange (-40.0, 6.0, 0.1);
    gainSlider.setValue (0.0, juce::dontSendNotification);
    gainSlider.setTextValueSuffix (" dB");
    gainSlider.setDoubleClickReturnValue (true, 0.0);
    gainSlider.onValueChange = [this]
    {
        const auto db = gainSlider.getValue();
        sendCommand (core::CommandType::setGain, db <= -40.0 ? 0.0 : core::decibelsToGain (db));
    };

    // Audio device: restore the user's last choice, fall back to the system default.
    const auto saved = audio::loadDeviceState (audio::defaultDeviceSettingsFile());
    const auto error = audio::initialiseAudioDevices (deviceManager, saved.get());
    player.setSource (&engine);
    deviceManager.addAudioCallback (&player);
    deviceManager.addChangeListener (this);

    if (error.isNotEmpty())
        setStatus ("Audio device problem: " + error + ". Open Audio settings to choose a device.", Colours::warning);
    else
        setStatus ("Ready. Formats: " + loader.registeredFormatNames().joinIntoString (", "), Colours::textMuted);

    updateDeviceLabel();
    setSize (900, 420);
    startTimerHz (30);
}

MainComponent::~MainComponent()
{
    stopTimer();
    deviceManager.removeChangeListener (this);
    deviceManager.removeAudioCallback (&player);
    player.setSource (nullptr);

    if (settingsWindow != nullptr)
        delete settingsWindow.getComponent();

    readAheadThread.stopThread (2000);
    setLookAndFeel (nullptr);
}

//==============================================================================
bool MainComponent::loadFile (const juce::File& file)
{
    auto opened = loader.open (file);
    if (! opened.ok())
    {
        setStatus (opened.error, Colours::error);
        return false;
    }

    const auto info = opened.info;
    if (const auto err = engine.loadTrack (deckIndex, std::move (opened)); err != core::CommandError::none)
    {
        setStatus (juce::String (core::toString (err).data()), Colours::error);
        return false;
    }

    trackLabel.setText (info.file.getFileNameWithoutExtension(), juce::dontSendNotification);
    trackDetailsLabel.setText (info.formatName + "  |  " + juce::String (info.sampleRate, 0) + " Hz  |  "
                                   + juce::String (info.numChannels) + " ch  |  "
                                   + juce::String (core::formatPlaybackTime (info.lengthSeconds())),
                               juce::dontSendNotification);
    positionSlider.setRange (0.0, std::max (0.001, info.lengthSeconds()));
    positionSlider.setValue (0.0, juce::dontSendNotification);
    positionSlider.setEnabled (true);
    setStatus ("Loaded " + info.file.getFileName(), Colours::textMuted);
    return true;
}

juce::String MainComponent::describeState()
{
    const auto s = engine.snapshot (deckIndex);
    juce::StringArray lines;
    lines.add ("device=" + audio::describeCurrentDevice (deviceManager));
    lines.add ("formats=" + loader.registeredFormatNames().joinIntoString (","));
    lines.add ("deckA.loaded=" + juce::String (s.loaded ? "true" : "false"));
    lines.add ("deckA.track=" + s.trackName);
    lines.add ("deckA.length=" + juce::String (s.lengthSeconds, 3));
    lines.add ("status=" + statusLabel.getText());
    return lines.joinIntoString ("\n");
}

void MainComponent::chooseFile()
{
    chooser = std::make_unique<juce::FileChooser> ("Choose an audio file",
                                                   juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                                                   loader.fileWildcard());
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc)
                          {
                              if (const auto f = fc.getResult(); f != juce::File())
                                  loadFile (f);
                          });
}

void MainComponent::togglePlay()
{
    const auto s = engine.snapshot (deckIndex);
    sendCommand (s.playing ? core::CommandType::pause : core::CommandType::play);
}

void MainComponent::sendCommand (core::CommandType type, double value)
{
    const auto err = engine.post ({ type, deckIndex, value });
    if (err == core::CommandError::notLoaded && (type == core::CommandType::setGain))
        return;
    if (err != core::CommandError::none)
        setStatus (juce::String (core::toString (err).data()), Colours::warning);
}

void MainComponent::showAudioSettings()
{
    if (settingsWindow != nullptr)
    {
        settingsWindow->toFront (true);
        return;
    }

    auto selector = std::make_unique<juce::AudioDeviceSelectorComponent> (deviceManager, 0, 0, 2, 2,
                                                                          false, false, true, false);
    selector->setSize (520, 360);

    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned (selector.release());
    options.dialogTitle = "Audio settings";
    options.dialogBackgroundColour = Colours::panel;
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = true;
    options.resizable = false;
    options.componentToCentreAround = this;
    settingsWindow = options.launchAsync();
}

void MainComponent::setStatus (const juce::String& text, juce::Colour colour)
{
    statusLabel.setText (text, juce::dontSendNotification);
    statusLabel.setColour (juce::Label::textColourId, colour);
}

void MainComponent::updateDeviceLabel()
{
    deviceLabel.setText (audio::describeCurrentDevice (deviceManager), juce::dontSendNotification);
}

//==============================================================================
void MainComponent::timerCallback()
{
    engine.collectGarbage();

    const auto s = engine.snapshot (deckIndex);
    playButton.setButtonText (s.playing ? "Pause" : "Play");
    playButton.setEnabled (s.loaded);
    stopButton.setEnabled (s.loaded);

    if (! userIsDraggingPosition && s.loaded)
        positionSlider.setValue (s.positionSeconds, juce::dontSendNotification);

    timeLabel.setText (juce::String (core::formatPlaybackTime (s.positionSeconds)) + " / "
                           + juce::String (core::formatPlaybackTime (s.lengthSeconds)),
                       juce::dontSendNotification);
    meter.setLevel (s.peakLevel);
}

void MainComponent::changeListenerCallback (juce::ChangeBroadcaster*)
{
    // The device changed (user selection, unplugged device, driver reset).
    updateDeviceLabel();
    if (! audio::saveDeviceState (deviceManager, audio::defaultDeviceSettingsFile()))
        setStatus ("Could not save audio settings", Colours::warning);
}

//==============================================================================
void MainComponent::paint (juce::Graphics& g)
{
    g.fillAll (Colours::background);

    auto area = getLocalBounds().reduced (Spacing::outer);
    area.removeFromTop (Spacing::controlHeight + Spacing::unit);
    auto deckArea = area.removeFromTop (220);

    g.setColour (Colours::panel);
    g.fillRoundedRectangle (deckArea.toFloat(), 6.0f);
    g.setColour (Colours::panelBorder);
    g.drawRoundedRectangle (deckArea.toFloat().reduced (0.5f), 6.0f, 1.0f);

    g.setColour (Colours::accent);
    g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    g.drawText ("DECK A", deckArea.reduced (Spacing::outer).removeFromTop (16), juce::Justification::topLeft);
}

void MainComponent::resized()
{
    auto area = getLocalBounds().reduced (Spacing::outer);

    auto header = area.removeFromTop (Spacing::controlHeight);
    settingsButton.setBounds (header.removeFromRight (140));
    header.removeFromRight (Spacing::unit);
    titleLabel.setBounds (header.removeFromLeft (260));
    deviceLabel.setBounds (header);
    area.removeFromTop (Spacing::unit);

    auto deck = area.removeFromTop (220).reduced (Spacing::outer);
    deck.removeFromTop (20);   // "DECK A" caption
    trackLabel.setBounds (deck.removeFromTop (28));
    trackDetailsLabel.setBounds (deck.removeFromTop (20));
    deck.removeFromTop (Spacing::unit);

    auto positionRow = deck.removeFromTop (Spacing::controlHeight);
    timeLabel.setBounds (positionRow.removeFromRight (150));
    positionRow.removeFromRight (Spacing::unit);
    positionSlider.setBounds (positionRow);
    deck.removeFromTop (Spacing::unit);

    meter.setBounds (deck.removeFromTop (8));
    deck.removeFromTop (Spacing::outer);

    auto transport = deck.removeFromTop (Spacing::controlHeight + 4);
    loadButton.setBounds (transport.removeFromLeft (140));
    transport.removeFromLeft (Spacing::unit);
    playButton.setBounds (transport.removeFromLeft (110));
    transport.removeFromLeft (Spacing::unit);
    stopButton.setBounds (transport.removeFromLeft (110));
    transport.removeFromLeft (Spacing::outer);
    gainLabel.setBounds (transport.removeFromLeft (40));
    gainSlider.setBounds (transport.removeFromLeft (260));

    area.removeFromTop (Spacing::unit);
    statusLabel.setBounds (area.removeFromBottom (24));
}

bool MainComponent::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::spaceKey)
    {
        togglePlay();
        return true;
    }
    return false;
}

bool MainComponent::isInterestedInFileDrag (const juce::StringArray& files)
{
    return files.size() == 1;
}

void MainComponent::filesDropped (const juce::StringArray& files, int, int)
{
    if (! files.isEmpty())
        loadFile (juce::File (files[0]));
}

} // namespace aidj::app
