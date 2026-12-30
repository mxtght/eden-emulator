// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <charconv>
#include <cstring>
#include <system_error>

#include "common/logging.h"
#include "core/file_sys/savedata_factory.h"
#include "core/file_sys/vfs/vfs.h"
#include "core/hle/service/filesystem/save_sync.h"

import common;
import common.fs;
import common.types;
import common.uuid;

namespace Service::FileSystem {

namespace {

std::string FormatProfile(const u128& user_id) {
    if (user_id == u128{}) {
        return {};
    }
    Common::UUID uuid;
    std::memcpy(uuid.uuid.data(), user_id.data(), sizeof(Common::UUID));
    return uuid.RawString();
}

} // Anonymous namespace

std::shared_ptr<const SyncedSave> OpenSyncedSave(u64 launched_title,
                                                 FileSys::SaveDataSpaceId space_id,
                                                 const FileSys::SaveDataAttribute& attribute,
                                                 const FileSys::VirtualDir& directory) {
    if (space_id != FileSys::SaveDataSpaceId::User ||
        (attribute.type != FileSys::SaveDataType::Account &&
         attribute.type != FileSys::SaveDataType::Device)) {
        return nullptr;
    }
    const auto service = CloudSync::GetGlobalService();
    auto manager = service ? service->GetManager() : nullptr;
    if (!manager) {
        return nullptr;
    }
    const CloudSync::SaveId id{.title = attribute.program_id,
                               .profile = FormatProfile(attribute.user_id)};
    const auto key = service->GetSaveKey(id);
    if (!key) {
        LOG_WARNING(Service_FS, "This profile is not linked to the cloud: its save stays local");
        service->ReportUnlinkedProfile(id.profile);
        return nullptr;
    }
    auto session = manager->OpenSave(*key, Common::FS::ToU8String(directory->GetFullPath()));
    if (!session) {
        return nullptr;
    }
    service->RememberSave(launched_title, *key);
    return std::make_shared<const SyncedSave>(std::move(manager), std::move(session));
}

void CloseSyncedSaves() {
    const auto service = CloudSync::GetGlobalService();
    const auto manager = service ? service->GetManager() : nullptr;
    if (manager && manager->CloseSaves() != CloudSync::Status::Success) {
        // Also part of the state the user sees.
        LOG_ERROR(Service_FS, "The last changes to a save could not be recorded for the cloud");
    }
}

std::filesystem::path GetSyncedSavePath(FileSys::VfsFilesystem& vfs, const CloudSync::SaveId& id) {
    const auto root = Common::FS::GetEdenPath(Common::FS::EdenPath::SaveDir);
    u128 user_id{};
    if (!id.profile.empty()) {
        user_id = Common::UUID{id.profile}.AsU128();
    }
    const auto relative = FileSys::SaveDataFactory::GetFullPath(
        {}, vfs.OpenDirectory(Common::FS::PathToUTF8String(root), FileSys::OpenMode::Read),
        FileSys::SaveDataSpaceId::User,
        id.profile.empty() ? FileSys::SaveDataType::Device : FileSys::SaveDataType::Account,
        id.title, user_id, 0);
    return Common::FS::ConcatPathSafe(root, relative);
}

std::vector<CloudSync::SaveId> ListSavesToSync(const std::vector<std::string>& profiles) {
    const auto root = Common::FS::GetEdenPath(Common::FS::EdenPath::SaveDir);
    std::vector<CloudSync::SaveId> saves;
    for (const auto& profile : profiles) {
        u128 user_id{};
        if (!profile.empty()) {
            user_id = Common::UUID{profile}.AsU128();
        }
        // Saves may be at either of two places, see SaveDataFactory::GetFullPath.
        for (const auto& relative :
             {FileSys::SaveDataFactory::GetUserGameSaveDataRoot(user_id, false),
              profile.empty() ? std::string{"/user/save/device"}
                              : FileSys::SaveDataFactory::GetUserGameSaveDataRoot(user_id, true)}) {
            std::error_code ec;
            for (std::filesystem::directory_iterator
                     it{Common::FS::ConcatPathSafe(root, relative), ec},
                 end;
                 !ec && it != end; it.increment(ec)) {
                const auto name = CloudSync::PathToUtf8(it->path().filename());
                u64 title{};
                const auto [last, error] =
                    std::from_chars(name.data(), name.data() + name.size(), title, 16);
                if (name.size() == 16 && error == std::errc{} &&
                    last == name.data() + name.size() &&
                    std::ranges::none_of(saves, [&](const CloudSync::SaveId& other) {
                        return other.title == title && other.profile == profile;
                    })) {
                    saves.push_back({title, profile});
                }
            }
        }
    }
    return saves;
}

} // namespace Service::FileSystem
