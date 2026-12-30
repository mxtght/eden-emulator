// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <system_error>

#include <catch2/catch_test_macros.hpp>

#include "cloud_sync/restorer.h"
#include "cloud_sync/snapshot.h"
#include "cloud_sync/version_store.h"

namespace CloudSync::Test {

inline constexpr std::string_view SaveKey = "account-0-0100000000001000";

/// A made-up save and its store, in a temporary directory removed at the end.
/// Real saves are never involved.
struct TemporarySave {
    TemporarySave() {
        std::random_device random;
        root = std::filesystem::temp_directory_path() /
               std::format("eden-cloud-sync-test-{:08x}{:08x}", random(), random());
        std::filesystem::create_directories(root / "save");
    }

    ~TemporarySave() {
        SetWriteBudgetForTesting(std::nullopt);
        std::error_code ec;
        std::filesystem::remove_all(root, ec);
    }

    TemporarySave(const TemporarySave&) = delete;
    TemporarySave& operator=(const TemporarySave&) = delete;

    static void WriteTo(const std::filesystem::path& path, std::string_view data) {
        std::filesystem::create_directories(path.parent_path());
        std::ofstream file{path, std::ios::binary | std::ios::trunc};
        file << data;
        file.close();
        REQUIRE(file.good());
    }

    static std::string ReadFrom(const std::filesystem::path& path) {
        std::ifstream file{path, std::ios::binary};
        REQUIRE(file.good());
        return {std::istreambuf_iterator<char>{file}, {}};
    }

    void Write(std::string_view name, std::string_view data) const {
        WriteTo(Save() / Utf8ToPath(name), data);
    }

    [[nodiscard]] std::string Read(std::string_view name) const {
        return ReadFrom(Save() / Utf8ToPath(name));
    }

    [[nodiscard]] std::filesystem::path Save() const {
        return root / "save";
    }

    [[nodiscard]] std::filesystem::path StoreRoot() const {
        return root / "store";
    }

    [[nodiscard]] std::filesystem::path Work() const {
        return root / "work";
    }

    [[nodiscard]] std::filesystem::path Blob(std::string_view data) const {
        const auto hash = HashBytes(data);
        REQUIRE(hash);
        return StoreRoot() / "blobs" / hash->substr(0, 2) / *hash;
    }

    static SnapshotRequest Request(std::int64_t created = 1000) {
        return {.save_key = std::string{SaveKey},
                .device = "pc1",
                .created = created,
                .origin = Origin::Commit};
    }

    Hash Snapshot(VersionStore& store, std::int64_t created = 1000) const {
        Hash id;
        REQUIRE(TakeSnapshot(store, Save(), Request(created), &id) == Status::Success);
        return id;
    }

    [[nodiscard]] Contents Current() const {
        Contents contents;
        REQUIRE(ReadContents(Save(), &contents) == Status::Success);
        return contents;
    }

    std::filesystem::path root;
};

} // namespace CloudSync::Test
