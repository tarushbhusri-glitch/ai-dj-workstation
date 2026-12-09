// Application entry point.
//
// Command line:
//   AiDjWorkstation.exe [audio-file]                    open the app, optionally loading a file
//   AiDjWorkstation.exe --smoke-test <report.txt> [audio-file]
//        launch, initialise audio, optionally load a file, write a state report and quit
//        (exit code 0 = OK). Used by CI to prove the GUI app starts on Windows.

#include "MainComponent.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace aidj::app
{

class MainWindow final : public juce::DocumentWindow
{
public:
    explicit MainWindow (const juce::String& name)
        : DocumentWindow (name, Colours::background, juce::DocumentWindow::allButtons)
    {
        setUsingNativeTitleBar (true);
        setContentOwned (new MainComponent(), true);
        setResizable (true, true);
        setResizeLimits (760, 380, 4000, 3000);
        centreWithSize (getWidth(), getHeight());
        setVisible (true);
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
        window = std::make_unique<MainWindow> (getApplicationName());

        auto args = juce::StringArray::fromTokens (commandLine, true);
        args.trim();
        args.removeEmptyStrings();
        for (auto& a : args)
            a = a.unquoted();

        const auto smokeIndex = args.indexOf ("--smoke-test");
        if (smokeIndex >= 0)
        {
            const auto report = juce::File::getCurrentWorkingDirectory().getChildFile (args[smokeIndex + 1]);
            args.removeRange (smokeIndex, 2);
            runSmokeTest (report, args.isEmpty() ? juce::File() : juce::File::getCurrentWorkingDirectory().getChildFile (args[0]));
            return;
        }

        if (! args.isEmpty())
            window->content().loadFile (juce::File::getCurrentWorkingDirectory().getChildFile (args[0]));
    }

    void shutdown() override { window = nullptr; }

    void systemRequestedQuit() override { quit(); }

    void anotherInstanceStarted (const juce::String&) override {}

private:
    void runSmokeTest (const juce::File& report, const juce::File& audioFile)
    {
        // Let the window, message loop and audio device run for a moment before reporting.
        juce::Timer::callAfterDelay (1500, [this, report, audioFile]
        {
            bool ok = true;
            if (audioFile != juce::File())
                ok = window->content().loadFile (audioFile);

            juce::Timer::callAfterDelay (500, [this, report, ok]
            {
                auto text = "app=" + getApplicationName() + " " + getApplicationVersion() + "\n"
                          + window->content().describeState() + "\n"
                          + "result=" + (ok ? "PASS" : "FAIL") + "\n";
                report.replaceWithText (text);
                setApplicationReturnValue (ok ? 0 : 1);
                quit();
            });
        });
    }

    std::unique_ptr<MainWindow> window;
};

} // namespace aidj::app

START_JUCE_APPLICATION (aidj::app::Application)
