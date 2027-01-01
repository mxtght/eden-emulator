// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "cloud_sync/backblaze.h"
#include "cloud_sync/cloud_folder.h"
#include "cloud_sync/file_util.h"
#include "cloud_sync/json.h"
#include "cloud_sync/onedrive.h"
#include "cloud_sync/platform.h"
#include "cloud_sync/service.h"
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

/// OneDrive only updates the size of a folder some time after a change.
bool MeasuresSoon(CloudProvider& cloud, const std::function<bool(std::uint64_t)>& expected) {
    const auto start = std::chrono::steady_clock::now();
    std::uint64_t size{};
    while (std::chrono::steady_clock::now() - start < 600s) {
        if (cloud.MeasureUsage(&size) == CloudStatus::Success && expected(size)) {
            std::cout << std::format("size known after {}\n",
                                     std::chrono::duration_cast<std::chrono::milliseconds>(
                                         std::chrono::steady_clock::now() - start));
            return true;
        }
        std::this_thread::sleep_for(2s);
    }
    std::cout << std::format("last size: {}\n", size);
    return false;
}

/// Only removes what it has just stored.
void CheckRemoval(CloudProvider& cloud) {
    // The folder always holds its own description.
    std::uint64_t before{};
    REQUIRE(MeasuresSoon(cloud, [&](std::uint64_t size) {
        before = size;
        return size != 0;
    }));
    const std::string old_data(1000, 'a');
    REQUIRE(cloud.Put("blobs/essai-1", old_data) == CloudStatus::Success);
    REQUIRE(cloud.Put("blobs/essai-2", old_data) == CloudStatus::Success);
    std::vector<CloudObject> objects;
    REQUIRE(cloud.ListObjects("blobs", &objects) == CloudStatus::Success);
    std::erase_if(objects, [](const CloudObject& object) { return object.name == "essai-0"; });
    REQUIRE(objects.size() == 2);
    std::ranges::sort(objects, {}, &CloudObject::name);
    REQUIRE(objects[0].name == "essai-1");
    REQUIRE(objects[0].size >= 1000);
    const auto expected = before + objects[0].size + objects[1].size;
    REQUIRE(MeasuresSoon(cloud, [&](std::uint64_t size) { return size == expected; }));

    std::string data;
    REQUIRE(cloud.Remove(objects[1]) == CloudStatus::Success);
    REQUIRE(cloud.Remove(objects[1]) == CloudStatus::Success);
    REQUIRE(cloud.Get("blobs/essai-2", 1000, &data) == CloudStatus::NotFound);
    // Stored again after the listing: it must outlive the removal of the older copy.
    REQUIRE(cloud.Renew("blobs/essai-1", old_data) == CloudStatus::Success);
    REQUIRE(cloud.Remove(objects[0]) == CloudStatus::Success);
    REQUIRE(cloud.Get("blobs/essai-1", 1000, &data) == CloudStatus::Success);
    REQUIRE(data == old_data);
    REQUIRE(cloud.ListObjects("blobs", &objects) == CloudStatus::Success);
    std::erase_if(objects, [](const CloudObject& object) { return object.name == "essai-0"; });
    REQUIRE(objects.size() == 1);
    REQUIRE(cloud.Remove(objects[0]) == CloudStatus::Success);
    REQUIRE(MeasuresSoon(cloud, [&](std::uint64_t size) { return size == before; }));
}

std::vector<CloudObject> ListBlobs(CloudProvider& cloud) {
    std::vector<CloudObject> objects;
    REQUIRE(cloud.ListObjects("blobs", &objects) == CloudStatus::Success);
    return objects;
}

/// The whole cleanup, on a folder made for this trial. Only the clock is fake: the files are kept
/// for ten minutes otherwise.
void CheckCleaning(CloudProvider& cloud, const std::string& folder) {
    constexpr std::string_view Key = "account-0-0100000000001234";
    constexpr Limits Chosen{.keep = 3, .quota_enabled = true};
    const auto blobs_before = ListBlobs(cloud).size();
    std::atomic<int> minutes{100};
    const auto options = [&](const TemporarySave& save, const char* device) {
        SyncOptions result;
        result.root = save.root / "sync";
        result.work_root = save.root / "work";
        result.device = device;
        result.cloud_folder = folder;
        result.first_retry = 1s;
        result.last_retry = 5s;
        result.clean_delay = 2s;
        result.resume_clean_delay = 200ms;
        result.safety_clock = [&minutes] { return std::chrono::minutes{minutes.load()}; };
        return result;
    };
    const auto eventually = [&](const auto& condition) {
        const auto end = std::chrono::steady_clock::now() + 90s + 2 * cloud.MeasureDelay();
        while (std::chrono::steady_clock::now() < end) {
            if (condition()) {
                return true;
            }
            std::this_thread::sleep_for(500ms);
        }
        return false;
    };
    TemporarySave first;
    {
        SyncManager one{options(first, "pc3"), cloud, cloud};
        REQUIRE(one.SetLimits(Chosen) == Status::Success);
        for (int i = 0; i < 6; ++i) {
            first.Write("main.bin", std::format("{} hours", i) + std::string(100'000, 'x'));
            REQUIRE(one.RecordSave(Key, first.Save()) == Status::Success);
            REQUIRE(one.WaitForUploads(60s));
        }
        // The files are kept for ten minutes. Not faster than a whole survey: one that seems to
        // last for minutes gives up.
        const auto pause = cloud.MeasureDelay().count() != 0 ? 40s : 0s;
        auto next = std::chrono::steady_clock::now();
        std::optional<CleaningState> seen;
        REQUIRE(eventually([&] {
            if (std::chrono::steady_clock::now() >= next) {
                minutes += 11;
                next = std::chrono::steady_clock::now() + pause;
            }
            const auto cleaning = one.GetState().cleaning;
            if (seen != cleaning) {
                seen = cleaning;
                std::cout << std::format("cleaning state: {}\n", static_cast<int>(cleaning));
            }
            return cleaning == CleaningState::Normal && ListBlobs(cloud).size() == blobs_before + 3;
        }));
        const bool applied = one.GetState().limits.limits == Chosen;
        REQUIRE(applied);
        // The three versions that are left, and what describes them.
        std::uint64_t files{};
        for (const auto& blob : ListBlobs(cloud)) {
            files += blob.size;
        }
        std::uint64_t size{};
        REQUIRE(MeasuresSoon(cloud, [&](std::uint64_t measured) {
            size = measured;
            return size > files && size < files + 50'000;
        }));
        REQUIRE(eventually([&] { return one.GetState().usage == size; }));
    }
    // Another computer gets the settings and the versions that are left, whole.
    TemporarySave second;
    SyncManager two{options(second, "pc4"), cloud, cloud};
    REQUIRE(eventually([&] { return two.GetState().limits.known; }));
    REQUIRE(two.GetState().limits.limits.keep == 3);
    std::vector<VersionInfo> history;
    REQUIRE(two.GetHistory(Key, &history, nullptr, second.Save()) == CloudStatus::Success);
    REQUIRE(history.size() == 3);
    const auto plan = two.PrepareLaunch(Key, second.Save());
    REQUIRE_FALSE(plan.damaged);
    REQUIRE(plan.action == LaunchAction::OfferRestore);
    REQUIRE(two.Update(Key, second.Save(), plan.versions.at(0)).local == Status::Success);
    const bool latest = ReadAll(second.Save()) == ReadAll(first.Save());
    REQUIRE(latest);
    REQUIRE(two.Choose(Key, second.Save(), history.back().id, {history.front().id}).local ==
            Status::Success);
    const bool oldest = ReadAll(second.Save()).at("main.bin").starts_with("3 hours");
    REQUIRE(oldest);
    REQUIRE(two.WaitForUploads(60s));
}

/// Everything a folder goes through, from its creation. It must be a new one.
void CheckFolder(CloudProvider& raw, bool encrypted, bool check_removal = true) {
    std::random_device random;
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
    if (check_removal) {
        CheckRemoval(cloud);
    }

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
    CheckCleaning(cloud, info.id);
}

} // Anonymous namespace

/// Never runs by itself: needs a key limited to a bucket made for tests.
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
    std::vector<CloudDirectory> folders;
    REQUIRE(browser.ListDirectories(bucket->id, &folders) == CloudStatus::Success);
    std::random_device random;
    CloudDirectory directory;
    REQUIRE(browser.CreateDirectory(bucket->id, std::format("Essai é {:08x}", random()),
                                    &directory) == CloudStatus::Success);

    BackblazeProvider cloud{*transport, key, directory.id};
    CheckFolder(cloud, encrypted);
}

/// Never runs by itself either: needs the data of a trial Eden, connected to an account made for
/// tests. Nothing is deleted there.
TEST_CASE("CloudSync: a real OneDrive gives back identical files", "[.][cloud_sync_real]") {
    const auto path = ReadEnvironment("EDEN_ESSAI_ONEDRIVE");
    if (!path) {
        SKIP("no account");
    }
    const auto root = Utf8ToPath(*path);
    std::random_device random;
    // The folder keeps the saves of the previous trials.
    const auto key = std::format("account-0-01{:06x}{:08x}", random() & 0xFFFFFF, random());
    TemporarySave first;
    TemporarySave second;
    std::string large(20 * 1024 * 1024, '\0');
    std::mt19937 generator{random()};
    std::ranges::generate(large, [&] { return static_cast<char>(generator()); });
    first.Write("main.bin", "50 hours");
    first.Write("dossier é/日本 +%&#.sav", "accents");
    first.Write("empty.bin", "");
    first.Write("large.bin", large);
    const auto expected = ReadAll(first.Save());
    {
        Service service{root, first.root / "work"};
        REQUIRE(service.Start() == ServiceStatus::Running);
        const bool encrypted = service.GetConnection()->folder.master_key.has_value();
        const auto one = service.GetManager();
        const auto send = [&] {
            const auto start = std::chrono::steady_clock::now();
            REQUIRE(one->RecordSave(key, first.Save()) == Status::Success);
            const bool sent = one->WaitForUploads(600s);
            REQUIRE(one->GetState().cloud == CloudStatus::Success);
            REQUIRE(sent);
            return std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - start);
        };
        const auto whole = send();
        first.Write("main.bin", "51 hours");
        const auto next = send();
        std::cout << std::format("encrypted: {}, first upload of 20 MiB: {}, next small save: {}\n",
                                 encrypted, whole, next);
        // The save disappears from this computer.
        std::filesystem::remove_all(first.Save());
        std::filesystem::create_directories(first.Save());
        const auto plan = one->PrepareLaunch(key, first.Save());
        REQUIRE(plan.action == LaunchAction::OfferRestore);
        REQUIRE(one->Update(key, first.Save(), plan.versions.at(0)).local == Status::Success);
        auto latest = expected;
        latest["main.bin"] = "51 hours";
        const bool identical = ReadAll(first.Save()) == latest;
        REQUIRE(identical);
        REQUIRE(service.HasSavedCredentials());
    }
    // Another computer: nothing is left here but the connection.
    std::filesystem::rename(root / "store", root / std::format("store-{:08x}", random()));
    Service service{root, second.root / "work"};
    REQUIRE(service.Start() == ServiceStatus::Running);
    const auto two = service.GetManager();
    std::vector<std::string> saves;
    REQUIRE(two->ListSaves(&saves) == CloudStatus::Success);
    REQUIRE(std::ranges::contains(saves, key));
    const auto plan = two->PrepareLaunch(key, second.Save());
    REQUIRE(plan.cloud_checked);
    REQUIRE_FALSE(plan.damaged);
    REQUIRE(plan.action == LaunchAction::OfferRestore);
    const auto result = two->Update(key, second.Save(), plan.versions.at(0));
    REQUIRE(result.cloud == CloudStatus::Success);
    REQUIRE(result.local == Status::Success);
    const bool identical = ReadAll(second.Save()) == ReadAll(first.Save());
    REQUIRE(identical);
    std::vector<VersionInfo> history;
    REQUIRE(two->GetHistory(key, &history, nullptr, second.Save()) == CloudStatus::Success);
    REQUIRE(history.size() == 2);
    REQUIRE(two->Choose(key, second.Save(), history.back().id, {history.front().id}).local ==
            Status::Success);
    const bool older = ReadAll(second.Save()) == expected;
    REQUIRE(older);
    REQUIRE(two->WaitForUploads(60s));
    REQUIRE(service.HasSavedCredentials());
}

/// Never runs by itself either: needs a saved connection. Everything happens in a new folder inside
/// the one that was chosen, which is left as it was.
TEST_CASE("CloudSync: a real OneDrive folder can be shared and cleaned", "[.][cloud_sync_real]") {
    const auto path = ReadEnvironment("EDEN_ESSAI_ONEDRIVE_DOSSIER");
    if (!path) {
        SKIP("no account");
    }
    // Nothing secret may reach a REQUIRE: a failure would print it.
    const auto root = Utf8ToPath(*path);
    const JsonDocument settings{ReadSmallFile(root / "settings.json", 65536).value_or("")};
    const auto parent = settings.Root()["directory"].String();
    const auto shown =
        UnprotectForUser(ReadSmallFile(root / "credentials.bin", 65536).value_or(""));
    const JsonDocument secrets{shown.value_or("")};
    const auto token = secrets.Root()["refresh_token"].String();
    const bool readable = parent && !parent->empty() && token && !token->empty();
    REQUIRE(readable);
    auto saved = *shown;
    auto last = *token;
    std::atomic<bool> kept{true};
    const auto account = std::make_shared<OneDriveAccount>(*token, [&](const std::string& next) {
        // As the emulator does: the previous one may stop working.
        const auto old = JsonString(last);
        const auto position = saved.find(old);
        if (position == std::string::npos) {
            kept = false;
            return;
        }
        saved.replace(position, old.size(), JsonString(next));
        last = next;
        const auto hidden = ProtectForUser(saved);
        kept = hidden && WriteFileAtomic(root / "credentials.bin", *hidden) == Status::Success;
    });
    const auto transport = CreateHttpTransport();
    OneDriveBrowser browser{*transport, account};
    OneDriveClient client{*transport, account};
    // Not a generator: they take long, and can be run at the same time.
    bool encrypted = false;
    bool only_removal = false;
    SECTION("plain") {}
    SECTION("encrypted") {
        encrypted = true;
    }
    SECTION("removal") {
        only_removal = true;
    }
    std::random_device random;
    const auto name = std::format("Essai é {:08x}", random());
    // Whatever happens. Goes to the recycle bin of the account. The name was made up right above.
    bool removed = false;
    const auto remove = [&](const std::string* made_up) {
        const auto find = [&](std::vector<OneDriveClient::Entry>& entries) {
            const auto status = client.List(*parent, {}, &entries);
            return std::pair{status == CloudStatus::Success,
                             std::ranges::find(entries, *made_up, &OneDriveClient::Entry::name)};
        };
        std::vector<OneDriveClient::Entry> entries;
        // Its tag changes if the service is still busy with it.
        for (int i = 0; i < 5 && !removed; ++i) {
            const auto [listed, made] = find(entries);
            removed = listed && made == entries.end();
            if (listed && !removed) {
                static_cast<void>(client.Remove(made->id, made->tag));
            }
        }
        if (!removed) {
            std::cout << "left there: " << *made_up << '\n';
        }
    };
    {
        const std::unique_ptr<const std::string, decltype(remove)> cleanup{&name, remove};
        CloudDirectory directory;
        REQUIRE(browser.CreateDirectory(*parent, name, &directory) == CloudStatus::Success);
        OneDriveProvider cloud{*transport, account, directory.id};
        if (only_removal) {
            REQUIRE(cloud.Put("blobs/essai-0", "description") == CloudStatus::Success);
            CheckRemoval(cloud);
        } else {
            CheckFolder(cloud, encrypted, false);
        }
    }
    REQUIRE(removed);
    REQUIRE(kept);
}
