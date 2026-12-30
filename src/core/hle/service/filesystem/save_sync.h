// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "cloud_sync/service.h"
#include "core/file_sys/fs_save_data_types.h"
#include "core/file_sys/vfs/vfs_types.h"

namespace Service::FileSystem {

/// A save being used by a game, and followed by the cloud synchronization.
struct SyncedSave {
    std::shared_ptr<CloudSync::SyncManager> manager;
    std::shared_ptr<CloudSync::SaveSession> session;

    /// Must be alive during any change to the save. Does nothing without a save.
    [[nodiscard]] static CloudSync::SaveSession::Modification Modify(
        const std::shared_ptr<const SyncedSave>& save) {
        return CloudSync::SaveSession::Modification{save ? save->session.get() : nullptr};
    }
};

/// Returns nothing when the save is not synchronized, always the case while the feature is disabled.
/// attribute.program_id must be set.
std::shared_ptr<const SyncedSave> OpenSyncedSave(u64 launched_title,
                                                 FileSys::SaveDataSpaceId space_id,
                                                 const FileSys::SaveDataAttribute& attribute,
                                                 const FileSys::VirtualDir& directory);

/// The game is gone, and so are its open files.
void CloseSyncedSaves();

/// Where a save is, or would be created.
std::filesystem::path GetSyncedSavePath(FileSys::VfsFilesystem& vfs, const CloudSync::SaveId& id);

/// Saves found on this computer. An empty profile stands for those shared by every profile.
std::vector<CloudSync::SaveId> ListSavesToSync(const std::vector<std::string>& profiles);

} // namespace Service::FileSystem
