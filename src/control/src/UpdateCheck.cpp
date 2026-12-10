#include "aidj/control/UpdateCheck.h"

#include <juce_core/juce_core.h>

#include <cctype>

namespace aidj::control
{

bool isSafeHttpsUrl (const std::string& url)
{
    if (url.rfind ("https://", 0) != 0 || url.size() > 2048)
        return false;
    const auto hostEnd = url.find ('/', 8);
    const auto host = url.substr (8, hostEnd == std::string::npos ? std::string::npos : hostEnd - 8);
    if (host.empty() || host.find ('@') != std::string::npos)
        return false;
    for (const char c : url)
        if (std::isspace (static_cast<unsigned char> (c)) || static_cast<unsigned char> (c) < 0x20)
            return false;
    return true;
}

UpdateCheckResult evaluateUpdateManifest (const std::string& json, const core::Version& current)
{
    UpdateCheckResult r;
    if (json.size() > 64 * 1024)
    {
        r.message = "The update information is too large";
        return r;
    }
    const auto parsed = juce::JSON::parse (juce::String::fromUTF8 (json.c_str()));
    if (! parsed.isObject())
    {
        r.message = "The update information could not be read";
        return r;
    }
    const auto version = core::Version::parse (parsed.getProperty ("version", {}).toString().toStdString());
    if (! version)
    {
        r.message = "The update information has no valid version";
        return r;
    }
    r.info.version = *version;
    r.info.url = parsed.getProperty ("url", {}).toString().toStdString();
    r.info.sha256 = parsed.getProperty ("sha256", {}).toString().toStdString();
    r.info.notes = parsed.getProperty ("notes", {}).toString().substring (0, 2000).toStdString();
    if (current.compare (*version) >= 0)
    {
        r.kind = UpdateCheckResult::Kind::upToDate;
        r.message = "You have the latest version (" + current.toString() + ")";
        return r;
    }
    if (! isSafeHttpsUrl (r.info.url))
    {
        r.message = "Version " + version->toString() + " is available, but its download link is not a secure HTTPS link";
        return r;
    }
    r.kind = UpdateCheckResult::Kind::updateAvailable;
    r.message = "Version " + version->toString() + " is available (you have " + current.toString() + ")";
    return r;
}

} // namespace aidj::control
