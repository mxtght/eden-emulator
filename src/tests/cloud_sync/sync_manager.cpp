// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>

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
        REQUIRE(two.Update(SaveKey, second.Save(), plan.versions.front()).local == Status::Success);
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
        const auto chosen = chosen_data == "offline"
                                ? *plan.local
                                : *std::ranges::find_if(plan.versions, [&](const Hash& id) {
                                      return id != *plan.local;
                                  });
        // The interface leaves the chosen one out, or not.
        auto replaced = plan.versions;
        if (GENERATE(false, true)) {
            std::erase(replaced, chosen);
        }
        result = two.Choose(SaveKey, second.Save(), chosen, replaced);
        REQUIRE(result.cloud == CloudStatus::Success);
        REQUIRE(result.local == Status::Success);
        REQUIRE(second.Read("a.bin") == chosen_data);
        REQUIRE(two.PrepareLaunch(SaveKey, second.Save()).action == LaunchAction::Play);
        REQUIRE(two.WaitForUploads(Timeout));
        std::vector<VersionInfo> versions;
        REQUIRE(two.GetHistory(SaveKey, &versions) == CloudStatus::Success);
        REQUIRE(versions.front().origin == Origin::Merge);
        // The first computer just sees a newer version, and both saves are still in the cloud.
        plan = one.PrepareLaunch(SaveKey, first.Save());
        if (chosen_data == "2") {
            // It already has these very files: there is nothing to ask.
            REQUIRE(plan.action == LaunchAction::Play);
            // What it does next follows the version of the cloud.
            play(first, one, "3");
            plan = two.PrepareLaunch(SaveKey, second.Save());
            REQUIRE(plan.action == LaunchAction::Update);
            REQUIRE(plan.versions.size() == 1);
            return;
        }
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
        std::vector<VersionInfo> versions;
        static_cast<void>(two.GetHistory(SaveKey, &versions));
        REQUIRE(versions.front().origin == Origin::Restore);
        REQUIRE(second.Read("a.bin") == "1");
        REQUIRE(two.WaitForUploads(Timeout));
        REQUIRE(two.PrepareLaunch(SaveKey, second.Save()).action == LaunchAction::Play);
        REQUIRE(std::ranges::contains(CloudHistory(cloud, "a.bin"), "worse"));
        // The first computer never left that save.
        REQUIRE(first.Read("a.bin") == "1");
        REQUIRE(one.PrepareLaunch(SaveKey, first.Save()).action == LaunchAction::Play);
        play(first, one, "2");
        plan = two.PrepareLaunch(SaveKey, second.Save());
        REQUIRE(plan.action == LaunchAction::Update);
        REQUIRE(plan.versions.size() == 1);
    }
    SECTION("The save was deleted") {
        fs::remove_all(second.Save());
        plan = two.PrepareLaunch(SaveKey, second.Save());
        REQUIRE(plan.action == LaunchAction::OfferRestore);
        REQUIRE(one.PrepareLaunch(SaveKey, first.Save()).action == LaunchAction::Play);
        REQUIRE(two.Update(SaveKey, second.Save(), plan.versions.front()).local == Status::Success);
        REQUIRE(second.Read("a.bin") == "1");
    }
    SECTION("The save was deleted before it could be sent") {
        SetFailure(cloud, true);
        const auto session = two.OpenSave(SaveKey, second.Save());
        PlayWrite(second, *session, "a.bin", "unsent");
        REQUIRE(two.CloseSaves() == Status::Success);
        fs::remove_all(second.Save());
        // Even offline: this computer still has it.
        plan = two.PrepareLaunch(SaveKey, second.Save());
        REQUIRE(plan.action == LaunchAction::OfferRestore);
        REQUIRE_FALSE(plan.cloud_checked);
        SetFailure(cloud, false);
        plan = two.PrepareLaunch(SaveKey, second.Save());
        REQUIRE(plan.action == LaunchAction::OfferRestore);
        REQUIRE(plan.cloud_checked);
        REQUIRE(two.Update(SaveKey, second.Save(), plan.versions.front()).local == Status::Success);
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
    REQUIRE(manager.GetHistory(SaveKey, &versions, nullptr, save.Save()) ==
            CloudStatus::Unavailable);
    REQUIRE(versions.size() == 2);
    REQUIRE(std::ranges::count_if(versions, &VersionInfo::current) == 1);
    REQUIRE(manager.ListSaves(&keys) == CloudStatus::Unavailable);
    REQUIRE(keys.size() == 1);
}

TEST_CASE("CloudSync: a save is sent without starting its game", "[cloud_sync][cloud_perte]") {
    TemporarySave save;
    FakeCloud cloud;
    SyncManager manager{Options(save), cloud, cloud};
    REQUIRE(manager.RecordSave(SaveKey, save.Save()) == Status::EmptySave);
    save.Write("a.bin", "one");
    REQUIRE(manager.RecordSave(SaveKey, save.Save()) == Status::Success);
    REQUIRE(manager.WaitForUploads(Timeout));
    REQUIRE(CloudHistory(cloud, "a.bin") == std::vector<std::string>{"one"});
    REQUIRE(manager.RecordSave(SaveKey, save.Save()) == Status::Unchanged);

    // Another computer with its own progress: nothing is overwritten, the user will choose.
    TemporarySave other;
    other.Write("a.bin", "two");
    auto options = Options(other);
    options.device = "pc2";
    SyncManager second{options, cloud, cloud};
    REQUIRE(second.RecordSave(SaveKey, other.Save()) == Status::Success);
    REQUIRE(second.WaitForUploads(Timeout));
    REQUIRE(CloudHistory(cloud, "a.bin").size() == 2);
    const auto plan = second.PrepareLaunch(SaveKey, other.Save());
    REQUIRE(plan.action == LaunchAction::Conflict);
    REQUIRE(plan.versions.size() == 2);
    REQUIRE(other.Read("a.bin") == "two");
}

TEST_CASE("CloudSync: what the cloud lost is sent again", "[cloud_sync][cloud_perte]") {
    TemporarySave save;
    FakeCloud cloud;
    auto options = Options(save);
    std::atomic<bool> right_folder{true};
    options.check_folder = [&right_folder](bool) {
        return right_folder ? CloudStatus::Success : CloudStatus::NotFound;
    };
    save.Write("a.bin", "one");
    {
        SyncManager manager{options, cloud, cloud};
        REQUIRE(manager.RecordSave(SaveKey, save.Save()) == Status::Success);
        REQUIRE(manager.WaitForUploads(Timeout));
        {
            // Emptied by hand, or by a cleaning rule of the service.
            std::scoped_lock lock{cloud.mutex};
            cloud.objects.clear();
            cloud.order.clear();
        }
        SECTION("in the right folder") {
            REQUIRE(manager.PrepareLaunch(SaveKey, save.Save()).action == LaunchAction::Play);
            REQUIRE(manager.WaitForUploads(Timeout));
            REQUIRE(CloudHistory(cloud, "a.bin") == std::vector<std::string>{"one"});
            std::scoped_lock lock{cloud.mutex};
            REQUIRE(cloud.objects.contains(std::format("keys/{}", SaveKey)));
        }
        SECTION("but not in a folder that is no longer the right one") {
            right_folder = false;
            REQUIRE(manager.PrepareLaunch(SaveKey, save.Save()).action ==
                    LaunchAction::CloudUnavailable);
            REQUIRE(manager.GetState().cloud == CloudStatus::NotFound);
        }
    }
    if (!right_folder) {
        // Nor after a restart, until the user connects again.
        save.Write("a.bin", "two");
        SyncManager manager{options, cloud, cloud};
        REQUIRE(manager.RecordSave(SaveKey, save.Save()) == Status::Success);
        REQUIRE(Eventually([&] { return manager.GetState().cloud == CloudStatus::NotFound; }));
        REQUIRE_FALSE(manager.WaitForUploads(50ms));
        {
            std::scoped_lock lock{cloud.mutex};
            REQUIRE(cloud.objects.empty());
        }
        right_folder = true;
        REQUIRE(manager.WaitForUploads(Timeout));
        REQUIRE(CloudHistory(cloud, "a.bin").size() == 1);
    }
}

TEST_CASE("CloudSync: unreadable versions of the cloud are reported", "[cloud_sync][cloud_perte]") {
    TemporarySave first;
    TemporarySave second;
    FakeCloud cloud;
    first.Write("a.bin", "one");
    SyncManager one{Options(first), cloud, cloud};
    REQUIRE(one.RecordSave(SaveKey, first.Save()) == Status::Success);
    REQUIRE(one.WaitForUploads(Timeout));
    REQUIRE_FALSE(one.PrepareLaunch(SaveKey, first.Save()).damaged);
    {
        std::scoped_lock lock{cloud.mutex};
        for (auto& [name, data] : cloud.objects) {
            if (name.starts_with("saves/")) {
                data[data.size() / 2] ^= 1;
            }
        }
    }
    SyncManager two{Options(second), cloud, cloud};
    const auto plan = two.PrepareLaunch(SaveKey, second.Save());
    REQUIRE(plan.action == LaunchAction::Play);
    REQUIRE(plan.damaged);
    bool damaged = false;
    std::vector<VersionInfo> history;
    REQUIRE(two.GetHistory(SaveKey, &history, &damaged) == CloudStatus::Success);
    REQUIRE(damaged);
}

TEST_CASE("CloudSync: the local save is always named in a conflict", "[cloud_sync][cloud_perte]") {
    FakeCloud cloud;
    TemporarySave saves[3];
    std::vector<std::unique_ptr<SyncManager>> managers;
    saves[0].Write("a.bin", "start");
    for (int i = 0; i < 3; ++i) {
        auto options = Options(saves[i]);
        options.device = std::format("pc{}", i);
        managers.push_back(std::make_unique<SyncManager>(options, cloud, cloud));
        const auto plan = managers[i]->PrepareLaunch(SaveKey, saves[i].Save());
        if (i != 0) {
            REQUIRE(plan.action == LaunchAction::OfferRestore);
            REQUIRE(managers[i]->Update(SaveKey, saves[i].Save(), plan.versions.front()).local ==
                    Status::Success);
        }
        REQUIRE(managers[i]->WaitForUploads(Timeout));
    }
    for (int i = 1; i < 3; ++i) {
        saves[i].Write("a.bin", std::format("progress {}", i));
        REQUIRE(managers[i]->RecordSave(SaveKey, saves[i].Save()) == Status::Success);
        REQUIRE(managers[i]->WaitForUploads(Timeout));
    }
    // Both contain the local save, which will be replaced whatever the choice is.
    const auto plan = managers[0]->PrepareLaunch(SaveKey, saves[0].Save());
    REQUIRE(plan.action == LaunchAction::Conflict);
    REQUIRE(plan.versions.size() == 2);
    REQUIRE(plan.local);
    REQUIRE_FALSE(std::ranges::contains(plan.versions, *plan.local));
}

TEST_CASE("CloudSync: an error is not hidden by the success of another save", "[cloud_sync]") {
    TemporarySave good;
    TemporarySave bad;
    FakeCloud cloud;
    SyncManager manager{Options(good), cloud, cloud};
    // A file where a directory is expected cannot be read.
    fs::remove_all(bad.Save());
    std::ofstream{bad.Save()} << "not a directory";
    const std::string bad_key = "device-0100000000002000";
    good.Write("a.bin", "one");
    REQUIRE(manager.RecordSave(bad_key, bad.Save()) == Status::IoError);
    REQUIRE(manager.RecordSave(SaveKey, good.Save()) == Status::Success);
    REQUIRE(manager.WaitForUploads(Timeout));
    auto state = manager.GetState();
    REQUIRE(state.local == Status::IoError);
    REQUIRE(state.local_save_key == bad_key);
    fs::remove_all(bad.Save());
    bad.Write("a.bin", "fine");
    REQUIRE(manager.RecordSave(bad_key, bad.Save()) == Status::Success);
    REQUIRE(manager.WaitForUploads(Timeout));
    REQUIRE(manager.GetState().local == Status::Success);
}

TEST_CASE("CloudSync: an error is over once the save is read at launch", "[cloud_sync]") {
    TemporarySave computer;
    FakeCloud cloud;
    SyncManager manager{Options(computer), cloud, cloud};
    fs::remove_all(computer.Save());
    std::ofstream{computer.Save()} << "not a directory";
    REQUIRE(manager.RecordSave(SaveKey, computer.Save()) == Status::IoError);
    REQUIRE(manager.GetState().local == Status::IoError);
    fs::remove_all(computer.Save());
    computer.Write("a.bin", "fine");
    REQUIRE(manager.PrepareLaunch(SaveKey, computer.Save()).action == LaunchAction::Play);
    REQUIRE(manager.WaitForUploads(Timeout));
    REQUIRE(manager.GetState().local == Status::Success);
}

namespace {

/// Answers when told to.
class SlowCloud final : public CloudProvider {
public:
    explicit SlowCloud(FakeCloud& cloud_) : cloud{cloud_} {}
    CloudStatus Put(std::string_view name, std::string_view data) override {
        return cloud.Put(name, data);
    }
    CloudStatus Get(std::string_view name, std::uint64_t size, std::string* out) override {
        Wait();
        return cloud.Get(name, size, out);
    }
    CloudStatus List(std::string_view directory, std::vector<std::string>* out) override {
        Wait();
        return cloud.List(directory, out);
    }

    std::atomic<bool> held{};
    std::atomic<bool> waiting{};

private:
    void Wait() {
        while (held) {
            waiting = true;
            std::this_thread::sleep_for(1ms);
        }
    }
    FakeCloud& cloud;
};

} // Anonymous namespace

TEST_CASE("CloudSync: looking at the history never holds a game", "[cloud_sync][cloud_perte]") {
    TemporarySave save;
    FakeCloud cloud;
    SlowCloud questions{cloud};
    SyncManager manager{Options(save), cloud, questions};
    questions.held = true;
    std::vector<VersionInfo> history;
    std::jthread reader{[&] { static_cast<void>(manager.GetHistory(SaveKey, &history)); }};
    REQUIRE(Eventually([&] { return questions.waiting.load(); }));
    const auto session = manager.OpenSave(SaveKey, save.Save());
    for (int i = 0; i < 10; ++i) {
        PlayWrite(save, *session, "a.bin", std::format("{}", i));
        manager.Commit(*session);
    }
    REQUIRE(manager.CloseSaves() == Status::Success);
    REQUIRE(manager.WaitForUploads(Timeout));
    REQUIRE(CloudHistory(cloud, "a.bin").back() == "9");
    questions.held = false;
}

TEST_CASE("CloudSync: a game started during a download keeps its save",
          "[cloud_sync][cloud_perte]") {
    TemporarySave first;
    TemporarySave second;
    FakeCloud cloud;
    first.Write("a.bin", "cloud");
    SyncManager one{Options(first), cloud, cloud};
    REQUIRE(one.RecordSave(SaveKey, first.Save()) == Status::Success);
    REQUIRE(one.WaitForUploads(Timeout));

    SlowCloud questions{cloud};
    SyncManager two{Options(second), cloud, questions};
    const auto plan = two.PrepareLaunch(SaveKey, second.Save());
    REQUIRE(plan.action == LaunchAction::OfferRestore);
    questions.waiting = false;
    questions.held = true;
    SyncManager::ApplyResult result;
    std::jthread restore{
        [&] { result = two.Update(SaveKey, second.Save(), plan.versions.front()); }};
    REQUIRE(Eventually([&] { return questions.waiting.load(); }));
    const auto session = two.OpenSave(SaveKey, second.Save());
    PlayWrite(second, *session, "a.bin", "playing");
    questions.held = false;
    restore.join();
    REQUIRE(result.local == Status::Interrupted);
    REQUIRE(second.Read("a.bin") == "playing");
}

TEST_CASE("CloudSync: what waits for the cloud is known before it answers",
          "[cloud_sync][cloud_perte]") {
    TemporarySave save;
    save.Write("a.bin", "offline");
    FakeCloud cloud;
    cloud.calls_before_failure = 0;
    {
        SyncManager manager{Options(save), cloud, cloud};
        REQUIRE(manager.GetState().checking);
        REQUIRE(manager.RecordSave(SaveKey, save.Save()) == Status::Success);
        REQUIRE(Eventually([&] { return manager.GetState().cloud == CloudStatus::Unavailable; }));
    }
    std::atomic<bool> answer{};
    auto options = Options(save);
    options.check_folder = [&](bool) {
        while (!answer) {
            std::this_thread::sleep_for(1ms);
        }
        return CloudStatus::Success;
    };
    cloud.calls_before_failure = -1;
    SyncManager manager{options, cloud, cloud};
    REQUIRE(manager.GetState().checking);
    const bool counted = Eventually([&] { return manager.GetState().pending == 1; });
    const bool checking = manager.GetState().checking;
    answer = true;
    REQUIRE(counted);
    REQUIRE(checking);
    REQUIRE(manager.WaitForUploads(Timeout));
    REQUIRE_FALSE(manager.GetState().checking);
}

TEST_CASE("CloudSync: a file that was busy is sent later by itself", "[cloud_sync][cloud_perte]") {
    TemporarySave save;
    save.Write("a.bin", "progress");
    FakeCloud cloud;
    cloud.calls_before_failure = 0;
    auto options = Options(save);
    SyncManager manager{options, cloud, cloud};
    REQUIRE(manager.RecordSave(SaveKey, save.Save()) == Status::Success);
    const auto hash = *HashBytes("progress");
    const auto blob = options.root / "store" / "blobs" / hash.substr(0, 2) / hash;
    fs::rename(blob, save.root / "held");
    {
        std::scoped_lock lock{cloud.mutex};
        cloud.calls_before_failure = -1;
    }
    REQUIRE(Eventually([&] { return manager.GetState().local != Status::Success; }));
    REQUIRE(manager.GetState().local_while_sending);
    fs::rename(save.root / "held", blob);
    // Nobody asks for anything.
    REQUIRE(manager.WaitForUploads(Timeout));
    REQUIRE(Eventually([&] { return manager.GetState().local == Status::Success; }));
}

TEST_CASE("CloudSync: a save whose replacement failed is not followed",
          "[cloud_sync][cloud_perte]") {
    TemporarySave save;
    TemporarySave other;
    FakeCloud cloud;
    other.Write("a.bin", "cloud");
    {
        SyncManager first{Options(other), cloud, cloud};
        REQUIRE(first.RecordSave(SaveKey, other.Save()) == Status::Success);
        REQUIRE(first.WaitForUploads(Timeout));
    }
    auto options = Options(save);
    const bool at_start = GENERATE(false, true);
    if (at_start) {
        // A previous run left a restore that cannot be finished.
        fs::create_directories(save.Work() / SaveKey / "new");
        TemporarySave::WriteTo(save.Work() / SaveKey / "journal", "damaged");
    } else {
        // The former save is set aside, but the new one cannot be put in place.
        options.before_restore_step = [](int step) { return step != 3; };
    }
    SyncManager manager{options, cloud, cloud};
    if (!at_start) {
        const auto plan = manager.PrepareLaunch(SaveKey, save.Save());
        REQUIRE(plan.action == LaunchAction::OfferRestore);
        REQUIRE(manager.Update(SaveKey, save.Save(), plan.versions.front()).local ==
                Status::Interrupted);
    }
    REQUIRE(manager.UnrecoveredSaves() == std::vector<std::string>{std::string{SaveKey}});
    REQUIRE_FALSE(manager.OpenSave(SaveKey, save.Save()));
    REQUIRE(manager.GetState().local == Status::Interrupted);
    REQUIRE(manager.RecordSave(SaveKey, save.Save()) == Status::Interrupted);
}

TEST_CASE("CloudSync: a save in use is left to its session", "[cloud_sync][cloud_perte]") {
    TemporarySave save;
    save.Write("a.bin", "half");
    FakeCloud cloud;
    SyncManager manager{Options(save), cloud, cloud};
    const auto session = manager.OpenSave(SaveKey, save.Save());
    REQUIRE(manager.RecordSave(SaveKey, save.Save()) == Status::ChangedDuringCopy);
    REQUIRE(manager.GetState().local == Status::Success);
    REQUIRE(manager.CloseSaves() == Status::Success);
    REQUIRE(manager.RecordSave(SaveKey, save.Save()) == Status::Success);
}

TEST_CASE("CloudSync: a long history stays quick to show", "[cloud_sync]") {
    TemporarySave save;
    FakeCloud cloud;
    cloud.calls_before_failure = 0;
    auto options = Options(save);
    constexpr int Count = 600;
    {
        VersionStore store{options.root / "store", "cloud"};
        for (int i = 0; i < Count; ++i) {
            save.Write("a.bin", std::to_string(i));
            // Clocks that go backwards.
            static_cast<void>(save.Snapshot(store, 100000 - i));
        }
        REQUIRE(store.ListPending(SaveKey).size() == Count);
    }
    SyncManager manager{options, cloud, cloud};
    std::vector<VersionInfo> versions;
    const auto start = std::chrono::steady_clock::now();
    static_cast<void>(manager.GetHistory(SaveKey, &versions));
    REQUIRE(std::chrono::steady_clock::now() - start < 10s);
    REQUIRE(versions.size() == Count);
    REQUIRE(versions.front().latest);
    for (int i = 0; i < Count; ++i) {
        REQUIRE(versions[static_cast<std::size_t>(i)].created == 100000 - (Count - 1 - i));
    }
}

TEST_CASE("CloudSync: a conflict between many versions can be settled", "[cloud_sync]") {
    TemporarySave save;
    FakeCloud cloud;
    auto options = Options(save);
    std::vector<Hash> versions;
    {
        TemporarySave source;
        source.Write("a.bin", "same");
        VersionStore store{options.root / "store", "cloud"};
        versions.push_back(source.Snapshot(store));
        const auto model = store.LoadVersion(SaveKey, versions.front());
        REQUIRE(model);
        for (int i = 0; i < 150; ++i) {
            auto version = *model;
            version.created = i;
            version.contents.directories = {std::format("d{}", i)};
            Hash id;
            REQUIRE(store.AddVersion(version, &id) == Status::Success);
            versions.push_back(id);
        }
    }
    SyncManager manager{options, cloud, cloud};
    REQUIRE(manager.Choose(SaveKey, save.Save(), versions[43], versions).local == Status::Success);
    REQUIRE(fs::is_directory(save.Save() / "d42"));
    REQUIRE(manager.WaitForUploads(Timeout));
    REQUIRE(manager.PrepareLaunch(SaveKey, save.Save()).action == LaunchAction::Play);
    std::vector<VersionInfo> history;
    REQUIRE(manager.GetHistory(SaveKey, &history) == CloudStatus::Success);
    REQUIRE(std::ranges::count_if(history, &VersionInfo::latest) == 1);
}

#ifdef _WIN32
TEST_CASE("CloudSync: a file name that is not text is reported", "[cloud_sync]") {
    TemporarySave save;
    save.Write("a.bin", "progress");
    std::ofstream{save.Save() / std::wstring{0xD800, L'x'}} << "x";
    FakeCloud cloud;
    SyncManager manager{Options(save), cloud, cloud};
    REQUIRE(manager.RecordSave(SaveKey, save.Save()) == Status::UnsafePath);
    REQUIRE(manager.GetState().local == Status::UnsafePath);
}
#endif

TEST_CASE("CloudSync: going back to a former save directory never hides the latest progress",
          "[cloud_sync][cloud_perte]") {
    // The saves were moved to another disk, which dies: the former directory is used again.
    const bool changed = GENERATE(false, true);
    const bool offline = GENERATE(false, true);
    INFO("Changed: " << changed << ", offline: " << offline);
    TemporarySave former;
    TemporarySave moved;
    FakeCloud cloud;
    SyncManager manager{Options(former), cloud, cloud};
    former.Write("a.bin", "1 hour");
    REQUIRE(manager.RecordSave(SaveKey, former.Save()) == Status::Success);
    moved.Write("a.bin", "1 hour");
    // The same save, elsewhere: nothing to ask.
    REQUIRE(manager.PrepareLaunch(SaveKey, moved.Save()).action == LaunchAction::Play);
    moved.Write("a.bin", "50 hours");
    REQUIRE(manager.RecordSave(SaveKey, moved.Save()) == Status::Success);
    REQUIRE(manager.WaitForUploads(Timeout));

    if (changed) {
        former.Write("a.bin", "2 hours");
    }
    SetFailure(cloud, offline);
    // As done when the directory changes, before any game starts.
    REQUIRE(manager.RecordSave(SaveKey, former.Save()) ==
            (changed ? Status::Success : Status::Unchanged));
    const auto plan = manager.PrepareLaunch(SaveKey, former.Save());
    REQUIRE(plan.cloud_checked == !offline);
    REQUIRE(plan.action == (changed ? LaunchAction::Conflict : LaunchAction::Update));
    const auto latest =
        *std::ranges::find_if(plan.versions, [&](const Hash& id) { return id != plan.local; });
    REQUIRE(manager.Choose(SaveKey, former.Save(), latest, plan.versions).local == Status::Success);
    REQUIRE(former.Read("a.bin") == "50 hours");
}

TEST_CASE("CloudSync: a directory that held another save starts a separate progress",
          "[cloud_sync][cloud_perte]") {
    // A profile linked to the wrong profile of the cloud, then to the right one again.
    constexpr std::string_view WrongKey = "account-1-0100000000001000";
    TemporarySave save;
    TemporarySave other;
    FakeCloud cloud;
    SyncManager manager{Options(save), cloud, cloud};
    save.Write("a.bin", "50 hours");
    REQUIRE(manager.RecordSave(SaveKey, save.Save()) == Status::Success);
    other.Write("a.bin", "10 hours");
    REQUIRE(manager.RecordSave(WrongKey, other.Save()) == Status::Success);

    auto plan = manager.PrepareLaunch(WrongKey, save.Save());
    REQUIRE(plan.action == LaunchAction::Conflict);
    const auto wrong =
        *std::ranges::find_if(plan.versions, [&](const Hash& id) { return id != plan.local; });
    REQUIRE(manager.Choose(WrongKey, save.Save(), wrong, plan.versions).local == Status::Success);
    REQUIRE(save.Read("a.bin") == "10 hours");

    plan = manager.PrepareLaunch(SaveKey, save.Save());
    REQUIRE(plan.action == LaunchAction::Conflict);
    const auto right =
        *std::ranges::find_if(plan.versions, [&](const Hash& id) { return id != plan.local; });
    REQUIRE(manager.Choose(SaveKey, save.Save(), right, plan.versions).local == Status::Success);
    REQUIRE(save.Read("a.bin") == "50 hours");
}

TEST_CASE("CloudSync: starting again from nothing offline does not replace the progress",
          "[cloud_sync][cloud_perte]") {
    TemporarySave save;
    FakeCloud cloud;
    SyncManager manager{Options(save), cloud, cloud};
    save.Write("a.bin", "50 hours");
    REQUIRE(manager.RecordSave(SaveKey, save.Save()) == Status::Success);
    REQUIRE(manager.WaitForUploads(Timeout));
    fs::remove_all(save.Save());
    SetFailure(cloud, true);
    REQUIRE(manager.PrepareLaunch(SaveKey, save.Save()).action == LaunchAction::OfferRestore);

    // The user starts without it.
    {
        const auto session = manager.OpenSave(SaveKey, save.Save());
        PlayWrite(save, *session, "a.bin", "5 minutes");
    }
    REQUIRE(manager.CloseSaves() == Status::Success);
    SetFailure(cloud, false);
    REQUIRE(manager.WaitForUploads(Timeout));
    REQUIRE(manager.PrepareLaunch(SaveKey, save.Save()).action == LaunchAction::Conflict);
}

TEST_CASE("CloudSync: a former save directory that receives the latest save asks nothing",
          "[cloud_sync]") {
    // The saves were moved to another disk, then back, and the emulator copied them itself.
    TemporarySave former;
    TemporarySave moved;
    FakeCloud cloud;
    SyncManager manager{Options(former), cloud, cloud};
    former.Write("a.bin", "1 hour");
    REQUIRE(manager.RecordSave(SaveKey, former.Save()) == Status::Success);
    moved.Write("a.bin", "1 hour");
    REQUIRE(manager.RecordSave(SaveKey, moved.Save()) == Status::Unchanged);
    for (const auto* text : {"20 hours", "50 hours"}) {
        moved.Write("a.bin", text);
        REQUIRE(manager.RecordSave(SaveKey, moved.Save()) == Status::Success);
    }

    former.Write("a.bin", "50 hours");
    REQUIRE(manager.PrepareLaunch(SaveKey, former.Save()).action == LaunchAction::Play);
    REQUIRE(manager.WaitForUploads(Timeout));
    REQUIRE(CloudHistory(cloud, "a.bin").size() == 3);
}

TEST_CASE("CloudSync: a new save started without any comparison does not replace the progress",
          "[cloud_sync][cloud_perte]") {
    // Started from the emulated HOME menu: PrepareLaunch is not called.
    const bool recorded_empty = GENERATE(false, true);
    INFO("Seen empty by RecordSave: " << recorded_empty);
    TemporarySave save;
    FakeCloud cloud;
    SyncManager manager{Options(save), cloud, cloud};
    save.Write("a.bin", "50 hours");
    REQUIRE(manager.RecordSave(SaveKey, save.Save()) == Status::Success);
    fs::remove_all(save.Save());
    if (recorded_empty) {
        // Cloud Sync starts, then stops before the game does.
        REQUIRE(manager.RecordSave(SaveKey, save.Save()) == Status::EmptySave);
        save.Write("a.bin", "5 minutes");
    } else {
        // Written by the emulator when it creates the save.
        save.Write(".yuzu_save_size", "size");
        const auto session = manager.OpenSave(SaveKey, save.Save());
        PlayWrite(save, *session, "a.bin", "5 minutes");
    }
    REQUIRE(manager.CloseSaves() == Status::Success);
    REQUIRE(manager.PrepareLaunch(SaveKey, save.Save()).action == LaunchAction::Conflict);
}

TEST_CASE("CloudSync: a game that erases its own save continues it", "[cloud_sync]") {
    TemporarySave save;
    FakeCloud cloud;
    SyncManager manager{Options(save), cloud, cloud};
    save.Write("a.bin", "50 hours");
    REQUIRE(manager.RecordSave(SaveKey, save.Save()) == Status::Success);
    {
        const auto session = manager.OpenSave(SaveKey, save.Save());
        fs::remove(save.Save() / "a.bin");
        // Opened again by the same game: still the choice of the player.
        const auto again = manager.OpenSave(SaveKey, save.Save());
        PlayWrite(save, *again, "a.bin", "new game");
    }
    REQUIRE(manager.CloseSaves() == Status::Success);
    REQUIRE(manager.PrepareLaunch(SaveKey, save.Save()).action == LaunchAction::Play);
}

TEST_CASE("CloudSync: the same save recorded by two computers asks nothing", "[cloud_sync]") {
    // The data of the emulator was copied by hand before connecting the second computer.
    TemporarySave first;
    TemporarySave second;
    FakeCloud cloud;
    auto options = Options(second);
    options.device = "pc2";
    SyncManager one{Options(first), cloud, cloud};
    SyncManager two{options, cloud, cloud};
    first.Write("a.bin", "50 hours");
    second.Write("a.bin", "50 hours");
    REQUIRE(one.RecordSave(SaveKey, first.Save()) == Status::Success);
    REQUIRE(two.RecordSave(SaveKey, second.Save()) == Status::Success);
    REQUIRE(one.WaitForUploads(Timeout));
    REQUIRE(two.WaitForUploads(Timeout));

    SECTION("Nothing else") {
        for (int i = 0; i < 2; ++i) {
            REQUIRE(two.PrepareLaunch(SaveKey, second.Save()).action == LaunchAction::Play);
            REQUIRE(two.WaitForUploads(Timeout));
            REQUIRE(one.PrepareLaunch(SaveKey, first.Save()).action == LaunchAction::Play);
            REQUIRE(one.WaitForUploads(Timeout));
        }
        // Progress is then followed as usual.
        first.Write("a.bin", "60 hours");
        REQUIRE(one.RecordSave(SaveKey, first.Save()) == Status::Success);
        REQUIRE(one.WaitForUploads(Timeout));
        REQUIRE(two.PrepareLaunch(SaveKey, second.Save()).action == LaunchAction::Update);
    }
    SECTION("One of them went on") {
        first.Write("a.bin", "60 hours");
        REQUIRE(one.RecordSave(SaveKey, first.Save()) == Status::Success);
        REQUIRE(one.WaitForUploads(Timeout));
        // Its progress continues what the other one has.
        const auto plan = two.PrepareLaunch(SaveKey, second.Save());
        REQUIRE(plan.action == LaunchAction::Update);
        REQUIRE(plan.versions.size() == 1);
        REQUIRE(two.Update(SaveKey, second.Save(), plan.versions.front()).local == Status::Success);
        REQUIRE(second.Read("a.bin") == "60 hours");
        REQUIRE(two.PrepareLaunch(SaveKey, second.Save()).action == LaunchAction::Play);
    }
    SECTION("One of them went back to it on purpose") {
        // Never taken for something old: it is offered to the others.
        first.Write("a.bin", "60 hours");
        second.Write("a.bin", "60 hours");
        const auto played = one.PrepareLaunch(SaveKey, first.Save());
        REQUIRE(played.action == LaunchAction::Play);
        REQUIRE(two.PrepareLaunch(SaveKey, second.Save()).action == LaunchAction::Play);
        const VersionStore store{Options(first).root / "store", Options(first).cloud_folder};
        const auto versions = store.ListVersions(SaveKey);
        const auto old = std::ranges::find_if(versions, [&](const Hash& id) {
            return store.LoadVersion(SaveKey, id)->parents.empty();
        });
        REQUIRE(old != versions.end());
        REQUIRE(one.Choose(SaveKey, first.Save(), *old, {}).local == Status::Success);
        REQUIRE(first.Read("a.bin") == "50 hours");
        REQUIRE(one.WaitForUploads(Timeout));
        REQUIRE(two.PrepareLaunch(SaveKey, second.Save()).action == LaunchAction::Update);
    }
    SECTION("It keeps its date") {
        // Launching a game is not progress: it must not look more recent than what others played.
        std::this_thread::sleep_for(1100ms);
        const VersionStore store{options.root / "store", options.cloud_folder};
        const auto date = [&] {
            std::optional<Hash> head;
            REQUIRE(store.GetHead(SaveKey, second.Save(), &head) == Status::Success);
            return store.LoadVersion(SaveKey, *head)->created;
        };
        const auto played = date();
        REQUIRE(two.PrepareLaunch(SaveKey, second.Save()).action == LaunchAction::Play);
        REQUIRE(store.ListVersions(SaveKey).size() == 1);
        REQUIRE(date() == played);
    }
    SECTION("A third one has it too") {
        REQUIRE(two.PrepareLaunch(SaveKey, second.Save()).action == LaunchAction::Play);
        REQUIRE(two.WaitForUploads(Timeout));
        TemporarySave third;
        auto others = Options(third);
        others.device = "pc3";
        SyncManager three{others, cloud, cloud};
        third.Write("a.bin", "50 hours");
        REQUIRE(three.RecordSave(SaveKey, third.Save()) == Status::Success);
        REQUIRE(three.WaitForUploads(Timeout));
        REQUIRE(one.PrepareLaunch(SaveKey, first.Save()).action == LaunchAction::Play);
        REQUIRE(one.WaitForUploads(Timeout));
        REQUIRE(three.PrepareLaunch(SaveKey, third.Save()).action == LaunchAction::Play);
        REQUIRE(three.WaitForUploads(Timeout));
        REQUIRE(two.PrepareLaunch(SaveKey, second.Save()).action == LaunchAction::Play);
    }
    SECTION("A new computer has nothing yet") {
        TemporarySave third;
        auto others = Options(third);
        others.device = "pc3";
        SyncManager three{others, cloud, cloud};
        const auto plan = three.PrepareLaunch(SaveKey, third.Save());
        REQUIRE(plan.action == LaunchAction::OfferRestore);
        REQUIRE(plan.versions.size() == 1);
        REQUIRE(three.Update(SaveKey, third.Save(), plan.versions.front()).local ==
                Status::Success);
        REQUIRE(third.Read("a.bin") == "50 hours");
        // Played at once: what the others recorded is older.
        third.Write("a.bin", "60 hours");
        REQUIRE(three.PrepareLaunch(SaveKey, third.Save()).action == LaunchAction::Play);
        REQUIRE(three.WaitForUploads(Timeout));
        REQUIRE(two.PrepareLaunch(SaveKey, second.Save()).action == LaunchAction::Update);
    }
    SECTION("Both settle a conflict the same way at once") {
        first.Write("a.bin", "60 hours");
        second.Write("a.bin", "55 hours");
        REQUIRE(one.RecordSave(SaveKey, first.Save()) == Status::Success);
        REQUIRE(two.RecordSave(SaveKey, second.Save()) == Status::Success);
        REQUIRE(one.WaitForUploads(Timeout));
        REQUIRE(two.WaitForUploads(Timeout));
        const auto mine = one.PrepareLaunch(SaveKey, first.Save());
        const auto theirs = two.PrepareLaunch(SaveKey, second.Save());
        REQUIRE(mine.action == LaunchAction::Conflict);
        REQUIRE(theirs.action == LaunchAction::Conflict);
        const auto chosen = *mine.local;
        const auto other = *theirs.local;
        // Dates are part of a version: these are two choices, not twice the same one.
        REQUIRE(one.Choose(SaveKey, first.Save(), chosen, {other}).local == Status::Success);
        std::this_thread::sleep_for(1100ms);
        REQUIRE(two.Choose(SaveKey, second.Save(), chosen, {other}).local == Status::Success);
        REQUIRE(one.WaitForUploads(Timeout));
        REQUIRE(two.WaitForUploads(Timeout));
        REQUIRE(one.PrepareLaunch(SaveKey, first.Save()).action == LaunchAction::Play);
        first.Write("a.bin", "70 hours");
        REQUIRE(one.PrepareLaunch(SaveKey, first.Save()).action == LaunchAction::Play);
        REQUIRE(one.WaitForUploads(Timeout));
        const auto plan = two.PrepareLaunch(SaveKey, second.Save());
        REQUIRE(plan.action == LaunchAction::Update);
        REQUIRE(plan.versions.size() == 1);
    }
    SECTION("A third one is behind both") {
        TemporarySave third;
        auto others = Options(third);
        others.device = "pc3";
        SyncManager three{others, cloud, cloud};
        const auto start = three.PrepareLaunch(SaveKey, third.Save());
        REQUIRE(three.Update(SaveKey, third.Save(), start.versions.at(0)).local == Status::Success);
        first.Write("a.bin", "60 hours");
        second.Write("a.bin", "60 hours");
        REQUIRE(one.RecordSave(SaveKey, first.Save()) == Status::Success);
        REQUIRE(two.RecordSave(SaveKey, second.Save()) == Status::Success);
        REQUIRE(one.WaitForUploads(Timeout));
        REQUIRE(two.WaitForUploads(Timeout));
        const auto plan = three.PrepareLaunch(SaveKey, third.Save());
        REQUIRE(plan.action == LaunchAction::Update);
        REQUIRE(plan.versions.size() == 1);
    }
    SECTION("A third one has its own progress") {
        TemporarySave third;
        auto others = Options(third);
        others.device = "pc3";
        SyncManager three{others, cloud, cloud};
        third.Write("a.bin", "20 hours");
        REQUIRE(three.RecordSave(SaveKey, third.Save()) == Status::Success);
        REQUIRE(three.WaitForUploads(Timeout));
        const auto plan = two.PrepareLaunch(SaveKey, second.Save());
        REQUIRE(plan.action == LaunchAction::Conflict);
        REQUIRE(plan.versions.size() == 2);
    }
}

TEST_CASE("CloudSync: a settled conflict stays settled", "[cloud_sync][cloud_perte]") {
    FakeCloud cloud;
    TemporarySave first;
    TemporarySave second;
    TemporarySave third;
    const auto options = [](const TemporarySave& save, std::string device) {
        auto result = Options(save);
        result.device = std::move(device);
        return result;
    };
    SyncManager one{options(first, "pc1"), cloud, cloud};
    // Only tries again when it is told to: the others must not see half of what it sends.
    auto patient = options(second, "pc2");
    patient.first_retry = patient.last_retry = Never;
    SyncManager two{patient, cloud, cloud};
    SyncManager three{options(third, "pc3"), cloud, cloud};
    const auto play = [](SyncManager& manager, const TemporarySave& save, std::string_view data) {
        save.Write("a.bin", data);
        REQUIRE(manager.RecordSave(SaveKey, save.Save()) == Status::Success);
        REQUIRE(manager.WaitForUploads(Timeout));
    };
    const auto connect = [&cloud](bool connected) {
        std::scoped_lock lock{cloud.mutex};
        cloud.calls_before_failure = connected ? -1 : 0;
    };
    const auto choose = [](SyncManager& manager, const TemporarySave& save, std::string_view data) {
        const auto plan = manager.PrepareLaunch(SaveKey, save.Save());
        REQUIRE(plan.action == LaunchAction::Conflict);
        std::vector<VersionInfo> history;
        REQUIRE(manager.GetHistory(SaveKey, &history, nullptr, save.Save()) ==
                CloudStatus::Success);
        const VersionStore store{save.root / "sync" / "store", "cloud"};
        const auto digest = HashBytes(data);
        const auto chosen = std::ranges::find_if(plan.versions, [&](const Hash& id) {
            return store.LoadVersion(SaveKey, id)->contents.files.at(0).digest.hash == digest;
        });
        REQUIRE(chosen != plan.versions.end());
        auto replaced = plan.versions;
        std::erase(replaced, *chosen);
        replaced.append_range(plan.twins);
        REQUIRE(manager.Choose(SaveKey, save.Save(), *chosen, replaced).local == Status::Success);
        REQUIRE(manager.WaitForUploads(Timeout));
        REQUIRE(save.Read("a.bin") == data);
    };

    SECTION("Even without the network") {
        play(one, first, "20 hours");
        play(two, second, "30 hours");
        const bool exported = GENERATE(false, true);
        if (exported) {
            // The other save is then complete on this computer.
            const auto plan = two.PrepareLaunch(SaveKey, second.Save());
            for (const auto& id : plan.versions) {
                if (id != plan.local) {
                    REQUIRE(two.Export(SaveKey, id, second.root / "copy").local == Status::Success);
                }
            }
        }
        choose(one, first, "30 hours");
        REQUIRE(two.PrepareLaunch(SaveKey, second.Save()).action == LaunchAction::Play);
        connect(false);
        REQUIRE(two.PrepareLaunch(SaveKey, second.Save()).action == LaunchAction::CloudUnavailable);
        second.Write("a.bin", "31 hours");
        REQUIRE(two.RecordSave(SaveKey, second.Save()) == Status::Success);
        connect(true);
        two.RetryUploads();
        REQUIRE(two.WaitForUploads(Timeout));
        REQUIRE(two.PrepareLaunch(SaveKey, second.Save()).action == LaunchAction::Play);
        REQUIRE(one.PrepareLaunch(SaveKey, first.Save()).action == LaunchAction::Update);
    }
    SECTION("Even when two computers settled another one toward the same save") {
        TemporarySave fourth;
        SyncManager four{options(fourth, "pc4"), cloud, cloud};
        play(one, first, "30 hours");
        play(two, second, "30 hours");
        play(three, third, "10 hours");
        // Neither of them sees what the other one settles.
        REQUIRE(one.PrepareLaunch(SaveKey, first.Save()).action == LaunchAction::Conflict);
        connect(false);
        second.Write("a.bin", "12 hours");
        REQUIRE(two.RecordSave(SaveKey, second.Save()) == Status::Success);
        second.Write("a.bin", "30 hours");
        REQUIRE(two.RecordSave(SaveKey, second.Save()) == Status::Success);
        REQUIRE(Eventually([&two] {
            const auto state = two.GetState();
            return !state.checking && state.cloud == CloudStatus::Unavailable;
        }));
        connect(true);
        choose(one, first, "30 hours");
        two.RetryUploads();
        REQUIRE(two.WaitForUploads(Timeout));
        play(four, fourth, "40 hours");
        const bool mine = GENERATE(false, true);
        choose(four, fourth, mine ? "40 hours" : "30 hours");
        REQUIRE(four.PrepareLaunch(SaveKey, fourth.Save()).action == LaunchAction::Play);
        for (const auto& [manager, save] : {std::pair{&one, &first}, std::pair{&two, &second}}) {
            REQUIRE(manager->PrepareLaunch(SaveKey, save->Save()).action ==
                    (mine ? LaunchAction::Update : LaunchAction::Play));
        }
    }
}

TEST_CASE("CloudSync: a save made of files already here is kept after an update",
          "[cloud_sync][cloud_perte]") {
    FakeCloud cloud;
    TemporarySave first;
    TemporarySave second;
    Hash newest;
    {
        SyncManager one{Options(first), cloud, cloud};
        for (const auto* data : {"10 hours", "20 hours"}) {
            first.Write("a.bin", data);
            REQUIRE(one.RecordSave(SaveKey, first.Save()) == Status::Success);
            REQUIRE(one.WaitForUploads(Timeout));
        }
        {
            // The other computer goes back to what this one had before.
            SyncManager two{Options(second), cloud, cloud};
            const auto start = two.PrepareLaunch(SaveKey, second.Save());
            REQUIRE(two.Update(SaveKey, second.Save(), start.versions.at(0)).local ==
                    Status::Success);
            second.Write("a.bin", "10 hours");
            REQUIRE(two.RecordSave(SaveKey, second.Save()) == Status::Success);
            REQUIRE(two.WaitForUploads(Timeout));
        }
        const auto plan = one.PrepareLaunch(SaveKey, first.Save());
        REQUIRE(plan.action == LaunchAction::Update);
        newest = plan.versions.at(0);
        REQUIRE(one.Update(SaveKey, first.Save(), newest).local == Status::Success);
        REQUIRE(one.WaitForUploads(Timeout));
    }
    cloud.calls_before_failure = 0;
    SyncManager one{Options(first), cloud, cloud};
    std::vector<VersionInfo> history;
    REQUIRE(one.GetHistory(SaveKey, &history, nullptr, first.Save()) == CloudStatus::Unavailable);
    REQUIRE(history.size() == 3);
    REQUIRE(history.front().id == newest);
    REQUIRE(history.front().current);
    REQUIRE(history.front().in_cloud);
    REQUIRE(history.front().on_this_computer);
}

TEST_CASE("CloudSync: what the cloud loses during an upload is sent again",
          "[cloud_sync][cloud_perte]") {
    /// Waits before it accepts some objects.
    struct SlowCloud final : CloudProvider {
        CloudStatus Put(std::string_view name, std::string_view data) override {
            if (name.starts_with(slow)) {
                waiting = true;
                while (held) {
                    std::this_thread::sleep_for(1ms);
                }
            }
            return cloud.Put(name, data);
        }
        CloudStatus Get(std::string_view name, std::uint64_t max_size, std::string* data) override {
            return cloud.Get(name, max_size, data);
        }
        CloudStatus List(std::string_view directory, std::vector<std::string>* names) override {
            return cloud.List(directory, names);
        }
        FakeCloud cloud;
        std::string slow;
        std::atomic<bool> held{};
        std::atomic<bool> waiting{};
    } cloud;
    cloud.slow = GENERATE("blobs/", "saves/");
    TemporarySave save;
    save.Write("a.bin", "10 hours");
    save.Write("b.bin", "settings");
    SyncManager manager{Options(save), cloud, cloud.cloud};
    REQUIRE(manager.RecordSave(SaveKey, save.Save()) == Status::Success);
    REQUIRE(manager.WaitForUploads(Timeout));
    cloud.waiting = false;
    cloud.held = true;
    save.Write("a.bin", "20 hours");
    const auto recorded = manager.RecordSave(SaveKey, save.Save());
    const bool waited = Eventually([&] { return cloud.waiting.load(); });
    {
        std::scoped_lock lock{cloud.cloud.mutex};
        cloud.cloud.objects.clear();
    }
    const auto action = manager.PrepareLaunch(SaveKey, save.Save()).action;
    cloud.held = false;
    REQUIRE(recorded == Status::Success);
    REQUIRE(waited);
    REQUIRE(action == LaunchAction::Play);
    REQUIRE(manager.WaitForUploads(Timeout));
    REQUIRE(manager.GetState().local == Status::Success);
    for (const auto* data : {"10 hours", "20 hours", "settings"}) {
        const auto name = std::format("blobs/{}", *HashBytes(data));
        std::scoped_lock lock{cloud.cloud.mutex};
        REQUIRE(cloud.cloud.objects.contains(name));
    }
}

TEST_CASE("CloudSync: files the cloud lost are sent again by who still has them",
          "[cloud_sync][cloud_perte]") {
    FakeCloud cloud;
    TemporarySave first;
    TemporarySave second;
    const auto connect = [&cloud](bool connected) {
        std::scoped_lock lock{cloud.mutex};
        cloud.calls_before_failure = connected ? -1 : 0;
    };
    {
        // More advanced, with the same files in the end.
        SyncManager two{Options(second), cloud, cloud};
        for (const auto* data : {"10 hours", "20 hours"}) {
            second.Write("a.bin", data);
            second.Write("b.bin", "settings");
            REQUIRE(two.RecordSave(SaveKey, second.Save()) == Status::Success);
            REQUIRE(two.WaitForUploads(Timeout));
        }
    }
    const auto blob = std::format("blobs/{}", *HashBytes("settings"));
    connect(false);
    // The upload only starts again when asked to.
    auto options = Options(first);
    options.first_retry = options.last_retry = std::chrono::hours{1};
    SyncManager one{options, cloud, cloud};
    first.Write("b.bin", "settings");
    SECTION("When the save is the same") {
        first.Write("a.bin", "20 hours");
    }
    SECTION("When only some files are here") {
        first.Write("a.bin", "5 hours");
    }
    REQUIRE(one.RecordSave(SaveKey, first.Save()) == Status::Success);
    REQUIRE(Eventually([&] { return one.GetState().cloud == CloudStatus::Unavailable; }));
    {
        std::scoped_lock lock{cloud.mutex};
        REQUIRE(cloud.objects.erase(blob) == 1);
        cloud.calls_before_failure = -1;
    }
    const auto plan = one.PrepareLaunch(SaveKey, first.Save());
    if (plan.action != LaunchAction::Play) {
        REQUIRE(plan.action == LaunchAction::Conflict);
        const auto other =
            std::ranges::find_if(plan.versions, [&](const Hash& id) { return id != *plan.local; });
        REQUIRE(other != plan.versions.end());
        REQUIRE(one.Choose(SaveKey, first.Save(), *other, {*plan.local}).local == Status::Success);
    }
    one.RetryUploads();
    REQUIRE(one.WaitForUploads(Timeout));
    std::scoped_lock lock{cloud.mutex};
    REQUIRE(cloud.objects.contains(blob));
}

TEST_CASE("CloudSync: the wrong folder does not make the history forget the right one",
          "[cloud_sync][cloud_perte]") {
    FakeCloud cloud;
    TemporarySave first;
    TemporarySave second;
    std::atomic<bool> right_folder{true};
    auto options = Options(first);
    options.check_folder = [&right_folder](bool) {
        return right_folder ? CloudStatus::Success : CloudStatus::NotFound;
    };
    SyncManager one{options, cloud, cloud};
    first.Write("a.bin", "20 hours");
    REQUIRE(one.RecordSave(SaveKey, first.Save()) == Status::Success);
    REQUIRE(one.WaitForUploads(Timeout));
    {
        SyncManager two{Options(second), cloud, cloud};
        const auto plan = two.PrepareLaunch(SaveKey, second.Save());
        REQUIRE(two.Update(SaveKey, second.Save(), plan.versions.at(0)).local == Status::Success);
        second.Write("a.bin", "30 hours");
        REQUIRE(two.RecordSave(SaveKey, second.Save()) == Status::Success);
        REQUIRE(two.WaitForUploads(Timeout));
    }
    std::vector<VersionInfo> history;
    REQUIRE(one.GetHistory(SaveKey, &history, nullptr, first.Save()) == CloudStatus::Success);
    REQUIRE(history.size() == 2);
    const auto newest = history.front().id;
    {
        std::scoped_lock lock{cloud.mutex};
        cloud.objects.clear();
        cloud.order.clear();
    }
    right_folder = false;
    for (int i = 0; i < 2; ++i) {
        REQUIRE(one.GetHistory(SaveKey, &history, nullptr, first.Save()) == CloudStatus::NotFound);
        REQUIRE(history.size() == 2);
        REQUIRE(history.front().id == newest);
        REQUIRE(history.front().latest);
    }
}

TEST_CASE("CloudSync: the history does not forget the cloud when it stops answering",
          "[cloud_sync][cloud_perte]") {
    FakeCloud cloud;
    TemporarySave first;
    TemporarySave second;
    auto others = Options(second);
    others.device = "pc2";
    auto one = std::make_unique<SyncManager>(Options(first), cloud, cloud);
    SyncManager two{others, cloud, cloud};
    const auto connect = [&cloud](bool connected) {
        std::scoped_lock lock{cloud.mutex};
        cloud.calls_before_failure = connected ? -1 : 0;
    };
    std::vector<VersionInfo> history;
    first.Write("a.bin", "20 hours");
    REQUIRE(one->RecordSave(SaveKey, first.Save()) == Status::Success);
    REQUIRE(one->WaitForUploads(Timeout));

    SECTION("The current version is always there") {
        // The other computer keeps the save of this one: only its description is received.
        second.Write("a.bin", "10 hours");
        REQUIRE(two.RecordSave(SaveKey, second.Save()) == Status::Success);
        REQUIRE(two.WaitForUploads(Timeout));
        const auto plan = two.PrepareLaunch(SaveKey, second.Save());
        REQUIRE(plan.action == LaunchAction::Conflict);
        const auto mine = *plan.local;
        const auto theirs =
            std::ranges::find_if(plan.versions, [&](const Hash& id) { return id != mine; });
        REQUIRE(theirs != plan.versions.end());
        REQUIRE(two.Choose(SaveKey, second.Save(), *theirs, {mine}).local == Status::Success);
        REQUIRE(two.WaitForUploads(Timeout));
        REQUIRE(one->PrepareLaunch(SaveKey, first.Save()).action == LaunchAction::Play);
        REQUIRE(one->WaitForUploads(Timeout));
        connect(false);
        if (GENERATE(false, true)) {
            one.reset();
            one = std::make_unique<SyncManager>(Options(first), cloud, cloud);
        }
        if (GENERATE(false, true)) {
            // Older versions of Eden only kept its description.
            VersionStore store{Options(first).root / "store", Options(first).cloud_folder};
            std::optional<Hash> head;
            REQUIRE(store.GetHead(SaveKey, first.Save(), &head) == Status::Success);
            fs::rename(Options(first).root / "store" / "saves" / SaveKey / "versions" / *head,
                       first.root / "held");
        }
        if (GENERATE(false, true)) {
            REQUIRE(one->RecordSave(SaveKey, first.Save()) == Status::Unchanged);
        } else {
            REQUIRE(one->PrepareLaunch(SaveKey, first.Save()).action ==
                    LaunchAction::CloudUnavailable);
        }
        REQUIRE(one->GetHistory(SaveKey, &history, nullptr, first.Save()) ==
                CloudStatus::Unavailable);
        const auto current = std::ranges::find_if(history, &VersionInfo::current);
        REQUIRE(current != history.end());
        REQUIRE(current->in_cloud);
        REQUIRE(current->on_this_computer);
        TemporarySave copy;
        REQUIRE(one->Export(SaveKey, current->id, copy.Save()).local == Status::Success);
        REQUIRE(copy.Read("a.bin") == "20 hours");
    }
    SECTION("What another computer sent is still replaced") {
        const auto start = two.PrepareLaunch(SaveKey, second.Save());
        REQUIRE(two.Update(SaveKey, second.Save(), start.versions.at(0)).local == Status::Success);
        second.Write("a.bin", "30 hours");
        REQUIRE(two.RecordSave(SaveKey, second.Save()) == Status::Success);
        REQUIRE(two.WaitForUploads(Timeout));
        first.Write("a.bin", "21 hours");
        REQUIRE(one->RecordSave(SaveKey, first.Save()) == Status::Success);
        REQUIRE(one->WaitForUploads(Timeout));
        REQUIRE(one->GetHistory(SaveKey, &history, nullptr, first.Save()) == CloudStatus::Success);
        const auto count = history.size();
        const auto chosen = history.back().id;
        connect(false);
        // As many times as the user hesitates.
        for (int i = 0; i < 3; ++i) {
            REQUIRE(one->GetHistory(SaveKey, &history, nullptr, first.Save()) ==
                    CloudStatus::Unavailable);
            REQUIRE(history.size() == count);
        }
        std::vector<Hash> replaced;
        for (const auto& version : history) {
            if (version.latest && version.id != chosen) {
                replaced.push_back(version.id);
            }
        }
        REQUIRE(replaced.size() == 2);
        REQUIRE(one->Choose(SaveKey, first.Save(), chosen, replaced).local == Status::Success);
        connect(true);
        one->RetryUploads();
        REQUIRE(one->WaitForUploads(Timeout));
        REQUIRE(one->PrepareLaunch(SaveKey, first.Save()).action == LaunchAction::Play);
        REQUIRE(two.PrepareLaunch(SaveKey, second.Save()).action == LaunchAction::Update);
    }
}

TEST_CASE("CloudSync: a choice made while another computer is sending hides nothing",
          "[cloud_sync][cloud_perte]") {
    FakeCloud cloud;
    TemporarySave first;
    TemporarySave second;
    TemporarySave third;
    auto patient = Options(second);
    patient.device = "pc2";
    patient.first_retry = patient.last_retry = Never;
    auto others = Options(third);
    others.device = "pc3";
    SyncManager one{Options(first), cloud, cloud};
    SyncManager two{patient, cloud, cloud};
    SyncManager three{others, cloud, cloud};
    const auto connect = [&cloud](int calls) {
        std::scoped_lock lock{cloud.mutex};
        cloud.calls_before_failure = calls;
    };
    const auto attempted = [&two] { return !two.GetState().checking; };
    first.Write("a.bin", "30 hours");
    REQUIRE(one.RecordSave(SaveKey, first.Save()) == Status::Success);
    third.Write("a.bin", "10 hours");
    REQUIRE(three.RecordSave(SaveKey, third.Save()) == Status::Success);
    REQUIRE(one.WaitForUploads(Timeout));
    REQUIRE(three.WaitForUploads(Timeout));
    second.Write("a.bin", "30 hours");
    REQUIRE(two.RecordSave(SaveKey, second.Save()) == Status::Success);
    REQUIRE(two.WaitForUploads(Timeout));
    connect(0);
    for (const auto data : {"12 hours", "31 hours"}) {
        second.Write("a.bin", data);
        REQUIRE(two.RecordSave(SaveKey, second.Save()) == Status::Success);
    }
    REQUIRE(Eventually(attempted));

    // The network goes away in the middle.
    connect(GENERATE(range(0, 8)));
    two.RetryUploads();
    REQUIRE(Eventually(attempted));
    connect(-1);
    const auto plan = one.PrepareLaunch(SaveKey, first.Save());
    REQUIRE(plan.action == LaunchAction::Conflict);
    std::optional<Hash> small;
    REQUIRE(VersionStore{third.root / "sync" / "store", "cloud"}.GetHead(
                SaveKey, third.Save(), &small) == Status::Success);
    const bool seen =
        std::ranges::contains(CloudHistory(cloud, "a.bin"), std::string_view{"31 hours"});
    auto replaced = plan.versions;
    REQUIRE(std::erase(replaced, *small) == 1);
    replaced.append_range(plan.twins);
    REQUIRE(one.Choose(SaveKey, first.Save(), *small, replaced).local == Status::Success);
    REQUIRE(one.WaitForUploads(Timeout));

    two.RetryUploads();
    REQUIRE(two.WaitForUploads(Timeout));
    // Dropped if it was seen, and asked about otherwise.
    REQUIRE(two.PrepareLaunch(SaveKey, second.Save()).action ==
            (seen ? LaunchAction::Update : LaunchAction::Conflict));
    REQUIRE(second.Read("a.bin") == "31 hours");
    const auto history = CloudHistory(cloud, "a.bin");
    for (const std::string_view data : {"10 hours", "12 hours", "30 hours", "31 hours"}) {
        REQUIRE(std::ranges::contains(history, data));
    }
}

TEST_CASE("CloudSync: a save dropped by a choice is only out of date",
          "[cloud_sync][cloud_perte]") {
    // Which of two identical versions comes first depends on their identifiers.
    const auto number = std::to_string(GENERATE(range(0, 12)));
    FakeCloud cloud;
    std::array<TemporarySave, 4> saves;
    std::vector<std::unique_ptr<SyncManager>> managers;
    for (std::size_t i = 0; i < saves.size(); ++i) {
        auto options = Options(saves[i]);
        options.device = "pc" + std::to_string(i);
        managers.push_back(std::make_unique<SyncManager>(options, cloud, cloud));
    }
    std::array<Hash, 4> versions;
    for (std::size_t i = 0; i < 3; ++i) {
        saves[i].Write("a.bin", std::to_string(i) + " hours " + number);
        REQUIRE(managers[i]->RecordSave(SaveKey, saves[i].Save()) == Status::Success);
        REQUIRE(managers[i]->WaitForUploads(Timeout));
        std::optional<Hash> head;
        const VersionStore store{saves[i].root / "sync" / "store", "cloud"};
        REQUIRE(store.GetHead(SaveKey, saves[i].Save(), &head) == Status::Success);
        versions[i] = head.value();
    }
    // Two computers choose the first save at the same time, each against another one.
    REQUIRE(managers[3]->PrepareLaunch(SaveKey, saves[3].Save()).action == LaunchAction::Conflict);
    REQUIRE(managers[0]->PrepareLaunch(SaveKey, saves[0].Save()).action == LaunchAction::Conflict);
    REQUIRE(managers[0]->Choose(SaveKey, saves[0].Save(), versions[0], {versions[1]}).local ==
            Status::Success);
    REQUIRE(managers[3]->Choose(SaveKey, saves[3].Save(), versions[0], {versions[2]}).local ==
            Status::Success);
    REQUIRE(managers[0]->WaitForUploads(Timeout));
    REQUIRE(managers[3]->WaitForUploads(Timeout));

    for (const std::size_t i : {1, 2}) {
        const auto plan = managers[i]->PrepareLaunch(SaveKey, saves[i].Save());
        REQUIRE(plan.action == LaunchAction::Update);
        REQUIRE(
            managers[i]->Update(SaveKey, saves[i].Save(), plan.versions.at(0), plan.twins).local ==
            Status::Success);
        REQUIRE(saves[i].Read("a.bin") == "0 hours " + number);
        REQUIRE(managers[i]->WaitForUploads(Timeout));
        REQUIRE(managers[i]->PrepareLaunch(SaveKey, saves[i].Save()).action == LaunchAction::Play);
    }
}

TEST_CASE("CloudSync: the trouble of a game does not delay the others",
          "[cloud_sync][cloud_perte]") {
    constexpr std::string_view OtherKey = "account-0-0100000000002000";
    TemporarySave broken;
    TemporarySave save;
    FakeCloud cloud;
    auto options = Options(save);
    options.last_retry = 1h;
    // Its receipts cannot be written.
    TemporarySave::WriteTo(options.root / "store" / "saves" / OtherKey / "sent", "");
    SyncManager manager{options, cloud, cloud};
    broken.Write("a.bin", "broken");
    REQUIRE(manager.RecordSave(OtherKey, broken.Save()) == Status::Success);
    // The attempts become rare.
    std::this_thread::sleep_for(3s);
    const auto sent = [&](std::string_view data) {
        return Eventually([&] {
            const auto history = CloudHistory(cloud, "a.bin");
            return std::ranges::contains(history, data);
        });
    };
    save.Write("a.bin", "50 hours");
    REQUIRE(manager.RecordSave(SaveKey, save.Save()) == Status::Success);
    REQUIRE(sent("50 hours"));
    std::this_thread::sleep_for(100ms);
    {
        std::scoped_lock lock{cloud.mutex};
        cloud.calls_before_failure = 0;
        cloud.fails_once = true;
    }
    save.Write("a.bin", "51 hours");
    const auto start = std::chrono::steady_clock::now();
    REQUIRE(manager.RecordSave(SaveKey, save.Save()) == Status::Success);
    REQUIRE(sent("51 hours"));
    REQUIRE(std::chrono::steady_clock::now() - start < 1s);
}

TEST_CASE("CloudSync: progress replaced by hand on one computer is not hidden",
          "[cloud_sync][cloud_perte]") {
    FakeCloud cloud;
    TemporarySave first;
    TemporarySave second;
    auto options = Options(second);
    options.device = "pc2";
    SyncManager one{Options(first), cloud, cloud};
    SyncManager two{options, cloud, cloud};
    const auto play = [](SyncManager& manager, const TemporarySave& save, std::string_view data) {
        save.Write("a.bin", data);
        REQUIRE(manager.RecordSave(SaveKey, save.Save()) == Status::Success);
        REQUIRE(manager.WaitForUploads(Timeout));
    };
    play(one, first, "10 hours");
    play(two, second, "10 hours");
    play(two, second, "15 hours");
    play(two, second, "10 hours");
    play(one, first, "20 hours");
    // Only the second computer went through the 15 hours: the 20 hours do not continue them.
    REQUIRE(two.PrepareLaunch(SaveKey, second.Save()).action == LaunchAction::Conflict);
    REQUIRE(one.PrepareLaunch(SaveKey, first.Save()).action == LaunchAction::Conflict);
}

TEST_CASE("CloudSync: a version without its receipt is not sent in a loop", "[cloud_sync]") {
    TemporarySave save;
    FakeCloud cloud;
    auto options = Options(save);
    options.last_retry = 1h;
    // A file where the directory of the receipts should be.
    TemporarySave::WriteTo(options.root / "store" / "saves" / SaveKey / "sent", "");
    SyncManager manager{options, cloud, cloud};
    save.Write("a.bin", "50 hours");
    REQUIRE(manager.RecordSave(SaveKey, save.Save()) == Status::Success);
    std::this_thread::sleep_for(1500ms);
    REQUIRE_FALSE(CloudHistory(cloud, "a.bin").empty());
    REQUIRE(manager.GetState().local != Status::Success);
    // 10 ms, 20 ms, 40 ms...: eight attempts at most, instead of a hundred.
    REQUIRE(CloudHistory(cloud, "a.bin").size() < 12);
}

TEST_CASE("CloudSync: any use of several computers", "[cloud_sync][cloud_perte]") {
    struct Computer {
        Computer(int number, FakeCloud& cloud)
            : options{Options(save)},
              manager{(options.device = "pc" + std::to_string(number), options), cloud, cloud} {}
        TemporarySave save;
        SyncOptions options;
        SyncManager manager;
    };
    const auto seed = GENERATE(range(0u, 24u));
    CAPTURE(seed);
    std::mt19937 random{seed};
    const auto pick = [&random](std::size_t count) { return random() % count; };
    FakeCloud cloud;
    int number = 0;
    int hours = 0;
    std::vector<std::unique_ptr<Computer>> computers;
    for (; number < 3; ++number) {
        computers.push_back(std::make_unique<Computer>(number, cloud));
    }
    // Everything is sent after each step: the cloud knows what every version went through.
    std::map<Hash, std::string> held;
    std::map<Hash, std::set<std::string>> passed;
    const auto study = [&] {
        std::scoped_lock lock{cloud.mutex};
        for (const auto& name : cloud.order) {
            if (const Hash id = name.substr(name.rfind('/') + 1);
                name.starts_with("saves/") && !held.contains(id)) {
                const auto version = ParseVersion(cloud.objects.find(name)->second);
                const auto& file = version->contents.files.at(0);
                held[id] = cloud.objects.find("blobs/" + file.digest.hash)->second;
                passed[id].insert(held[id]);
                for (const auto& parent : version->parents) {
                    passed[id].insert_range(passed.at(parent));
                }
            }
        }
    };
    // Everything that was played is in the past of the given versions themselves. That another
    // computer went through it with the same save is not enough: nobody would be told.
    const auto know_everything = [&](const std::vector<Hash>& versions) {
        std::set<std::string> known;
        for (const auto& id : versions) {
            known.insert_range(passed.at(id));
        }
        return std::ranges::all_of(held,
                                   [&](const auto& one) { return known.contains(one.second); });
    };
    // Everything that was played is in the past of the given saves, or of the same save elsewhere.
    const auto cover_everything = [&](const std::vector<std::string>& saves) {
        std::set<std::string> covered{saves.begin(), saves.end()};
        for (std::size_t before = 0; before != covered.size();) {
            before = covered.size();
            for (const auto& [id, save] : held) {
                if (covered.contains(save)) {
                    covered.insert_range(passed.at(id));
                }
            }
        }
        return std::ranges::all_of(held,
                                   [&](const auto& one) { return covered.contains(one.second); });
    };
    std::string story;
    for (int step = 0; step < 14; ++step) {
        auto& computer = *computers[pick(computers.size())];
        const auto directory = computer.save.Save();
        const bool empty = !std::filesystem::exists(directory / "a.bin");
        switch (pick(5)) {
        case 0:
            if (empty) {
                break;
            }
            // Copied by hand to another computer.
            {
                auto& other = *computers[pick(computers.size())];
                const auto save = computer.save.Read("a.bin");
                story += computer.options.device + " copied to " + other.options.device + "; ";
                other.save.Write("a.bin", save);
                static_cast<void>(other.manager.RecordSave(SaveKey, other.save.Save()));
                REQUIRE(other.manager.WaitForUploads(Timeout));
            }
            break;
        case 1:
            if (pick(3) == 0) {
                story += "new computer; ";
                computers[pick(computers.size())] = std::make_unique<Computer>(number++, cloud);
                break;
            }
            [[fallthrough]];
        default: {
            INFO(story << computer.options.device << " launches");
            study();
            const auto plan = computer.manager.PrepareLaunch(SaveKey, directory);
            REQUIRE(computer.manager.WaitForUploads(Timeout));
            study();
            std::vector<std::string> offered;
            for (const auto& id : plan.versions) {
                offered.push_back(held.at(id));
            }
            CAPTURE(offered);
            if (plan.action != LaunchAction::Play) {
                auto shown = plan.versions;
                shown.append_range(plan.twins);
                REQUIRE(know_everything(shown));
            }
            // Never a question between two identical saves.
            REQUIRE(std::set<std::string>{offered.begin(), offered.end()}.size() == offered.size());
            const auto mine = empty ? std::string{} : computer.save.Read("a.bin");
            switch (plan.action) {
            case LaunchAction::Play:
                // Nothing the user would not know about.
                REQUIRE(cover_everything({mine}));
                if (!empty) {
                    std::optional<Hash> head;
                    const VersionStore store{computer.options.root / "store",
                                             computer.options.cloud_folder};
                    REQUIRE(store.GetHead(SaveKey, directory, &head) == Status::Success);
                    REQUIRE(know_everything({head.value()}));
                }
                break;
            case LaunchAction::Update:
            case LaunchAction::OfferRestore:
                REQUIRE(offered.size() == 1);
                REQUIRE(offered.front() != mine);
                REQUIRE(cover_everything(offered));
                REQUIRE(
                    computer.manager.Update(SaveKey, directory, plan.versions.front(), plan.twins)
                        .local == Status::Success);
                REQUIRE(computer.save.Read("a.bin") == offered.front());
                break;
            case LaunchAction::Conflict: {
                REQUIRE(offered.size() > 1);
                REQUIRE(cover_everything(offered));
                const auto chosen = pick(offered.size());
                auto replaced = plan.versions;
                replaced.erase(replaced.begin() + static_cast<std::ptrdiff_t>(chosen));
                replaced.append_range(plan.twins);
                REQUIRE(computer.manager.Choose(SaveKey, directory, plan.versions[chosen], replaced)
                            .local == Status::Success);
                REQUIRE(computer.save.Read("a.bin") == offered[chosen]);
                break;
            }
            default:
                FAIL("unexpected action");
            }
            REQUIRE(computer.manager.WaitForUploads(Timeout));
            // Nothing is asked twice.
            REQUIRE(computer.manager.PrepareLaunch(SaveKey, directory).action ==
                    LaunchAction::Play);
            story += computer.options.device + " launched; ";
            if (pick(3) != 0) {
                computer.save.Write("a.bin", std::to_string(++hours) + " hours");
                static_cast<void>(computer.manager.RecordSave(SaveKey, directory));
                REQUIRE(computer.manager.WaitForUploads(Timeout));
                story += computer.options.device + " played " + std::to_string(hours) + "; ";
            }
        }
        }
        study();
        for (const auto& each : computers) {
            // What a computer follows is complete there, and in the cloud.
            const VersionStore store{each->options.root / "store", each->options.cloud_folder};
            std::optional<Hash> head;
            REQUIRE(store.GetHead(SaveKey, each->save.Save(), &head) == Status::Success);
            if (head) {
                CAPTURE(story);
                REQUIRE(std::ranges::contains(store.ListVersions(SaveKey), *head));
                REQUIRE(store.VerifyVersion(SaveKey, *head) == Status::Success);
                REQUIRE(store.HasReceipt(SaveKey, *head));
                REQUIRE(held.contains(*head));
            }
        }
    }
}

TEST_CASE("CloudSync: a brief failure after a long game is retried at once",
          "[cloud_sync][cloud_perte]") {
    /// The game saves again during each upload. In the end, one call fails.
    struct BusyCloud final : CloudProvider {
        CloudStatus Put(std::string_view name, std::string_view data) override {
            if (name.starts_with("saves/") && left > 0) {
                play(--left);
                if (left == 0) {
                    fail = true;
                }
            } else if (name.starts_with("blobs/") && fail.exchange(false)) {
                return CloudStatus::Unavailable;
            }
            return cloud.Put(name, data);
        }
        CloudStatus Get(std::string_view name, std::uint64_t max_size, std::string* data) override {
            return cloud.Get(name, max_size, data);
        }
        CloudStatus List(std::string_view directory, std::vector<std::string>* names) override {
            return cloud.List(directory, names);
        }
        FakeCloud cloud;
        std::function<void(int)> play;
        std::atomic<int> left{10};
        std::atomic<bool> fail{};
    } cloud;
    TemporarySave save;
    auto options = Options(save);
    options.last_retry = 1h;
    SyncManager manager{options, cloud, cloud};
    cloud.play = [&](int number) {
        save.Write("a.bin", std::to_string(number));
        REQUIRE(manager.RecordSave(SaveKey, save.Save()) == Status::Success);
    };
    save.Write("a.bin", "start");
    REQUIRE(manager.RecordSave(SaveKey, save.Save()) == Status::Success);
    REQUIRE(Eventually([&] { return cloud.left == 0 && !cloud.fail; }));
    const auto failed = std::chrono::steady_clock::now();
    REQUIRE(manager.WaitForUploads(Timeout));
    REQUIRE(std::chrono::steady_clock::now() - failed < 2s);
    REQUIRE(CloudHistory(cloud.cloud, "a.bin").size() == 11);
}
