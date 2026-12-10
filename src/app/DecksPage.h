#pragma once
// Professional Decks page (spec 12.3): two scrolling waveforms on top, deck A | mixer | deck B,
// and a compact library browser underneath.

#include "DeckPanel.h"
#include "MixerPanel.h"
#include "TrackBrowser.h"

namespace aidj::app
{

class DecksPage final : public juce::Component, private juce::Timer
{
public:
    explicit DecksPage (AppServices& services);
    ~DecksPage() override;

    std::function<void (std::int64_t trackId, int deck)> onLoadRequest;
    std::function<void (const juce::File&, int deck)> onFileDropped;
    std::function<void (const juce::String&)> onMessage;

    DeckPanel& deckPanel (int i) { return *decks[static_cast<std::size_t> (i)]; }
    TrackBrowser& browser() { return trackBrowser; }

    void resized() override;
    void paint (juce::Graphics& g) override;
    void visibilityChanged() override;

private:
    void timerCallback() override;

    AppServices& services;
    std::array<std::unique_ptr<DeckPanel>, 2> decks;
    std::array<ScrollingWaveform, 2> waves;
    MixerPanel mixer;
    TrackBrowser trackBrowser;
};

} // namespace aidj::app
