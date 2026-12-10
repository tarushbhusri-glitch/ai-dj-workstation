#include "HomePage.h"

namespace aidj::app
{

HomePage::HomePage (AppServices& s) : services (s)
{
    styleValue (heading, Fonts::heading());
    heading.setText ("AI DJ Workstation", juce::dontSendNotification);
    styleValue (subheading, Fonts::body(), Colours::textMuted);
    subheading.setText ("Import your music, then mix on two professional decks.", juce::dontSendNotification);
    styleValue (status, Fonts::small(), Colours::textMuted, juce::Justification::topLeft);
    for (auto* c : std::initializer_list<juce::Component*> { &heading, &subheading, &status, &importButton, &decksButton, &libraryButton })
        addAndMakeVisible (c);
    importButton.setColour (juce::TextButton::buttonColourId, Colours::accent.withAlpha (0.35f));
    importButton.onClick = [this] { if (onImport) onImport(); };
    decksButton.onClick = [this] { if (onOpenDecks) onOpenDecks(); };
    libraryButton.onClick = [this] { if (onOpenLibrary) onOpenLibrary(); };
    services.addChangeListener (this);
    refresh();
}

HomePage::~HomePage() { services.removeChangeListener (this); }

void HomePage::refresh()
{
    auto& db = services.db();
    stats.clear();
    int analysed = 0, missing = 0;
    try
    {
        data::TrackQuery q;
        q.analysisStatus = core::AnalysisStatus::done;
        analysed = static_cast<int> (db.tracks (q).size());
        data::TrackQuery m;
        m.status = data::TrackStatus::missing;
        missing = static_cast<int> (db.tracks (m).size());
        stats.push_back ({ "TRACKS", juce::String (db.trackCount()) });
        stats.push_back ({ "PLAYLISTS", juce::String (db.playlists().size()) });
        stats.push_back ({ "ANALYSED", juce::String (analysed) });
        stats.push_back ({ "MISSING FILES", juce::String (missing) });
    }
    catch (const std::exception& e)
    {
        status.setText (e.what(), juce::dontSendNotification);
    }
    juce::String text;
    text << "Audio: " << (services.audioError().isNotEmpty() ? services.audioError() : services.deviceSummary());
    status.setText (text, juce::dontSendNotification);
    repaint();
}

void HomePage::paint (juce::Graphics& g)
{
    g.fillAll (Colours::background);
    auto area = getLocalBounds().reduced (Spacing::outer * 2);
    area.removeFromTop (80);
    auto cards = area.removeFromTop (96);
    const int n = std::max (1, static_cast<int> (stats.size()));
    const int w = std::min (220, (cards.getWidth() - (n - 1) * Spacing::outer) / n);
    for (const auto& s : stats)
    {
        auto card = cards.removeFromLeft (w);
        cards.removeFromLeft (Spacing::outer);
        drawPanel (g, card.toFloat());
        auto inner = card.reduced (16, 12);
        g.setColour (Colours::textMuted);
        g.setFont (Fonts::label());
        g.drawText (s.label, inner.removeFromTop (16), juce::Justification::centredLeft);
        g.setColour (Colours::textPrimary);
        g.setFont (Fonts::display());
        g.drawText (s.value, inner, juce::Justification::centredLeft);
    }
}

void HomePage::resized()
{
    auto area = getLocalBounds().reduced (Spacing::outer * 2);
    heading.setBounds (area.removeFromTop (40));
    subheading.setBounds (area.removeFromTop (24));
    area.removeFromTop (16);
    area.removeFromTop (96);
    area.removeFromTop (Spacing::outer * 2);
    auto buttons = area.removeFromTop (40);
    importButton.setBounds (buttons.removeFromLeft (180));
    buttons.removeFromLeft (Spacing::gap);
    decksButton.setBounds (buttons.removeFromLeft (180));
    buttons.removeFromLeft (Spacing::gap);
    libraryButton.setBounds (buttons.removeFromLeft (180));
    area.removeFromTop (Spacing::outer);
    status.setBounds (area.removeFromTop (60));
}

void PlaceholderPage::paint (juce::Graphics& g)
{
    g.fillAll (Colours::background);
    auto area = getLocalBounds().reduced (Spacing::outer * 2);
    g.setColour (Colours::textPrimary);
    g.setFont (Fonts::heading());
    g.drawText (titleText, area.removeFromTop (40), juce::Justification::centredLeft);
    g.setColour (Colours::textMuted);
    g.setFont (Fonts::body());
    g.drawFittedText (bodyText, area.removeFromTop (80), juce::Justification::topLeft, 4);
}

} // namespace aidj::app
