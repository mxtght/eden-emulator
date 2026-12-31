// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "cloud_sync/cloud_provider.h"
#include "cloud_sync/crypto.h"

namespace CloudSync {

/// Object that makes a cloud directory an Eden folder. Never encrypted.
inline constexpr std::string_view FolderFileName = "eden-cloud-sync.txt";

struct FolderInfo {
    /// Random, identifies the folder wherever it is moved.
    std::string id;
    /// Absent when the folder is not encrypted. Must be stored like a password.
    std::optional<std::string> master_key;
};

enum class FolderStatus {
    Success,
    /// There is no Eden folder there.
    NotFound,
    /// Encrypted, and no password was given.
    PasswordNeeded,
    WrongPassword,
    /// A password was given, but the folder is not encrypted.
    NotEncrypted,
    /// Made by a more recent version.
    Unsupported,
    Damaged,
    Unavailable,
    Rejected,
    /// The computer could not do what encryption needs.
    LocalError,
};

/// Reads the description of an Eden folder.
[[nodiscard]] FolderStatus OpenFolder(CloudProvider& provider,
                                      const std::optional<std::string>& password,
                                      FolderInfo* out_info);

/// Turns a cloud directory into an Eden folder. If it already is one, opens it instead: nothing is
/// ever replaced. Without password, it is not encrypted.
[[nodiscard]] FolderStatus CreateFolder(CloudProvider& provider,
                                        const std::optional<std::string>& password,
                                        FolderInfo* out_info, const PasswordCost& cost = {});

/// Success only if the directory still is the Eden folder with this identifier, else NotFound.
[[nodiscard]] CloudStatus CheckFolder(CloudProvider& provider, std::string_view id);

/// Encrypts names and contents on their way to another provider.
class EncryptedProvider final : public CloudProvider {
public:
    EncryptedProvider(CloudProvider& provider, FolderKeys keys);

    [[nodiscard]] CloudStatus Put(std::string_view name, std::string_view data) override;
    [[nodiscard]] CloudStatus Get(std::string_view name, std::uint64_t max_size,
                                  std::string* out_data) override;
    [[nodiscard]] CloudStatus List(std::string_view directory,
                                   std::vector<std::string>* out_names) override;
    [[nodiscard]] CloudStatus Renew(std::string_view name, std::string_view data) override;
    [[nodiscard]] CloudStatus ListObjects(std::string_view directory,
                                          std::vector<CloudObject>* out_objects) override;
    [[nodiscard]] CloudStatus Remove(const CloudObject& object) override;
    [[nodiscard]] CloudStatus MeasureUsage(std::uint64_t* out_size) override;
    [[nodiscard]] std::chrono::milliseconds MeasureDelay() const override;
    [[nodiscard]] CloudStatus ListInside(std::string_view directory,
                                         const std::vector<std::string>& names,
                                         std::vector<std::vector<CloudObject>>* out_objects,
                                         std::size_t* out_others) override;

private:
    [[nodiscard]] std::optional<std::string> HideDirectory(std::string_view directory) const;
    [[nodiscard]] std::optional<std::string> HideName(std::string_view name) const;

    CloudProvider& provider;
    const FolderKeys keys;
};

} // namespace CloudSync
