// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>

#include "cloud_sync/cloud_provider.h"
#include "cloud_sync/limits.h"
#include "cloud_sync/status.h"

namespace CloudSync {

struct SharedLimitsState {
    Limits limits;
    /// Someone chose them, on any computer. Otherwise these are the default ones.
    bool defined{};
    /// The cloud was asked at least once, so that defined can be trusted.
    bool known{};

    bool operator==(const SharedLimitsState&) const = default;
};

/// The limits of an Eden folder, kept on this computer too so that they apply offline. Thread safe.
class SharedLimits {
public:
    /// What the file says about another folder is ignored.
    SharedLimits(std::filesystem::path file, std::string cloud_folder, std::string device);

    [[nodiscard]] SharedLimitsState Get() const;

    /// Applies here at once, and is sent by the next Synchronize.
    [[nodiscard]] Status Set(const Limits& limits);
    [[nodiscard]] bool HasUnsent() const;

    /// Sends what was chosen here, or takes the latest choice of another computer.
    [[nodiscard]] CloudStatus Synchronize(CloudProvider& provider);

private:
    struct Stored {
        /// Name of the object it comes from. Empty until it is sent.
        std::string name;
        Limits limits;
    };

    /// The mutex must be held, as below.
    [[nodiscard]] Status Save(const Stored& stored);
    void Load();

    const std::filesystem::path file;
    const std::string cloud_folder;
    const std::string device;

    mutable std::mutex mutex;
    SharedLimitsState state;
    std::string name;
    /// Increases at each Set, to notice those made during a Synchronize.
    std::uint64_t changes{};
};

} // namespace CloudSync
