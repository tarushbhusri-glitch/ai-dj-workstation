#include "aidj/control/MusicServices.h"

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
        { "streaming", "Streaming services (Spotify, Apple Music, TIDAL, Beatport, SoundCloud and others)",
          MusicService::Status::notAvailable,
          "Not available in this version. Streaming into DJ software needs an official API and an agreement with each "
          "service; none is in place, so the app does not connect to any of them or ask for your passwords." },
        { "stores", "Download stores", MusicService::Status::notAvailable,
          "Buy and download tracks from your store as usual, then add the folder to the library." },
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
bool CredentialStore::available() noexcept { return false; }
std::string CredentialStore::store (const std::string&, const std::string&, const std::string&)
{
    return "secure credential storage is only available on Windows";
}
std::string CredentialStore::load (const std::string&, const std::string&) { return {}; }
bool CredentialStore::remove (const std::string&, const std::string&) { return false; }
#endif

} // namespace aidj::control
