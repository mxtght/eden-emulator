// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#ifdef _WIN32

#include <chrono>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "cloud_sync/service.h"
#include "tests/cloud_sync/fake_services.h"
#include "tests/cloud_sync/temporary_save.h"

using namespace CloudSync;
using namespace std::chrono_literals;
using CloudSync::Test::FakeBackblaze;
using CloudSync::Test::FakeOneDrive;
using CloudSync::Test::FakeService;
using CloudSync::Test::TemporarySave;

namespace fs = std::filesystem;

namespace {

constexpr std::uint64_t Title = 0x0100000000001000;
const std::string ProfileA(32, 'a');
const std::string ProfileB(32, 'b');

/// Several connections to the same fake service, each cancelled on its own.
class Forwarder final : public HttpTransport {
public:
    explicit Forwarder(FakeService& service_) : service{service_} {}

    std::optional<HttpResponse> Send(const HttpRequest& request) override {
        return cancelled ? std::nullopt : service.Send(request);
    }
    void Cancel() override {
        cancelled = true;
    }
    void Resume() override {
        cancelled = false;
    }
    bool IsCancelled() const override {
        return cancelled;
    }

private:
    FakeService& service;
    std::atomic<bool> cancelled{};
};

std::unique_ptr<Service> MakeService(const TemporarySave& computer, FakeService& cloud) {
    return std::make_unique<Service>(computer.root / "sync", computer.Work(),
                                     [&cloud] { return std::make_unique<Forwarder>(cloud); });
}

Connection Connect(FakeService& cloud, bool onedrive, bool encrypt) {
    Connection connection{.kind = onedrive ? ServiceKind::OneDrive : ServiceKind::Backblaze,
                          .key = {"key", "secret"},
                          .refresh_token = "r1",
                          .directory = onedrive ? "id-Eden" : "b1/mine/Eden/",
                          .directory_label = "Eden"};
    const auto password = encrypt ? std::optional<std::string>{"password"} : std::nullopt;
    if (onedrive) {
        auto account = std::make_shared<OneDriveAccount>(
            connection.refresh_token,
            [&connection](const std::string& token) { connection.refresh_token = token; });
        OneDriveProvider provider{cloud, account, connection.directory};
        REQUIRE(CreateFolder(provider, password, &connection.folder, {.log2_n = 14}) ==
                FolderStatus::Success);
    } else {
        BackblazeProvider provider{cloud, connection.key, connection.directory};
        REQUIRE(CreateFolder(provider, password, &connection.folder, {.log2_n = 14}) ==
                FolderStatus::Success);
    }
    return connection;
}

void Play(const TemporarySave& computer, Service& service, const std::string& key,
          std::string_view data) {
    const auto manager = service.GetManager();
    REQUIRE(manager);
    const auto session = manager->OpenSave(key, computer.Save());
    {
        SaveSession::Modification modification{session.get()};
        computer.Write("a.bin", data);
    }
    manager->Commit(*session);
    REQUIRE(manager->CloseSaves() == Status::Success);
    REQUIRE(manager->WaitForUploads(10s));
}

} // Anonymous namespace

TEST_CASE("CloudSync: nothing exists while disabled", "[cloud_sync]") {
    TemporarySave computer;
    FakeBackblaze cloud;
    const auto service = MakeService(computer, cloud);
    REQUIRE(service->Start() == ServiceStatus::Disabled);
    REQUIRE_FALSE(service->GetManager());
    REQUIRE_FALSE(service->GetConnection());
    service->Stop();
    REQUIRE_FALSE(fs::exists(computer.root / "sync"));
    REQUIRE_FALSE(fs::exists(computer.Work()));
    REQUIRE(cloud.requests.empty());
}

TEST_CASE("CloudSync: from one computer to another", "[cloud_sync][cloud_restauration]") {
    const bool onedrive = GENERATE(false, true);
    const bool encrypt = GENERATE(false, true);
    INFO("OneDrive: " << onedrive << ", encrypted: " << encrypt);
    std::unique_ptr<FakeService> cloud;
    if (onedrive) {
        cloud = std::make_unique<FakeOneDrive>();
    } else {
        cloud = std::make_unique<FakeBackblaze>();
    }
    TemporarySave first;
    auto connection = Connect(*cloud, onedrive, encrypt);
    {
        const auto service = MakeService(first, *cloud);
        REQUIRE(service->Enable(connection) == ServiceStatus::Running);
        REQUIRE_FALSE(service->GetSaveKey({Title, ProfileA}));
        REQUIRE(service->GetSaveKey({Title, ""}) == "device-0100000000001000");
        REQUIRE(service->PublishProfile(ProfileA, "Zoé") == CloudStatus::Success);
        Play(first, *service, *service->GetSaveKey({Title, ProfileA}), "progress");
        // Another emulator must not touch the same data.
        REQUIRE(MakeService(first, *cloud)->Start() == ServiceStatus::AlreadyRunning);
        const auto shown = service->GetConnection();
        REQUIRE(shown);
        REQUIRE(shown->key.secret.empty());
        REQUIRE(shown->refresh_token.empty());
        REQUIRE(shown->folder.master_key.has_value() == encrypt);
        REQUIRE(shown->folder.master_key.value_or("").empty());
    }
    {
        // Started again, from what is on the disk only.
        const auto service = MakeService(first, *cloud);
        REQUIRE(service->Start() == ServiceStatus::Running);
        Play(first, *service, *service->GetSaveKey({Title, ProfileA}), "more progress");
    }
    // No secret in clear on the disk.
    for (const auto& entry : fs::recursive_directory_iterator{first.root / "sync"}) {
        if (entry.is_regular_file()) {
            const auto text = TemporarySave::ReadFrom(entry.path());
            REQUIRE(text.find("secret") == std::string::npos);
            REQUIRE(text.find("refresh_token") == std::string::npos);
        }
    }

    if (onedrive) {
        // Each computer signs in by itself.
        connection.refresh_token = std::format("r{}", static_cast<FakeOneDrive&>(*cloud).refresh);
    }
    TemporarySave second;
    const auto service = MakeService(second, *cloud);
    REQUIRE(service->Enable(connection) == ServiceStatus::Running);
    std::vector<CloudProfile> found;
    REQUIRE(service->ListCloudProfiles(&found) == CloudStatus::Success);
    REQUIRE(found.size() == 1);
    REQUIRE(found[0].id == ProfileA);
    REQUIRE(found[0].name == "Zoé");
    REQUIRE(service->LinkProfile(ProfileB, found[0].id) == Status::Success);
    // Only one local profile may use it.
    REQUIRE(service->LinkProfile(std::string(32, 'c'), found[0].id) != Status::Success);
    const auto key = service->GetSaveKey({Title, ProfileB});
    REQUIRE(key);
    const auto id = service->ReadSaveKey(*key);
    REQUIRE(id);
    REQUIRE(id->title == Title);
    REQUIRE(id->profile == ProfileB);
    const auto manager = service->GetManager();
    std::vector<std::string> keys;
    REQUIRE(manager->ListSaves(&keys) == CloudStatus::Success);
    REQUIRE(keys == std::vector<std::string>{*key});
    const auto plan = manager->PrepareLaunch(*key, second.Save());
    REQUIRE(plan.action == LaunchAction::OfferRestore);
    REQUIRE(manager->Update(*key, second.Save(), plan.versions.front()).local == Status::Success);
    REQUIRE(second.Read("a.bin") == "more progress");
}

TEST_CASE("CloudSync: a new profile takes the place of a deleted one",
          "[cloud_sync][cloud_perte][cloud_restauration]") {
    TemporarySave computer;
    FakeBackblaze cloud;
    std::string key;
    {
        const auto service = MakeService(computer, cloud);
        REQUIRE(service->Enable(Connect(cloud, false, false)) == ServiceStatus::Running);
        service->SetLocalProfiles({ProfileA});
        REQUIRE(service->PublishProfile(ProfileA, "Player") == CloudStatus::Success);
        key = *service->GetSaveKey({Title, ProfileA});
        Play(computer, *service, key, "progress");

        // Deleted, then created again: Eden gives it another identifier.
        service->SetLocalProfiles({ProfileB});
        // Restoring to a profile that is gone would look like a success.
        REQUIRE_FALSE(service->ReadSaveKey(key));
        REQUIRE(service->LinkProfile(ProfileB, ProfileA) == Status::Success);
        REQUIRE(service->ReadSaveKey(key)->profile == ProfileB);
    }
    const auto service = MakeService(computer, cloud);
    REQUIRE(service->Start() == ServiceStatus::Running);
    REQUIRE(service->GetSaveKey({Title, ProfileB}) == key);
    TemporarySave other;
    const auto manager = service->GetManager();
    const auto plan = manager->PrepareLaunch(key, other.Save());
    REQUIRE(plan.action == LaunchAction::OfferRestore);
    REQUIRE(manager->Update(key, other.Save(), plan.versions.front()).local == Status::Success);
    REQUIRE(other.Read("a.bin") == "progress");

    // The first one comes back, from a backup of Eden: both are kept apart.
    service->SetLocalProfiles({ProfileA, ProfileB});
    REQUIRE_FALSE(service->GetCloudProfile(ProfileA));
    REQUIRE(service->LinkProfile(ProfileA, ProfileA) != Status::Success);
    REQUIRE(service->PublishProfile(ProfileA, "Player") == CloudStatus::Success);
    REQUIRE(service->GetCloudProfile(ProfileA));
    REQUIRE(service->GetCloudProfile(ProfileA) != ProfileA);
    REQUIRE(service->GetCloudProfile(ProfileB) == ProfileA);
}

TEST_CASE("CloudSync: the save of a new profile does not replace the previous progress",
          "[cloud_sync][cloud_perte]") {
    const bool reconnect = GENERATE(false, true);
    INFO("Disconnected in between: " << reconnect);
    TemporarySave old_profile;
    TemporarySave new_profile;
    FakeBackblaze cloud;
    const auto connection = Connect(cloud, false, false);
    const auto service = MakeService(old_profile, cloud);
    REQUIRE(service->Enable(connection) == ServiceStatus::Running);
    service->SetLocalProfiles({ProfileA});
    REQUIRE(service->PublishProfile(ProfileA, "Player") == CloudStatus::Success);
    const auto key = *service->GetSaveKey({Title, ProfileA});
    Play(old_profile, *service, key, "50 hours");

    // The new profile plays before it is linked.
    new_profile.Write("a.bin", "5 minutes");
    service->SetLocalProfiles({ProfileB});
    if (reconnect) {
        REQUIRE(service->Disable() == ServiceStatus::Disabled);
        REQUIRE(service->Enable(connection) == ServiceStatus::Running);
    }
    REQUIRE(service->LinkProfile(ProfileB, ProfileA) == Status::Success);
    REQUIRE(service->GetSaveKey({Title, ProfileB}) == key);

    const auto manager = service->GetManager();
    REQUIRE(manager->RecordSave(key, new_profile.Save()) == Status::Success);
    REQUIRE(manager->WaitForUploads(10s));
    const auto plan = manager->PrepareLaunch(key, new_profile.Save());
    REQUIRE(plan.action == LaunchAction::Conflict);
    REQUIRE(plan.versions.size() == 2);
    const auto other =
        plan.versions.front() == *plan.local ? plan.versions.back() : plan.versions.front();
    REQUIRE(manager->Choose(key, new_profile.Save(), other, plan.versions).local ==
            Status::Success);
    REQUIRE(new_profile.Read("a.bin") == "50 hours");
    REQUIRE(manager->PrepareLaunch(key, new_profile.Save()).action == LaunchAction::Play);
}

TEST_CASE("CloudSync: connecting again with the same profile asks nothing", "[cloud_sync]") {
    // Also when the profile was created again and its save copied by hand.
    const bool copied = GENERATE(false, true);
    INFO("Copied to another profile: " << copied);
    TemporarySave computer;
    FakeBackblaze cloud;
    const auto connection = Connect(cloud, false, false);
    const auto service = MakeService(computer, cloud);
    REQUIRE(service->Enable(connection) == ServiceStatus::Running);
    service->SetLocalProfiles({ProfileA});
    REQUIRE(service->PublishProfile(ProfileA, "Player") == CloudStatus::Success);
    const auto key = *service->GetSaveKey({Title, ProfileA});
    Play(computer, *service, key, "one");
    Play(computer, *service, key, "two");

    REQUIRE(service->Disable() == ServiceStatus::Disabled);
    if (!copied) {
        computer.Write("a.bin", "three");
    }
    REQUIRE(service->Enable(connection) == ServiceStatus::Running);
    const auto& profile = copied ? ProfileB : ProfileA;
    service->SetLocalProfiles({profile});
    REQUIRE(service->LinkProfile(profile, ProfileA) == Status::Success);
    const auto manager = service->GetManager();
    REQUIRE(manager->PrepareLaunch(key, computer.Save()).action == LaunchAction::Play);
    REQUIRE(manager->WaitForUploads(10s));
    REQUIRE(manager->PrepareLaunch(key, computer.Save()).action == LaunchAction::Play);
}

TEST_CASE("CloudSync: a token that cannot be stored is reported", "[cloud_sync]") {
    TemporarySave computer;
    FakeOneDrive cloud;
    const auto service = MakeService(computer, cloud);
    REQUIRE(service->Enable(Connect(cloud, true, false)) == ServiceStatus::Running);
    Play(computer, *service, "device-0100000000001000", "progress");
    REQUIRE(service->HasSavedCredentials());
    // A file cannot replace a directory that is not empty.
    const auto file = computer.root / "sync" / "credentials.bin";
    fs::remove(file);
    fs::create_directories(file / "full");
    {
        std::scoped_lock lock{cloud.mutex};
        ++cloud.token;
    }
    std::vector<CloudProfile> found;
    REQUIRE(service->ListCloudProfiles(&found) == CloudStatus::Success);
    REQUIRE_FALSE(service->HasSavedCredentials());
    service->RetryCredentials();
    REQUIRE_FALSE(service->HasSavedCredentials());
    fs::remove_all(file);
    service->RetryCredentials();
    REQUIRE(service->HasSavedCredentials());
    service->Stop();
    const auto next = MakeService(computer, cloud);
    REQUIRE(next->Start() == ServiceStatus::Running);
    REQUIRE(next->ListCloudProfiles(&found) == CloudStatus::Success);
}

TEST_CASE("CloudSync: disabling forgets credentials but no version", "[cloud_sync][cloud_perte]") {
    TemporarySave computer;
    FakeBackblaze cloud;
    const auto connection = Connect(cloud, false, false);
    const auto service = MakeService(computer, cloud);
    REQUIRE(service->Enable(connection) == ServiceStatus::Running);
    Play(computer, *service, "device-0100000000001000", "progress");
    const auto files = cloud.files;
    // Even when another tool made it read-only.
    fs::permissions(computer.root / "sync" / "credentials.bin", fs::perms::owner_write,
                    fs::perm_options::remove);
    REQUIRE(service->Disable() == ServiceStatus::Disabled);
    REQUIRE_FALSE(service->GetManager());
    REQUIRE(cloud.files == files);
    REQUIRE_FALSE(fs::exists(computer.root / "sync" / "credentials.bin"));
    REQUIRE(MakeService(computer, cloud)->Start() == ServiceStatus::Disabled);
    REQUIRE(service->Enable(connection) == ServiceStatus::Running);
    const auto manager = service->GetManager();
    REQUIRE(manager->PrepareLaunch("device-0100000000001000", computer.Save()).action ==
            LaunchAction::Play);
}

TEST_CASE("CloudSync: another emulator keeps its connection", "[cloud_sync][cloud_perte]") {
    TemporarySave computer;
    FakeBackblaze cloud;
    const auto first = MakeService(computer, cloud);
    REQUIRE(first->Enable(Connect(cloud, false, true)) == ServiceStatus::Running);
    const auto settings = TemporarySave::ReadFrom(computer.root / "sync" / "settings.json");
    const auto credentials = TemporarySave::ReadFrom(computer.root / "sync" / "credentials.bin");
    const auto second = MakeService(computer, cloud);
    REQUIRE(second->Start() == ServiceStatus::AlreadyRunning);
    FakeBackblaze other;
    REQUIRE(second->Enable(Connect(other, false, false)) == ServiceStatus::AlreadyRunning);
    REQUIRE(second->Disable() == ServiceStatus::AlreadyRunning);
    REQUIRE(TemporarySave::ReadFrom(computer.root / "sync" / "settings.json") == settings);
    REQUIRE(TemporarySave::ReadFrom(computer.root / "sync" / "credentials.bin") == credentials);
}

TEST_CASE("CloudSync: disabling lasts even with damaged settings", "[cloud_sync]") {
    TemporarySave computer;
    FakeBackblaze cloud;
    TemporarySave::WriteTo(computer.root / "sync" / "settings.json", "damaged");
    const auto service = MakeService(computer, cloud);
    REQUIRE(service->Start() == ServiceStatus::ConnectAgain);
    REQUIRE(service->Disable() == ServiceStatus::Disabled);
    REQUIRE(MakeService(computer, cloud)->Start() == ServiceStatus::Disabled);
}

TEST_CASE("CloudSync: damaged settings are not taken for disabled", "[cloud_sync][cloud_perte]") {
    TemporarySave computer;
    FakeBackblaze cloud;
    {
        const auto service = MakeService(computer, cloud);
        REQUIRE(service->Enable(Connect(cloud, false, false)) == ServiceStatus::Running);
    }
    const auto damaged = GENERATE(std::string{"settings.json"}, std::string{"credentials.bin"});
    TemporarySave::WriteTo(computer.root / "sync" / damaged, GENERATE("", "{}", "damaged"));
    const auto service = MakeService(computer, cloud);
    REQUIRE(service->Start() == ServiceStatus::ConnectAgain);
    REQUIRE(service->Enable(Connect(cloud, false, false)) == ServiceStatus::Running);
}

TEST_CASE("CloudSync: giving up on the cloud before playing", "[cloud_sync]") {
    TemporarySave computer;
    FakeBackblaze cloud;
    const auto service = MakeService(computer, cloud);
    REQUIRE(service->Enable(Connect(cloud, false, false)) == ServiceStatus::Running);
    const auto manager = service->GetManager();
    service->CancelQuestions();
    REQUIRE(manager->PrepareLaunch("device-0100000000001000", computer.Save()).action ==
            LaunchAction::CloudUnavailable);
    // Uploads go on.
    Play(computer, *service, "device-0100000000001000", "progress");
    service->ResumeQuestions();
    REQUIRE(manager->PrepareLaunch("device-0100000000001000", computer.Save()).action ==
            LaunchAction::Play);
}

TEST_CASE("CloudSync: saves a game used are remembered", "[cloud_sync]") {
    TemporarySave computer;
    FakeBackblaze cloud;
    const auto service = MakeService(computer, cloud);
    REQUIRE(service->Enable(Connect(cloud, false, false)) == ServiceStatus::Running);
    REQUIRE(service->GetRememberedSaves(Title).empty());
    service->RememberSave(Title, "device-0100000000001000");
    service->RememberSave(Title, "device-0100000000002000");
    service->RememberSave(Title, "device-0100000000001000");
    service->RememberSave(Title, "../outside");
    REQUIRE(service->GetRememberedSaves(Title) ==
            std::vector<std::string>{"device-0100000000001000", "device-0100000000002000"});
    REQUIRE_FALSE(service->ReadSaveKey("device-01"));
    REQUIRE_FALSE(service->ReadSaveKey(std::string(32, 'd') + "-0100000000001000"));
}

TEST_CASE("CloudSync: credentials only serve the folder they belong to", "[cloud_sync]") {
    // The emulator was killed between writing the credentials and the settings of another folder.
    TemporarySave computer;
    FakeBackblaze cloud;
    const auto encrypted = Connect(cloud, false, true);
    auto other = encrypted;
    other.directory = "b1/mine/Other/";
    BackblazeProvider provider{cloud, other.key, other.directory};
    REQUIRE(CreateFolder(provider, std::nullopt, &other.folder) == FolderStatus::Success);
    REQUIRE(encrypted.folder.id != other.folder.id);
    const auto settings = computer.root / "sync" / "settings.json";
    const auto service = MakeService(computer, cloud);
    REQUIRE(service->Enable(encrypted) == ServiceStatus::Running);
    const auto previous = TemporarySave::ReadFrom(settings);
    REQUIRE(service->Enable(other) == ServiceStatus::Running);
    service->Stop();
    TemporarySave::WriteTo(settings, previous);
    REQUIRE(service->Start() == ServiceStatus::ConnectAgain);
    REQUIRE(service->Enable(encrypted) == ServiceStatus::Running);
}

#endif
