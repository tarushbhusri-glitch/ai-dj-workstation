#pragma once
// Music sources (spec Part 11, Rule 8 "no fabricated integrations").
//
// Real, working sources only: the user's files, Audius (public API), SoundCloud (official API
// with the user's own keys) and Spotify playlist import (metadata through the official Web API).
// DRM-protected services are listed as not available, with the reason. See OnlineMusic.h.

#include <string>
#include <vector>

namespace aidj::control
{

struct MusicService
{
    enum class Status { available, needsSetup, notAvailable };
    std::string id;            // stable, e.g. "local"
    std::string name;
    Status status = Status::notAvailable;
    std::string detail;        // plain English: what works, or what would be needed
};

[[nodiscard]] const std::vector<MusicService>& musicServices();

/** Secure storage for service keys and tokens. On Windows this is the Windows Credential
    Manager (per-user, encrypted by the OS). Elsewhere (development builds) secrets are kept in
    memory for the current run only; nothing is written in plain text. */
class CredentialStore
{
public:
    [[nodiscard]] static bool available() noexcept;
    /** Returns an error text, empty on success. `secret` is never logged. */
    static std::string store (const std::string& service, const std::string& account, const std::string& secret);
    [[nodiscard]] static std::string load (const std::string& service, const std::string& account);   // "" if none
    static bool remove (const std::string& service, const std::string& account);
};

} // namespace aidj::control
