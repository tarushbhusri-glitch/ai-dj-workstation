#include "aidj/control/MusicServices.h"

#include <map>
#include <mutex>

#if defined(_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <wincred.h>
 #pragma comment(lib, "advapi32.lib")
#endif

namespace aidj::control
{

const std::vector<MusicService>& musicServices()
{
    static const std::vector<MusicService> services {
        { "local", "Music files on this PC", MusicService::Status::available,
          "MP3, WAV, FLAC, AIFF, OGG and more from folders you choose. Analysis and AI mixing work fully offline." },
        { "audius", "Audius", MusicService::Status::available,
          "Search and stream full tracks that artists made streamable on Audius. No account or key needed." },
        { "soundcloud", "SoundCloud", MusicService::Status::needsSetup,
          "Streams tracks SoundCloud's API allows to be played, with your own free API keys from soundcloud.com/you/apps." },
        { "spotify", "Spotify (playlist import only)", MusicService::Status::needsSetup,
          "Reads your playlists and Liked Songs with your own Spotify app Client ID, then finds playable copies in your "
          "files, on Audius or SoundCloud. Spotify audio itself is DRM-protected and is never played or recorded." },
        { "drm", "Apple Music, TIDAL, Amazon Music, YouTube Music", MusicService::Status::notAvailable,
          "Their audio is DRM-protected or their terms forbid DJ use, so the app cannot play it. Buy DRM-free copies "
          "(Beatport, Bandcamp, Juno Download) and add the folder to the library." },
    };
    return services;
}

#if defined(_WIN32)
namespace
{
std::wstring widen (const std::string& s)
{
    if (s.empty())
        return {};
    const int n = MultiByteToWideChar (CP_UTF8, 0, s.data(), static_cast<int> (s.size()), nullptr, 0);
    std::wstring w (static_cast<std::size_t> (n), L'\0');
    MultiByteToWideChar (CP_UTF8, 0, s.data(), static_cast<int> (s.size()), w.data(), n);
    return w;
}

std::wstring target (const std::string& service, const std::string& account)
{
    return widen ("AI DJ Workstation/" + service + "/" + account);
}
} // namespace

bool CredentialStore::available() noexcept { return true; }

std::string CredentialStore::store (const std::string& service, const std::string& account, const std::string& secret)
{
    if (secret.size() > CRED_MAX_CREDENTIAL_BLOB_SIZE)
        return "the secret is too long";
    auto t = target (service, account);
    auto user = widen (account);
    CREDENTIALW c {};
    c.Type = CRED_TYPE_GENERIC;
    c.TargetName = t.data();
    c.CredentialBlobSize = static_cast<DWORD> (secret.size());
    c.CredentialBlob = reinterpret_cast<LPBYTE> (const_cast<char*> (secret.data()));
    c.Persist = CRED_PERSIST_LOCAL_MACHINE;
    c.UserName = user.data();
    if (! CredWriteW (&c, 0))
        return "Windows Credential Manager refused to store it (error " + std::to_string (GetLastError()) + ")";
    return {};
}

std::string CredentialStore::load (const std::string& service, const std::string& account)
{
    PCREDENTIALW c = nullptr;
    const auto t = target (service, account);
    if (! CredReadW (t.c_str(), CRED_TYPE_GENERIC, 0, &c) || c == nullptr)
        return {};
    std::string secret (reinterpret_cast<const char*> (c->CredentialBlob), c->CredentialBlobSize);
    SecureZeroMemory (c->CredentialBlob, c->CredentialBlobSize);
    CredFree (c);
    return secret;
}

bool CredentialStore::remove (const std::string& service, const std::string& account)
{
    const auto t = target (service, account);
    return CredDeleteW (t.c_str(), CRED_TYPE_GENERIC, 0) != FALSE;
}
#else
// No OS credential vault wired up on this platform (development builds): keep secrets in memory
// for this run only, never on disk.
namespace
{
std::mutex memoryLock;
std::map<std::string, std::string>& memoryVault()
{
    static std::map<std::string, std::string> vault;
    return vault;
}
} // namespace
bool CredentialStore::available() noexcept { return false; }
std::string CredentialStore::store (const std::string& service, const std::string& account, const std::string& secret)
{
    std::lock_guard<std::mutex> g (memoryLock);
    memoryVault()[service + "/" + account] = secret;
    return {};
}
std::string CredentialStore::load (const std::string& service, const std::string& account)
{
    std::lock_guard<std::mutex> g (memoryLock);
    const auto it = memoryVault().find (service + "/" + account);
    return it == memoryVault().end() ? std::string() : it->second;
}
bool CredentialStore::remove (const std::string& service, const std::string& account)
{
    std::lock_guard<std::mutex> g (memoryLock);
    return memoryVault().erase (service + "/" + account) > 0;
}
#endif

} // namespace aidj::control
