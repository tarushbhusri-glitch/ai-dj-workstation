#include "aidj/control/Http.h"

#include "aidj/control/UpdateCheck.h"

#include <cctype>

namespace aidj::control
{

namespace
{
bool allowedUrl (const std::string& url)
{
    return isSafeHttpsUrl (url) || url.rfind ("http://127.0.0.1:", 0) == 0;
}

juce::URL::InputStreamOptions optionsFor (const HttpRequest& r, int* status, juce::StringPairArray* responseHeaders)
{
    juce::String extra;
    for (const auto& [name, value] : r.headers)
        extra << juce::String::fromUTF8 (name.c_str()) << ": " << juce::String::fromUTF8 (value.c_str()) << "\r\n";
    return juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
        .withExtraHeaders (extra)
        .withConnectionTimeoutMs (r.timeoutMs)
        .withStatusCode (status)
        .withResponseHeaders (responseHeaders)
        .withNumRedirectsToFollow (r.followRedirects ? 5 : 0)
        .withHttpRequestCmd (juce::String (r.method));
}

juce::URL makeUrl (const HttpRequest& r)
{
    // Without parsing: signed stream links must reach the server byte for byte.
    auto url = juce::URL::createWithoutParsing (juce::String::fromUTF8 (r.url.c_str()));
    if (! r.body.empty())
        url = url.withPOSTData (juce::MemoryBlock (r.body.data(), r.body.size()));
    return url;
}
} // namespace

HttpResponse JuceHttpClient::send (const HttpRequest& request)
{
    HttpResponse out;
    if (! allowedUrl (request.url))
    {
        out.error = "refused a non-HTTPS address";
        return out;
    }
    int status = 0;
    juce::StringPairArray headers;
    auto stream = makeUrl (request).createInputStream (optionsFor (request, &status, &headers));
    out.status = status;
    for (const auto& key : headers.getAllKeys())
        out.headers[key.toLowerCase().toStdString()] = headers[key].toStdString();
    if (stream == nullptr)
    {
        if (status == 0)
            out.error = "could not connect";
        return out;
    }
    juce::MemoryBlock block;
    stream->readIntoMemoryBlock (block, 32 * 1024 * 1024);
    out.body.assign (static_cast<const char*> (block.getData()), block.getSize());
    return out;
}

std::string JuceHttpClient::download (const HttpRequest& request, const juce::File& dest, const DownloadProgress& progress,
                                      std::int64_t maxBytes)
{
    if (! allowedUrl (request.url))
        return "refused a non-HTTPS address";
    int status = 0;
    juce::StringPairArray headers;
    auto stream = makeUrl (request).createInputStream (optionsFor (request, &status, &headers));
    if (stream == nullptr)
        return status > 0 ? "the server answered " + std::to_string (status) : std::string ("could not connect");
    if (status >= 400)
        return "the server answered " + std::to_string (status);

    const auto total = stream->getTotalLength();
    if (total > maxBytes)
        return "the file is too large";
    dest.getParentDirectory().createDirectory();
    const auto temp = dest.getSiblingFile (dest.getFileName() + ".part");
    temp.deleteFile();
    {
        juce::FileOutputStream out (temp);
        if (! out.openedOk())
            return "could not write to the cache folder";
        juce::HeapBlock<char> buffer (64 * 1024);
        std::int64_t done = 0;
        for (;;)
        {
            const auto n = stream->read (buffer.get(), 64 * 1024);
            if (n <= 0)
                break;
            done += n;
            if (done > maxBytes)
            {
                out.flush();
                temp.deleteFile();
                return "the file is too large";
            }
            out.write (buffer.get(), static_cast<std::size_t> (n));
            if (progress && ! progress (done, total))
            {
                out.flush();
                temp.deleteFile();
                return "cancelled";
            }
        }
        out.flush();
        if (done == 0)
        {
            temp.deleteFile();
            return "the server sent no audio";
        }
        if (total > 0 && done < total)
        {
            temp.deleteFile();
            return "the download was interrupted";
        }
    }
    dest.deleteFile();
    if (! temp.moveFileTo (dest))
        return "could not write to the cache folder";
    return {};
}

std::string urlEncode (std::string_view text)
{
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (const unsigned char c : text)
    {
        if (std::isalnum (c) || c == '-' || c == '_' || c == '.' || c == '~')
            out.push_back (static_cast<char> (c));
        else
        {
            out.push_back ('%');
            out.push_back (hex[c >> 4]);
            out.push_back (hex[c & 15]);
        }
    }
    return out;
}

std::string formEncode (const std::vector<std::pair<std::string, std::string>>& fields)
{
    std::string out;
    for (const auto& [k, v] : fields)
    {
        if (! out.empty())
            out.push_back ('&');
        out += urlEncode (k) + "=" + urlEncode (v);
    }
    return out;
}

std::map<std::string, std::string> parseQuery (std::string_view query)
{
    auto decode = [] (std::string_view s)
    {
        std::string out;
        for (std::size_t i = 0; i < s.size(); ++i)
        {
            if (s[i] == '+')
                out.push_back (' ');
            else if (s[i] == '%' && i + 2 < s.size() && std::isxdigit (static_cast<unsigned char> (s[i + 1]))
                     && std::isxdigit (static_cast<unsigned char> (s[i + 2])))
            {
                out.push_back (static_cast<char> (std::stoi (std::string (s.substr (i + 1, 2)), nullptr, 16)));
                i += 2;
            }
            else
                out.push_back (s[i]);
        }
        return out;
    };
    std::map<std::string, std::string> out;
    std::size_t start = 0;
    while (start <= query.size())
    {
        auto end = query.find ('&', start);
        if (end == std::string_view::npos)
            end = query.size();
        const auto part = query.substr (start, end - start);
        if (! part.empty())
        {
            const auto eq = part.find ('=');
            if (eq == std::string_view::npos)
                out[decode (part)] = {};
            else
                out[decode (part.substr (0, eq))] = decode (part.substr (eq + 1));
        }
        start = end + 1;
    }
    return out;
}

std::string urlHost (const std::string& url)
{
    if (url.rfind ("https://", 0) != 0)
        return {};
    auto host = url.substr (8, url.find_first_of ("/?#", 8) - 8);
    if (const auto colon = host.find (':'); colon != std::string::npos)
        host.resize (colon);
    for (auto& c : host)
        c = static_cast<char> (std::tolower (static_cast<unsigned char> (c)));
    return host;
}

std::string base64 (std::string_view data)
{
    static const char* table = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    std::size_t i = 0;
    auto byte = [&] (std::size_t k) { return static_cast<std::uint32_t> (static_cast<unsigned char> (data[k])); };
    for (; i + 2 < data.size(); i += 3)
    {
        const auto v = (byte (i) << 16) | (byte (i + 1) << 8) | byte (i + 2);
        out += { table[(v >> 18) & 63], table[(v >> 12) & 63], table[(v >> 6) & 63], table[v & 63] };
    }
    if (data.size() - i == 1)
    {
        const auto v = byte (i) << 16;
        out += { table[(v >> 18) & 63], table[(v >> 12) & 63], '=', '=' };
    }
    else if (data.size() - i == 2)
    {
        const auto v = (byte (i) << 16) | (byte (i + 1) << 8);
        out += { table[(v >> 18) & 63], table[(v >> 12) & 63], table[(v >> 6) & 63], '=' };
    }
    return out;
}

} // namespace aidj::control
