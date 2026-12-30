// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#ifdef _WIN32

#include <chrono>
#include <cstring>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <thread>

#include <catch2/catch_test_macros.hpp>

#include "cloud_sync/backblaze.h"
#include "cloud_sync/cloud_folder.h"
#include "cloud_sync/service.h"
#include "core/core.h"
#include "core/file_sys/fssrv/fssrv_sf_path.h"
#include "core/file_sys/vfs/vfs_real.h"
#include "core/hle/service/cmif_types.h"
#include "core/hle/service/filesystem/fsp/fs_i_file.h"
#include "core/hle/service/filesystem/fsp/fs_i_filesystem.h"
#include "core/hle/service/filesystem/save_sync.h"
#include "tests/cloud_sync/fake_services.h"
#include "tests/cloud_sync/temporary_save.h"

import common;
import common.fs;
import common.types;

using namespace Service::FileSystem;
using namespace std::chrono_literals;
using CloudSync::Test::FakeBackblaze;
using CloudSync::Test::TemporarySave;

namespace {

constexpr u64 Title = 0x0100000000001000;
const std::string Key = "device-0100000000001000";

class Forwarder final : public CloudSync::HttpTransport {
public:
    explicit Forwarder(FakeBackblaze& cloud_) : cloud{cloud_} {}
    std::optional<CloudSync::HttpResponse> Send(const CloudSync::HttpRequest& request) override {
        return cloud.Send(request);
    }
    void Cancel() override {}
    void Resume() override {}
    bool IsCancelled() const override {
        return false;
    }

private:
    FakeBackblaze& cloud;
};

/// The feature, enabled for one test.
struct EnabledSync {
    EnabledSync() {
        service = std::make_shared<CloudSync::Service>(
            computer.root / "sync", computer.Work(),
            [this] { return std::make_unique<Forwarder>(cloud); });
        CloudSync::Connection connection{.kind = CloudSync::ServiceKind::Backblaze,
                                         .key = {"key", "secret"},
                                         .directory = "b1/mine/Eden/",
                                         .directory_label = "Eden"};
        CloudSync::BackblazeProvider provider{cloud, connection.key, connection.directory};
        REQUIRE(CloudSync::CreateFolder(provider, std::nullopt, &connection.folder) ==
                CloudSync::FolderStatus::Success);
        REQUIRE(service->Enable(connection) == CloudSync::ServiceStatus::Running);
        CloudSync::SetGlobalService(service);
        computer.Write("old.bin", "old");
        directory = vfs.OpenDirectory(CloudSync::PathToUtf8(computer.Save()),
                                      FileSys::OpenMode::ReadWrite);
    }
    ~EnabledSync() {
        CloudSync::SetGlobalService(nullptr);
    }

    static FileSys::SaveDataAttribute Attribute(FileSys::SaveDataType type) {
        return FileSys::SaveDataAttribute::Make(Title, type, {}, 0);
    }

    TemporarySave computer;
    FakeBackblaze cloud;
    std::shared_ptr<CloudSync::Service> service;
    FileSys::RealVfsFilesystem vfs;
    FileSys::VirtualDir directory;
};

FileSys::Sf::Path MakePath(std::string_view text) {
    FileSys::Sf::Path path{};
    std::memcpy(path.str, text.data(), text.size());
    return path;
}

} // Anonymous namespace

TEST_CASE("CloudSync: a game that commits its save has it sent", "[cloud_sync][core]") {
    EnabledSync sync;
    Core::System system;
    auto save = OpenSyncedSave(Title, FileSys::SaveDataSpaceId::User,
                               EnabledSync::Attribute(FileSys::SaveDataType::Device),
                               sync.directory);
    REQUIRE(save);
    REQUIRE(sync.service->GetRememberedSaves(Title) == std::vector<std::string>{Key});
    const auto manager = sync.service->GetManager();
    {
        auto filesystem = std::make_shared<IFileSystem>(system, sync.directory, SizeGetter{}, save);
        const auto path = MakePath("/new.bin");
        const auto old_path = MakePath("/old.bin");
        REQUIRE(filesystem->CreateFile(path, 0, 4).IsSuccess());
        REQUIRE(filesystem->DeleteFile(old_path).IsSuccess());
        std::shared_ptr<IFile> file;
        REQUIRE(filesystem->OpenFile(&file, path, 6).IsSuccess());
        const std::string data = "data";
        REQUIRE(file->Write(std::span{reinterpret_cast<const u8*>(data.data()), data.size()},
                            FileSys::WriteOption::None, 0, 4)
                    .IsSuccess());
        // Readable by others before the file is closed, or a version would miss it.
        REQUIRE(sync.computer.Read("new.bin") == "data");
        REQUIRE(filesystem->Commit().IsSuccess());
        REQUIRE(manager->WaitForUploads(10s));
        for (int i = 0; i < 100 && !manager->GetState().last_upload; ++i) {
            std::this_thread::sleep_for(50ms);
        }
        REQUIRE(manager->GetState().last_upload);
    }
    CloseSyncedSaves();
    REQUIRE(manager->WaitForUploads(10s));

    // The save is lost with the computer, and comes back from the cloud.
    std::filesystem::remove_all(sync.computer.Save());
    const auto plan = manager->PrepareLaunch(Key, sync.computer.Save());
    REQUIRE(plan.action == CloudSync::LaunchAction::OfferRestore);
    REQUIRE(manager->Update(Key, sync.computer.Save(), plan.versions.front()).local ==
            CloudSync::Status::Success);
    REQUIRE(sync.computer.Read("new.bin") == "data");
    REQUIRE_FALSE(std::filesystem::exists(sync.computer.Save() / "old.bin"));
}

TEST_CASE("CloudSync: only the saves of games are followed", "[cloud_sync][core]") {
    EnabledSync sync;
    using enum FileSys::SaveDataSpaceId;
    using Type = FileSys::SaveDataType;
    REQUIRE_FALSE(OpenSyncedSave(Title, System, EnabledSync::Attribute(Type::System),
                                 sync.directory));
    REQUIRE_FALSE(OpenSyncedSave(Title, User, EnabledSync::Attribute(Type::Cache),
                                 sync.directory));
    REQUIRE_FALSE(OpenSyncedSave(Title, Temporary, EnabledSync::Attribute(Type::Temporary),
                                 sync.directory));
    auto attribute = EnabledSync::Attribute(Type::Account);
    attribute.user_id = {1, 2};
    // Never silent.
    REQUIRE_FALSE(OpenSyncedSave(Title, User, attribute, sync.directory));
    REQUIRE(sync.service->TakeUnlinkedProfiles().size() == 1);
    REQUIRE(sync.service->TakeUnlinkedProfiles().empty());

    CloudSync::SetGlobalService(nullptr);
    REQUIRE_FALSE(OpenSyncedSave(Title, User, EnabledSync::Attribute(Type::Device),
                                 sync.directory));
}

TEST_CASE("CloudSync: the saves of this computer are found", "[cloud_sync][core]") {
    TemporarySave computer;
    const auto previous = Common::FS::GetEdenPath(Common::FS::EdenPath::SaveDir);
    struct Restore {
        std::filesystem::path path;
        ~Restore() {
            Common::FS::SetEdenPath(Common::FS::EdenPath::SaveDir, path);
        }
    } restore{previous};
    Common::FS::SetEdenPath(Common::FS::EdenPath::SaveDir, computer.root);

    const std::string profile = "0123456789abcdef0123456789abcdef";
    FileSys::RealVfsFilesystem vfs;
    const std::vector<CloudSync::SaveId> expected{{Title, {}}, {Title + 0x1000, profile}};
    for (const auto& id : expected) {
        const auto path = GetSyncedSavePath(vfs, id);
        REQUIRE(CloudSync::PathToUtf8(path).starts_with(CloudSync::PathToUtf8(computer.root)));
        std::filesystem::create_directories(path);
        // Not saves.
        std::filesystem::create_directories(path.parent_path() / "0100");
        std::filesystem::create_directories(path.parent_path() / "not a title !!!!");
    }
    const auto found = ListSavesToSync({{}, profile});
    REQUIRE(found.size() == expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i) {
        REQUIRE(found[i].title == expected[i].title);
        REQUIRE(found[i].profile == expected[i].profile);
    }
}

#endif
