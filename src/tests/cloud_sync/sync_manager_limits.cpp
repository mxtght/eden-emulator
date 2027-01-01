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
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "cloud_sync/file_util.h"
#include "cloud_sync/shared_limits.h"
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

/// Shows what was there some time ago.
struct LateCloud final : CloudSync::Test::WrappedCloud {
    using WrappedCloud::WrappedCloud;
    CloudStatus Put(std::string_view name, std::string_view data) override {
        const auto status = cloud.Put(name, data);
        Note();
        return status;
    }
    CloudStatus Remove(const CloudObject& object) override {
        const auto status = cloud.Remove(object);
        Note();
        return status;
    }
    CloudStatus MeasureUsage(std::uint64_t* out_size) override {
        std::scoped_lock lock{mutex};
        ++measures;
        if (failing) {
            return CloudStatus::Unavailable;
        }
        *out_size = 0;
        for (const auto& [time, size] : sizes) {
            if (time + 1s <= std::chrono::steady_clock::now()) {
                *out_size = size;
            }
        }
        return CloudStatus::Success;
    }
    std::chrono::milliseconds MeasureDelay() const override {
        return 1200ms;
    }
    void Note() {
        std::uint64_t size{};
        static_cast<void>(cloud.MeasureUsage(&size));
        std::scoped_lock lock{mutex};
        sizes.emplace_back(std::chrono::steady_clock::now(), size);
    }
    std::mutex mutex;
    int measures{};
    bool failing{};
    std::vector<std::pair<std::chrono::steady_clock::time_point, std::uint64_t>> sizes;
};

/// The program writes its file again as soon as it can: nothing must be put back.
bool Release(const std::filesystem::path& file) {
    return Eventually([&] {
        std::error_code ec;
        if (std::filesystem::is_directory(file, ec)) {
            std::filesystem::remove_all(file, ec);
        }
        return std::filesystem::is_regular_file(file, ec);
    });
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

TEST_CASE("CloudSync: a cleanup asks for the limits first", "[cloud_sync][cloud_perte]") {
    FakeCloud cloud;
    ManualClock clock;
    TemporarySave one;
    TemporarySave two;
    auto options = Options(one, clock);
    options.clean_delay = 1500ms;
    SyncManager first{options, cloud, cloud};
    REQUIRE(first.SetLimits({.keep = 3}) == Status::Success);
    for (int i = 0; i < 3; ++i) {
        Record(first, one, std::format("{} hours", i));
    }
    REQUIRE(first.WaitForUploads(Timeout));
    std::this_thread::sleep_for(100ms);
    // This one makes a cleanup necessary, later on.
    Record(first, one, "3 hours");
    REQUIRE(first.WaitForUploads(Timeout));

    auto two_options = Options(two, clock, "pc2");
    two_options.clean_delay = 1h;
    SyncManager second{two_options, cloud, cloud};
    REQUIRE(second.SetLimits({.keep = 50}) == Status::Success);
    const auto plan = second.PrepareLaunch(SaveKey, two.Save());
    REQUIRE(plan.action == LaunchAction::OfferRestore);
    REQUIRE(second.Update(SaveKey, two.Save(), plan.versions.front()).local == Status::Success);
    for (int i = 4; i < 12; ++i) {
        Record(second, two, std::format("{} hours", i));
    }
    REQUIRE(second.WaitForUploads(Timeout));
    std::vector<VersionInfo> before;
    REQUIRE(second.GetHistory(SaveKey, &before) == CloudStatus::Success);
    REQUIRE(before.size() >= 11);
    REQUIRE(Eventually([&] { return first.GetState().limits.limits.keep == 50; }));
    std::this_thread::sleep_for(200ms);
    std::vector<VersionInfo> after;
    REQUIRE(second.GetHistory(SaveKey, &after) == CloudStatus::Success);
    REQUIRE(after.size() == before.size());
}

TEST_CASE("CloudSync: each cloud folder has its own history", "[cloud_sync][cloud_perte]") {
    TemporarySave save;
    ManualClock clock;
    FakeCloud first;
    FakeCloud second;
    const auto options = Options(save, clock);
    auto other_options = options;
    other_options.cloud_folder = "other";

    SECTION("Going back to a folder that keeps more") {
        {
            SyncManager manager{options, first, first};
            REQUIRE(manager.SetLimits({.keep = 50}) == Status::Success);
            for (int i = 0; i < 20; ++i) {
                Record(manager, save, std::format("{} hours", i));
            }
            REQUIRE(manager.WaitForUploads(Timeout));
        }
        {
            SyncManager manager{other_options, second, second};
            REQUIRE(manager.WaitForUploads(Timeout));
            // Nothing goes away before someone chooses.
            std::this_thread::sleep_for(200ms);
            REQUIRE(CountLocal(options) == 20);
            REQUIRE(manager.SetLimits({.keep = 5}) == Status::Success);
            REQUIRE(Eventually([&] { return CountLocal(options) == 5; }));
            Record(manager, save, "20 hours");
            REQUIRE(manager.WaitForUploads(Timeout));
        }
        SyncManager manager{options, first, first};
        REQUIRE(manager.WaitForUploads(Timeout));
        for (int i = 0; i < 5; ++i) {
            clock.minutes += 11;
            std::this_thread::sleep_for(50ms);
        }
        std::vector<VersionInfo> versions;
        REQUIRE(manager.GetHistory(SaveKey, &versions) == CloudStatus::Success);
        REQUIRE(versions.size() == 21);
        REQUIRE(CountObjects(first, "blobs/") == 21);
    }
    SECTION("The current save was already old in the other folder") {
        {
            SyncManager manager{options, first, first};
            Record(manager, save, "this computer");
            REQUIRE(manager.WaitForUploads(Timeout));
            TemporarySave two;
            SyncManager other{Options(two, clock, "pc2"), first, first};
            const auto plan = other.PrepareLaunch(SaveKey, two.Save());
            REQUIRE(plan.action == LaunchAction::OfferRestore);
            REQUIRE(other.Update(SaveKey, two.Save(), plan.versions.front()).local ==
                    Status::Success);
            for (int i = 0; i < 12; ++i) {
                Record(other, two, std::format("{} hours", i));
            }
            REQUIRE(other.WaitForUploads(Timeout));
            REQUIRE(CleansUntil(first, clock, 10));
            REQUIRE(manager.PrepareLaunch(SaveKey, save.Save()).action == LaunchAction::Update);
        }
        SyncManager manager{other_options, second, second};
        REQUIRE(manager.RecordSave(SaveKey, save.Save()) == Status::Unchanged);
        REQUIRE(manager.WaitForUploads(Timeout));
        TemporarySave three;
        auto three_options = Options(three, clock, "pc3");
        three_options.cloud_folder = "other";
        SyncManager reader{three_options, second, second};
        const auto plan = reader.PrepareLaunch(SaveKey, three.Save());
        REQUIRE(plan.action == LaunchAction::OfferRestore);
        REQUIRE(reader.Update(SaveKey, three.Save(), plan.versions.front()).local ==
                Status::Success);
        REQUIRE(ReadProgress(three.Save()) == "this computer");
    }
}

TEST_CASE("CloudSync: a version being chosen is not removed", "[cloud_sync][cloud_perte]") {
    TemporarySave save;
    FakeCloud cloud;
    ManualClock clock;
    const auto options = Options(save, clock);
    SyncManager manager{options, cloud, cloud};
    REQUIRE(manager.SetLimits({.keep = 4}) == Status::Success);
    REQUIRE(manager.WaitForUploads(Timeout));
    SetFailing(cloud, true);
    for (int i = 0; i < 4; ++i) {
        Record(manager, save, std::format("{} hours", i));
    }
    std::vector<VersionInfo> versions;
    static_cast<void>(manager.GetHistory(SaveKey, &versions));
    REQUIRE(versions.size() == 4);
    const auto chosen = versions.back().id;
    {
        const auto hold = manager.Hold(SaveKey, chosen);
        Record(manager, save, "changed elsewhere");
        std::this_thread::sleep_for(200ms);
        REQUIRE(CountLocal(options) == 5);
        REQUIRE(manager.Choose(SaveKey, save.Save(), chosen, {}).local == Status::Success);
        REQUIRE(ReadProgress(save.Save()) == "0 hours");
    }
    // Not kept for ever.
    REQUIRE(Eventually([&] { return CountLocal(options) == 4; }));
}

TEST_CASE("CloudSync: a forged pack removes no local version", "[cloud_sync][cloud_perte]") {
    TemporarySave save;
    FakeCloud cloud;
    ManualClock clock;
    const auto options = Options(save, clock);
    SyncManager manager{options, cloud, cloud};
    for (int i = 0; i < 5; ++i) {
        Record(manager, save, std::format("{} hours", i));
    }
    REQUIRE(manager.WaitForUploads(Timeout));
    {
        std::scoped_lock lock{cloud.mutex};
        Pack forged;
        const auto prefix = std::format("saves/{}/", SaveKey);
        for (const auto& [name, data] : cloud.objects) {
            if (name.starts_with(prefix)) {
                forged.versions.emplace(name.substr(prefix.size()), data);
            }
        }
        const auto text = Serialize(forged);
        cloud.objects[prefix + PackName(*HashBytes(text))] = text;
    }
    std::vector<VersionInfo> versions;
    bool damaged = false;
    REQUIRE(manager.GetHistory(SaveKey, &versions, &damaged) == CloudStatus::Success);
    REQUIRE(damaged);
    REQUIRE(versions.size() == 5);
    manager.RetryUploads();
    for (int i = 0; i < 3; ++i) {
        clock.minutes += 11;
        std::this_thread::sleep_for(50ms);
    }
    REQUIRE(CountLocal(options) == 5);
    REQUIRE(CountObjects(cloud, "blobs/") == 5);
    REQUIRE(Eventually([&] { return manager.GetState().cleaning == CleaningState::Suspended; }));
}

TEST_CASE("CloudSync: unreadable limits remove nothing", "[cloud_sync][cloud_perte]") {
    TemporarySave save;
    FakeCloud cloud;
    ManualClock clock;
    const auto options = Options(save, clock);
    const bool known = GENERATE(false, true);
    if (known) {
        // What was chosen before does not count any more: more may have to be kept.
        SyncManager manager{options, cloud, cloud};
        REQUIRE(manager.SetLimits({.keep = 10}) == Status::Success);
        REQUIRE(manager.WaitForUploads(Timeout));
    }
    cloud.objects["settings/" + LimitsName(3, "pc2")] = "damaged";
    SyncManager manager{options, cloud, cloud};
    for (int i = 0; i < 14; ++i) {
        Record(manager, save, std::format("{} hours", i));
    }
    REQUIRE(manager.WaitForUploads(Timeout));
    REQUIRE(Eventually([&] { return manager.GetState().cleaning == CleaningState::Suspended; }));
    REQUIRE(manager.GetState().limits.unreadable);
    REQUIRE(CountLocal(options) == 14);
    REQUIRE(CountObjects(cloud, "blobs/") == 14);
    const auto shown = manager.GetState().limits.limits;
    REQUIRE(manager.ChangeLimits(shown, shown) == Status::Success);
    REQUIRE(Eventually([&] { return CountLocal(options) == 10; }));
    REQUIRE(CleansUntil(cloud, clock, 10));
    REQUIRE_FALSE(manager.GetState().limits.unreadable);
}

TEST_CASE("CloudSync: nothing is cleaned while a choice cannot be sent",
          "[cloud_sync][cloud_perte]") {
    FakeCloud cloud;
    ManualClock clock;
    TemporarySave one;
    TemporarySave two;
    const auto options = Options(one, clock);
    const auto file = options.root / "limits";
    {
        // Chosen offline, last time.
        SharedLimits limits{file, "cloud", "pc1"};
        REQUIRE(limits.Set({.keep = 10}) == Status::Success);
        REQUIRE(limits.Synchronize(cloud) == CloudStatus::Success);
        REQUIRE(limits.Set({.keep = 10, .quota_enabled = true}) == Status::Success);
    }
    SyncManager second{Options(two, clock, "pc2"), cloud, cloud};
    REQUIRE(second.SetLimits({.keep = 50}) == Status::Success);
    for (int i = 0; i < 20; ++i) {
        Record(second, two, std::format("{} hours", i));
    }
    REQUIRE(second.WaitForUploads(Timeout));
    SetFailing(cloud, true);
    SyncManager first{options, cloud, cloud};
    // Another program holds the file.
    std::filesystem::rename(file, one.root / "backup");
    std::filesystem::create_directories(file / "held");
    SetFailing(cloud, false);
    for (int i = 0; i < 30; ++i) {
        clock.minutes += 11;
        std::this_thread::sleep_for(50ms);
    }
    REQUIRE(CountObjects(cloud, "blobs/") == 20);
    REQUIRE(first.GetState().cloud == CloudStatus::Success);
    REQUIRE(Release(file));
    // Without waiting for anything else to happen.
    REQUIRE(Eventually([&] {
        const auto limits = first.GetState().limits.limits;
        return limits.keep == 50 && limits.quota_enabled;
    }));
    REQUIRE(Eventually([&] { return first.GetState().cleaning == CleaningState::Normal; }));
    std::vector<VersionInfo> versions;
    REQUIRE(second.GetHistory(SaveKey, &versions) == CloudStatus::Success);
    REQUIRE(versions.size() == 20);
}

TEST_CASE("CloudSync: local versions are kept while the limits cannot be saved",
          "[cloud_sync][cloud_perte]") {
    FakeCloud cloud;
    ManualClock clock;
    TemporarySave one;
    TemporarySave two;
    const auto options = Options(one, clock);
    const auto file = options.root / "limits";
    const auto backup = one.root / "backup";
    {
        SyncManager manager{options, cloud, cloud};
        REQUIRE(manager.SetLimits({.keep = 50}) == Status::Success);
        for (int i = 0; i < 20; ++i) {
            Record(manager, one, std::format("{} hours", i));
        }
        REQUIRE(manager.WaitForUploads(Timeout));
    }
    REQUIRE(CountLocal(options) == 20);
    SharedLimits other{two.root / "limits", "cloud", "pc2"};
    {
        // Fewer versions for a while. The quota is still to be sent.
        SharedLimits limits{file, "cloud", "pc1"};
        REQUIRE(limits.Set({.keep = 10}) == Status::Success);
        REQUIRE(limits.Synchronize(cloud) == CloudStatus::Success);
        REQUIRE(limits.Set({.keep = 10, .quota_enabled = true}) == Status::Success);
    }
    REQUIRE(other.Synchronize(cloud) == CloudStatus::Success);
    REQUIRE(other.Set({.keep = 50}) == Status::Success);
    REQUIRE(other.Synchronize(cloud) == CloudStatus::Success);

    // The file is held as soon as the program has started.
    struct HoldingCloud final : CloudSync::Test::WrappedCloud {
        using WrappedCloud::WrappedCloud;
        CloudStatus List(std::string_view directory, std::vector<std::string>* out) override {
            if (directory == "settings" && on_settings) {
                std::exchange(on_settings, nullptr)();
            }
            return cloud.List(directory, out);
        }
        std::function<void()> on_settings;
    } holding{cloud};
    holding.on_settings = [&] {
        std::filesystem::rename(file, backup);
        std::filesystem::create_directories(file / "held");
    };
    SyncManager first{options, holding, cloud};
    REQUIRE(Eventually([&] { return first.GetState().limits.unsaved; }));
    std::this_thread::sleep_for(300ms);
    REQUIRE(CountLocal(options) == 20);
    // Saves do not wait.
    Record(first, one, "20 hours");
    REQUIRE(first.WaitForUploads(Timeout));
    REQUIRE(CountLocal(options) == 21);

    REQUIRE(Release(file));
    REQUIRE(Eventually([&] {
        const auto limits = first.GetState().limits;
        return !limits.unsaved && limits.limits.keep == 50 && limits.limits.quota_enabled;
    }));
    std::this_thread::sleep_for(100ms);
    REQUIRE(CountLocal(options) == 21);
}

TEST_CASE("CloudSync: the space used is right even when the service counts late", "[cloud_sync]") {
    FakeCloud cloud;
    LateCloud late{cloud};
    ManualClock clock;
    TemporarySave save;
    auto options = Options(save, clock);
    const std::string large(100'000, 'x');
    const auto real = [&] {
        std::uint64_t size{};
        static_cast<void>(cloud.MeasureUsage(&size));
        return size;
    };
    SyncManager manager{options, late, cloud};
    REQUIRE(manager.SetLimits({.keep = 3}) == Status::Success);
    for (int i = 0; i < 8; ++i) {
        Record(manager, save, std::to_string(i) + large);
    }
    REQUIRE(manager.WaitForUploads(Timeout));
    REQUIRE(manager.GetState().usage.value_or(0) > 700'000);
    REQUIRE(CleansUntil(cloud, clock, 3));
    // At once, within what the descriptions take.
    REQUIRE(Eventually([&] { return manager.GetState().usage.value_or(0) < 400'000; }));
    REQUIRE(manager.GetState().usage.value_or(0) > 300'000);
    // Then exactly, although nothing else happens.
    REQUIRE(Eventually([&] { return manager.GetState().usage == real(); }));
    std::this_thread::sleep_for(1500ms);
    REQUIRE(manager.GetState().usage == real());
}

TEST_CASE("CloudSync: what others send counts although this computer never stops", "[cloud_sync]") {
    FakeCloud cloud;
    LateCloud late{cloud};
    ManualClock clock;
    TemporarySave save;
    SyncManager manager{Options(save, clock), late, cloud};
    REQUIRE(manager.SetLimits({.keep = 50}) == Status::Success);
    Record(manager, save, "first");
    REQUIRE(manager.WaitForUploads(Timeout));
    REQUIRE(late.Put("blobs/" + std::string(64, 'a'), std::string(1'000'000, 'x')) ==
            CloudStatus::Success);
    // Far more often than the delay of the service.
    bool counted = false;
    for (int i = 0; i < 60 && !counted; ++i) {
        Record(manager, save, std::to_string(i));
        std::this_thread::sleep_for(50ms);
        counted = manager.GetState().usage.value_or(0) > 1'000'000;
    }
    REQUIRE(counted);
}

TEST_CASE("CloudSync: a size that cannot be measured is asked again, but not all the time",
          "[cloud_sync]") {
    FakeCloud cloud;
    LateCloud late{cloud};
    ManualClock clock;
    TemporarySave save;
    auto options = Options(save, clock);
    options.clean_delay = 1500ms;
    late.failing = true;
    SyncManager manager{options, late, cloud};
    for (int i = 0; i < 20; ++i) {
        Record(manager, save, std::to_string(i));
        REQUIRE(manager.WaitForUploads(Timeout));
    }
    {
        std::scoped_lock lock{late.mutex};
        REQUIRE(late.measures <= 4);
        late.failing = false;
    }
    // Although nothing else happens.
    REQUIRE(Eventually([&] {
        std::uint64_t size{};
        static_cast<void>(cloud.MeasureUsage(&size));
        return manager.GetState().usage == size;
    }));
}

TEST_CASE("CloudSync: a refused access differs from a full service", "[cloud_sync]") {
    /// Nothing can be stored any more.
    struct FullCloud final : CloudSync::Test::WrappedCloud {
        using WrappedCloud::WrappedCloud;
        CloudStatus Put(std::string_view, std::string_view) override {
            return CloudStatus::Rejected;
        }
    };
    FakeCloud cloud;
    FullCloud full{cloud};
    ManualClock clock;
    TemporarySave save;
    auto options = Options(save, clock);
    const bool valid = GENERATE(false, true);
    options.check_folder = [valid](bool) {
        return valid ? CloudStatus::Success : CloudStatus::Rejected;
    };
    // Sent before the size is even asked for.
    SharedLimits limits{options.root / "limits", "cloud", "pc1"};
    REQUIRE(limits.Set({.keep = 20}) == Status::Success);
    SyncManager manager{options, full, cloud};
    REQUIRE(Eventually([&] { return manager.GetState().cloud == CloudStatus::Rejected; }));
    REQUIRE_FALSE(manager.GetState().usage);
    REQUIRE(manager.GetState().answered == valid);
}
