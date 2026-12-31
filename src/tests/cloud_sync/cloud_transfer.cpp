// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "cloud_sync/cloud_transfer.h"
#include "tests/cloud_sync/fake_cloud.h"
#include "tests/cloud_sync/temporary_save.h"

using namespace CloudSync;
using CloudSync::Test::FakeCloud;
using CloudSync::Test::SaveKey;
using CloudSync::Test::TemporarySave;

namespace fs = std::filesystem;

namespace {

/// Every version visible in the cloud must be complete.
void RequireCompleteCloud(const FakeCloud& cloud) {
    for (const auto& [name, data] : cloud.objects) {
        if (!name.starts_with("saves/")) {
            continue;
        }
        const auto version = ParseVersion(data);
        REQUIRE(version);
        for (const auto& file : version->contents.files) {
            const auto blob = cloud.objects.find("blobs/" + file.digest.hash);
            REQUIRE(blob != cloud.objects.end());
            REQUIRE(HashBytes(blob->second) == file.digest.hash);
        }
        for (const auto& parent : version->parents) {
            REQUIRE(cloud.objects.contains("saves/" + std::string{SaveKey} + "/" + parent));
        }
    }
}

Status RestoreInto(const TemporarySave& computer, VersionStore& store, const Hash& id) {
    Restorer restorer{store, computer.Work()};
    return restorer.Restore(
        {.save_key = std::string{SaveKey}, .version = id, .save_directory = computer.Save()});
}

} // Anonymous namespace

TEST_CASE("CloudSync: a destroyed computer loses nothing that was sent",
          "[cloud_sync][cloud_restauration]") {
    FakeCloud cloud;
    Contents expected;
    Hash id;
    {
        TemporarySave destroyed;
        destroyed.Write("slot0/progress.bin", std::string("\0\xff\r\n\x1a", 5));
        destroyed.Write("slot0/é.sav", std::string(700000, 'z'));
        destroyed.Write("zero.bin", "");
        fs::create_directories(destroyed.Save() / "empty");
        VersionStore store{destroyed.StoreRoot(), "cloud"};
        id = destroyed.Snapshot(store);
        expected = destroyed.Current();
        const auto result = CloudTransfer{store, cloud}.UploadPending(SaveKey);
        REQUIRE(result.cloud == CloudStatus::Success);
        REQUIRE(result.local == Status::Success);
        REQUIRE(result.uploaded == 1);
        REQUIRE(store.ListPending(SaveKey).empty());
    }

    TemporarySave fresh;
    VersionStore store{fresh.StoreRoot(), "cloud"};
    CloudTransfer transfer{store, cloud};
    CloudTransfer::RemoteState remote;
    REQUIRE(transfer.FetchHistory(SaveKey, &remote) == CloudStatus::Success);
    REQUIRE_FALSE(remote.damaged);
    REQUIRE(remote.heads == std::vector{id});
    REQUIRE(store.ListVersions(SaveKey).empty());
    const auto result = transfer.Download(SaveKey, id);
    REQUIRE(result.cloud == CloudStatus::Success);
    REQUIRE(result.local == Status::Success);
    REQUIRE(RestoreInto(fresh, store, id) == Status::Success);
    REQUIRE(fresh.Current() == expected);
    REQUIRE(fresh.Read("slot0/progress.bin") == std::string("\0\xff\r\n\x1a", 5));
    REQUIRE(store.ListPending(SaveKey).empty());
}

TEST_CASE("CloudSync: an interrupted upload resumes", "[cloud_sync][cloud_perte]") {
    const bool answer_lost = GENERATE(false, true);
    TemporarySave save;
    FakeCloud cloud;
    cloud.answer_lost = answer_lost;
    std::vector<Hash> ids;
    {
        VersionStore store{save.StoreRoot(), "cloud"};
        for (int i = 0; i < 4; ++i) {
            save.Write("a.bin", "version " + std::to_string(i));
            save.Write("b" + std::to_string(i) + ".bin", std::to_string(i));
            ids.push_back(save.Snapshot(store, 1000 - i));
        }
        REQUIRE(store.ListPending(SaveKey) == ids);
    }

    // The network dies after each possible number of calls, and the emulator restarts every time.
    CloudStatus status = CloudStatus::Unavailable;
    for (int attempt = 0; status != CloudStatus::Success; ++attempt) {
        REQUIRE(attempt < 100);
        VersionStore store{save.StoreRoot(), "cloud"};
        // The last version takes five: its save, a look at the cloud, two new files, itself.
        cloud.calls_before_failure = attempt % 6;
        status = CloudTransfer{store, cloud}.UploadPending(SaveKey).cloud;
        RequireCompleteCloud(cloud);
    }
    VersionStore store{save.StoreRoot(), "cloud"};
    REQUIRE(store.ListPending(SaveKey).empty());
    REQUIRE(std::ranges::count_if(cloud.objects, [](const auto& object) {
                return object.first.starts_with("saves/");
            }) == 4);

    cloud.calls_before_failure = -1;
    cloud.puts = 0;
    REQUIRE(CloudTransfer{store, cloud}.UploadPending(SaveKey).cloud == CloudStatus::Success);
    REQUIRE(cloud.puts == 0);
}

TEST_CASE("CloudSync: a single failed call never publishes an incomplete version",
          "[cloud_sync][cloud_perte]") {
    // Two versions of two files each: six calls.
    const int failed_call = GENERATE(0, 1, 2, 3, 4, 5);
    const auto failure = GENERATE(CloudStatus::Unavailable, CloudStatus::Rejected);
    INFO("call " << failed_call);
    TemporarySave save;
    FakeCloud cloud;
    VersionStore store{save.StoreRoot(), "cloud"};
    for (const auto* data : {"1", "2"}) {
        save.Write("a.bin", std::string{"a"} + data);
        save.Write("b.bin", std::string{"b"} + data);
        static_cast<void>(save.Snapshot(store));
    }
    cloud.calls_before_failure = failed_call;
    cloud.fails_once = true;
    cloud.failure_status = failure;
    CloudTransfer transfer{store, cloud};
    REQUIRE(transfer.UploadPending(SaveKey).cloud == failure);
    RequireCompleteCloud(cloud);
    REQUIRE_FALSE(store.ListPending(SaveKey).empty());
    REQUIRE(transfer.UploadPending(SaveKey).cloud == CloudStatus::Success);
    RequireCompleteCloud(cloud);
    REQUIRE(store.ListPending(SaveKey).empty());
}

TEST_CASE("CloudSync: unchanged files are sent once", "[cloud_sync]") {
    TemporarySave save;
    FakeCloud cloud;
    save.Write("big.bin", std::string(100000, 'x'));
    save.Write("small.bin", "1");
    VersionStore store{save.StoreRoot(), "cloud"};
    CloudTransfer transfer{store, cloud};
    static_cast<void>(save.Snapshot(store));
    REQUIRE(transfer.UploadPending(SaveKey).uploaded == 1);
    cloud.puts = 0;
    save.Write("small.bin", "2");
    static_cast<void>(save.Snapshot(store));
    REQUIRE(transfer.UploadPending(SaveKey).uploaded == 1);
    REQUIRE(cloud.puts == 2);
}

TEST_CASE("CloudSync: a damaged local version does not block the others",
          "[cloud_sync][cloud_perte]") {
    TemporarySave save;
    FakeCloud cloud;
    save.Write("a.bin", "one");
    {
        VersionStore store{save.StoreRoot(), "cloud"};
        static_cast<void>(save.Snapshot(store));
        save.Write("a.bin", "two");
        static_cast<void>(save.Snapshot(store));
    }
    TemporarySave::WriteTo(save.Blob("one"), "bad");
    VersionStore store{save.StoreRoot(), "cloud"};
    const auto result = CloudTransfer{store, cloud}.UploadPending(SaveKey);
    REQUIRE(result.cloud == CloudStatus::Success);
    REQUIRE(result.local == Status::Corrupted);
    REQUIRE(result.uploaded == 1);
    REQUIRE(store.ListPending(SaveKey).size() == 1);
}

TEST_CASE("CloudSync: a damaged receipt causes a new upload", "[cloud_sync][cloud_perte]") {
    TemporarySave save;
    FakeCloud cloud;
    save.Write("a.bin", "one");
    VersionStore store{save.StoreRoot(), "cloud"};
    const auto id = save.Snapshot(store);
    CloudTransfer transfer{store, cloud};
    REQUIRE(transfer.UploadPending(SaveKey).uploaded == 1);
    TemporarySave::WriteTo(save.StoreRoot() / "saves" / SaveKey / "sent" / "cloud" / id, "");
    REQUIRE(transfer.UploadPending(SaveKey).uploaded == 1);
}

TEST_CASE("CloudSync: what was just received is not sent back", "[cloud_sync]") {
    TemporarySave first;
    TemporarySave second;
    FakeCloud cloud;
    first.Write("a.bin", "same");
    first.Write("b.bin", "same");
    first.Write("c.bin", "other");
    VersionStore source{first.StoreRoot(), "cloud"};
    const auto id = first.Snapshot(source);
    REQUIRE(CloudTransfer{source, cloud}.UploadPending(SaveKey).uploaded == 1);
    VersionStore store{second.StoreRoot(), "cloud"};
    const auto result = CloudTransfer{store, cloud}.Download(SaveKey, id);
    REQUIRE(result.local == Status::Success);
    REQUIRE_FALSE(result.to_send);
    REQUIRE(store.HasReceipt(SaveKey, id));
    REQUIRE(store.ListPending(SaveKey).empty());
}

TEST_CASE("CloudSync: a failed download changes nothing", "[cloud_sync][cloud_perte]") {
    TemporarySave first;
    TemporarySave second;
    FakeCloud cloud;
    first.Write("a.bin", "aaaa");
    first.Write("b.bin", "bbbb");
    Hash id;
    {
        VersionStore store{first.StoreRoot(), "cloud"};
        id = first.Snapshot(store);
        REQUIRE(CloudTransfer{store, cloud}.UploadPending(SaveKey).uploaded == 1);
    }
    second.Write("a.bin", "current");

    SECTION("Network cut at each call") {
        for (int calls = 0; calls < 3; ++calls) {
            TemporarySave computer;
            VersionStore store{computer.StoreRoot(), "cloud"};
            cloud.calls_before_failure = calls;
            REQUIRE(CloudTransfer{store, cloud}.Download(SaveKey, id).cloud ==
                    CloudStatus::Unavailable);
            REQUIRE(store.ListVersions(SaveKey).empty());
            REQUIRE(RestoreInto(computer, store, id) != Status::Success);
            // Then it comes back.
            cloud.calls_before_failure = -1;
            REQUIRE(CloudTransfer{store, cloud}.Download(SaveKey, id).local == Status::Success);
            REQUIRE(RestoreInto(computer, store, id) == Status::Success);
            REQUIRE(computer.Read("a.bin") == "aaaa");
        }
    }
    SECTION("Damaged file") {
        cloud.objects["blobs/" + *HashBytes("bbbb")] = "evil";
        VersionStore store{second.StoreRoot(), "cloud"};
        REQUIRE(CloudTransfer{store, cloud}.Download(SaveKey, id).local == Status::Corrupted);
        REQUIRE(store.ListVersions(SaveKey).empty());
        // Even once the current save is recorded, and could be replaced.
        static_cast<void>(second.Snapshot(store));
        REQUIRE(RestoreInto(second, store, id) == Status::NotFound);
    }
    SECTION("File larger than announced") {
        cloud.objects["blobs/" + *HashBytes("bbbb")] = std::string(1000, 'b');
        VersionStore store{second.StoreRoot(), "cloud"};
        REQUIRE(CloudTransfer{store, cloud}.Download(SaveKey, id).cloud == CloudStatus::NotFound);
    }
    SECTION("Full disk") {
        VersionStore store{second.StoreRoot(), "cloud"};
        SetWriteBudgetForTesting(5);
        const auto result = CloudTransfer{store, cloud}.Download(SaveKey, id);
        SetWriteBudgetForTesting(std::nullopt);
        REQUIRE(result.local == Status::IoError);
        REQUIRE(store.ListVersions(SaveKey).empty());
    }
    REQUIRE(second.Read("a.bin") == "current");
}

TEST_CASE("CloudSync: damaged or hostile remote versions are skipped",
          "[cloud_sync][cloud_perte]") {
    TemporarySave save;
    FakeCloud cloud;
    save.Write("a.bin", "good");
    VersionStore store{save.StoreRoot(), "cloud"};
    const auto id = save.Snapshot(store);
    CloudTransfer transfer{store, cloud};
    REQUIRE(transfer.UploadPending(SaveKey).uploaded == 1);

    const auto prefix = "saves/" + std::string{SaveKey} + "/";
    cloud.objects[prefix + "not-a-hash"] = "x";
    cloud.objects[prefix + Hash(64, 'a')] = "not a version";
    Version hostile{.save_key = std::string{SaveKey}, .device = "pc9"};
    hostile.contents.files = {{"../../outside.bin", {*HashBytes("good"), 4}}};
    const auto text = Serialize(hostile);
    cloud.objects[prefix + *HashBytes(text)] = text;
    // Genuine, but belongs to another save.
    auto other = *store.LoadVersion(SaveKey, id);
    other.save_key = "other";
    const auto other_text = Serialize(other);
    cloud.objects[prefix + *HashBytes(other_text)] = other_text;

    CloudTransfer::RemoteState remote;
    REQUIRE(transfer.FetchHistory(SaveKey, &remote) == CloudStatus::Success);
    REQUIRE(remote.damaged);
    REQUIRE(remote.heads == std::vector{id});
    REQUIRE(transfer.Download(SaveKey, *HashBytes(text)).local == Status::Corrupted);
}

TEST_CASE("CloudSync: a computer that lags behind sees a newer save", "[cloud_sync][cloud_perte]") {
    TemporarySave first;
    TemporarySave second;
    FakeCloud cloud;
    VersionStore store1{first.StoreRoot(), "cloud"};
    VersionStore store2{second.StoreRoot(), "cloud"};
    CloudTransfer transfer1{store1, cloud};
    CloudTransfer transfer2{store2, cloud};
    first.Write("a.bin", "one");
    const auto one = first.Snapshot(store1, 99999);
    REQUIRE(transfer1.UploadPending(SaveKey).uploaded == 1);
    REQUIRE(transfer2.Download(SaveKey, one).local == Status::Success);
    REQUIRE(RestoreInto(second, store2, one) == Status::Success);

    // The clock of the first computer went back in time.
    first.Write("a.bin", "two");
    static_cast<void>(first.Snapshot(store1, 2));
    first.Write("a.bin", "three");
    const auto three = first.Snapshot(store1, 1);
    REQUIRE(transfer1.UploadPending(SaveKey).uploaded == 2);

    CloudTransfer::RemoteState remote;
    REQUIRE(transfer2.FetchHistory(SaveKey, &remote) == CloudStatus::Success);
    REQUIRE(remote.heads == std::vector{three});
    const auto load = [&store2](const Hash& id) { return store2.LoadVersion(SaveKey, id); };
    REQUIRE(Compare(one, three, load) == Relation::RemoteNewer);

    // Both play before synchronizing: nothing is overwritten.
    second.Write("a.bin", "other");
    const auto other = second.Snapshot(store2, 500000);
    REQUIRE(transfer2.UploadPending(SaveKey).uploaded == 1);
    REQUIRE(transfer1.FetchHistory(SaveKey, &remote) == CloudStatus::Success);
    REQUIRE(remote.heads.size() == 2);
    REQUIRE(Compare(other, three, load) == Relation::Diverged);
}

TEST_CASE("CloudSync: a file damaged after its check is recorded again",
          "[cloud_sync][cloud_perte]") {
    TemporarySave save;
    FakeCloud cloud;
    VersionStore store{save.StoreRoot(), "cloud"};
    save.Write("a.bin", "one");
    static_cast<void>(save.Snapshot(store));
    TemporarySave::WriteTo(save.Blob("one"), "bad");
    save.Write("b.bin", "two");
    static_cast<void>(save.Snapshot(store));
    REQUIRE(CloudTransfer{store, cloud}.UploadPending(SaveKey).uploaded == 2);
    RequireCompleteCloud(cloud);
}

TEST_CASE("CloudSync: a version never sent does not pass for sent", "[cloud_sync][cloud_perte]") {
    TemporarySave save;
    FakeCloud cloud;
    VersionStore store{save.StoreRoot(), "cloud"};
    CloudTransfer transfer{store, cloud};
    save.Write("a.bin", "one");
    static_cast<void>(save.Snapshot(store));
    REQUIRE(transfer.UploadPending(SaveKey).uploaded == 1);
    save.Write("b.bin", "two");
    const auto id = save.Snapshot(store);

    SECTION("Its file cannot be read for a moment") {
        // Already checked once: the store believes that it is there.
        TemporarySave::WriteTo(save.Blob("two"), "bad");
        const auto result = transfer.Download(SaveKey, id);
        REQUIRE((result.cloud != CloudStatus::Success || result.local != Status::Success));
        REQUIRE(store.ListPending(SaveKey) == std::vector{id});
        TemporarySave::WriteTo(save.Blob("two"), "two");
    }
    SECTION("The cloud has its damaged file") {
        TemporarySave::WriteTo(save.Blob("one"), "bad");
        const auto result = transfer.Download(SaveKey, id);
        REQUIRE(result.cloud == CloudStatus::Success);
        REQUIRE(result.local == Status::Success);
        REQUIRE(store.VerifyVersion(SaveKey, id) == Status::Success);
        REQUIRE(store.ListPending(SaveKey) == std::vector{id});
    }
    REQUIRE(transfer.UploadPending(SaveKey).uploaded == 1);
    REQUIRE(store.ListPending(SaveKey).empty());
    RequireCompleteCloud(cloud);
}
