// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "cloud_sync/sync_manager.h"
#include "tests/cloud_sync/fake_cloud.h"
#include "tests/cloud_sync/temporary_save.h"

using namespace CloudSync;
using namespace std::chrono_literals;
using CloudSync::Test::FakeCloud;
using CloudSync::Test::SaveKey;
using CloudSync::Test::TemporarySave;

namespace fs = std::filesystem;

namespace {

constexpr auto Never = 1h;
constexpr auto Timeout = 10s;

SyncOptions Options(const TemporarySave& save, std::chrono::milliseconds idle = Never) {
    return {.root = save.root / "sync",
            .work_root = save.root / "work",
            .device = "pc1",
            .cloud_folder = "cloud",
            .idle_delay = idle,
            .first_retry = 10ms,
            .last_retry = 50ms};
}

/// Writes the way the emulator does.
void PlayWrite(const TemporarySave& save, SaveSession& session, std::string_view name,
               std::string_view data) {
    SaveSession::Modification modification{&session};
    save.Write(name, data);
}

bool Eventually(const std::function<bool()>& condition) {
    const auto end = std::chrono::steady_clock::now() + Timeout;
    while (std::chrono::steady_clock::now() < end) {
        if (condition()) {
            return true;
        }
        std::this_thread::sleep_for(2ms);
    }
    return condition();
}

/// Contents of every version in the cloud, looking only at one file.
std::vector<std::string> CloudHistory(FakeCloud& cloud, std::string_view file_name) {
    std::scoped_lock lock{cloud.mutex};
    std::vector<std::string> history;
    for (const auto& name : cloud.order) {
        if (name.starts_with("saves/")) {
            const auto version = ParseVersion(cloud.objects.find(name)->second);
            for (const auto& file : version->contents.files) {
                if (file.path == file_name) {
                    history.push_back(cloud.objects.find("blobs/" + file.digest.hash)->second);
                }
            }
        }
    }
    return history;
}

void SetFailure(FakeCloud& cloud, bool failing, CloudStatus status = CloudStatus::Unavailable) {
    std::scoped_lock lock{cloud.mutex};
    cloud.failure_status = status;
    cloud.calls_before_failure = failing ? 0 : -1;
}

} // Anonymous namespace

TEST_CASE("CloudSync: a commit reaches the cloud by itself", "[cloud_sync]") {
    TemporarySave save;
    FakeCloud cloud;
    SyncManager manager{Options(save), cloud, cloud};
    const auto session = manager.OpenSave(SaveKey, save.Save());
    REQUIRE(session);
    PlayWrite(save, *session, "a.bin", "one");
    manager.Commit(*session);
    REQUIRE(Eventually([&] { return CloudHistory(cloud, "a.bin").size() == 1; }));
    REQUIRE(manager.WaitForUploads(Timeout));
    const auto state = manager.GetState();
    REQUIRE(state.pending == 0);
    REQUIRE(state.last_upload);
    REQUIRE(state.local == Status::Success);

    // Committing again without any change sends nothing.
    manager.Commit(*session);
    REQUIRE(manager.CloseSaves() == Status::Success);
    REQUIRE(manager.WaitForUploads(Timeout));
    REQUIRE(CloudHistory(cloud, "a.bin") == std::vector<std::string>{"one"});
}

TEST_CASE("CloudSync: a game that never commits is recorded", "[cloud_sync][cloud_perte]") {
    TemporarySave save;
    FakeCloud cloud;
    SECTION("Once it stops writing") {
        SyncManager manager{Options(save, 30ms), cloud, cloud};
        const auto session = manager.OpenSave(SaveKey, save.Save());
        PlayWrite(save, *session, "a.bin", "one");
        REQUIRE(Eventually([&] { return CloudHistory(cloud, "a.bin").size() == 1; }));
    }
    SECTION("When it stops") {
        SyncManager manager{Options(save), cloud, cloud};
        const auto session = manager.OpenSave(SaveKey, save.Save());
        PlayWrite(save, *session, "a.bin", "one");
        REQUIRE(manager.CloseSaves() == Status::Success);
        REQUIRE(manager.WaitForUploads(Timeout));
        REQUIRE(CloudHistory(cloud, "a.bin").size() == 1);
    }
    SECTION("When the emulator closes, uploading next time") {
        SetFailure(cloud, true);
        {
            SyncManager manager{Options(save), cloud, cloud};
            const auto session = manager.OpenSave(SaveKey, save.Save());
            PlayWrite(save, *session, "a.bin", "one");
        }
        REQUIRE(CloudHistory(cloud, "a.bin").empty());
        SetFailure(cloud, false);
        SyncManager manager{Options(save), cloud, cloud};
        REQUIRE(manager.WaitForUploads(Timeout));
        REQUIRE(CloudHistory(cloud, "a.bin").size() == 1);
    }
}

TEST_CASE("CloudSync: nothing is recorded in the middle of a write", "[cloud_sync][cloud_perte]") {
    TemporarySave save;
    FakeCloud cloud;
    SyncManager manager{Options(save, 1ms), cloud, cloud};
    const auto session = manager.OpenSave(SaveKey, save.Save());
    {
        SaveSession::Modification modification{session.get()};
        save.Write("a.bin", "half");
        std::this_thread::sleep_for(100ms);
        REQUIRE(CloudHistory(cloud, "a.bin").empty());
        save.Write("a.bin", "whole");
    }
    REQUIRE(Eventually([&] { return !CloudHistory(cloud, "a.bin").empty(); }));
    REQUIRE(CloudHistory(cloud, "a.bin") == std::vector<std::string>{"whole"});
}

TEST_CASE("CloudSync: a game that writes all the time is still recorded consistently",
          "[cloud_sync][cloud_perte]") {
    TemporarySave save;
    FakeCloud cloud;
    SyncManager manager{Options(save), cloud, cloud};
    const auto session = manager.OpenSave(SaveKey, save.Save());
    // Both files always match when the game commits, and never do in between.
    for (int i = 0; i < 60; ++i) {
        PlayWrite(save, *session, "a.bin", std::to_string(i));
        PlayWrite(save, *session, "b.bin", std::to_string(i));
        manager.Commit(*session);
    }
    REQUIRE(manager.CloseSaves() == Status::Success);
    REQUIRE(manager.WaitForUploads(Timeout));
    const auto first = CloudHistory(cloud, "a.bin");
    REQUIRE(first == CloudHistory(cloud, "b.bin"));
    REQUIRE(first.back() == "59");
    REQUIRE(first.size() >= 10);
}

TEST_CASE("CloudSync: a slow or dead network never holds the game", "[cloud_sync]") {
    TemporarySave save;
    FakeCloud cloud;
    SetFailure(cloud, true);
    SyncManager manager{Options(save), cloud, cloud};
    const auto session = manager.OpenSave(SaveKey, save.Save());
    PlayWrite(save, *session, "a.bin", "one");
    manager.Commit(*session);
    REQUIRE(Eventually([&] {
        const auto state = manager.GetState();
        return state.pending == 1 && state.cloud == CloudStatus::Unavailable;
    }));
    REQUIRE_FALSE(manager.WaitForUploads(1ms));
    SetFailure(cloud, false);
    REQUIRE(manager.WaitForUploads(Timeout));
    REQUIRE(manager.GetState().cloud == CloudStatus::Success);

    SetFailure(cloud, true, CloudStatus::Rejected);
    PlayWrite(save, *session, "a.bin", "two");
    manager.Commit(*session);
    REQUIRE(Eventually([&] { return manager.GetState().cloud == CloudStatus::Rejected; }));
    SetFailure(cloud, false);
    manager.RetryUploads();
    REQUIRE(manager.WaitForUploads(Timeout));
}

TEST_CASE("CloudSync: a full disk is reported, then recovers", "[cloud_sync][cloud_perte]") {
    TemporarySave save;
    FakeCloud cloud;
    SyncManager manager{Options(save), cloud, cloud};
    const auto session = manager.OpenSave(SaveKey, save.Save());
    PlayWrite(save, *session, "a.bin", "one");
    SetWriteBudgetForTesting(0);
    manager.Commit(*session);
    REQUIRE(Eventually([&] { return manager.GetState().local == Status::IoError; }));
    REQUIRE(manager.GetState().local_save_key == SaveKey);
    SetWriteBudgetForTesting(std::nullopt);
    REQUIRE(Eventually([&] { return manager.GetState().local == Status::Success; }));
    REQUIRE(manager.WaitForUploads(Timeout));
    REQUIRE(CloudHistory(cloud, "a.bin") == std::vector<std::string>{"one"});
}

TEST_CASE("CloudSync: decisions before a game starts", "[cloud_sync][cloud_perte]") {
    FakeCloud cloud;
    TemporarySave first;
    TemporarySave second;
    const auto play = [&](TemporarySave& save, SyncManager& manager, std::string_view data) {
        const auto session = manager.OpenSave(SaveKey, save.Save());
        PlayWrite(save, *session, "a.bin", data);
        manager.Commit(*session);
        REQUIRE(manager.CloseSaves() == Status::Success);
        REQUIRE(manager.WaitForUploads(Timeout));
    };
    SyncManager one{Options(first), cloud, cloud};
    REQUIRE(one.PrepareLaunch(SaveKey, first.Save()).action == LaunchAction::Play);
    play(first, one, "1");
    REQUIRE(one.PrepareLaunch(SaveKey, first.Save()).action == LaunchAction::Play);

    // A new computer.
    SyncManager two{Options(second), cloud, cloud};
    auto plan = two.PrepareLaunch(SaveKey, second.Save());
    REQUIRE(plan.action == LaunchAction::OfferRestore);
    REQUIRE(plan.versions.size() == 1);
    auto result = two.Update(SaveKey, second.Save(), plan.versions.front());
    REQUIRE(result.cloud == CloudStatus::Success);
    REQUIRE(result.local == Status::Success);
    REQUIRE(second.Read("a.bin") == "1");
    REQUIRE(two.PrepareLaunch(SaveKey, second.Save()).action == LaunchAction::Play);

    SECTION("The other computer went further") {
        play(first, one, "2");
        plan = two.PrepareLaunch(SaveKey, second.Save());
        REQUIRE(plan.action == LaunchAction::Update);
        {
            // Not while the game is running.
            const auto session = two.OpenSave(SaveKey, second.Save());
            REQUIRE(two.Update(SaveKey, second.Save(), plan.versions.front()).local ==
                    Status::Interrupted);
            REQUIRE(second.Read("a.bin") == "1");
            REQUIRE(two.CloseSaves() == Status::Success);
        }
        REQUIRE(two.Update(SaveKey, second.Save(), plan.versions.front()).local ==
                Status::Success);
        REQUIRE(second.Read("a.bin") == "2");
    }
    SECTION("The other computer went further, but the user keeps the local save") {
        play(first, one, "2");
        plan = two.PrepareLaunch(SaveKey, second.Save());
        REQUIRE(plan.action == LaunchAction::Update);
        REQUIRE(plan.local);
        SECTION("and updates the cloud with it") {
            result = two.Choose(SaveKey, second.Save(), *plan.local, plan.versions);
            REQUIRE(result.cloud == CloudStatus::Success);
            REQUIRE(result.local == Status::Success);
            REQUIRE(second.Read("a.bin") == "1");
            REQUIRE(two.PrepareLaunch(SaveKey, second.Save()).action == LaunchAction::Play);
            REQUIRE(two.WaitForUploads(Timeout));
            plan = one.PrepareLaunch(SaveKey, first.Save());
            REQUIRE(plan.action == LaunchAction::Update);
            REQUIRE(one.Update(SaveKey, first.Save(), plan.versions.front()).local ==
                    Status::Success);
            REQUIRE(first.Read("a.bin") == "1");
        }
        SECTION("and leaves the cloud alone") {
            play(second, two, "3");
            plan = two.PrepareLaunch(SaveKey, second.Save());
            REQUIRE(plan.action == LaunchAction::Conflict);
            REQUIRE(plan.versions.size() == 2);
        }
        // Whatever the choice, the newer version stays in the cloud.
        REQUIRE(std::ranges::contains(CloudHistory(cloud, "a.bin"), "2"));
    }
    SECTION("The save changes between the question and the answer") {
        play(first, one, "2");
        plan = two.PrepareLaunch(SaveKey, second.Save());
        second.Write("a.bin", "just now");
        REQUIRE(two.Update(SaveKey, second.Save(), plan.versions.front()).local ==
                Status::ChangedDuringCopy);
        REQUIRE(second.Read("a.bin") == "just now");
        REQUIRE(two.PrepareLaunch(SaveKey, second.Save()).action == LaunchAction::Conflict);
    }
    SECTION("Both went further") {
        const auto chosen_data = GENERATE(std::string{"2"}, std::string{"offline"});
        play(first, one, "2");
        // Found modified without any session, as after a crash.
        second.Write("a.bin", "offline");
        plan = two.PrepareLaunch(SaveKey, second.Save());
        REQUIRE(plan.action == LaunchAction::Conflict);
        REQUIRE(plan.versions.size() == 2);
        REQUIRE(plan.local);
        REQUIRE(second.Read("a.bin") == "offline");
        const auto chosen =
            chosen_data == "offline"
                ? *plan.local
                : *std::ranges::find_if(plan.versions,
                                        [&](const Hash& id) { return id != *plan.local; });
        result = two.Choose(SaveKey, second.Save(), chosen, plan.versions);
        REQUIRE(result.cloud == CloudStatus::Success);
        REQUIRE(result.local == Status::Success);
        REQUIRE(second.Read("a.bin") == chosen_data);
        REQUIRE(two.PrepareLaunch(SaveKey, second.Save()).action == LaunchAction::Play);
        REQUIRE(two.WaitForUploads(Timeout));
        // The first computer just sees a newer version, and both saves are still in the cloud.
        plan = one.PrepareLaunch(SaveKey, first.Save());
        REQUIRE(plan.action == LaunchAction::Update);
        REQUIRE(one.Update(SaveKey, first.Save(), plan.versions.front()).local == Status::Success);
        REQUIRE(first.Read("a.bin") == chosen_data);
        const auto history = CloudHistory(cloud, "a.bin");
        REQUIRE(std::ranges::contains(history, "2"));
        REQUIRE(std::ranges::contains(history, "offline"));
    }
    SECTION("Going back in time while the disk holds something new") {
        const auto old = plan.versions.front();
        play(second, two, "bad");
        second.Write("a.bin", "worse");
        REQUIRE(two.Choose(SaveKey, second.Save(), old, {}).local == Status::Success);
        REQUIRE(second.Read("a.bin") == "1");
        REQUIRE(two.WaitForUploads(Timeout));
        REQUIRE(two.PrepareLaunch(SaveKey, second.Save()).action == LaunchAction::Play);
        plan = one.PrepareLaunch(SaveKey, first.Save());
        REQUIRE(plan.action == LaunchAction::Update);
        REQUIRE(std::ranges::contains(CloudHistory(cloud, "a.bin"), "worse"));
    }
    SECTION("The save was deleted") {
        fs::remove_all(second.Save());
        plan = two.PrepareLaunch(SaveKey, second.Save());
        REQUIRE(plan.action == LaunchAction::OfferRestore);
        REQUIRE(one.PrepareLaunch(SaveKey, first.Save()).action == LaunchAction::Play);
        REQUIRE(two.Update(SaveKey, second.Save(), plan.versions.front()).local ==
                Status::Success);
        REQUIRE(second.Read("a.bin") == "1");
    }
    SECTION("The save was deleted before it could be sent") {
        SetFailure(cloud, true);
        const auto session = two.OpenSave(SaveKey, second.Save());
        PlayWrite(second, *session, "a.bin", "unsent");
        REQUIRE(two.CloseSaves() == Status::Success);
        fs::remove_all(second.Save());
        REQUIRE(two.PrepareLaunch(SaveKey, second.Save()).action ==
                LaunchAction::CloudUnavailable);
        SetFailure(cloud, false);
        plan = two.PrepareLaunch(SaveKey, second.Save());
        REQUIRE(plan.action == LaunchAction::OfferRestore);
        REQUIRE(two.Update(SaveKey, second.Save(), plan.versions.front()).local ==
                Status::Success);
        REQUIRE(second.Read("a.bin") == "unsent");
    }
}

TEST_CASE("CloudSync: the user sees every version and can get any of them",
          "[cloud_sync][cloud_restauration]") {
    TemporarySave save;
    FakeCloud cloud;
    SyncManager manager{Options(save), cloud, cloud};
    const auto session = manager.OpenSave(SaveKey, save.Save());
    for (const auto* text : {"one", "two and more"}) {
        PlayWrite(save, *session, "a.bin", text);
        manager.Commit(*session);
        REQUIRE(manager.WaitForUploads(Timeout));
        REQUIRE(Eventually([&] { return manager.GetState().last_delay.has_value(); }));
    }
    REQUIRE(manager.CloseSaves() == Status::Success);
    REQUIRE(manager.WaitForUploads(Timeout));

    // Another computer, which has never seen this save.
    TemporarySave other;
    SyncManager second{Options(other), cloud, cloud};
    std::vector<std::string> keys;
    REQUIRE(second.ListSaves(&keys) == CloudStatus::Success);
    REQUIRE(keys == std::vector<std::string>{std::string{SaveKey}});
    std::vector<VersionInfo> versions;
    REQUIRE(second.GetHistory(SaveKey, &versions) == CloudStatus::Success);
    REQUIRE(versions.size() == 2);
    // Most recent first, even within the same second.
    REQUIRE(versions[0].latest);
    REQUIRE_FALSE(versions[1].latest);
    REQUIRE(versions[0].size == 12);
    for (const auto& version : versions) {
        REQUIRE(version.in_cloud);
        REQUIRE_FALSE(version.on_this_computer);
        REQUIRE_FALSE(version.current);
        const auto directory = other.root / "copy" / version.id;
        const auto result = second.Export(SaveKey, version.id, directory);
        REQUIRE(result.cloud == CloudStatus::Success);
        REQUIRE(result.local == Status::Success);
        REQUIRE(TemporarySave::ReadFrom(directory / "a.bin").size() == version.size);
        // Never over something else.
        REQUIRE(second.Export(SaveKey, version.id, directory).local == Status::IoError);
    }

    SetFailure(cloud, true);
    REQUIRE(manager.GetHistory(SaveKey, &versions) == CloudStatus::Unavailable);
    REQUIRE(versions.size() == 2);
    REQUIRE(std::ranges::count_if(versions, &VersionInfo::current) == 1);
    REQUIRE(manager.ListSaves(&keys) == CloudStatus::Unavailable);
    REQUIRE(keys.size() == 1);
}
