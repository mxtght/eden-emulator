// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <chrono>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "cloud_sync/cloud_provider.h"
#include "cloud_sync/safety_clock.h"
#include "cloud_sync/version_store.h"

namespace CloudSync {

/// Moves versions between a store and a cloud service.
///
///   blobs/<hash>                 file contents
///   saves/<save key>/<hash>      serialized versions
///   saves/<save key>/pack-<hash> versions that were removed, see Pack
///   keys/<save key>              tells which saves exist: encrypted directories have no readable
///   name
///
/// There is no separate upload queue to keep in sync: versions without a receipt are the queue.
class CloudTransfer {
public:
    CloudTransfer(VersionStore& store, CloudProvider& provider, SafetyClock clock = &SafetyNow);

    struct UploadResult {
        /// First service error, which stops the upload.
        CloudStatus cloud{CloudStatus::Success};
        /// Local trouble with a version, skipped so that it does not hold back the others.
        Status local{Status::Success};
        std::size_t uploaded{};
        /// What the service received.
        std::uint64_t bytes{};
    };

    /// Uploads every pending version of a save, oldest first.
    [[nodiscard]] UploadResult UploadPending(std::string_view save_key);

    /// damaged tells that some of them could not be read.
    [[nodiscard]] CloudStatus ListSaves(std::vector<std::string>* out_keys,
                                        bool* out_damaged = nullptr);

    struct RemoteState {
        /// Remote versions no other remote version descends from.
        std::vector<Hash> heads;
        /// Every readable remote version, but those that were archived.
        std::vector<Hash> versions;
        std::vector<Hash> packs;
        /// Everything the directory of the save holds.
        std::vector<CloudObject> objects;
        /// Some remote versions are damaged, or archived although nothing replaces them. The others
        /// are still usable.
        bool damaged{};
        /// The cloud no longer has versions it had received.
        bool missing{};
    };

    /// Learns the remote history, without downloading any save.
    /// listed: what the directory of the save was just seen to hold, if it was.
    [[nodiscard]] CloudStatus FetchHistory(std::string_view save_key, RemoteState* out_state,
                                           const std::vector<CloudObject>* listed = nullptr);

    struct DownloadResult {
        CloudStatus cloud{CloudStatus::Success};
        Status local{Status::Success};
        /// Some files were already here, and nothing proves that the cloud still has them: the
        /// version waits to be sent.
        bool to_send{};
    };

    /// Downloads a complete version into the store, checking everything.
    [[nodiscard]] DownloadResult Download(std::string_view save_key, const Hash& id);

private:
    [[nodiscard]] CloudStatus FetchOnce(std::string_view save_key,
                                        const std::vector<CloudObject>* listed,
                                        RemoteState* out_state);
    /// Removed versions that the cloud may know nothing of.
    [[nodiscard]] std::unordered_map<Hash, std::string> FindUndescribed(
        std::string_view save_key, const std::optional<std::string>& mark) const;
    /// Files that versions with a receipt brought to the cloud, or were received with.
    [[nodiscard]] std::unordered_set<Hash> SentBlobs(std::string_view save_key) const;

    /// Since when a file is known to be in the cloud, looking again if that is too old. Empty when
    /// it has to be sent, or when the service fails.
    [[nodiscard]] std::optional<std::chrono::milliseconds> FindInCloud(std::string_view save_key,
                                                                       const Hash& blob,
                                                                       CloudStatus* out_status);
    /// Sends the descriptions of the versions that were removed here before the cloud got them.
    void SendPacks(std::string_view save_key, std::string_view mark, UploadResult& result);
    /// Sends the files of a version that are no longer in the cloud.
    void CheckFiles(const Version& version, UploadResult& result);

    VersionStore& store;
    CloudProvider& provider;
    const SafetyClock clock;
    /// When each file was last known to be in the cloud, and needed there.
    std::unordered_map<Hash, std::chrono::milliseconds> seen_blobs;
    /// When each save was last looked at to fill the above.
    std::map<std::string, std::chrono::milliseconds, std::less<>> looked;
    /// Versions that took so long to send that their files have to be checked, and when they became
    /// visible.
    std::unordered_map<Hash, std::chrono::milliseconds> late;
    /// Removed versions the cloud was seen to have anyway, unless receipts were forgotten since.
    struct Described {
        std::string mark;
        std::unordered_set<Hash> versions;
    };
    std::map<std::string, Described, std::less<>> described;
    /// Saves whose key is known to be in the cloud.
    std::set<std::string, std::less<>> announced;
};

} // namespace CloudSync
