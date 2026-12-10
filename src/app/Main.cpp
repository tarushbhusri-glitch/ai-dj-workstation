// Application entry point.
//
// Command line:
//   AiDjWorkstation.exe [audio-file]             open the app; a file argument is imported and loaded on deck A
//   AiDjWorkstation.exe --data-dir <folder>      keep the library and settings in <folder> (portable mode)
//   AiDjWorkstation.exe --smoke-test <report.txt> [audio-file]
//        start with a temporary library, initialise audio, import the file, load it on deck A, play it,
//        write a state report and quit (exit code 0 = OK). Used by CI to prove the GUI app works on Windows.
//        Add --screenshots <folder> to save a PNG of each page.

#include "MainComponent.h"
#include "MidiController.h"
#include "OnlineServices.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace aidj::app
{

class MainWindow final : public juce::DocumentWindow
{
public:
    MainWindow (const juce::String& name, control::AppPaths paths)
        : DocumentWindow (name, Colours::background, juce::DocumentWindow::allButtons)
    {
        setUsingNativeTitleBar (true);
        setContentOwned (new MainComponent (std::move (paths)), true);
        setResizable (true, true);
        setResizeLimits (1100, 680, 8000, 5000);
        centreWithSize (getWidth(), getHeight());
        setVisible (true);
        if (auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
            if (display->userBounds.getWidth() <= 1600)
                setFullScreen (true);   // maximise on laptop-sized screens
    }

    MainComponent& content() { return *dynamic_cast<MainComponent*> (getContentComponent()); }

    void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }

private:
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainWindow)
};

class Application final : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return JUCE_APPLICATION_NAME_STRING; }
    const juce::String getApplicationVersion() override { return JUCE_APPLICATION_VERSION_STRING; }
    bool moreThanOneInstanceAllowed() override { return true; }

    void initialise (const juce::String& commandLine) override
    {
        auto args = juce::StringArray::fromTokens (commandLine, true);
        args.trim();
        args.removeEmptyStrings();
        for (auto& a : args)
            a = a.unquoted();
        const auto cwd = juce::File::getCurrentWorkingDirectory();

        juce::File report;
        bool smoke = false;
        if (const auto i = args.indexOf ("--screenshots"); i >= 0)
        {
            screenshotDir = cwd.getChildFile (args[i + 1]);
            args.removeRange (i, 2);
        }
        if (const auto i = args.indexOf ("--smoke-test"); i >= 0)
        {
            smoke = true;
            report = cwd.getChildFile (args[i + 1]);
            args.removeRange (i, 2);
        }

        control::AppPaths paths;
        if (const auto i = args.indexOf ("--data-dir"); i >= 0)
        {
            paths = control::AppPaths::inFolder (cwd.getChildFile (args[i + 1]));
            args.removeRange (i, 2);
        }
        else if (smoke)
        {
            smokeDir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                           .getNonexistentChildFile ("aidj-smoke", "", false);
            paths = control::AppPaths::inFolder (smokeDir);
        }
        else
        {
            paths = control::AppPaths::standard();
        }

        try
        {
            window = std::make_unique<MainWindow> (getApplicationName(), paths);
        }
        catch (const std::exception& e)
        {
            // Most likely the library database could not be opened (permissions, corrupt file).
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "AI DJ Workstation could not start",
                                                    juce::String ("The music library could not be opened:\n") + e.what()
                                                        + "\n\nFolder: " + paths.dataDir.getFullPathName());
            if (smoke)
            {
                report.replaceWithText (juce::String ("result=FAIL\nerror=") + e.what() + "\n");
                setApplicationReturnValue (1);
                quit();
            }
            return;
        }

        const auto audioFile = args.isEmpty() ? juce::File() : cwd.getChildFile (args[0]);
        if (smoke)
        {
            runSmokeTest (report, audioFile);
            return;
        }
        if (audioFile.existsAsFile())
            window->content().importAndLoad (audioFile, 0);
    }

    void shutdown() override
    {
        window = nullptr;
        if (smokeDir != juce::File())
            smokeDir.deleteRecursively();
    }

    void systemRequestedQuit() override { quit(); }
    void anotherInstanceStarted (const juce::String&) override {}

private:
    void runSmokeTest (const juce::File& report, const juce::File& audioFile)
    {
        // Let the window, message loop and audio device run before acting.
        juce::Timer::callAfterDelay (1500, [this, report, audioFile]
        {
            auto& main = window->content();
            bool ok = true;
            juce::String notes;
            if (audioFile != juce::File())
            {
                ok = main.importAndLoad (audioFile, 0);
                if (! ok)
                    notes << "import/load failed; ";
            }
            // Visit every page once so each one is constructed, laid out and painted.
            for (auto p : { MainComponent::Page::library, MainComponent::Page::online, MainComponent::Page::settings,
                            MainComponent::Page::home, MainComponent::Page::decks })
                main.showPage (p);

            waitForLoad (report, audioFile, ok, notes, 0);
        });
    }

    void waitForLoad (const juce::File& report, const juce::File& audioFile, bool ok, juce::String notes, int attempt)
    {
        auto& main = window->content();
        auto& services = main.appServices();
        const bool loaded = services.engine().snapshot (0).loaded;
        // Wait for the decode and (up to ~20 s) for the background analysis of the track.
        const bool analysed = services.deck (0).analysis() != nullptr || services.analysis().completedThisSession() > 0;
        if (audioFile != juce::File() && ok && (! loaded || ! analysed) && attempt < 200)
        {
            juce::Timer::callAfterDelay (100, [=, this] { waitForLoad (report, audioFile, ok, notes, attempt + 1); });
            return;
        }
        if (audioFile != juce::File())
        {
            if (! loaded)
            {
                ok = false;
                notes << "deck A did not load; ";
            }
            else
            {
                services.deck (0).play();
            }
        }
        juce::Timer::callAfterDelay (800, [this, report, ok, notes]
        {
            // AI DJ: add two short demo tracks, wait for their analysis, then start Autopilot.
            auto& svc = window->content().appServices();
            const auto added = svc.createDemoTracks (2, true);
            waitForAutopilot (report, ok, added == 2 ? notes : notes + "demo tracks not created; ", 0);
        });
    }

    void waitForAutopilot (const juce::File& report, bool ok, juce::String notes, int attempt)
    {
        auto& main = window->content();
        auto& svc = main.appServices();
        data::TrackQuery q;
        q.analysisStatus = core::AnalysisStatus::done;
        const auto analysed = svc.db().tracks (q).size();
        if (analysed < 2 && attempt < 400)
        {
            juce::Timer::callAfterDelay (100, [=, this] { waitForAutopilot (report, ok, notes, attempt + 1); });
            return;
        }
        svc.deck (0).pause();
        // The smoke test must not depend on the internet: no online songs for this Autopilot run.
        svc.online().setAiCrateEnabled (false);
        main.showPage (MainComponent::Page::studio);
        const auto error = main.studioPage().startSession();
        if (error.isNotEmpty())
        {
            ok = false;
            notes << "autopilot: " << error << "; ";
        }
        juce::Timer::callAfterDelay (2500, [this, report, ok, notes]
        {
            auto& m = window->content();
            auto okNow = ok;
            auto notesNow = notes;
            const auto& ai = m.appServices().autoDj().status();
            if (ai.phase == control::AutoDjStatus::Phase::error || ai.phase == control::AutoDjStatus::Phase::idle
                || ai.currentId == 0)
            {
                okNow = false;
                notesNow << "autopilot did not start a track (" << juce::String::fromUTF8 (ai.message.c_str()) << "); ";
            }
            finishSmoke (report, okNow, notesNow);
        });
    }

    void finishSmoke (const juce::File& report, bool ok, juce::String notes)
    {
        {
            auto& m = window->content();
            // Set planner: plan a short set from the demo tracks.
            m.showPage (MainComponent::Page::playlists);
            if (m.plannerPage().planFor ("20 minute house set, start with familiar songs and build up") < 1)
            {
                ok = false;
                notes << "set planner planned no tracks; ";
            }
            // MIDI: learn a fader for deck B's volume and move it.
            {
                auto& midi = m.appServices().midi();
                midi.beginLearn (control::MidiAction::volume, 1);
                midi.handle ({ control::MidiEvent::Kind::controlChange, 1, 7, 100 });
                midi.handle ({ control::MidiEvent::Kind::controlChange, 1, 7, 0 });
                if (midi.map().find (control::MidiAction::volume, 1) == nullptr)
                {
                    ok = false;
                    notes << "MIDI learn failed; ";
                }
                midi.handle ({ control::MidiEvent::Kind::controlChange, 1, 7, 127 });
            }
            if (juce::SystemStats::getEnvironmentVariable ("AIDJ_SMOKE_ONLINE", {}) == "1")
            {
                // Optional live check (CI, non-blocking): stream a real Audius track onto deck B.
                checkOnline (report, ok, notes, 0, {});
                return;
            }
            writeReport (report, ok, notes);
        }
    }

    void checkOnline (const juce::File& report, bool ok, juce::String notes, int attempt, juce::String stage)
    {
        auto& m = window->content();
        auto& svc = m.appServices();
        if (attempt == 0)
        {
            m.showPage (MainComponent::Page::online);
            svc.online().popular ("audius", "House", [this, report, ok, notes] (std::vector<control::OnlineTrack> tracks, juce::String error) {
                const control::OnlineTrack* pick = nullptr;
                for (const auto& t : tracks)
                    if (t.streamable && t.durationSeconds > 60 && t.durationSeconds < 420)
                    {
                        pick = &t;
                        break;
                    }
                if (pick == nullptr)
                {
                    writeReport (report, ok, notes + "online: no Audius track (" + error + "); online=FAIL; ");
                    return;
                }
                window->content().onlinePage().searchFor (juce::String::fromUTF8 (pick->title.c_str()));
                window->content().appServices().online().add (*pick, [this, report, ok, notes] (std::int64_t id, juce::String err) {
                    if (id == 0)
                    {
                        writeReport (report, ok, notes + "online: stream failed (" + err + "); online=FAIL; ");
                        return;
                    }
                    window->content().loadToDeck (id, 1);
                    checkOnline (report, ok, notes, 1, juce::String (id));
                });
            });
            return;
        }
        if (! svc.engine().snapshot (1).loaded && attempt < 600)
        {
            juce::Timer::callAfterDelay (100, [=, this] { checkOnline (report, ok, notes, attempt + 1, stage); });
            return;
        }
        juce::String n = notes;
        if (svc.engine().snapshot (1).loaded)
        {
            n << "online: Audius track " << stage << " streamed and loaded on deck B; online=PASS; ";
            if (auto t = svc.db().track (stage.getLargeIntValue()))
                n << "format=" << juce::String::fromUTF8 (t->format.c_str()) << "; ";
        }
        else
            n << "online: deck B did not load the streamed track; online=FAIL; ";
        if (screenshotDir != juce::File())
        {
            m.showPage (MainComponent::Page::online);
            const auto image = m.createComponentSnapshot (m.getLocalBounds(), true, 1.0f);
            juce::PNGImageFormat png;
            juce::FileOutputStream out (screenshotDir.getChildFile ("online-live.png"));
            if (out.openedOk())
            {
                out.setPosition (0);
                out.truncate();
                png.writeImageToStream (image, out);
            }
        }
        writeReport (report, ok, n);
    }

    void writeReport (const juce::File& report, bool ok, const juce::String& notes)
    {
        {
            auto& m = window->content();
            if (screenshotDir != juce::File())
                saveScreenshots (m);
            juce::String text;
            text << "app=" << getApplicationName() << " " << getApplicationVersion() << "\n"
                 << m.describeState() << "\n";
            if (notes.isNotEmpty())
                text << "notes=" << notes << "\n";
            text << "result=" << (ok ? "PASS" : "FAIL") << "\n";
            report.replaceWithText (text);
            setApplicationReturnValue (ok ? 0 : 1);
            quit();
        }
    }

    /** Renders every page to PNG (used for documentation and visual checks in CI). */
    void saveScreenshots (MainComponent& m)
    {
        screenshotDir.createDirectory();
        const std::pair<MainComponent::Page, const char*> pages[] = {
            { MainComponent::Page::home, "home" },         { MainComponent::Page::library, "library" },
            { MainComponent::Page::decks, "decks" },       { MainComponent::Page::studio, "studio" },
            { MainComponent::Page::settings, "settings" }, { MainComponent::Page::playlists, "sets" },
            { MainComponent::Page::history, "history" },   { MainComponent::Page::online, "online" }
        };
        for (const auto& [page, name] : pages)
        {
            m.showPage (page);
            const auto image = m.createComponentSnapshot (m.getLocalBounds(), true, 1.0f);
            juce::PNGImageFormat png;
            juce::FileOutputStream out (screenshotDir.getChildFile (juce::String (name) + ".png"));
            if (out.openedOk())
            {
                out.setPosition (0);
                out.truncate();
                png.writeImageToStream (image, out);
            }
        }
        // The music sources section of Settings (scrolled into view).
        m.showPage (MainComponent::Page::settings);
        m.settingsPage().showMusicSources();
        {
            const auto image = m.createComponentSnapshot (m.getLocalBounds(), true, 1.0f);
            juce::PNGImageFormat png;
            juce::FileOutputStream out (screenshotDir.getChildFile ("settings-sources.png"));
            if (out.openedOk())
            {
                out.setPosition (0);
                out.truncate();
                png.writeImageToStream (image, out);
            }
        }
        m.showPage (MainComponent::Page::decks);
    }

    std::unique_ptr<MainWindow> window;
    juce::File smokeDir, screenshotDir;
};

} // namespace aidj::app

START_JUCE_APPLICATION (aidj::app::Application)
