// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace CloudSync {

/// Bytes are kept in std::string, like everywhere else in this library.

[[nodiscard]] std::string ToHex(std::string_view bytes);
/// Lowercase only.
[[nodiscard]] std::optional<std::string> FromHex(std::string_view text);
[[nodiscard]] std::string ToBase64(std::string_view bytes);
/// Without padding, safe in a URL.
[[nodiscard]] std::string ToBase64Url(std::string_view bytes);

/// Cryptographically secure. Empty if the system cannot provide any.
[[nodiscard]] std::string RandomBytes(std::size_t count);
[[nodiscard]] std::optional<std::string> Sha256(std::string_view data);
[[nodiscard]] std::optional<std::string> Sha1Hex(std::string_view data);

struct PasswordCost {
    std::uint32_t log2_n{17};
    std::uint32_t r{8};
    std::uint32_t p{1};
};

/// Slow on purpose, to make guessing passwords expensive. Refuses costs out of reasonable bounds.
[[nodiscard]] std::optional<std::string> DeriveKeyFromPassword(std::string_view password,
                                                               std::string_view salt,
                                                               const PasswordCost& cost);

/// AES-256-GCM with a random nonce. context is authenticated but not stored.
[[nodiscard]] std::optional<std::string> Seal(std::string_view key, std::string_view data,
                                              std::string_view context);
[[nodiscard]] std::optional<std::string> Open(std::string_view key, std::string_view sealed,
                                              std::string_view context);
/// Bytes Seal adds.
inline constexpr std::size_t SealOverhead = 12 + 16;

/// Keys used inside an encrypted cloud folder.
class FolderKeys {
public:
    /// master must be 32 bytes long.
    [[nodiscard]] static std::optional<FolderKeys> Derive(std::string_view master);

    /// Always the same result for the same name, so that names can be compared and listed.
    [[nodiscard]] std::optional<std::string> EncryptName(std::string_view directory,
                                                         std::string_view name) const;
    [[nodiscard]] std::optional<std::string> DecryptName(std::string_view directory,
                                                         std::string_view text) const;
    /// Short and one-way.
    [[nodiscard]] std::optional<std::string> HideDirectory(std::string_view name) const;

    [[nodiscard]] const std::string& ContentKey() const {
        return content;
    }

private:
    std::string content;
    std::string names;
    std::string directories;
};

} // namespace CloudSync
