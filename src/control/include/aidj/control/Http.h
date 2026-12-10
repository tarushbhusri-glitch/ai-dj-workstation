#pragma once
// Minimal HTTPS client used by the online music sources (Audius, SoundCloud, Spotify).
// The interface lets tests replace the network with canned responses; the real client is a thin
// wrapper over juce::URL (WinINet on Windows). Only https:// URLs are accepted, except the
// loopback address used by the Spotify sign-in redirect.

#include <juce_core/juce_core.h>

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace aidj::control
{

struct HttpRequest
{
    std::string method = "GET";
    std::string url;
    std::vector<std::pair<std::string, std::string>> headers;
    std::string body;                  // sent as-is (form or JSON)
    int timeoutMs = 15000;
    bool followRedirects = true;
};

struct HttpResponse
{
    int status = 0;
    std::string body;
    std::map<std::string, std::string> headers;   // lower-case names
    std::string error;                 // transport problem ("could not connect"), empty otherwise

    [[nodiscard]] bool ok() const noexcept { return error.empty() && status >= 200 && status < 300; }
    [[nodiscard]] std::string header (const std::string& lowerName) const
    {
        const auto it = headers.find (lowerName);
        return it == headers.end() ? std::string() : it->second;
    }
};

/** Progress callback: (bytes so far, total or -1). Return false to cancel. */
using DownloadProgress = std::function<bool (std::int64_t, std::int64_t)>;

class HttpClient
{
public:
    virtual ~HttpClient() = default;
    virtual HttpResponse send (const HttpRequest& request) = 0;
    /** Streams the body into `dest` (replaced). Returns an error text, empty on success.
        Refuses bodies larger than `maxBytes`. */
    virtual std::string download (const HttpRequest& request, const juce::File& dest, const DownloadProgress& progress,
                                  std::int64_t maxBytes) = 0;
};

/** The real network client (juce::URL). Thread-safe: each call opens its own connection. */
class JuceHttpClient final : public HttpClient
{
public:
    HttpResponse send (const HttpRequest& request) override;
    std::string download (const HttpRequest& request, const juce::File& dest, const DownloadProgress& progress,
                          std::int64_t maxBytes) override;
};

[[nodiscard]] std::string urlEncode (std::string_view text);
[[nodiscard]] std::string formEncode (const std::vector<std::pair<std::string, std::string>>& fields);
/** Parses "a=1&b=two%20words" (query strings and form bodies). */
[[nodiscard]] std::map<std::string, std::string> parseQuery (std::string_view query);
/** Host part of an https:// URL, lower case ("" if not one). */
[[nodiscard]] std::string urlHost (const std::string& url);
[[nodiscard]] std::string base64 (std::string_view data);

} // namespace aidj::control
