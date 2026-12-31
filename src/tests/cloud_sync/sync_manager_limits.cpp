// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <format>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "cloud_sync/file_util.h"
#include "cloud_sync/sync_manager.h"
#include "tests/cloud_sync/fake_cloud.h"
#include "tests/cloud_sync/temporary_save.h"

using namespace CloudSync;
using namespace std::chrono_literals;
using CloudSync::Test::FakeCloud;
using CloudSync::Test::SaveKey;
using CloudSync::Test::TemporarySave;

namespace {

constexpr auto Timeout = 20s;

struct ManualClock {
    std::atomic<std::int64_t> minutes{100};
    [[nodiscard]] SafetyClock Get() {
        return [this] { return std::chrono::minutes{minutes.load()}; };
    }
};

/// Cleans as often as possible: only the clock says when files may be removed.
SyncOptions Options(const TemporarySave& save, ManualClock& clock, std::string device = "pc1") {
    return {.root = save.root / "sync",
            .work_root = save.root / "work",
            .device = std::move(device),
            .cloud_folder = "cloud",
            .first_retry = 10ms,
            .last_retry = 50ms,
            .clean_delay = 20ms,
            .resume_clean_delay = 5ms,
            .safety_clock = clock.Get()};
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

void SetFailing(FakeCloud& cloud, bool failing) {
    std::scoped_lock lock{cloud.mutex};
    cloud.calls_before_failure = failing ? 0 : -1;
}

void Record(SyncManager& manager, const TemporarySave& save, const std::string& progress) {
    save.Write("a.bin", progress);
    REQUIRE(manager.RecordSave(SaveKey, save.Save()) == Status::Success);
}

std::string ReadProgress(const std::filesystem::path& directory) {
    return ReadSmallFile(directory / "a.bin", 1000).value_or("missing");
}

std::size_t CountObjects(FakeCloud& cloud, std::string_view prefix) {
    std::scoped_lock lock{cloud.mutex};
    return static_cast<std::size_t>(std::ranges::count_if(
        cloud.objects, [&](const auto& object) { return object.first.starts_with(prefix); }));
}

/// Lets the time files are kept for pass until only so many are left.
bool CleansUntil(FakeCloud& cloud, ManualClock& clock, std::size_t blobs) {
    return Eventually([&] {
        clock.minutes += 11;
        std::this_thread::sleep_for(50ms);
        return CountObjects(cloud, "blobs/") == blobs;
    });
}

std::size_t CountLocal(const SyncOptions& options) {
    return VersionStore{options.root / "store", "cloud"}.ListVersions(SaveKey).size();
}

} // Anonymous namespace

TEST_CASE("CloudSync: only the most recent versions are kept, here and in the cloud",
          "[cloud_sync][cloud_perte]") {
    TemporarySave save;
    FakeCloud cloud;
    ManualClock clock;
    const auto options = Options(save, clock);
    SyncManager manager{options, cloud, cloud};
    for (int i = 0; i < 16; ++i) {
        Record(manager, save, std::format("{} hours", i));
    }
    REQUIRE(manager.WaitForUploads(Timeout));
    REQUIRE(Eventually([&] { return CountLocal(options) == 10; }));
    std::vector<VersionInfo> versions;
    REQUIRE(manager.GetHistory(SaveKey, &versions, nullptr, save.Save()) == CloudStatus::Success);
    REQUIRE(versions.size() == 10);
    REQUIRE(versions.front().current);
    REQUIRE(versions.front().latest);

    REQUIRE(Eventually([&] { return manager.GetState().cleaning == CleaningState::Normal; }));
    REQUIRE(cloud.removed.empty());
    REQUIRE(CleansUntil(cloud, clock, 10));
    for (const auto& version : versions) {
        TemporarySave copy;
        REQUIRE(manager.Export(SaveKey, version.id, copy.root / "copy").local == Status::Success);
    }

    SECTION("A lower limit applies at once") {
        REQUIRE(manager.SetLimits({.keep = 3}) == Status::Success);
        REQUIRE(manager.GetHistory(SaveKey, &versions) == CloudStatus::Success);
        REQUIRE(versions.size() == 3);
        REQUIRE(Eventually([&] { return CountLocal(options) == 3; }));
        REQUIRE(CleansUntil(cloud, clock, 3));
    }
    SECTION("A new computer gets the latest one") {
        TemporarySave other;
        SyncManager second{Options(other, clock, "pc2"), cloud, cloud};
        const auto plan = second.PrepareLaunch(SaveKey, other.Save());
        REQUIRE(plan.action == LaunchAction::OfferRestore);
        REQUIRE(second.Update(SaveKey, other.Save(), plan.versions.front()).local ==
                Status::Success);
        REQUIRE(ReadProgress(other.Save()) == "15 hours");
    }
}

TEST_CASE("CloudSync: a computer that comes back late has an older save, not a conflict",
          "[cloud_sync][cloud_perte]") {
    FakeCloud cloud;
    ManualClock clock;
    TemporarySave one;
    TemporarySave two;
    const auto two_options = Options(two, clock, "pc2");
    SyncManager first{Options(one, clock), cloud, cloud};
    Record(first, one, "start");
    REQUIRE(first.WaitForUploads(Timeout));
    {
        SyncManager second{two_options, cloud, cloud};
        const auto plan = second.PrepareLaunch(SaveKey, two.Save());
        REQUIRE(plan.action == LaunchAction::OfferRestore);
        REQUIRE(second.Update(SaveKey, two.Save(), plan.versions.front()).local == Status::Success);
        REQUIRE(second.WaitForUploads(Timeout));
    }
    for (int i = 0; i < 14; ++i) {
        Record(first, one, std::format("{} hours", i));
    }
    REQUIRE(first.WaitForUploads(Timeout));
    REQUIRE(CleansUntil(cloud, clock, 10));

    SyncManager second{two_options, cloud, cloud};
    SECTION("Its save is older") {
        REQUIRE(second.PrepareLaunch(SaveKey, two.Save()).action == LaunchAction::Update);
        REQUIRE(second.WaitForUploads(Timeout));
        // What its directory holds is not removed, however old it is.
        std::vector<VersionInfo> versions;
        REQUIRE(second.GetHistory(SaveKey, &versions, nullptr, two.Save()) == CloudStatus::Success);
        REQUIRE(versions.size() == 11);
        REQUIRE(versions.back().current);
        REQUIRE(CountLocal(two_options) == 1);
    }
    SECTION("It went on from there") {
        two.Write("a.bin", "another way");
        REQUIRE(second.PrepareLaunch(SaveKey, two.Save()).action == LaunchAction::Conflict);
        REQUIRE(second.WaitForUploads(Timeout));
        for (int i = 14; i < 30; ++i) {
            Record(first, one, std::format("{} hours", i));
        }
        REQUIRE(first.WaitForUploads(Timeout));
        for (int i = 0; i < 10; ++i) {
            clock.minutes += 11;
            std::this_thread::sleep_for(50ms);
        }
        // Both sides are still there.
        const auto again = second.PrepareLaunch(SaveKey, two.Save());
        REQUIRE(again.action == LaunchAction::Conflict);
        REQUIRE(again.versions.size() == 2);
        for (const auto& id : again.versions) {
            TemporarySave copy;
            REQUIRE(first.Export(SaveKey, id, copy.root / "copy").local == Status::Success);
        }
    }
}

TEST_CASE("CloudSync: the limit applies offline once it is known", "[cloud_sync][cloud_perte]") {
    TemporarySave save;
    FakeCloud cloud;
    ManualClock clock;
    const auto options = Options(save, clock);
    const bool known = GENERATE(true, false);
    if (known) {
        SyncManager manager{options, cloud, cloud};
        REQUIRE(manager.SetLimits({.keep = 4}) == Status::Success);
        REQUIRE(manager.WaitForUploads(Timeout));
    }
    SetFailing(cloud, true);
    {
        SyncManager manager{options, cloud, cloud};
        for (int i = 0; i < 12; ++i) {
            Record(manager, save, std::format("{} hours", i));
        }
        if (known) {
            REQUIRE(Eventually([&] { return CountLocal(options) == 4; }));
        } else {
            // Another computer may want to keep more.
            std::this_thread::sleep_for(300ms);
            REQUIRE(CountLocal(options) == 12);
        }
    }
    SetFailing(cloud, false);
    SyncManager manager{options, cloud, cloud};
    REQUIRE(manager.WaitForUploads(Timeout));
    TemporarySave other;
    SyncManager second{Options(other, clock, "pc2"), cloud, cloud};
    const auto plan = second.PrepareLaunch(SaveKey, other.Save());
    REQUIRE(plan.action == LaunchAction::OfferRestore);
    REQUIRE(second.Update(SaveKey, other.Save(), plan.versions.front()).local == Status::Success);
    REQUIRE(ReadProgress(other.Save()) == "11 hours");
}

TEST_CASE("CloudSync: an exceeded quota holds the uploads", "[cloud_sync][cloud_perte]") {
    TemporarySave save;
    FakeCloud cloud;
    ManualClock clock;
    SyncManager manager{Options(save, clock), cloud, cloud};
    const auto count_versions = [&] {
        return CountObjects(cloud, std::format("saves/{}/", SaveKey));
    };
    Record(manager, save, std::string(3000, 'a'));
    REQUIRE(manager.WaitForUploads(Timeout));
    REQUIRE(manager.GetState().usage);
    REQUIRE(*manager.GetState().usage > 3000);

    Limits limits{.quota_enabled = true, .quota = Megabyte};
    REQUIRE(manager.SetLimits(limits) == Status::Success);
    REQUIRE(manager.WaitForUploads(Timeout));
    REQUIRE_FALSE(manager.GetState().uploads_blocked);

    // Another computer fills the folder.
    const auto large = "blobs/" + std::string(64, 'e');
    {
        std::scoped_lock lock{cloud.mutex};
        cloud.objects[large] = std::string(2 * Megabyte, 'x');
    }
    REQUIRE(Eventually([&] {
        manager.RetryUploads();
        return manager.GetState().uploads_blocked;
    }));
    Record(manager, save, "next");
    // Closing the program does not wait for nothing.
    const auto start = std::chrono::steady_clock::now();
    REQUIRE_FALSE(manager.WaitForUploads(Timeout));
    REQUIRE(std::chrono::steady_clock::now() - start < Timeout / 2);
    REQUIRE(manager.GetState().pending == 1);
    REQUIRE(count_versions() == 1);

    SECTION("A higher quota") {
        limits.quota = 10 * Megabyte;
        REQUIRE(manager.SetLimits(limits) == Status::Success);
    }
    SECTION("No quota") {
        limits.quota_enabled = false;
        REQUIRE(manager.SetLimits(limits) == Status::Success);
    }
    SECTION("Not blocking") {
        limits.block_uploads = false;
        REQUIRE(manager.SetLimits(limits) == Status::Success);
    }
    SECTION("Space made from elsewhere") {
        std::scoped_lock lock{cloud.mutex};
        cloud.objects.erase(large);
    }
    REQUIRE(Eventually([&] { return manager.WaitForUploads(20ms); }));
    REQUIRE(count_versions() == 2);
    REQUIRE_FALSE(manager.GetState().uploads_blocked);
}
