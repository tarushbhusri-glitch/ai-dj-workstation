#include "DecksPage.h"

namespace aidj::app
{

DecksPage::DecksPage (AppServices& s)
    : services (s), mixer (s.engine(), s.deck (0), s.deck (1)), trackBrowser (s, true), aiPanel (s)
{
    aiPanel.onLayoutChange = [this] { resized(); };
    aiPanel.onMessage = [this] (const juce::String& m) { if (onMessage) onMessage (m); };
    addAndMakeVisible (aiPanel);
    for (int i = 0; i < 2; ++i)
    {
        auto& panel = decks[static_cast<std::size_t> (i)];
        panel = std::make_unique<DeckPanel> (s.deck (i), s.engine());
        panel->onTrackDropped = [this] (std::int64_t id, int deck) { if (onLoadRequest) onLoadRequest (id, deck); };
        panel->onFileDropped = [this] (const juce::File& f, int deck) { if (onFileDropped) onFileDropped (f, deck); };
        panel->onMessage = [this] (const juce::String& m) { if (onMessage) onMessage (m); };
        panel->onAnalyseRequest = [this] (std::int64_t id) { services.analysis().analyseNow ({ id }, true); };
        addAndMakeVisible (*panel);

        auto& w = waves[static_cast<std::size_t> (i)];
        w.setDeckColour (Colours::forDeck (i));
        w.setLabel (i == 0 ? "A" : "B");
        w.onScrub = [this, i] (double t) { services.deck (i).seek (t); };
        addAndMakeVisible (w);
    }
    addAndMakeVisible (mixer);
    trackBrowser.onLoad = [this] (std::int64_t id, int deck) { if (onLoadRequest) onLoadRequest (id, deck); };
    trackBrowser.onMessage = [this] (const juce::String& m) { if (onMessage) onMessage (m); };
    addAndMakeVisible (trackBrowser);
}

DecksPage::~DecksPage() { stopTimer(); }

void DecksPage::visibilityChanged()
{
    if (isVisible())
    {
        timerCallback();   // show the current state at once, not one tick later
        aiPanel.refresh();
        startTimerHz (30);
    }
    else
        stopTimer();
}

void DecksPage::timerCallback()
{
    auto& engine = services.engine();
    const auto a = engine.snapshot (0);
    const auto b = engine.snapshot (1);
    const auto master = engine.masterSnapshot();
    decks[0]->update (a);
    decks[1]->update (b);
    const audio::DeckSnapshot* snaps[] = { &a, &b };
    for (int i = 0; i < 2; ++i)
    {
        auto& w = waves[static_cast<std::size_t> (i)];
        w.setTrack (services.deck (i).decoded(), services.deck (i).analysis());
        w.setState (snaps[i]->positionSeconds, decks[static_cast<std::size_t> (i)]->markers (*snaps[i]));
    }
    mixer.update (a, b, master);
    if (++aiRefreshCounter % 6 == 0)
        aiPanel.refresh();   // ~5 Hz is plenty for text
}

void DecksPage::setSimpleMode (bool simple)
{
    for (auto& d : decks)
        d->setSimpleMode (simple);
}

void DecksPage::paint (juce::Graphics& g) { g.fillAll (Colours::background); }

void DecksPage::resized()
{
    auto area = getLocalBounds().reduced (Spacing::gap);
    const auto h = area.getHeight();
    auto waveArea = area.removeFromTop (juce::jlimit (90, 200, h / 6));
    waves[0].setBounds (waveArea.removeFromTop (waveArea.getHeight() / 2).withTrimmedBottom (2));
    waves[1].setBounds (waveArea.withTrimmedTop (2));
    area.removeFromTop (Spacing::gap);
    aiPanel.setBounds (area.removeFromTop (aiPanel.preferredHeight()));
    area.removeFromTop (Spacing::gap);

    auto browserArea = area.removeFromBottom (juce::jlimit (140, 400, area.getHeight() * 32 / 100));
    area.removeFromBottom (Spacing::gap);
    trackBrowser.setBounds (browserArea);

    const auto mixerW = juce::jlimit (240, 340, area.getWidth() / 4);
    const auto deckW = (area.getWidth() - mixerW - 2 * Spacing::gap) / 2;
    decks[0]->setBounds (area.removeFromLeft (deckW));
    decks[1]->setBounds (area.removeFromRight (deckW));
    mixer.setBounds (area.reduced (Spacing::gap, 0));
}

} // namespace aidj::app
