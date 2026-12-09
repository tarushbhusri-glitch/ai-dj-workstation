#include "aidj/audio/DeviceSettings.h"

namespace aidj::audio
{

juce::Array<DeviceDescription> listOutputDevices (juce::AudioDeviceManager& manager)
{
    juce::Array<DeviceDescription> result;

    for (auto* type : manager.getAvailableDeviceTypes())
    {
        type->scanForDevices();
        result.add ({ type->getTypeName(), type->getDeviceNames (false) });
    }

    return result;
}

juce::String initialiseAudioDevices (juce::AudioDeviceManager& manager, const juce::XmlElement* savedState)
{
    // selectDefaultDeviceOnFailure = true: if the saved device was unplugged, use the default.
    auto error = manager.initialise (0, 2, savedState, true);

    if (error.isEmpty() && manager.getCurrentAudioDevice() == nullptr)
        error = "No audio output device is available";

    return error;
}

juce::String describeCurrentDevice (juce::AudioDeviceManager& manager)
{
    auto* device = manager.getCurrentAudioDevice();
    if (device == nullptr)
        return "No audio device open";

    const auto rate = device->getCurrentSampleRate();
    const auto block = device->getCurrentBufferSizeSamples();
    const auto latencyMs = rate > 0.0 ? 1000.0 * block / rate : 0.0;

    return device->getTypeName() + ": " + device->getName() + " @ " + juce::String (rate, 0) + " Hz, "
         + juce::String (block) + " samples (" + juce::String (latencyMs, 1) + " ms)";
}

juce::File defaultDeviceSettingsFile()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
        .getChildFile ("AI DJ Workstation")
        .getChildFile ("audio-device.xml");
}

std::unique_ptr<juce::XmlElement> loadDeviceState (const juce::File& file)
{
    if (! file.existsAsFile())
        return nullptr;

    auto xml = juce::parseXML (file);
    if (xml != nullptr && xml->hasTagName ("DEVICESETUP"))
        return xml;

    return nullptr;
}

bool saveDeviceState (juce::AudioDeviceManager& manager, const juce::File& file)
{
    auto xml = manager.createStateXml();
    if (xml == nullptr)
        return true;   // nothing changed from defaults; nothing to save

    if (! file.getParentDirectory().createDirectory())
        return false;

    return xml->writeTo (file);
}

} // namespace aidj::audio
