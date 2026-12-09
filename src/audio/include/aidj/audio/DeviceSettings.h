#pragma once
// Audio device discovery, selection and persistence (spec Part 22, step 8).
// Device back-ends (WASAPI / DirectSound on Windows) are chosen by JUCE's
// AudioDeviceManager, which acts as the platform adapter.

#include <juce_audio_devices/juce_audio_devices.h>

#include <memory>

namespace aidj::audio
{

struct DeviceDescription
{
    juce::String typeName;
    juce::StringArray outputDevices;
};

/** Lists every available device type (WASAPI, DirectSound, ALSA, ...) and its output devices. */
[[nodiscard]] juce::Array<DeviceDescription> listOutputDevices (juce::AudioDeviceManager& manager);

/** Opens the saved device (if any and still present) or falls back to the system default.
    Returns an empty string on success, otherwise a human-readable error. Playback-only: 0 inputs, 2 outputs. */
[[nodiscard]] juce::String initialiseAudioDevices (juce::AudioDeviceManager& manager,
                                                   const juce::XmlElement* savedState);

/** One-line summary such as "Windows Audio: Speakers (Realtek) @ 48000 Hz, 480 samples (10.0 ms)". */
[[nodiscard]] juce::String describeCurrentDevice (juce::AudioDeviceManager& manager);

[[nodiscard]] juce::File defaultDeviceSettingsFile();
[[nodiscard]] std::unique_ptr<juce::XmlElement> loadDeviceState (const juce::File& file);
bool saveDeviceState (juce::AudioDeviceManager& manager, const juce::File& file);

} // namespace aidj::audio
