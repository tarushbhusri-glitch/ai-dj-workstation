#include "SetPlannerPage.h"

#include <cmath>

namespace aidj::app
{

namespace
{
juce::String utf8 (const std::string& s) { return juce::String::fromUTF8 (s.c_str()); }

juce::String clock (double minutes)
{
    const auto s = juce::jmax (0, juce::roundToInt (minutes * 60.0));
    if (s >= 3600)
        return juce::String (s / 3600) + ":" + juce::String ((s / 60) % 60).paddedLeft ('0', 2) + ":" + juce::String (s % 60).paddedLeft ('0', 2);
    return juce::String (s / 60) + ":" + juce::String (s % 60).paddedLeft ('0', 2);
}

constexpr int kRowHeight = 30;
} // namespace

SetPlannerPage::SetPlannerPage (AppServices& s) : services (s)
{
    styleValue (heading, Fonts::heading());
    heading.setText ("Playlists and Sets", juce::dontSendNotification);
    styleValue (subheading, Fonts::body(), Colours::textMuted);
    subheading.setText ("Plan a whole set before you play it: review every track and why it is there, edit it, save it or let "
                        "Autopilot play it.",
                        juce::dontSendNotification);
    styleCaption (requestCaption);
    requestCaption.setText ("DESCRIBE THE SET", juce::dontSendNotification);
    styleCaption (playlistCaption);
    playlistCaption.setText ("SAVED PLAYLISTS", juce::dontSendNotification);
    styleValue (notesLabel, Fonts::small(), Colours::warning, juce::Justification::topLeft);

    requestBox.setMultiLine (true);
    requestBox.setReturnKeyStartsNewLine (false);
    requestBox.setFont (juce::Font (Fonts::body()));
    requestBox.setTextToShowWhenEmpty ("e.g. Create a 90-minute Bollywood and commercial music set for a house party. Start with "
                                       "familiar songs, increase the energy gradually and finish with high-energy dance tracks.",
                                       Colours::textFaint);
    requestBox.onReturnKey = [this] { planNow(); };

    planButton.setColour (juce::TextButton::buttonColourId, Colours::ai.withAlpha (0.45f));
    planButton.onClick = [this] { planNow(); };
    planButton.setTooltip ("Plan a set from the description (Enter)");
    replanButton.onClick = [this] { replanRest(); };
    replanButton.setTooltip ("Keep the set up to the selected track (and every locked track) and plan the rest again");
    upButton.onClick = [this] {
        const auto r = list.getSelectedRow();
        if (r > 0)
        {
            brain::moveEntry (plan, static_cast<std::size_t> (r), static_cast<std::size_t> (r - 1));
            makePlanner().retime (plan, library);
            list.updateContent();
            list.selectRow (r - 1);
            repaint();
        }
    };
    downButton.onClick = [this] {
        const auto r = list.getSelectedRow();
        if (r >= 0 && r + 1 < static_cast<int> (plan.entries.size()))
        {
            brain::moveEntry (plan, static_cast<std::size_t> (r), static_cast<std::size_t> (r + 1));
            makePlanner().retime (plan, library);
            list.updateContent();
            list.selectRow (r + 1);
            repaint();
        }
    };
    removeButton.onClick = [this] {
        const auto r = list.getSelectedRow();
        if (r >= 0 && r < static_cast<int> (plan.entries.size()))
        {
            removed.push_back (plan.entries[static_cast<std::size_t> (r)].trackId);
            brain::removeEntry (plan, static_cast<std::size_t> (r));
            makePlanner().retime (plan, library);
            list.updateContent();
            repaint();
            updateButtons();
        }
    };
    removeButton.setTooltip ("Take the track out of this set (re-planning will not bring it back)");
    lockButton.onClick = [this] {
        const auto r = list.getSelectedRow();
        if (r >= 0 && r < static_cast<int> (plan.entries.size()))
        {
            auto& e = plan.entries[static_cast<std::size_t> (r)];
            e.locked = ! e.locked;
            list.repaintRow (r);
            updateButtons();
        }
    };
    lockButton.setTooltip ("Locked tracks stay in the set, at about the same time, when you re-plan");
    saveButton.onClick = [this] { savePlaylist(); };
    exportButton.onClick = [this] { exportPlan(); };
    exportButton.setTooltip ("Save the set as an M3U playlist (for other players) or a text track list");
    playButton.setColour (juce::TextButton::buttonColourId, Colours::ai.withAlpha (0.45f));
    playButton.onClick = [this] { playSet(); };
    playButton.setTooltip ("Autopilot plays the set in this order with planned transitions; edits on this page update the queue");
    openPlaylistButton.onClick = [this] { loadPlaylist(); };
    openPlaylistButton.setTooltip ("Show a saved playlist here as a set: times, energy and order you can edit and play");

    list.setModel (this);
    list.setRowHeight (kRowHeight);
    list.setColour (juce::ListBox::backgroundColourId, Colours::panel);
    list.setOutlineThickness (0);

    for (auto* c : { (juce::Component*) &heading, (juce::Component*) &subheading, (juce::Component*) &requestCaption,
                     (juce::Component*) &requestBox, (juce::Component*) &sourceBox, (juce::Component*) &planButton,
                     (juce::Component*) &notesLabel, (juce::Component*) &list, (juce::Component*) &replanButton,
                     (juce::Component*) &upButton, (juce::Component*) &downButton, (juce::Component*) &removeButton,
                     (juce::Component*) &lockButton, (juce::Component*) &saveButton, (juce::Component*) &exportButton,
                     (juce::Component*) &playButton, (juce::Component*) &playlistCaption, (juce::Component*) &playlistBox,
                     (juce::Component*) &openPlaylistButton })
        addAndMakeVisible (c);
    sourceBox.setTooltip ("Which music the planner may use");
    refreshPlaylists();
    updateButtons();
}

SetPlannerPage::~SetPlannerPage()
{
    list.setModel (nullptr);
}

void SetPlannerPage::visibilityChanged()
{
    if (isVisible())
    {
        refreshPlaylists();
        if (requestBox.isEmpty())
            requestBox.setText (services.lastRequest(), false);
    }
}

void SetPlannerPage::refreshPlaylists()
{
    const auto selSource = sourceBox.getSelectedId();
    const auto selList = playlistBox.getSelectedId();
    sourceBox.clear (juce::dontSendNotification);
    playlistBox.clear (juce::dontSendNotification);
    sourceIds = { 0 };
    playlistIds.clear();
    sourceBox.addItem ("Whole library", 1);
    int id = 2;
    for (const auto& p : services.db().playlists())
    {
        sourceIds.push_back (p.id);
        sourceBox.addItem ("Only: " + utf8 (p.name), id);
        playlistIds.push_back (p.id);
        playlistBox.addItem (utf8 (p.name) + "  (" + juce::String (p.trackCount) + ")", id - 1);
        ++id;
    }
    sourceBox.setSelectedId (selSource > 0 && selSource <= sourceBox.getNumItems() ? selSource : 1, juce::dontSendNotification);
    if (playlistBox.getNumItems() > 0)
        playlistBox.setSelectedId (selList > 0 && selList <= playlistBox.getNumItems() ? selList : 1, juce::dontSendNotification);
    playlistBox.setTextWhenNoChoicesAvailable ("No playlists yet");
    openPlaylistButton.setEnabled (playlistBox.getNumItems() > 0);
}

brain::SetPlanner SetPlannerPage::makePlanner() const
{
    auto request = brain::parseSessionRequest (planRequest.toStdString());
    brain::SetPlanner p (request, static_cast<std::uint64_t> (juce::Time::currentTimeMillis()), services.autoDj().weights());
    p.setPreferences (control::learnPreferences (services.db(), library));
    return p;
}

int SetPlannerPage::planFor (const juce::String& request)
{
    requestBox.setText (request, false);
    planRequest = request;
    std::vector<std::int64_t> only;
    const auto src = sourceBox.getSelectedId() - 1;
    if (src > 0 && src < static_cast<int> (sourceIds.size()))
        only = services.db().playlistTrackIds (sourceIds[static_cast<std::size_t> (src)]);
    library = control::loadCandidates (services.db(), only);
    removed.clear();
    if (library.empty())
    {
        plan = {};
        status ("No analysed tracks to plan with yet. Import music (or add the demo tracks in the AI DJ Studio).", Colours::warning);
    }
    else
    {
        plan = makePlanner().plan (library);
        status ("Planned " + juce::String (plan.entries.size()) + " tracks, " + clock (plan.totalMinutes) + " long", Colours::ai);
    }
    list.updateContent();
    list.deselectAllRows();
    updateButtons();
    repaint();
    return static_cast<int> (plan.entries.size());
}

void SetPlannerPage::planNow()
{
    const auto text = requestBox.getText().trim();
    if (text.isEmpty())
    {
        status ("Describe the set first (length, genres, mood, how the energy should go)", Colours::warning);
        return;
    }
    services.db().setSetting ("studio.lastRequest", text.toStdString());
    planFor (text);
}

void SetPlannerPage::replanRest()
{
    if (plan.entries.empty())
        return;
    const auto r = list.getSelectedRow();
    const auto keep = r < 0 ? 0u : static_cast<std::size_t> (r + 1);
    plan = makePlanner().replan (plan, keep, library, removed);
    list.updateContent();
    updateButtons();
    repaint();
    status ("Re-planned the set after track " + juce::String (static_cast<int> (keep)), Colours::ai);
}

void SetPlannerPage::loadPlaylist()
{
    const auto i = playlistBox.getSelectedId() - 1;
    if (i < 0 || i >= static_cast<int> (playlistIds.size()))
        return;
    const auto ids = services.db().playlistTrackIds (playlistIds[static_cast<std::size_t> (i)]);
    library = control::loadCandidates (services.db());
    plan = {};
    for (const auto id : ids)
    {
        brain::SetEntry e;
        e.trackId = id;
        e.reason = "from your playlist";
        plan.entries.push_back (e);
    }
    if (planRequest.isEmpty())
        planRequest = requestBox.getText().isNotEmpty() ? requestBox.getText() : juce::String ("1 hour");
    auto planner = makePlanner();
    planner.retime (plan, library);
    list.updateContent();
    updateButtons();
    repaint();
    status ("Opened \"" + playlistBox.getText() + "\" as a set: " + clock (plan.totalMinutes));
}

void SetPlannerPage::savePlaylist()
{
    if (plan.entries.empty())
        return;
    auto request = planRequest.isNotEmpty() ? planRequest : juce::String ("AI set");
    auto name = "AI set: " + request.substring (0, 48).trim() + (request.length() > 48 ? "..." : "");
    const auto id = services.db().createPlaylist (name.toStdString());
    services.db().setPlaylistTracks (id, plan.trackIds());
    refreshPlaylists();
    status ("Saved as playlist \"" + name + "\"", Colours::accent);
}

juce::String SetPlannerPage::label (std::int64_t id) const
{
    if (const auto r = services.db().track (id))
        return utf8 (r->artist.empty() ? r->displayTitle() : r->artist + " - " + r->displayTitle());
    return "Track " + juce::String (id);
}

void SetPlannerPage::exportPlan()
{
    if (plan.entries.empty())
        return;
    chooser = std::make_unique<juce::FileChooser> ("Export the set", juce::File::getSpecialLocation (juce::File::userMusicDirectory)
                                                                         .getChildFile ("AI DJ set.m3u"),
                                                   "*.m3u;*.m3u8;*.txt");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this] (const juce::FileChooser& fc) {
                              const auto file = fc.getResult();
                              if (file == juce::File())
                                  return;
                              auto labelOf = [this] (std::int64_t id) { return label (id).toStdString(); };
                              std::string text;
                              if (file.hasFileExtension ("txt"))
                                  text = brain::toText (plan, labelOf);
                              else
                                  text = brain::toM3u (plan, [this] (std::int64_t id) {
                                      const auto r = services.db().track (id);
                                      return r ? r->filePath : std::string {};
                                  }, labelOf);
                              if (file.replaceWithText (juce::String::fromUTF8 (text.c_str()), false, false, "\r\n"))
                                  status ("Exported to " + file.getFullPathName(), Colours::accent);
                              else
                                  status ("Could not write " + file.getFullPathName(), Colours::error);
                          });
}

void SetPlannerPage::playSet()
{
    if (plan.entries.empty())
        return;
    const auto error = services.playSet (planRequest.isNotEmpty() ? planRequest : requestBox.getText(), plan.trackIds());
    if (error.isNotEmpty())
    {
        status (error, Colours::warning);
        return;
    }
    status ("Autopilot is playing the set", Colours::ai);
    if (onPlayed)
        onPlayed();
}

void SetPlannerPage::status (const juce::String& text, juce::Colour colour)
{
    if (onStatus)
        onStatus (text, colour);
}

void SetPlannerPage::updateButtons()
{
    const bool has = ! plan.entries.empty();
    const auto r = list.getSelectedRow();
    const bool sel = r >= 0 && r < static_cast<int> (plan.entries.size());
    replanButton.setEnabled (has);
    replanButton.setButtonText (sel ? "Re-plan after this" : "Re-plan all");
    upButton.setEnabled (sel && r > 0);
    downButton.setEnabled (sel && r + 1 < static_cast<int> (plan.entries.size()));
    removeButton.setEnabled (sel);
    lockButton.setEnabled (sel);
    lockButton.setButtonText (sel && plan.entries[static_cast<std::size_t> (r)].locked ? "Unlock" : "Lock");
    saveButton.setEnabled (has);
    exportButton.setEnabled (has);
    playButton.setEnabled (has);
    juce::String notes;
    for (const auto& n : plan.notes)
        notes << utf8 (n) << "\n";
    notesLabel.setText (notes.trim(), juce::dontSendNotification);
}

int SetPlannerPage::getNumRows()
{
    return static_cast<int> (plan.entries.size());
}

void SetPlannerPage::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (row < 0 || row >= static_cast<int> (plan.entries.size()))
        return;
    const auto& e = plan.entries[static_cast<std::size_t> (row)];
    g.fillAll (selected ? Colours::accent.withAlpha (0.18f) : (row % 2 == 0 ? Colours::panel : Colours::panelRaised.withAlpha (0.5f)));
    auto r = juce::Rectangle<int> (0, 0, width, height).reduced (8, 0);
    g.setFont (juce::Font (Fonts::small()));
    g.setColour (Colours::textFaint);
    g.drawText (juce::String (row + 1), r.removeFromLeft (28), juce::Justification::centredLeft);
    g.setColour (Colours::textMuted);
    g.drawText (clock (e.startMinutes), r.removeFromLeft (56), juce::Justification::centredLeft);
    auto right = r.removeFromRight (juce::jmin (420, r.getWidth() / 2));
    g.setColour (Colours::textPrimary);
    g.setFont (juce::Font (Fonts::body()));
    g.drawText ((e.locked ? juce::String::fromUTF8 ("\xf0\x9f\x94\x92 ") : juce::String()) + label (e.trackId) + (e.relaxed ? " *" : ""),
                r.reduced (4, 0), juce::Justification::centredLeft, true);
    g.setFont (juce::Font (Fonts::small()));
    g.setColour (Colours::textMuted);
    g.drawText (juce::String (juce::roundToInt (e.bpm)) + " BPM", right.removeFromLeft (64), juce::Justification::centredLeft);
    g.drawText (utf8 (e.key), right.removeFromLeft (36), juce::Justification::centredLeft);
    // Energy bar: the track's energy, with a tick where the plan wants it.
    auto bar = right.removeFromLeft (70).reduced (4, height / 2 - 4).toFloat();
    g.setColour (Colours::panelBorder);
    g.fillRoundedRectangle (bar, 2.0f);
    g.setColour (std::abs (e.energy - e.targetEnergy) < 0.12 ? Colours::accent : Colours::warning);
    g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * static_cast<float> (juce::jlimit (0.0, 1.0, e.energy))), 2.0f);
    g.setColour (Colours::ai);
    const auto tx = bar.getX() + bar.getWidth() * static_cast<float> (juce::jlimit (0.0, 1.0, e.targetEnergy));
    g.drawLine (tx, bar.getY() - 3.0f, tx, bar.getBottom() + 3.0f, 2.0f);
    g.setColour (Colours::textFaint);
    g.drawText (utf8 (e.reason), right.reduced (6, 0), juce::Justification::centredLeft, true);
}

juce::String SetPlannerPage::getTooltipForRow (int row)
{
    if (row < 0 || row >= static_cast<int> (plan.entries.size()))
        return {};
    const auto& e = plan.entries[static_cast<std::size_t> (row)];
    return utf8 (e.reason) + "\nEnergy " + juce::String (juce::roundToInt (e.energy * 100)) + "% (plan "
           + juce::String (juce::roundToInt (e.targetEnergy * 100)) + "%)" + (e.locked ? "\nLocked" : "");
}

void SetPlannerPage::selectedRowsChanged (int)
{
    updateButtons();
}

void SetPlannerPage::drawCurve (juce::Graphics& g, juce::Rectangle<float> area) const
{
    g.setColour (Colours::panel);
    g.fillRoundedRectangle (area, Spacing::radius);
    auto inner = area.reduced (10.0f, 8.0f);
    g.setFont (juce::Font (Fonts::label()));
    g.setColour (Colours::textMuted);
    g.drawText ("ENERGY: PLAN (line) AND TRACKS (bars)", inner.removeFromTop (14.0f), juce::Justification::centredLeft);
    if (plan.entries.empty() || plan.totalMinutes <= 0.0)
        return;
    const auto total = std::max (plan.totalMinutes, plan.targetMinutes);
    auto xOf = [&] (double m) { return inner.getX() + inner.getWidth() * static_cast<float> (m / total); };
    auto yOf = [&] (double e) { return inner.getBottom() - inner.getHeight() * static_cast<float> (juce::jlimit (0.0, 1.0, e)); };
    const auto sel = list.getSelectedRow();
    for (std::size_t i = 0; i < plan.entries.size(); ++i)
    {
        const auto& e = plan.entries[i];
        juce::Rectangle<float> r (xOf (e.startMinutes) + 1.0f, yOf (e.energy), std::max (2.0f, xOf (e.startMinutes + e.playMinutes) - xOf (e.startMinutes) - 2.0f),
                                  inner.getBottom() - yOf (e.energy));
        g.setColour ((static_cast<int> (i) == sel ? Colours::accent : Colours::accent.withAlpha (0.45f)));
        g.fillRect (r);
    }
    const auto request = brain::parseSessionRequest (planRequest.toStdString());
    juce::Path p;
    for (int k = 0; k <= 60; ++k)
    {
        const auto prog = k / 60.0;
        const auto x = xOf (prog * plan.targetMinutes);
        const auto y = yOf (request.targetEnergy (prog));
        if (k == 0)
            p.startNewSubPath (x, y);
        else
            p.lineTo (x, y);
    }
    g.setColour (Colours::ai);
    g.strokePath (p, juce::PathStrokeType (2.0f));
}

void SetPlannerPage::paint (juce::Graphics& g)
{
    g.fillAll (Colours::background);
    drawCurve (g, curveArea.toFloat());
    if (plan.entries.empty())
    {
        g.setColour (Colours::textFaint);
        g.setFont (juce::Font (Fonts::body()));
        g.drawText ("Describe a set and press Plan set, or open a saved playlist as a set.", list.getBounds(),
                    juce::Justification::centred);
    }
    else
    {
        g.setColour (Colours::textMuted);
        g.setFont (juce::Font (Fonts::small()));
        g.drawText (juce::String (plan.entries.size()) + " tracks, " + clock (plan.totalMinutes) + " of " + clock (plan.targetMinutes),
                    curveArea.withY (curveArea.getBottom() + 4).withHeight (18), juce::Justification::centredRight);
    }
}

void SetPlannerPage::resized()
{
    auto area = getLocalBounds().reduced (Spacing::outer * 2);
    heading.setBounds (area.removeFromTop (40));
    subheading.setBounds (area.removeFromTop (24));
    area.removeFromTop (Spacing::outer);

    auto left = area.removeFromLeft (juce::jlimit (300, 400, area.getWidth() / 3));
    area.removeFromLeft (Spacing::outer * 2);
    requestCaption.setBounds (left.removeFromTop (18));
    requestBox.setBounds (left.removeFromTop (110));
    left.removeFromTop (Spacing::gap);
    sourceBox.setBounds (left.removeFromTop (Spacing::controlHeight));
    left.removeFromTop (Spacing::gap);
    planButton.setBounds (left.removeFromTop (Spacing::controlHeight + 8));
    left.removeFromTop (Spacing::gap);
    notesLabel.setBounds (left.removeFromTop (70));
    left.removeFromTop (Spacing::outer);
    playlistCaption.setBounds (left.removeFromTop (18));
    playlistBox.setBounds (left.removeFromTop (Spacing::controlHeight));
    left.removeFromTop (Spacing::gap);
    openPlaylistButton.setBounds (left.removeFromTop (Spacing::controlHeight).removeFromLeft (140));

    curveArea = area.removeFromTop (130);
    area.removeFromTop (24);
    auto outputRow = area.removeFromBottom (Spacing::controlHeight + 4);
    area.removeFromBottom (Spacing::gap);
    auto editRow = area.removeFromBottom (Spacing::controlHeight);
    area.removeFromBottom (Spacing::gap);
    list.setBounds (area);
    for (auto* b : { &replanButton, &upButton, &downButton, &removeButton, &lockButton })
    {
        b->setBounds (editRow.removeFromLeft (b == &replanButton ? 150 : 96));
        editRow.removeFromLeft (Spacing::gap);
    }
    playButton.setBounds (outputRow.removeFromRight (160));
    outputRow.removeFromRight (Spacing::gap);
    saveButton.setBounds (outputRow.removeFromLeft (150));
    outputRow.removeFromLeft (Spacing::gap);
    exportButton.setBounds (outputRow.removeFromLeft (110));
}

} // namespace aidj::app
