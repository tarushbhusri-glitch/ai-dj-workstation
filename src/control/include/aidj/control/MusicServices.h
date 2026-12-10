#pragma once
// Music sources and streaming services (spec Part 11, Rule 8 "no fabricated integrations").
//
// The app plays the user's own files. Streaming services are listed so the user can see where
// things stand, but each one stays "not available" until there is an official API and a
// permission (partnership / licence) that allows its streams in DJ software. Nothing here makes
// a network connection or imitates a sign-in.

#include <string>
#include <vector>

namespace aidj::control
{

struct MusicService
{
    enum class Status { available, notAvailable };
    std::string id;            // stable, e.g. "local"
    std::string name;
    Status status = Status::notAvailable;
    std::string detail;        // plain English: what works, or what would be needed
};

[[nodiscard]] const std::vector<MusicService>& musicServices();

/** Secure storage for service tokens (for future, permitted integrations). On Windows this is
    the Windows Credential Manager (per-user, encrypted by the OS); elsewhere it is unavailable
    and nothing is written in plain text. */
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
