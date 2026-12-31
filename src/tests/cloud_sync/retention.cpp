// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <filesystem>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "cloud_sync/file_util.h"
#include "cloud_sync/limits.h"
#include "cloud_sync/retention.h"
#include "tests/cloud_sync/temporary_save.h"

using namespace CloudSync;
using CloudSync::Test::SaveKey;
using CloudSync::Test::TemporarySave;

namespace fs = std::filesystem;

namespace {

/// Versions that only exist in memory.
struct Versions {
    Hash Add(std::int64_t created, std::vector<Hash> parents) {
        Version version;
        version.save_key = SaveKey;
        version.device = "pc1";
        version.created = created;
        version.parents = std::move(parents);
        const auto name = std::to_string(all.size());
        version.contents.files.push_back(
            {.path = "a.bin", .digest = {.hash = *HashBytes(name), .size = name.size()}});
        const auto text = Serialize(version);
        const auto id = *HashBytes(text);
        all.emplace(id, version);
        texts.emplace(id, text);
        return id;
    }
    [[nodiscard]] Ancestry Of(const std::vector<Hash>& versions) const {
        return {versions, [this](const Hash& id) {
                    const auto it = all.find(id);
                    return it == all.end() ? std::nullopt : std::optional{it->second};
                }};
    }
    std::unordered_map<Hash, Version> all;
    std::unordered_map<Hash, std::string> texts;
};

std::vector<Hash> Sorted(std::vector<Hash> list) {
    std::ranges::sort(list);
    return list;
}

} // Anonymous namespace

TEST_CASE("CloudSync: only the oldest versions expire", "[cloud_sync][cloud_perte]") {
    Versions versions;
    std::vector<Hash> line;
    for (int i = 0; i < 15; ++i) {
        // The clock goes backwards: it must not matter.
        line.push_back(
            versions.Add(1000 - i, line.empty() ? std::vector<Hash>{} : std::vector{line.back()}));
    }

    SECTION("The last ones of a line are kept, whatever the clock says") {
        const auto ancestry = versions.Of(line);
        REQUIRE(ancestry.Heads() == std::vector{line.back()});
        REQUIRE(Sorted(ancestry.Expired(10)) == Sorted({line.begin(), line.begin() + 5}));
        REQUIRE(ancestry.Expired(15).empty());
    }
    SECTION("The current one is kept even with the lowest limit") {
        REQUIRE(Sorted(versions.Of(line).Expired(1)) == Sorted({line.begin(), line.end() - 1}));
    }
    SECTION("Both sides of a conflict are kept") {
        const auto old_side = versions.Add(1, {line[0]});
        auto all = line;
        all.push_back(old_side);
        const auto ancestry = versions.Of(all);
        REQUIRE(Sorted(ancestry.Heads()) == Sorted({line.back(), old_side}));
        REQUIRE_FALSE(std::ranges::contains(ancestry.Expired(1), old_side));
        REQUIRE_FALSE(std::ranges::contains(ancestry.Expired(1), line.back()));
    }
    SECTION("Versions are linked through those that are gone") {
        const auto ancestry = versions.Of({line[0], line[14]});
        REQUIRE(ancestry.Heads() == std::vector{line[14]});
        REQUIRE(ancestry.Missing().empty());
    }
    SECTION("An unreadable ancestor is reported") {
        versions.all.erase(line[7]);
        REQUIRE(versions.Of(line).Missing().contains(line[7]));
    }
}

TEST_CASE("CloudSync: packs keep descriptions intact", "[cloud_sync][cloud_perte]") {
    Versions versions;
    const auto first = versions.Add(1, {});
    versions.Add(2, {first});
    const auto packs = SplitIntoPacks(versions.texts);
    REQUIRE(packs.size() == 1);
    const auto text = Serialize(packs[0]);
    const auto read = ParsePack(SaveKey, text);
    REQUIRE(read);
    REQUIRE(read->versions == versions.texts);

    REQUIRE_FALSE(ParsePack("account-0-0100000000002000", text));
    REQUIRE_FALSE(ParsePack(SaveKey, text.substr(0, text.size() - 1)));
    REQUIRE_FALSE(ParsePack(SaveKey, text + "5"));
    REQUIRE_FALSE(ParsePack(SaveKey, text + "99999999999999999999999\n"));
    REQUIRE_FALSE(ParsePack(SaveKey, "eden-cloud-sync-pack 1\n"));
    REQUIRE_FALSE(ParsePack(SaveKey, ""));

    REQUIRE(ReadPackName(PackName(first)) == first);
    REQUIRE_FALSE(ReadPackName(first));
    REQUIRE_FALSE(ReadPackName("pack-../x"));
}

TEST_CASE("CloudSync: pruning keeps the ancestry and the files in use",
          "[cloud_sync][cloud_perte]") {
    TemporarySave save;
    VersionStore store{save.StoreRoot(), "cloud"};
    save.Write("shared.bin", "shared");
    std::vector<Hash> ids;
    for (int i = 0; i < 4; ++i) {
        save.Write("a.bin", "progress " + std::to_string(i));
        ids.push_back(save.Snapshot(store, 1000 + i));
    }
    REQUIRE(store.ListDirectoryHeads() == std::unordered_set{ids[3]});

    REQUIRE(store.Prune(SaveKey, {ids[0], ids[1]}) == Status::Success);
    REQUIRE(store.RemoveUnusedBlobs() == Status::Success);
    REQUIRE(store.ListVersions(SaveKey) == Sorted({ids[2], ids[3]}));
    REQUIRE(store.ListHeads(SaveKey) == std::vector{ids[3]});
    REQUIRE_FALSE(fs::exists(save.Blob("progress 0")));
    REQUIRE_FALSE(fs::exists(save.Blob("progress 1")));
    REQUIRE(store.VerifyVersion(SaveKey, ids[2]) == Status::Success);
    REQUIRE(store.VerifyVersion(SaveKey, ids[3]) == Status::Success);
    const VersionLoader load = [&](const Hash& id) { return store.LoadVersion(SaveKey, id); };
    REQUIRE(Compare(ids[0], ids[3], load) == Relation::RemoteNewer);
    REQUIRE_FALSE(store.IsArchived(SaveKey, ids[0]));

    SECTION("A pack replaces the separate descriptions") {
        const auto text = Serialize(SplitIntoPacks(store.ReadPruned(SaveKey)).at(0));
        const auto hash = *HashBytes(text);
        REQUIRE(store.AddPack(SaveKey, hash, "other") == Status::Corrupted);
        REQUIRE(store.AddPack(SaveKey, hash, text) == Status::Success);
        REQUIRE(store.ReadPruned(SaveKey).empty());
        REQUIRE(store.IsArchived(SaveKey, ids[0]));
        REQUIRE_FALSE(store.IsArchived(SaveKey, ids[2]));
        REQUIRE_FALSE(store.HasReceipt(SaveKey, hash));
        REQUIRE(store.AddReceipt(SaveKey, hash, store.ReceiptMark(SaveKey).value()) ==
                Status::Success);
        REQUIRE(store.HasReceipt(SaveKey, hash));

        const VersionStore other{save.StoreRoot(), "cloud"};
        REQUIRE(Compare(ids[0], ids[3], [&](const Hash& id) {
                    return other.LoadVersion(SaveKey, id);
                }) == Relation::RemoteNewer);
        REQUIRE(other.ReadPack(SaveKey, hash).size() == 2);
    }
    SECTION("A version that came back is not described as removed") {
        const auto version = store.LoadVersion(SaveKey, ids[1]);
        TemporarySave::WriteTo(save.Blob("progress 1"), "progress 1");
        Hash again;
        REQUIRE(store.AddVersion(*version, &again) == Status::Success);
        REQUIRE(again == ids[1]);
        const auto pruned = store.ReadPruned(SaveKey);
        REQUIRE(pruned.contains(ids[0]));
        REQUIRE_FALSE(pruned.contains(ids[1]));
    }
    SECTION("Nothing is removed while a version cannot be read") {
        TemporarySave::WriteTo(save.StoreRoot() / "saves" / SaveKey / "versions" / ids[2], "x");
        TemporarySave::WriteTo(save.Blob("unknown"), "unknown");
        REQUIRE(store.RemoveUnusedBlobs() == Status::Corrupted);
        REQUIRE(fs::exists(save.Blob("unknown")));
        REQUIRE(fs::exists(save.Blob("progress 2")));
    }
    SECTION("A full disk removes nothing") {
        SetWriteBudgetForTesting(0);
        REQUIRE(store.Prune(SaveKey, {ids[2]}) != Status::Success);
        SetWriteBudgetForTesting(std::nullopt);
        REQUIRE(store.VerifyVersion(SaveKey, ids[2]) == Status::Success);
    }
}

TEST_CASE("CloudSync: shared limits are checked", "[cloud_sync]") {
    Limits limits;
    REQUIRE(limits.keep == 10);
    REQUIRE_FALSE(limits.quota_enabled);
    REQUIRE(limits.quota == 10 * Gigabyte);
    REQUIRE(ParseLimits(Serialize(limits)) == limits);
    REQUIRE(GetQuotaLevel(limits, 50 * Gigabyte) == QuotaLevel::Normal);

    limits.quota_enabled = true;
    REQUIRE(GetQuotaLevel(limits, 8 * Gigabyte - 1) == QuotaLevel::Normal);
    REQUIRE(GetQuotaLevel(limits, 8 * Gigabyte) == QuotaLevel::Reminder);
    REQUIRE(GetQuotaPercent(limits, 8'600 * Megabyte) == 86);
    REQUIRE(GetQuotaLevel(limits, 10 * Gigabyte) == QuotaLevel::Reminder);
    REQUIRE(GetQuotaLevel(limits, 10 * Gigabyte + 1) == QuotaLevel::Exceeded);
    limits.reminder_enabled = false;
    REQUIRE(GetQuotaLevel(limits, 9 * Gigabyte) == QuotaLevel::Normal);
    limits.block_uploads = false;
    limits.keep = Limits::MaxKeep;
    limits.quota = Limits::MaxQuota;
    REQUIRE(ParseLimits(Serialize(limits)) == limits);
    REQUIRE(GetQuotaPercent(limits, Limits::MaxQuota) == 100);

    limits.keep = 0;
    REQUIRE_FALSE(ParseLimits(Serialize(limits)));
    limits.keep = Limits::MaxKeep + 1;
    REQUIRE_FALSE(ParseLimits(Serialize(limits)));
    REQUIRE_FALSE(ParseLimits(""));
    REQUIRE_FALSE(ParseLimits("{}"));

    REQUIRE(ReadLimitsName(LimitsName(12, "pc1")) == 12);
    REQUIRE(LimitsName(9, "z") < LimitsName(10, "a"));
    REQUIRE_FALSE(ReadLimitsName("12-pc1"));
    REQUIRE_FALSE(ReadLimitsName("00000000x2-pc1"));
}
