// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <string_view>
#include <vector>

#include "cloud_sync/cloud_provider.h"
#include "cloud_sync/version_store.h"

namespace CloudSync {

/// Moves versions between a store and a cloud service.
///
///   blobs/<hash>                 file contents
///   saves/<save key>/<hash>      serialized versions
///
/// There is no separate upload queue to keep in sync: versions without a receipt are the queue.
class CloudTransfer {
public:
    CloudTransfer(VersionStore& store, CloudProvider& provider);

    struct UploadResult {
        /// First service error, which stops the upload.
        CloudStatus cloud{CloudStatus::Success};
        /// Local trouble with a version, skipped so that it does not hold back the others.
        Status local{Status::Success};
        std::size_t uploaded{};
    };

    /// Uploads every pending version of a save, oldest first.
    [[nodiscard]] UploadResult UploadPending(std::string_view save_key);

    struct RemoteState {
        /// Remote versions no other remote version descends from.
        std::vector<Hash> heads;
        /// Some remote versions are damaged. The others are still usable.
        bool damaged{};
    };

    /// Learns the remote history, without downloading any save.
    [[nodiscard]] CloudStatus FetchHistory(std::string_view save_key, RemoteState* out_state);

    struct DownloadResult {
        CloudStatus cloud{CloudStatus::Success};
        Status local{Status::Success};
    };

    /// Downloads a complete version into the store, checking everything.
    [[nodiscard]] DownloadResult Download(std::string_view save_key, const Hash& id);

private:
    VersionStore& store;
    CloudProvider& provider;
};

} // namespace CloudSync
