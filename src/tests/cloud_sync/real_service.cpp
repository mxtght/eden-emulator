// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "cloud_sync/backblaze.h"
#include "cloud_sync/cloud_folder.h"
#include "cloud_sync/sync_manager.h"
#include "tests/cloud_sync/temporary_save.h"

using namespace CloudSync;
using namespace std::chrono_literals;
using CloudSync::Test::SaveKey;
using CloudSync::Test::TemporarySave;

namespace {

std::optional<std::string> ReadEnvironment(const char* name) {
    char* value = nullptr;
    std::size_t size = 0;
#ifdef _WIN32
    if (_dupenv_s(&value, &size, name) != 0 || !value) {
        return std::nullopt;
    }
    const std::unique_ptr<char, decltype(&std::free)> owner{value, &std::free};
#else
    value = std::getenv(name);
    if (!value) {
        return std::nullopt;
    }
#endif
    return std::string{value};
}

std::map<std::string, std::string> ReadAll(const std::filesystem::path& directory) {
    std::map<std::string, std::string> files;
    for (const auto& entry : std::filesystem::recursive_directory_iterator{directory}) {
        if (entry.is_regular_file()) {
            files.emplace(PathToUtf8(entry.path().lexically_relative(directory)),
                          TemporarySave::ReadFrom(entry.path()));
        }
    }
    return files;
}

} // Anonymous namespace

/// Never runs by itself: needs a key limited to a bucket made for tests. Nothing is deleted there.
TEST_CASE("CloudSync: a real Backblaze bucket gives back identical files", "[.][cloud_sync_real]") {
    const auto id = ReadEnvironment("EDEN_ESSAI_B2_KEY_ID");
    const auto secret = ReadEnvironment("EDEN_ESSAI_B2_APPLICATION_KEY");
    const auto bucket_name = ReadEnvironment("EDEN_ESSAI_B2_BUCKET");
    if (!id || !secret || !bucket_name) {
        SKIP("no key");
    }
    // Compared outside of REQUIRE from now on: a failure must not print any of them.
    const BackblazeKey key{*id, *secret};
    const bool encrypted = GENERATE(false, true);
    const auto transport = CreateHttpTransport();
    BackblazeBrowser browser{*transport, key};
    std::vector<CloudDirectory> buckets;
    REQUIRE(browser.ListDirectories("", &buckets) == CloudStatus::Success);
    const auto bucket = std::ranges::find(buckets, *bucket_name, &CloudDirectory::name);
    const bool found = bucket != buckets.end();
    REQUIRE(found);
    std::random_device random;
    CloudDirectory directory;
    REQUIRE(browser.CreateDirectory(bucket->id, std::format("Essai é {:08x}", random()),
                                    &directory) == CloudStatus::Success);

    const auto open = [&] { return BackblazeProvider{*transport, key, directory.id}; };
    auto raw = open();
    const auto password =
        encrypted ? std::optional<std::string>{"essai-mdp-1"} : std::optional<std::string>{};
    FolderInfo info;
    REQUIRE(CreateFolder(raw, password, &info) == FolderStatus::Success);
    FolderInfo again;
    REQUIRE(OpenFolder(raw, password, &again) == FolderStatus::Success);
    const bool same_folder = again.id == info.id && again.master_key == info.master_key;
    REQUIRE(same_folder);
    std::unique_ptr<CloudProvider> hidden;
    if (encrypted) {
        const auto keys = FolderKeys::Derive(*info.master_key);
        const bool derived = keys.has_value();
        REQUIRE(derived);
        hidden = std::make_unique<EncryptedProvider>(raw, *keys);
    }
    CloudProvider& cloud = encrypted ? *hidden : raw;

    const auto options = [&](const TemporarySave& save, std::string device) {
        return SyncOptions{.root = save.root / "sync",
                           .work_root = save.root / "work",
                           .device = std::move(device),
                           .cloud_folder = info.id,
                           .first_retry = 1s,
                           .last_retry = 5s};
    };
    TemporarySave first;
    std::string large(20 * 1024 * 1024, '\0');
    std::mt19937 generator{random()};
    std::ranges::generate(large, [&] { return static_cast<char>(generator()); });
    first.Write("main.bin", "50 hours");
    first.Write("dossier é/日本 +%&#.sav", "accents");
    first.Write("empty.bin", "");
    first.Write("large.bin", large);
    const auto expected = ReadAll(first.Save());
    REQUIRE(expected.size() == 4);
    {
        SyncManager one{options(first, "pc1"), cloud, cloud};
        auto start = std::chrono::steady_clock::now();
        REQUIRE(one.RecordSave(SaveKey, first.Save()) == Status::Success);
        REQUIRE(one.WaitForUploads(300s));
        const auto whole = std::chrono::steady_clock::now() - start;
        first.Write("main.bin", "51 hours");
        start = std::chrono::steady_clock::now();
        REQUIRE(one.RecordSave(SaveKey, first.Save()) == Status::Success);
        REQUIRE(one.WaitForUploads(60s));
        std::cout << std::format("encrypted: {}, first upload of 20 MiB: {}, next small save: {}\n",
                                 encrypted,
                                 std::chrono::duration_cast<std::chrono::milliseconds>(whole),
                                 std::chrono::duration_cast<std::chrono::milliseconds>(
                                     std::chrono::steady_clock::now() - start));

        // The save disappears from this computer.
        std::filesystem::remove_all(first.Save());
        std::filesystem::create_directories(first.Save());
        const auto plan = one.PrepareLaunch(SaveKey, first.Save());
        REQUIRE(plan.action == LaunchAction::OfferRestore);
        REQUIRE(one.Update(SaveKey, first.Save(), plan.versions.at(0)).local == Status::Success);
        auto latest = expected;
        latest["main.bin"] = "51 hours";
        const bool identical = ReadAll(first.Save()) == latest;
        REQUIRE(identical);
    }
    // The computer is destroyed: another one starts from nothing, with its own connection.
    TemporarySave second;
    SyncManager two{options(second, "pc2"), cloud, cloud};
    std::vector<std::string> saves;
    REQUIRE(two.ListSaves(&saves) == CloudStatus::Success);
    REQUIRE(saves == std::vector<std::string>{std::string{SaveKey}});
    const auto plan = two.PrepareLaunch(SaveKey, second.Save());
    REQUIRE(plan.cloud_checked);
    REQUIRE_FALSE(plan.damaged);
    REQUIRE(plan.action == LaunchAction::OfferRestore);
    const auto result = two.Update(SaveKey, second.Save(), plan.versions.at(0));
    REQUIRE(result.cloud == CloudStatus::Success);
    REQUIRE(result.local == Status::Success);
    const bool identical = ReadAll(second.Save()) == ReadAll(first.Save());
    REQUIRE(identical);
    // The older version is still there.
    std::vector<VersionInfo> history;
    REQUIRE(two.GetHistory(SaveKey, &history, nullptr, second.Save()) == CloudStatus::Success);
    REQUIRE(history.size() == 2);
    REQUIRE(two.Choose(SaveKey, second.Save(), history.back().id, {history.front().id}).local ==
            Status::Success);
    const bool older = ReadAll(second.Save()) == expected;
    REQUIRE(older);
    REQUIRE(two.WaitForUploads(60s));
}
