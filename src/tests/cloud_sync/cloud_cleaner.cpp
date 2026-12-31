// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <format>
#include <functional>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>

#include "cloud_sync/cloud_cleaner.h"
#include "cloud_sync/shared_limits.h"
#include "tests/cloud_sync/fake_cloud.h"
#include "tests/cloud_sync/temporary_save.h"

using namespace CloudSync;
using namespace std::chrono_literals;
using CloudSync::Test::FakeCloud;
using CloudSync::Test::SaveKey;
using CloudSync::Test::TemporarySave;
using CloudSync::Test::WrappedCloud;

namespace {

const std::string SaveDirectory = std::format("saves/{}/", SaveKey);

struct FakeTime {
    std::chrono::milliseconds now{1h};
    [[nodiscard]] SafetyClock Clock() {
        return [this] { return now; };
    }
};

/// A computer with its own store, and its own connection to the shared cloud.
struct Computer {
    Computer(CloudProvider& cloud, FakeTime& time)
        : store{save.StoreRoot(), "cloud"}, transfer{store, cloud, time.Clock()},
          cleaner{store, cloud, transfer, time.Clock()} {}

    Hash Play(const std::string& progress) {
        save.Write("a.bin", progress);
        return save.Snapshot(store, ++date);
    }
    CloudTransfer::UploadResult Send() {
        return transfer.UploadPending(SaveKey);
    }
    CloudCleaner::Result Clean(std::size_t keep = 10) {
        return cleaner.Run(keep, [] { return false; });
    }

    TemporarySave save;
    VersionStore store;
    CloudTransfer transfer;
    CloudCleaner cleaner;
    std::int64_t date{1000};
};

/// What the cloud offers: every version but the archived ones.
std::vector<Hash> ListLive(const FakeCloud& cloud) {
    std::unordered_set<Hash> archived;
    std::vector<Hash> live;
    for (const auto& [name, data] : cloud.objects) {
        if (name.starts_with(SaveDirectory) && ReadPackName(name.substr(SaveDirectory.size()))) {
            const auto pack = ParsePack(SaveKey, data);
            REQUIRE(pack);
            for (const auto& [id, text] : pack->versions) {
                archived.insert(id);
            }
        }
    }
    for (const auto& [name, data] : cloud.objects) {
        if (name.starts_with(SaveDirectory)) {
            const auto id = name.substr(SaveDirectory.size());
            if (IsHash(id) && !archived.contains(id)) {
                live.push_back(id);
            }
        }
    }
    return live;
}

bool IsComplete(const FakeCloud& cloud, const Hash& id) {
    const auto version = ParseVersion(cloud.objects.at(SaveDirectory + id));
    REQUIRE(version);
    return std::ranges::all_of(version->contents.files, [&](const auto& file) {
        const auto blob = cloud.objects.find("blobs/" + file.digest.hash);
        return blob != cloud.objects.end() && HashBytes(blob->second) == file.digest.hash;
    });
}

std::size_t CountBlobs(const FakeCloud& cloud) {
    return static_cast<std::size_t>(std::ranges::count_if(
        cloud.objects, [](const auto& object) { return object.first.starts_with("blobs/"); }));
}

} // Anonymous namespace

TEST_CASE("CloudSync: old versions leave the cloud in two steps", "[cloud_sync][cloud_perte]") {
    FakeCloud cloud;
    cloud.keeps_copies = GENERATE(true, false);
    FakeTime time;
    Computer one{cloud, time};
    one.save.Write("settings.bin", "same everywhere");
    std::vector<Hash> ids;
    for (int i = 0; i < 15; ++i) {
        ids.push_back(one.Play(std::format("{} hours", i)));
    }
    REQUIRE(one.Send().cloud == CloudStatus::Success);
    REQUIRE(ListLive(cloud).size() == 15);

    auto result = one.Clean();
    REQUIRE(result.cloud == CloudStatus::Success);
    REQUIRE(result.archived == 5);
    REQUIRE(result.removed == 0);
    REQUIRE(result.waiting);
    auto expected = std::vector<Hash>{ids.begin() + 5, ids.end()};
    std::ranges::sort(expected);
    REQUIRE(ListLive(cloud) == expected);
    REQUIRE(CountBlobs(cloud) == 16);

    time.now += 9min;
    REQUIRE(one.Clean().removed == 0);
    time.now += 2min;
    result = one.Clean();
    REQUIRE(result.removed == 10);
    REQUIRE_FALSE(result.waiting);
    REQUIRE(CountBlobs(cloud) == 11);
    REQUIRE(ListLive(cloud) == expected);
    for (const auto& id : expected) {
        REQUIRE(IsComplete(cloud, id));
    }

    // Nothing is left to do, nor to send again.
    cloud.puts = 0;
    time.now += 1h;
    REQUIRE(one.Clean().removed == 0);
    REQUIRE(one.Send().cloud == CloudStatus::Success);
    CloudTransfer::RemoteState remote;
    REQUIRE(one.transfer.FetchHistory(SaveKey, &remote) == CloudStatus::Success);
    REQUIRE_FALSE(remote.missing);
    REQUIRE_FALSE(remote.damaged);
    REQUIRE(cloud.puts == 0);

    // A computer that was away since the start only has something older, not a conflict.
    Computer two{cloud, time};
    REQUIRE(two.transfer.FetchHistory(SaveKey, &remote) == CloudStatus::Success);
    REQUIRE(remote.heads == std::vector{ids.back()});
    REQUIRE(remote.versions.size() == 10);
    REQUIRE(Compare(ids[0], ids.back(), [&](const Hash& id) {
                return two.store.LoadVersion(SaveKey, id);
            }) == Relation::RemoteNewer);
    REQUIRE(two.transfer.Download(SaveKey, ids.back()).cloud == CloudStatus::Success);
    REQUIRE(two.store.VerifyVersion(SaveKey, ids.back()) == Status::Success);
}

TEST_CASE("CloudSync: a version sent while another computer cleans stays complete",
          "[cloud_sync][cloud_perte]") {
    FakeCloud cloud;
    cloud.keeps_copies = GENERATE(true, false);
    FakeTime time;
    Computer one{cloud, time};
    Computer two{cloud, time};
    // The same contents come back later: their file is only used by archived versions meanwhile.
    static_cast<void>(one.Play("start"));
    for (int i = 0; i < 5; ++i) {
        static_cast<void>(one.Play(std::format("{} hours", i)));
    }
    REQUIRE(one.Send().cloud == CloudStatus::Success);
    REQUIRE(two.Clean(2).archived == 4);
    time.now += 11min;

    Hash again;
    SECTION("Before the removals") {
        again = one.Play("start");
        REQUIRE(one.Send().uploaded == 1);
        REQUIRE(two.Clean(2).cloud == CloudStatus::Success);
    }
    SECTION("Between two removals") {
        bool sent = false;
        cloud.before_remove = [&] {
            if (std::exchange(sent, true)) {
                return;
            }
            again = one.Play("start");
            REQUIRE(one.Send().uploaded == 1);
        };
        REQUIRE(two.Clean(2).removed != 0);
        REQUIRE(sent);
        cloud.before_remove = nullptr;
    }
    REQUIRE(IsComplete(cloud, again));
    time.now += 11min;
    REQUIRE(two.Clean(2).cloud == CloudStatus::Success);
    time.now += 11min;
    REQUIRE(two.Clean(2).cloud == CloudStatus::Success);
    REQUIRE(IsComplete(cloud, again));
}

TEST_CASE("CloudSync: a very slow upload is checked before it is trusted",
          "[cloud_sync][cloud_perte]") {
    FakeTime time;
    FakeCloud cloud;
    /// The second file takes longer than what a cleanup waits for.
    struct SlowCloud final : WrappedCloud {
        using WrappedCloud::WrappedCloud;
        CloudStatus Put(std::string_view name, std::string_view data) override {
            if (data == "large" && on_large) {
                on_large();
            }
            return cloud.Put(name, data);
        }
        std::function<void()> on_large;
    } slow{cloud};
    Computer one{slow, time};
    Computer two{cloud, time};
    static_cast<void>(one.Play("start"));
    for (int i = 0; i < 5; ++i) {
        static_cast<void>(one.Play(std::format("{} hours", i)));
    }
    REQUIRE(one.Send().cloud == CloudStatus::Success);

    REQUIRE(two.Clean(2).archived == 4);
    one.save.Write("b.bin", "large");
    const auto id = one.Play("start");
    slow.on_large = [&] {
        REQUIRE(two.Clean(2).cloud == CloudStatus::Success);
        time.now += 11min;
        REQUIRE(two.Clean(2).cloud == CloudStatus::Success);
    };
    REQUIRE(one.Send().uploaded == 0);
    REQUIRE(one.store.ListPending(SaveKey) == std::vector{id});
    // A cleanup that looked before the version was there may still be removing files.
    REQUIRE(one.Send().uploaded == 0);
    slow.on_large = nullptr;
    time.now += 5min;
    REQUIRE(one.Send().uploaded == 1);
    REQUIRE(IsComplete(cloud, id));
    REQUIRE(one.store.ListPending(SaveKey).empty());
}

TEST_CASE("CloudSync: a damaged cloud is not cleaned", "[cloud_sync][cloud_perte]") {
    FakeCloud cloud;
    FakeTime time;
    Computer one{cloud, time};
    std::vector<Hash> ids;
    for (int i = 0; i < 6; ++i) {
        ids.push_back(one.Play(std::format("{} hours", i)));
    }
    REQUIRE(one.Send().cloud == CloudStatus::Success);
    Computer two{cloud, time};

    SECTION("A version cannot be read") {
        cloud.objects[SaveDirectory + ids[3]] = "damaged";
    }
    SECTION("A version cannot be read any more") {
        REQUIRE(two.Clean(2).archived == 4);
        cloud.objects[SaveDirectory + std::string(64, 'a')] = "damaged";
    }
    SECTION("The latest version lost a file") {
        cloud.objects.erase("blobs/" + *HashBytes("5 hours"));
    }
    SECTION("The latest version lost a file after the others were archived") {
        REQUIRE(two.Clean(2).archived == 4);
        cloud.objects.erase("blobs/" + *HashBytes("5 hours"));
    }
    for (int i = 0; i < 3; ++i) {
        const auto result = two.Clean(2);
        REQUIRE(result.cloud == CloudStatus::Success);
        REQUIRE(result.suspended);
        REQUIRE(result.removed == 0);
        time.now += 11min;
    }
    REQUIRE(cloud.removed.empty());
}

TEST_CASE("CloudSync: a refused removal is reported and changes nothing else",
          "[cloud_sync][cloud_perte]") {
    FakeCloud cloud;
    /// A key that may not delete.
    struct StrictCloud final : WrappedCloud {
        using WrappedCloud::WrappedCloud;
        CloudStatus Remove(const CloudObject&) override {
            return CloudStatus::Rejected;
        }
    } strict{cloud};
    FakeTime time;
    Computer one{strict, time};
    for (int i = 0; i < 6; ++i) {
        static_cast<void>(one.Play(std::format("{} hours", i)));
    }
    REQUIRE(one.Send().cloud == CloudStatus::Success);
    REQUIRE_FALSE(one.Clean(2).refused);
    time.now += 11min;
    const auto result = one.Clean(2);
    REQUIRE(result.refused);
    REQUIRE(result.cloud == CloudStatus::Success);
    REQUIRE(CountBlobs(cloud) == 6);
    static_cast<void>(one.Play("next"));
    REQUIRE(one.Send().uploaded == 1);
}

TEST_CASE("CloudSync: a cleanup can stop after any call", "[cloud_sync][cloud_perte]") {
    const int calls = GENERATE(range(0, 30));
    INFO("calls " << calls);
    FakeCloud cloud;
    FakeTime time;
    Hash last;
    TemporarySave copy;
    {
        Computer one{cloud, time};
        for (int i = 0; i < 6; ++i) {
            last = one.Play(std::format("{} hours", i));
        }
        REQUIRE(one.Send().cloud == CloudStatus::Success);
    }
    Computer two{cloud, time};
    cloud.calls_before_failure = calls;
    static_cast<void>(two.Clean(2));
    time.now += 11min;
    static_cast<void>(two.Clean(2));
    const auto check = [&] {
        const auto live = ListLive(cloud);
        REQUIRE((live.size() == 6 || live.size() == 2));
        REQUIRE(std::ranges::contains(live, last));
        for (const auto& id : live) {
            REQUIRE(IsComplete(cloud, id));
        }
    };
    check();
    // Another computer finishes.
    cloud.calls_before_failure = -1;
    Computer three{cloud, time};
    REQUIRE(three.Clean(2).cloud == CloudStatus::Success);
    time.now += 11min;
    REQUIRE(three.Clean(2).cloud == CloudStatus::Success);
    check();
    REQUIRE(CountBlobs(cloud) == 2);
}

TEST_CASE("CloudSync: versions removed before being sent keep their place in the history",
          "[cloud_sync][cloud_perte]") {
    FakeCloud cloud;
    FakeTime time;
    Computer one{cloud, time};
    const auto first = one.Play("start");
    REQUIRE(one.Send().cloud == CloudStatus::Success);
    Computer two{cloud, time};
    REQUIRE(two.transfer.Download(SaveKey, first).cloud == CloudStatus::Success);

    // A long time without network.
    const auto lost = one.Play("1 hour");
    const auto last = one.Play("2 hours");
    REQUIRE(one.store.Prune(SaveKey, {lost}) == Status::Success);
    REQUIRE(one.store.RemoveUnusedBlobs() == Status::Success);
    const int calls = GENERATE(range(0, 8));
    cloud.calls_before_failure = calls;
    static_cast<void>(one.Send());
    cloud.calls_before_failure = -1;

    CloudTransfer::RemoteState remote;
    REQUIRE(two.transfer.FetchHistory(SaveKey, &remote) == CloudStatus::Success);
    REQUIRE(remote.heads.size() == 1);
    REQUIRE(one.Send().cloud == CloudStatus::Success);
    REQUIRE(two.transfer.FetchHistory(SaveKey, &remote) == CloudStatus::Success);
    REQUIRE(remote.heads == std::vector{last});
    REQUIRE(Compare(first, last, [&](const Hash& id) {
                return two.store.LoadVersion(SaveKey, id);
            }) == Relation::RemoteNewer);
}

TEST_CASE("CloudSync: packs do not pile up", "[cloud_sync][cloud_perte]") {
    FakeCloud cloud;
    FakeTime time;
    Computer one{cloud, time};
    Computer two{cloud, time};
    const auto count_packs = [&] {
        return std::ranges::count_if(cloud.objects, [](const auto& object) {
            return object.first.starts_with(SaveDirectory + "pack-");
        });
    };
    std::vector<Hash> ids;
    for (int i = 0; i < 30; ++i) {
        ids.push_back(one.Play(std::format("{} hours", i)));
        REQUIRE(one.Send().cloud == CloudStatus::Success);
        time.now += 11min;
        REQUIRE((i % 2 == 0 ? one : two).Clean(3).cloud == CloudStatus::Success);
        REQUIRE(count_packs() <= 4);
        REQUIRE(ListLive(cloud).size() <= 3);
    }
    Computer three{cloud, time};
    CloudTransfer::RemoteState remote;
    REQUIRE(three.transfer.FetchHistory(SaveKey, &remote) == CloudStatus::Success);
    REQUIRE(Compare(ids.front(), ids.back(), [&](const Hash& id) {
                return three.store.LoadVersion(SaveKey, id);
            }) == Relation::RemoteNewer);
    REQUIRE(std::ranges::all_of(
        ids, [&](const Hash& id) { return three.store.LoadVersion(SaveKey, id).has_value(); }));
}

TEST_CASE("CloudSync: computers that send and clean at random lose nothing",
          "[cloud_sync][cloud_perte]") {
    // Other seeds can be explored without compiling again.
    const auto* const first = std::getenv("EDEN_ESSAI_GRAINE");
    const auto seed = GENERATE(range(0U, 6U)) +
                      (first ? static_cast<unsigned>(std::strtoul(first, nullptr, 10)) : 0U);
    INFO("seed " << seed);
    std::mt19937 random{seed};
    const auto pick = [&](int count) { return static_cast<int>(random() % count); };
    FakeCloud cloud;
    cloud.keeps_copies = seed % 2 == 0;
    FakeTime time;
    std::vector<std::unique_ptr<Computer>> computers;
    std::vector<bool> busy(3);
    std::function<void()> step;
    int depth = 0;

    const auto check = [&] {
        const auto live = ListLive(cloud);
        for (const auto& id : live) {
            const bool confirmed = std::ranges::any_of(computers, [&](const auto& computer) {
                return computer->store.HasReceipt(SaveKey, id);
            });
            if (confirmed) {
                INFO("version " << id);
                REQUIRE(IsComplete(cloud, id));
            }
        }
    };
    /// Each call takes time before and after it does something. The others go on meanwhile.
    struct BusyCloud final : WrappedCloud {
        using WrappedCloud::WrappedCloud;
        CloudStatus Around(const std::function<CloudStatus()>& call) {
            pause();
            const auto status = call();
            pause();
            return status;
        }
        CloudStatus Put(std::string_view name, std::string_view data) override {
            return Around([&] { return cloud.Put(name, data); });
        }
        CloudStatus Renew(std::string_view name, std::string_view data) override {
            return Around([&] { return cloud.Renew(name, data); });
        }
        CloudStatus Remove(const CloudObject& object) override {
            return Around([&] { return cloud.Remove(object); });
        }
        CloudStatus ListObjects(std::string_view name, std::vector<CloudObject>* out) override {
            return Around([&] { return cloud.ListObjects(name, out); });
        }
        std::function<void()> pause;
    } shared{cloud};
    const bool slow = seed % 3 == 0;
    shared.pause = [&] {
        time.now += std::chrono::seconds{pick(slow ? 50 : 5)};
        if (slow && pick(12) == 0) {
            // The computer slept.
            time.now += 11min;
        }
        // Mostly cleanups: this is when they could hurt.
        ++depth;
        if (pick(3) == 0) {
            step();
        }
        --depth;
    };
    for (int i = 0; i < 3; ++i) {
        computers.push_back(std::make_unique<Computer>(shared, time));
    }
    step = [&] {
        const auto index = static_cast<std::size_t>(pick(3));
        if (busy[index]) {
            return;
        }
        busy[index] = true;
        auto& computer = *computers[index];
        switch (depth != 0 && pick(2) == 0 ? 3 : pick(4)) {
        case 0:
        case 1:
            // Few different contents, so that the same files come back all the time.
            computer.save.Write("b.bin", std::to_string(pick(2)));
            computer.save.Write("a.bin", std::to_string(pick(4)));
            if (Hash id;
                TakeSnapshot(computer.store, computer.save.Save(),
                             TemporarySave::Request(++computer.date), &id) == Status::Success) {
                REQUIRE(computer.Send().cloud == CloudStatus::Success);
            }
            break;
        case 2:
            REQUIRE(computer.Send().cloud == CloudStatus::Success);
            break;
        default:
            REQUIRE(computer.Clean(2).cloud == CloudStatus::Success);
            break;
        }
        busy[index] = false;
        check();
    };
    for (int i = 0; i < 60; ++i) {
        step();
        time.now += std::chrono::minutes{pick(6)};
    }

    // Once everybody is done, only what is kept is left. Each computer has its own progress.
    shared.pause = [] {};
    for (int i = 0; i < 4; ++i) {
        time.now += 11min;
        for (const auto& computer : computers) {
            REQUIRE(computer->Send().cloud == CloudStatus::Success);
            REQUIRE(computer->Clean(2).cloud == CloudStatus::Success);
        }
        check();
    }
    std::unordered_set<Hash> needed;
    const auto live = ListLive(cloud);
    for (const auto& id : live) {
        REQUIRE(IsComplete(cloud, id));
        for (const auto& file :
             ParseVersion(cloud.objects.at(SaveDirectory + id))->contents.files) {
            needed.insert(file.digest.hash);
        }
    }
    for (const auto& computer : computers) {
        REQUIRE(computer->store.ListPending(SaveKey).empty());
        for (const auto& head : computer->store.ListHeads(SaveKey)) {
            REQUIRE(std::ranges::contains(live, head));
        }
    }
    REQUIRE(CountBlobs(cloud) == needed.size());
}

TEST_CASE("CloudSync: limits are shared by every computer", "[cloud_sync]") {
    FakeCloud cloud;
    TemporarySave files;
    const auto open = [&](std::string device, std::string folder = "folder") {
        return SharedLimits{files.root / device, std::move(folder), device};
    };
    auto one = open("pc1");
    auto two = open("pc2");
    REQUIRE_FALSE(one.Get().known);
    REQUIRE(one.Synchronize(cloud) == CloudStatus::Success);
    REQUIRE(one.Get().known);
    REQUIRE_FALSE(one.Get().defined);

    Limits limits;
    limits.keep = 20;
    REQUIRE(one.Set(limits) == Status::Success);
    REQUIRE(one.HasUnsent());
    cloud.calls_before_failure = 1;
    REQUIRE(one.Synchronize(cloud) == CloudStatus::Unavailable);
    REQUIRE(one.HasUnsent());
    REQUIRE(open("pc1").Get().limits == limits);
    cloud.calls_before_failure = -1;
    REQUIRE(one.Synchronize(cloud) == CloudStatus::Success);
    REQUIRE_FALSE(one.HasUnsent());

    REQUIRE(two.Synchronize(cloud) == CloudStatus::Success);
    REQUIRE(two.Get().defined);
    REQUIRE(two.Get().limits == limits);
    limits.quota_enabled = true;
    REQUIRE(two.Set(limits) == Status::Success);
    REQUIRE(two.Synchronize(cloud) == CloudStatus::Success);
    REQUIRE(one.Synchronize(cloud) == CloudStatus::Success);
    REQUIRE(one.Get().limits == limits);

    SECTION("Another folder has its own") {
        REQUIRE_FALSE(open("pc1", "other").Get().defined);
    }
    SECTION("Two changes at the same time settle on the same one") {
        for (const auto& [device, keep] : {std::pair{"a", 5}, std::pair{"b", 6}}) {
            Limits change;
            change.keep = static_cast<std::uint32_t>(keep);
            cloud.objects["settings/" + LimitsName(9, device)] = Serialize(change);
        }
        REQUIRE(one.Synchronize(cloud) == CloudStatus::Success);
        REQUIRE(two.Synchronize(cloud) == CloudStatus::Success);
        REQUIRE(one.Get().limits.keep == 6);
        REQUIRE(two.Get().limits.keep == 6);
    }
    SECTION("A damaged change is ignored") {
        cloud.objects["settings/" + LimitsName(9, "a")] = "damaged";
        REQUIRE(one.Synchronize(cloud) == CloudStatus::Success);
        REQUIRE(one.Get().limits == limits);
    }
    SECTION("An emptied cloud gets them back") {
        cloud.objects.clear();
        REQUIRE(one.Synchronize(cloud) == CloudStatus::Success);
        REQUIRE(cloud.objects.size() == 1);
    }
}
