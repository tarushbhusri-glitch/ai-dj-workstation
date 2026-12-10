#pragma once
// Music Library page (spec Part 6, 12.2): import files / folders (watched), sources sidebar
// (all, recently played, missing, duplicates, playlists), the track table and scan progress.

#include "TrackBrowser.h"

namespace aidj::app
{

class LibraryPage final : public juce::Component,
                          private juce::ListBoxModel,
                          private juce::ChangeListener,
                          private juce::Timer
{
public:
    explicit LibraryPage (AppServices& services);
    ~LibraryPage() override;

    TrackBrowser& browser() { return trackBrowser; }
    std::function<void (std::int64_t, int)> onLoadRequest;
    std::function<void (const juce::String&)> onMessage;

    void chooseFilesToImport();
    void chooseFolderToImport();
    void showSource (const TrackSource& source);

    void paint (juce::Graphics& g) override;
    void resized() override;

private:
    int getNumRows() override { return static_cast<int> (sources.size()); }
    void paintListBoxItem (int row, juce::Graphics&, int w, int h, bool selected) override;
    void selectedRowsChanged (int lastRowSelected) override;
    void listBoxItemClicked (int row, const juce::MouseEvent&) override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    void rebuildSources();
    void newPlaylist();

    AppServices& services;
    juce::ListBox sidebar;
    std::vector<TrackSource> sources;
    TrackBrowser trackBrowser;
    juce::TextButton importFiles { "Import files..." }, importFolder { "Import folder..." }, rescan { "Rescan" },
                     addPlaylist { "+ New playlist" };
    juce::Label activity;
    double progressValue = -1.0;
    juce::ProgressBar progress { progressValue };
    std::unique_ptr<juce::FileChooser> chooser;
    int sourcesGeneration = -1;
};

} // namespace aidj::app
