#pragma once
// Fast content fingerprint for duplicate and moved-file detection (LIB-06 / LIB-07):
// 64-bit FNV-1a over the file size plus the first and last 256 KiB. Identical files always
// match; different files collide with negligible probability for a music library.

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>

namespace aidj::core
{

/** Hex fingerprint, or an empty string if the file cannot be read. Never throws. */
[[nodiscard]] std::string contentFingerprint (const std::filesystem::path& file) noexcept;

/** FNV-1a 64-bit, continuing from `seed`. */
[[nodiscard]] std::uint64_t fnv1a64 (std::span<const std::uint8_t> data,
                                     std::uint64_t seed = 0xcbf29ce484222325ull) noexcept;

} // namespace aidj::core
