// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>

namespace CloudSync {

/// Synchronizing needs everything below, and an HttpTransport.
[[nodiscard]] bool IsPlatformSupported();

/// Encrypts data so that only the current user of this computer can read it.
[[nodiscard]] std::optional<std::string> ProtectForUser(std::string_view data);
[[nodiscard]] std::optional<std::string> UnprotectForUser(std::string_view data);

/// Held until destroyed, or until the program ends in any way.
class FileLock {
public:
    virtual ~FileLock() = default;
};

/// Returns nothing if another program holds it.
[[nodiscard]] std::unique_ptr<FileLock> AcquireFileLock(const std::filesystem::path& path);

/// Waits for the browser to come back after signing in. Only reachable from this computer.
class LoginListener {
public:
    virtual ~LoginListener() = default;

    [[nodiscard]] virtual std::uint16_t Port() const = 0;

    /// Returns the address of the next request, such as "/?code=...", and answers with a page
    /// showing message. Empty when stopped.
    [[nodiscard]] virtual std::optional<std::string> Wait(std::stop_token stop,
                                                          std::string_view message) = 0;
};

[[nodiscard]] std::unique_ptr<LoginListener> CreateLoginListener();

} // namespace CloudSync
