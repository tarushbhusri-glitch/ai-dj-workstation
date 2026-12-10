#include "LibraryPage.h"

#include "aidj/audio/TrackLoader.h"

namespace aidj::app
{

LibraryPage::LibraryPage (AppServices& s) : services (s), trackBrowser (s, false)
{
    sidebar.setModel (this);
    sidebar.setRowHeight (30);
    sidebar.setColour (juce::ListBox::backgroundColourId, Colours::panel);
    addAndMakeVisible (sidebar);

    trackBrowser.onLoad = [this] (std::int64_t id, int deck) { if (onLoadRequest) onLoadRequest (id, deck); };
    trackBrowser.onMessage = [this] (const juce::String& m) { if (onMessage) onMessage (m); };
    addAndMakeVisible (trackBrowser);

    importFiles.onClick = [this] { chooseFilesToImport(); };
    importFolder.onClick = [this] { chooseFolderToImport(); };
    importFolder.setTooltip ("Import a folder and keep watching it for new files");
    rescan.onClick = [this] { services.scanner().rescanAll(); };
    rescan.setTooltip ("Check watched folders for new files and the library for moved or missing files");
    addPlaylist.onClick = [this] { newPlaylist(); };
    importFiles.setColour (juce::TextButton::buttonColourId, Colours::accent.withAlpha (0.3f));
    for (auto* b : { &importFiles, &importFolder, &rescan, &addPlaylist })
        addAndMakeVisible (b);

    styleValue (activity, Fonts::small(), Colours::textMuted);
    addAndMakeVisible (activity);
    addChildComponent (progress);

    services.scanner().addChangeListener (this);
    rebuildSources();
    sidebar.selectRow (0);
    startTimerHz (4);
}

LibraryPage::~LibraryPage()
{
    services.scanner().removeChangeListener (this);
    sidebar.setModel (nullptr);
}

void LibraryPage::rebuildSources()
{
    sourcesGeneration = services.libraryGeneration();
    const auto current = trackBrowser.source();
    sources.clear();
    sources.push_back ({ TrackSource::Kind::all, 0, "All tracks" });
    sources.push_back ({ TrackSource::Kind::recent, 0, "Recently played" });
    sources.push_back ({ TrackSource::Kind::missing, 0, "Missing files" });
    sources.push_back ({ TrackSource::Kind::duplicates, 0, "Possible duplicates" });
    for (const auto& pl : services.db().playlists())
        sources.push_back ({ TrackSource::Kind::playlist, pl.id, juce::String::fromUTF8 (pl.name.c_str()) });
    sidebar.updateContent();
    for (int i = 0; i < static_cast<int> (sources.size()); ++i)
        if (sources[static_cast<std::size_t> (i)] == current)
            sidebar.selectRow (i, false, true);
    sidebar.repaint();
}

void LibraryPage::showSource (const TrackSource& source)
{
    for (int i = 0; i < static_cast<int> (sources.size()); ++i)
        if (sources[static_cast<std::size_t> (i)] == source)
        {
            sidebar.selectRow (i);
            return;
        }
    trackBrowser.setSource (source);
}

void LibraryPage::paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected)
{
    if (row < 0 || row >= static_cast<int> (sources.size()))
        return;
    const auto& src = sources[static_cast<std::size_t> (row)];
    if (selected)
    {
        g.setColour (Colours::accent.withAlpha (0.2f));
        g.fillRoundedRectangle (juce::Rectangle<float> (4.0f, 1.0f, static_cast<float> (w) - 8.0f, static_cast<float> (h) - 2.0f), 4.0f);
    }
    if (src.kind == TrackSource::Kind::playlist && (row == 0 || sources[static_cast<std::size_t> (row - 1)].kind != TrackSource::Kind::playlist))
    {
        g.setColour (Colours::panelBorder);
        g.fillRect (8, 0, w - 16, 1);
    }
    g.setColour (selected ? Colours::textPrimary : Colours::textMuted);
    g.setFont (Fonts::body());
    const auto icon = src.kind == TrackSource::Kind::playlist ? juce::String (juce::CharPointer_UTF8 ("\xe2\x99\xaa  ")) : juce::String();
    g.drawText (icon + src.name, juce::Rectangle<int> (w, h).reduced (14, 0), juce::Justification::centredLeft, true);
}

void LibraryPage::selectedRowsChanged (int row)
{
    if (row >= 0 && row < static_cast<int> (sources.size()))
        trackBrowser.setSource (sources[static_cast<std::size_t> (row)]);
}

void LibraryPage::listBoxItemClicked (int row, const juce::MouseEvent& e)
{
    if (! e.mods.isPopupMenu() || row < 0 || row >= static_cast<int> (sources.size()))
        return;
    const auto src = sources[static_cast<std::size_t> (row)];
    if (src.kind != TrackSource::Kind::playlist)
        return;
    juce::PopupMenu menu;
    menu.addItem ("Rename...", [this, src]
    {
        auto* w = new juce::AlertWindow ("Rename playlist", {}, juce::MessageBoxIconType::NoIcon);
        w->addTextEditor ("name", src.name);
        w->addButton ("Rename", 1, juce::KeyPress (juce::KeyPress::returnKey));
        w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w, src] (int r)
        {
            const auto name = w->getTextEditorContents ("name").trim();
            if (r == 1 && name.isNotEmpty())
            {
                services.db().renamePlaylist (src.playlistId, name.toStdString());
                services.libraryChanged();
            }
        }), true);
    });
    menu.addItem ("Delete playlist", [this, src]
    {
        services.db().deletePlaylist (src.playlistId);
        services.libraryChanged();
        sidebar.selectRow (0);
    });
    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

void LibraryPage::newPlaylist()
{
    auto* w = new juce::AlertWindow ("New playlist", "Name:", juce::MessageBoxIconType::NoIcon);
    w->addTextEditor ("name", "New playlist");
    w->addButton ("Create", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w] (int r)
    {
        const auto name = w->getTextEditorContents ("name").trim();
        if (r == 1 && name.isNotEmpty())
        {
            const auto id = services.db().createPlaylist (name.toStdString());
            services.libraryChanged();
            rebuildSources();
            showSource ({ TrackSource::Kind::playlist, id, name });
        }
    }), true);
}

void LibraryPage::chooseFilesToImport()
{
    audio::TrackLoader loader;
    chooser = std::make_unique<juce::FileChooser> ("Import audio files",
                                                   juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                                                   loader.fileWildcard());
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::canSelectMultipleItems,
                          [this] (const juce::FileChooser& fc)
                          {
                              const auto files = fc.getResults();
                              if (! files.isEmpty())
                                  services.scanner().importFiles (files);
                          });
}

void LibraryPage::chooseFolderToImport()
{
    chooser = std::make_unique<juce::FileChooser> ("Import a music folder (it will be watched for new files)",
                                                   juce::File::getSpecialLocation (juce::File::userMusicDirectory));
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [this] (const juce::FileChooser& fc)
                          {
                              const auto folder = fc.getResult();
                              if (folder.isDirectory())
                                  services.scanner().importFolder (folder, true, true);
                          });
}

void LibraryPage::changeListenerCallback (juce::ChangeBroadcaster*) { timerCallback(); }

void LibraryPage::timerCallback()
{
    auto& scanner = services.scanner();
    if (scanner.isBusy())
    {
        progressValue = scanner.progress();
        progress.setVisible (true);
        activity.setText (scanner.currentActivity(), juce::dontSendNotification);
    }
    else
    {
        progress.setVisible (false);
        const auto r = scanner.lastReport();
        if (r.filesSeen > 0)
        {
            juce::String text;
            text << "Last scan: " << r.added << " added, " << r.updated << " updated, " << r.relinked << " relinked, "
                 << r.markedMissing << " missing, " << r.failed << " failed";
            if (! r.errors.isEmpty())
                text << "  (" << r.errors[0] << ")";
            activity.setText (text, juce::dontSendNotification);
        }
        else
        {
            activity.setText (juce::String (services.db().trackCount()) + " tracks in the library", juce::dontSendNotification);
        }
    }
    if (sourcesGeneration != services.libraryGeneration())
        rebuildSources();
}

void LibraryPage::paint (juce::Graphics& g)
{
    g.fillAll (Colours::background);
    auto area = getLocalBounds().reduced (Spacing::outer);
    auto side = area.removeFromLeft (220);
    drawPanel (g, side.toFloat());
    g.setColour (Colours::textMuted);
    g.setFont (Fonts::label());
    g.drawText ("SOURCES", side.removeFromTop (28).reduced (14, 0), juce::Justification::centredLeft);
}

void LibraryPage::resized()
{
    auto area = getLocalBounds().reduced (Spacing::outer);
    auto side = area.removeFromLeft (220);
    side.removeFromTop (28);
    addPlaylist.setBounds (side.removeFromBottom (40).reduced (10, 6));
    sidebar.setBounds (side.reduced (2, 0));
    area.removeFromLeft (Spacing::outer);

    auto top = area.removeFromTop (Spacing::controlHeight);
    importFiles.setBounds (top.removeFromLeft (140));
    top.removeFromLeft (Spacing::gap);
    importFolder.setBounds (top.removeFromLeft (140));
    top.removeFromLeft (Spacing::gap);
    rescan.setBounds (top.removeFromLeft (90));
    top.removeFromLeft (Spacing::outer);
    progress.setBounds (top.removeFromRight (180).reduced (0, 6));
    activity.setBounds (top);
    area.removeFromTop (Spacing::outer);
    trackBrowser.setBounds (area);
}

} // namespace aidj::app
