#include "HomePage.h"

namespace aidj::app
{

HomePage::HomePage (AppServices& s) : services (s)
{
    styleValue (heading, Fonts::heading());
    heading.setText ("AI DJ Workstation", juce::dontSendNotification);
    styleValue (subheading, Fonts::body(), Colours::textMuted);
    subheading.setText ("Press START MIXING and the AI DJ plays a set from your library, or mix yourself on the decks.",
                        juce::dontSendNotification);
    styleValue (status, Fonts::small(), Colours::textMuted, juce::Justification::topLeft);
    styleValue (continueInfo, Fonts::small(), Colours::textMuted, juce::Justification::topLeft);
    for (auto* c : std::initializer_list<juce::Component*> { &heading, &subheading, &status, &continueInfo, &startButton, &createButton,
                                                             &continueButton, &exploreButton, &importButton, &decksButton, &libraryButton })
        addAndMakeVisible (c);
    startButton.setColour (juce::TextButton::buttonColourId, Colours::ai.withAlpha (0.6f));
    startButton.setTooltip ("The AI DJ starts a set straight away (uses your last request, or a 1-hour journey)");
    startButton.onClick = [this] { if (onStartMixing) onStartMixing ({}); };
    createButton.setTooltip ("Choose genre, mood, energy, length and style, then start");
    createButton.onClick = [this] { if (onOpenStudio) onOpenStudio(); };
    continueButton.setTooltip ("Start a new set with the same request as your last session");
    continueButton.onClick = [this] { if (onStartMixing) onStartMixing (continueRequest); };
    exploreButton.onClick = [this] { if (onOpenLibrary) onOpenLibrary(); };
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
    continueRequest.clear();
    try
    {
        const auto sessions = db.sessions (1);
        if (! sessions.empty())
        {
            const auto cfg = juce::String::fromUTF8 (sessions[0].config.c_str());
            continueRequest = cfg.upToFirstOccurrenceOf ("\n", false, false);
            continueInfo.setText ("Last session: " + cfg.fromFirstOccurrenceOf ("\n", false, false) + "  ("
                                      + juce::String (sessions[0].trackCount) + " tracks, "
                                      + juce::String::fromUTF8 (sessions[0].startedAt.substr (0, 10).c_str()) + ")",
                                  juce::dontSendNotification);
        }
        else
            continueInfo.setText ("No sessions yet.", juce::dontSendNotification);
    }
    catch (const std::exception&)
    {
    }
    continueButton.setEnabled (! continueInfo.getText().startsWith ("No sessions"));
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
    area.removeFromTop (64 + Spacing::outer * 2 + 22 + Spacing::outer);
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
    {
        auto row = area.removeFromTop (64);
        startButton.setBounds (row.removeFromLeft (260));
        row.removeFromLeft (Spacing::outer);
        for (auto* b : { &createButton, &continueButton, &exploreButton })
        {
            b->setBounds (row.removeFromLeft (170).withSizeKeepingCentre (170, 44));
            row.removeFromLeft (Spacing::gap);
        }
        area.removeFromTop (Spacing::gap);
        continueInfo.setBounds (area.removeFromTop (22).withTrimmedLeft (260 + Spacing::outer));
        area.removeFromTop (Spacing::outer * 2);
    }
    area.removeFromTop (Spacing::outer);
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
