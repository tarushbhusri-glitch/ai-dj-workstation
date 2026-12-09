#include "TestSignals.h"

#include "aidj/audio/DeviceSettings.h"

#include <catch2/catch_test_macros.hpp>

using namespace aidj;

TEST_CASE ("Device types are discovered without crashing", "[audio][devices]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    juce::AudioDeviceManager manager;
    const auto devices = audio::listOutputDevices (manager);

   #if JUCE_WINDOWS
    // WASAPI ("Windows Audio") must always be available on Windows 10+.
    bool hasWasapi = false;
    for (const auto& d : devices)
        hasWasapi |= d.typeName.containsIgnoreCase ("Windows Audio");
    REQUIRE (hasWasapi);
   #endif

    for (const auto& d : devices)
        REQUIRE (d.typeName.isNotEmpty());
}

TEST_CASE ("Device description with no device open", "[audio][devices]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    juce::AudioDeviceManager manager;
    REQUIRE (audio::describeCurrentDevice (manager) == "No audio device open");
}

TEST_CASE ("Device state file handling", "[audio][devices]")
{
    test::TempDir tmp;

    SECTION ("missing file returns null")
    {
        REQUIRE (audio::loadDeviceState (tmp.dir.getChildFile ("none.xml")) == nullptr);
    }
    SECTION ("malformed or foreign XML is ignored")
    {
        const auto f = tmp.dir.getChildFile ("bad.xml");
        REQUIRE (f.replaceWithText ("<NOTDEVICES/>"));
        REQUIRE (audio::loadDeviceState (f) == nullptr);
        REQUIRE (f.replaceWithText ("garbage <<<"));
        REQUIRE (audio::loadDeviceState (f) == nullptr);
    }
    SECTION ("valid DEVICESETUP is loaded")
    {
        const auto f = tmp.dir.getChildFile ("ok.xml");
        REQUIRE (f.replaceWithText (R"(<DEVICESETUP deviceType="Windows Audio" audioOutputDeviceName="Speakers"/>)"));
        const auto xml = audio::loadDeviceState (f);
        REQUIRE (xml != nullptr);
        REQUIRE (xml->getStringAttribute ("deviceType") == "Windows Audio");
    }
    SECTION ("settings path is in the per-user app data folder")
    {
        const auto f = audio::defaultDeviceSettingsFile();
        REQUIRE (f.getFileName() == "audio-device.xml");
        REQUIRE (f.getParentDirectory().getFileName() == "AI DJ Workstation");
    }
}
