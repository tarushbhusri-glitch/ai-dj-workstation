#pragma once
// SHA-256 and base64url helpers (used for the OAuth PKCE code challenge, RFC 7636).
// Pure C++, no JUCE or OS headers.

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace aidj::core
{

[[nodiscard]] std::array<std::uint8_t, 32> sha256 (std::string_view data);
[[nodiscard]] std::string toHex (const std::array<std::uint8_t, 32>& digest);
/** Base64url without padding (RFC 4648 section 5). */
[[nodiscard]] std::string base64Url (const std::uint8_t* data, std::size_t size);

} // namespace aidj::core
