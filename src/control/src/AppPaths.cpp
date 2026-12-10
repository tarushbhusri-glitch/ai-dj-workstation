#include "aidj/control/AppPaths.h"

#include <filesystem>

namespace aidj::control
{

AppPaths AppPaths::standard()
{
    AppPaths p;
    const auto roaming = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
#if JUCE_WINDOWS
    // userApplicationDataDirectory = %APPDATA%; caches go to %LOCALAPPDATA%.
    auto local = juce::File (juce::SystemStats::getEnvironmentVariable ("LOCALAPPDATA", roaming.getFullPathName()));
#else
    auto local = roaming;
#endif
    p.dataDir = roaming.getChildFile ("AI DJ Workstation");
    p.cacheDir = local.getChildFile ("AI DJ Workstation").getChildFile ("cache");
    p.dataDir.createDirectory();
    p.cacheDir.createDirectory();
    p.artworkDir().createDirectory();
    return p;
}

AppPaths AppPaths::inFolder (const juce::File& root)
{
    AppPaths p;
    p.dataDir = root.getChildFile ("data");
    p.cacheDir = root.getChildFile ("cache");
    p.dataDir.createDirectory();
    p.cacheDir.createDirectory();
    p.artworkDir().createDirectory();
    return p;
}

std::filesystem::path toStdPath (const juce::File& file)
{
#if JUCE_WINDOWS
    return std::filesystem::path (file.getFullPathName().toWideCharPointer());
#else
    return std::filesystem::path (file.getFullPathName().toStdString());
#endif
}

} // namespace aidj::control
