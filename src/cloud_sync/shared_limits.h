// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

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
    /// The latest choice cannot be read, or cannot be replaced: nothing may be removed, since more
    /// versions may have to be kept. Choosing again is the way out.
    bool unreadable{};
    /// They could not be written down on this computer. A choice made here is not sent, and what
    /// the other computers want to keep may not apply yet.
    bool unsaved{};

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
    /// Same, but only for what differs between the two: another computer may have changed the rest
    /// since the first one was shown.
    [[nodiscard]] Status Change(const Limits& from, const Limits& to);
    [[nodiscard]] bool HasUnsent() const;
    /// Whether calling Synchronize again soon is useless: nothing is left to send, nor to save.
    [[nodiscard]] bool IsSettled() const;

    /// Sends what was chosen here, or takes the latest choice of another computer. Never goes back
    /// to an earlier one. What cannot be written down here first is not sent, without an error: the
    /// saves do not have to wait.
    [[nodiscard]] CloudStatus Synchronize(CloudProvider& provider);

private:
    /// An object sent from here, which the cloud may hold although it was not confirmed.
    struct Attempt {
        std::string name;
        /// What was chosen here then, before the changes of other computers were added.
        Limits chosen;
        Limits sent;
    };

    struct Stored {
        /// Name of the object it comes from. Empty until it is sent.
        std::string name;
        Limits limits;
        /// Until it is sent: what it replaces.
        std::string base_name;
        Limits base;
        /// Same. The oldest first.
        std::vector<Attempt> attempts;
    };

    /// The mutex must be held, as below.
    [[nodiscard]] Status Save(const Stored& stored);
    void Apply(const Stored& stored);
    /// What the cloud holds applies even if it cannot be saved here: until the program is closed.
    void SaveFromCloud(const Stored& stored);
    [[nodiscard]] Status SetLocked(const Limits& limits);
    /// Sends what was chosen here. Releases the lock meanwhile.
    [[nodiscard]] CloudStatus Send(CloudProvider& provider, const std::vector<std::string>& names,
                                   std::unique_lock<std::mutex>& lock);
    void Load();

    const std::filesystem::path file;
    const std::string cloud_folder;
    const std::string device;

    mutable std::mutex mutex;
    SharedLimitsState state;
    std::string name;
    std::string base_name;
    Limits base;
    std::vector<Attempt> attempts;
    /// The file is late.
    bool unsaved{};
    /// The last attempt to write it failed, except when the user was told at once.
    bool failing{};
    /// Increases at each Set, to notice those made during a Synchronize.
    std::uint64_t changes{};
};

} // namespace CloudSync
