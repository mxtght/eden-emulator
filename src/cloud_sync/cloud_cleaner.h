// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <chrono>
#include <cstddef>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "cloud_sync/cloud_provider.h"
#include "cloud_sync/cloud_transfer.h"
#include "cloud_sync/safety_clock.h"
#include "cloud_sync/version_store.h"

namespace CloudSync {

/// Keeps the most recent versions of each save in the cloud, and removes the others. The only thing
/// that ever removes anything there. Several computers may do it at the same time.
///
/// Versions are first archived: their descriptions join a pack, and nobody offers them any more.
/// Their files are removed later on, see Safety. What nothing explains is left alone.
class CloudCleaner {
public:
    CloudCleaner(VersionStore& store, CloudProvider& provider, CloudTransfer& transfer,
                 SafetyClock clock = &SafetyNow);

    struct Result {
        CloudStatus cloud{CloudStatus::Success};
        /// The service refuses to remove anything, usually because the key does not allow it.
        bool refused{};
        /// Something in the cloud is damaged: nothing is removed as long as it could be needed.
        bool suspended{};
        /// Copies are waiting for their removal.
        bool waiting{};
        /// should_stop returned true before the end, or something changed meanwhile.
        bool stopped{};
        /// The service took too long to answer for what it said to be relied on.
        bool slow{};
        /// Saves whose versions the cloud no longer shows, although it had received them.
        std::vector<std::string> missing;
        std::size_t saves{};
        std::size_t archived{};
        std::size_t removed{};
        /// Bytes, as far as this computer knows.
        std::uint64_t added{};
        std::uint64_t freed{};
    };

    /// Archives and removes what is due. Stops early, at a safe point, once should_stop returns
    /// true.
    [[nodiscard]] Result Run(std::size_t keep, const std::function<bool()>& should_stop);

private:
    struct Save {
        std::string key;
        CloudTransfer::RemoteState remote;
        /// Its latest versions have all their files.
        bool complete{true};
    };

    [[nodiscard]] CloudStatus Archive(Save& save, std::size_t keep, Result& result);
    /// Copies that nothing needs any more.
    [[nodiscard]] std::vector<CloudObject> FindUseless(const std::vector<Save>& saves,
                                                       const std::vector<CloudObject>& blobs) const;

    VersionStore& store;
    CloudProvider& provider;
    CloudTransfer& transfer;
    const SafetyClock clock;
    /// Useless copies, and since when they are known to be. Forgotten when the program closes.
    std::map<std::string, std::chrono::milliseconds> useless_since;
    /// Same, for saves of the cloud without any version. Another computer may be sending the first.
    std::map<std::string, std::chrono::milliseconds> empty_since;
};

} // namespace CloudSync
