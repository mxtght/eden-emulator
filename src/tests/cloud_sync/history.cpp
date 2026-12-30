// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <chrono>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "cloud_sync/file_util.h"
#include "cloud_sync/history.h"

using namespace CloudSync;

namespace {

/// Versions that only exist in memory, and hold one file.
struct Versions {
    Hash Add(const std::string& save, std::vector<Hash> parents, Origin origin = Origin::Commit) {
        const auto file = HashBytes(save);
        REQUIRE(file);
        Version version{.save_key = "account-1", .parents = std::move(parents), .origin = origin};
        version.created = static_cast<std::int64_t>(all.size());
        version.contents.files.push_back(
            {.path = "a.bin", .digest = {.hash = *file, .size = save.size()}});
        const auto id = HashBytes(Serialize(version));
        REQUIRE(id);
        all.emplace(*id, std::move(version));
        return *id;
    }
    [[nodiscard]] History Compare(const std::vector<Hash>& versions,
                                  const std::optional<Hash>& preferred = {}) const {
        return {versions,
                [this](const Hash& id) {
                    const auto it = all.find(id);
                    return it == all.end() ? std::nullopt : std::optional{it->second};
                },
                preferred};
    }
    std::unordered_map<Hash, Version> all;
};

} // Anonymous namespace

TEST_CASE("CloudSync: competing versions are compared", "[cloud_sync][cloud_perte]") {
    Versions versions;
    const auto start = versions.Add("50 hours", {});
    const auto twin = versions.Add("50 hours", {});
    const auto played = versions.Add("60 hours", {start});

    SECTION("What another one went through is older") {
        const auto history = versions.Compare({twin, played});
        REQUIRE(history.Latest() == std::vector{played});
        REQUIRE(history.IsReplaced(twin, played));
        REQUIRE(history.Twins().empty());
    }
    SECTION("Step by step") {
        // The last one only went through a 60 hours that knew nothing of the 50 hours: alone, it
        // would not replace the first one.
        const auto copied = versions.Add("60 hours", {});
        const auto further = versions.Add("70 hours", {played});
        const auto last = versions.Add("80 hours", {versions.Add("70 hours", {copied, twin})});
        REQUIRE(versions.Compare({played, last}).Latest().size() == 2);
        const auto history = versions.Compare({played, further, last});
        REQUIRE(history.Latest() == std::vector{last});
        REQUIRE(history.IsReplaced(played, last));
    }
    SECTION("Separate progress is kept, each save once") {
        const auto other = versions.Add("55 hours", {twin});
        const auto same = versions.Add("55 hours", {});
        REQUIRE(versions.Compare({played, other, same}).Latest().size() == 2);
    }
    SECTION("Going back on purpose is not older") {
        const auto back = versions.Add("50 hours", {played, start}, Origin::Restore);
        const auto further = versions.Add("70 hours", {played});
        REQUIRE(versions.Compare({back, further}).Latest().size() == 2);
    }
    SECTION("What only one of them went through is never hidden") {
        const auto other = versions.Add("55 hours", {twin});
        const auto back = versions.Add("50 hours", {other});
        const auto history = versions.Compare({back, played});
        REQUIRE(history.Latest().size() == 2);
        REQUIRE_FALSE(history.IsReplaced(back, played));
    }
    SECTION("The same save, each knowing something else") {
        const auto one = versions.Add("60 hours", {start, versions.Add("20 hours", {})});
        const auto two = versions.Add("60 hours", {start, versions.Add("30 hours", {})});
        for (const auto& preferred : {one, two}) {
            const auto history = versions.Compare({one, two}, preferred);
            REQUIRE(history.Latest() == std::vector{preferred});
            REQUIRE(history.Twins() == std::vector{preferred == one ? two : one});
        }
    }
    SECTION("What replaces the preferred one stands for the same save") {
        // Whatever the order of the identifiers.
        for (int i = 0; i < 32; ++i) {
            const auto number = std::to_string(i);
            const auto dropped = versions.Add("40 hours " + number, {});
            const auto chosen = versions.Add("60 hours " + number, {});
            const auto other = versions.Add("30 hours " + number, {});
            const auto one = versions.Add("60 hours " + number, {dropped, chosen});
            const auto two = versions.Add("60 hours " + number, {other, chosen});
            for (const auto& local : {dropped, chosen}) {
                const auto history = versions.Compare({one, two, local}, local);
                REQUIRE(history.Latest().size() == 1);
                REQUIRE(history.Twins().size() == 1);
                REQUIRE(history.IsReplaced(local, history.Latest().front()));
            }
            REQUIRE(versions.Compare({one, two, dropped}, dropped).Latest() == std::vector{one});
        }
    }
    SECTION("Nothing is assumed when a part of the past is missing") {
        const auto one = versions.Add("60 hours", {Hash(64, 'b')});
        const auto two = versions.Add("70 hours", {versions.Add("60 hours", {})});
        REQUIRE(versions.Compare({one, two}).Latest().size() == 2);
    }
    SECTION("Two that went through each other are both kept") {
        const auto one = versions.Add("60 hours", {versions.Add("70 hours", {})});
        const auto two = versions.Add("70 hours", {versions.Add("60 hours", {})});
        const auto history = versions.Compare({one, two});
        REQUIRE(history.Latest().size() == 2);
        REQUIRE_FALSE(history.IsReplaced(one, two));
    }
    SECTION("An unreadable one is never left out") {
        const Hash missing(64, 'a');
        const auto latest = versions.Compare({missing, played}).Latest();
        REQUIRE(std::ranges::contains(latest, missing));
        REQUIRE(std::ranges::contains(latest, played));
    }
}

TEST_CASE("CloudSync: a cloud full of competing versions does not block Eden", "[cloud_sync]") {
    // Anyone who can write in the folder can add them.
    Versions versions;
    auto last = versions.Add("0", {});
    for (int i = 1; i < 1000; ++i) {
        last = versions.Add(std::to_string(i), {last});
    }
    std::vector<Hash> heads;
    for (int i = 0; i < 1000; ++i) {
        heads.push_back(versions.Add("head " + std::to_string(i), {last},
                                     i % 2 == 0 ? Origin::Commit : Origin::Merge));
    }
    const auto start = std::chrono::steady_clock::now();
    REQUIRE(versions.Compare(heads).Latest().size() == heads.size());
    // Far more than needed, even on a slow computer: comparing them two by two took minutes.
    REQUIRE(std::chrono::steady_clock::now() - start < std::chrono::seconds{20});
}
