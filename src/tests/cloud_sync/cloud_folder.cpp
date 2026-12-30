// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "cloud_sync/cloud_folder.h"
#include "cloud_sync/cloud_transfer.h"
#include "cloud_sync/crypto.h"
#include "tests/cloud_sync/fake_cloud.h"
#include "tests/cloud_sync/temporary_save.h"

using namespace CloudSync;
using CloudSync::Test::FakeCloud;
using CloudSync::Test::SaveKey;
using CloudSync::Test::TemporarySave;

namespace {

/// Weak on purpose: tests would be slow otherwise.
constexpr PasswordCost FastCost{.log2_n = 14};

std::string& FolderFile(FakeCloud& cloud) {
    return cloud.objects.find(FolderFileName)->second;
}

} // Anonymous namespace

TEST_CASE("CloudSync: known cryptographic answers", "[cloud_sync]") {
    // RFC 7914, except for its cost which is below what is accepted here.
    REQUIRE_FALSE(DeriveKeyFromPassword("pleaseletmein", "SodiumChlorideSalt",
                                        {.log2_n = 13, .r = 8, .p = 1}));
    REQUIRE_FALSE(DeriveKeyFromPassword("p", "SodiumChlorideSalt", {.log2_n = 30, .r = 8, .p = 1}));
    // RFC 7914, section 12, second to last vector.
    const auto key = DeriveKeyFromPassword("pleaseletmein", "SodiumChlorideSalt", FastCost);
    REQUIRE(key);
    REQUIRE(ToHex(*key) == "f2675cd8e4f9cff7d1bae0ec33fb8780c0917f10d16d9a0d5afa89489a05e473");
    REQUIRE(ToHex(*Sha256("abc")) ==
            "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    REQUIRE(Sha1Hex("abc") == "a9993e364706816aba3e25717850c26c9cd0d89d");
    REQUIRE(ToBase64("foob") == "Zm9vYg==");
    REQUIRE(ToBase64Url("\xfb\xff\xfe") == "-__-");
    REQUIRE(FromHex("00ff") == std::string("\0\xff", 2));
    REQUIRE_FALSE(FromHex("0F"));
    REQUIRE_FALSE(FromHex("123"));
}

TEST_CASE("CloudSync: sealed data cannot be read or changed", "[cloud_sync][cloud_perte]") {
    const std::string key(32, 'k');
    const auto sealed = Seal(key, "progress", "blobs/a");
    REQUIRE(sealed);
    REQUIRE(sealed->size() == 8 + SealOverhead);
    REQUIRE(sealed->find("progress") == std::string::npos);
    REQUIRE(Open(key, *sealed, "blobs/a") == "progress");
    REQUIRE(Seal(key, "progress", "blobs/a") != sealed);
    REQUIRE_FALSE(Open(key, *sealed, "blobs/b"));
    REQUIRE_FALSE(Open(std::string(32, 'x'), *sealed, "blobs/a"));
    REQUIRE_FALSE(Open(key, sealed->substr(1), "blobs/a"));
    REQUIRE_FALSE(Open(key, "", "blobs/a"));
    for (std::size_t i = 0; i < sealed->size(); ++i) {
        auto changed = *sealed;
        changed[i] = static_cast<char>(changed[i] ^ 1);
        REQUIRE_FALSE(Open(key, changed, "blobs/a"));
    }
    REQUIRE(Open(key, *Seal(key, "", "x"), "x") == "");
}

TEST_CASE("CloudSync: encrypted names can be read back", "[cloud_sync]") {
    const auto keys = FolderKeys::Derive(std::string(32, 'm'));
    REQUIRE(keys);
    for (const std::string name : {"a", "ab", "abc", "0123456789abcdef", "device-0100", ""}) {
        const auto hidden = keys->EncryptName("saves/x", name);
        REQUIRE(hidden);
        REQUIRE(hidden == keys->EncryptName("saves/x", name));
        REQUIRE(hidden != keys->EncryptName("saves/y", name));
        REQUIRE(keys->DecryptName("saves/x", *hidden) == name);
        REQUIRE_FALSE(keys->DecryptName("saves/y", *hidden));
    }
    REQUIRE_FALSE(keys->DecryptName("saves/x", "zz"));
    REQUIRE_FALSE(FolderKeys::Derive("short"));
}

TEST_CASE("CloudSync: a cloud folder is created once", "[cloud_sync][cloud_perte]") {
    FakeCloud cloud;
    FolderInfo created;
    FolderInfo opened;
    REQUIRE(OpenFolder(cloud, std::nullopt, &opened) == FolderStatus::NotFound);

    SECTION("Without encryption") {
        REQUIRE(CreateFolder(cloud, std::nullopt, &created) == FolderStatus::Success);
        REQUIRE_FALSE(created.master_key);
        REQUIRE(OpenFolder(cloud, std::nullopt, &opened) == FolderStatus::Success);
        REQUIRE(opened.id == created.id);
        // Asking again only finds the existing one.
        const auto before = cloud.objects;
        REQUIRE(CreateFolder(cloud, std::nullopt, &opened) == FolderStatus::Success);
        REQUIRE(opened.id == created.id);
        // Someone who wants encryption must not be told that everything is fine.
        REQUIRE(CreateFolder(cloud, "password", &opened, FastCost) == FolderStatus::NotEncrypted);
        REQUIRE(OpenFolder(cloud, "password", &opened) == FolderStatus::NotEncrypted);
        REQUIRE(cloud.objects == before);
    }
    SECTION("With encryption") {
        REQUIRE(CreateFolder(cloud, "pässword", &created, FastCost) == FolderStatus::Success);
        REQUIRE(created.master_key);
        REQUIRE(FolderFile(cloud).find("pässword") == std::string::npos);
        REQUIRE(FolderFile(cloud).find(ToHex(*created.master_key)) == std::string::npos);
        REQUIRE(OpenFolder(cloud, std::nullopt, &opened) == FolderStatus::PasswordNeeded);
        REQUIRE(OpenFolder(cloud, "password", &opened) == FolderStatus::WrongPassword);
        REQUIRE(OpenFolder(cloud, "pässword", &opened) == FolderStatus::Success);
        REQUIRE(opened.master_key == created.master_key);
    }
    SECTION("Someone removes the encryption") {
        REQUIRE(CreateFolder(cloud, "password", &created, FastCost) == FolderStatus::Success);
        FolderFile(cloud) = "eden-cloud-sync 1\nid " + created.id + "\nencryption none\nend\n";
        REQUIRE(OpenFolder(cloud, "password", &opened) == FolderStatus::NotEncrypted);
    }
    SECTION("Unexpected contents") {
        REQUIRE(CreateFolder(cloud, "password", &created, FastCost) == FolderStatus::Success);
        auto& text = FolderFile(cloud);
        const auto good = text;
        text = "eden-cloud-sync 2\nanything";
        REQUIRE(OpenFolder(cloud, "password", &opened) == FolderStatus::Unsupported);
        for (std::size_t size = 0; size < good.size(); ++size) {
            text = good.substr(0, size);
            REQUIRE(CreateFolder(cloud, "password", &opened, FastCost) != FolderStatus::Success);
            REQUIRE(text == good.substr(0, size));
        }
    }
    SECTION("Network trouble") {
        cloud.calls_before_failure = 1;
        REQUIRE(CreateFolder(cloud, std::nullopt, &created) == FolderStatus::Unavailable);
        cloud.calls_before_failure = 0;
        cloud.failure_status = CloudStatus::Rejected;
        REQUIRE(CreateFolder(cloud, std::nullopt, &created) == FolderStatus::Rejected);
        REQUIRE(cloud.objects.empty());
    }
}

TEST_CASE("CloudSync: an encrypted folder reveals nothing and gives everything back",
          "[cloud_sync][cloud_restauration]") {
    FakeCloud cloud;
    FolderInfo info;
    REQUIRE(CreateFolder(cloud, "password", &info, FastCost) == FolderStatus::Success);
    EncryptedProvider encrypted{cloud, *FolderKeys::Derive(*info.master_key)};

    TemporarySave first;
    first.Write("hero.bin", "secret progress");
    first.Write("deep/zero.bin", "");
    const auto expected = first.Current();
    Hash id;
    {
        VersionStore store{first.StoreRoot(), info.id};
        first.Snapshot(store);
        first.Write("hero.bin", "more secret progress");
        first.Snapshot(store);
        first.Write("hero.bin", "secret progress");
        id = first.Snapshot(store);
        REQUIRE(CloudTransfer{store, encrypted}.UploadPending(SaveKey).uploaded == 3);
    }
    for (const auto& [name, data] : cloud.objects) {
        for (const auto* text : {"secret", "hero", "0100000000001000"}) {
            REQUIRE(name.find(text) == std::string::npos);
            REQUIRE(data.find(text) == std::string::npos);
        }
        REQUIRE(name.find(id) == std::string::npos);
        REQUIRE(name.size() < 150);
    }

    // Another computer, which only knows the password.
    TemporarySave second;
    REQUIRE(OpenFolder(cloud, "password", &info) == FolderStatus::Success);
    EncryptedProvider again{cloud, *FolderKeys::Derive(*info.master_key)};
    VersionStore store{second.StoreRoot(), info.id};
    CloudTransfer transfer{store, again};
    CloudTransfer::RemoteState remote;
    REQUIRE(transfer.FetchHistory(SaveKey, &remote) == CloudStatus::Success);
    REQUIRE_FALSE(remote.damaged);
    REQUIRE(remote.heads == std::vector{id});
    REQUIRE(transfer.Download(SaveKey, id).local == Status::Success);
    Restorer restorer{store, second.Work()};
    REQUIRE(restorer.Restore({.save_key = std::string{SaveKey},
                              .version = id,
                              .save_directory = second.Save()}) == Status::Success);
    REQUIRE(second.Current() == expected);

    // Damage is noticed, whatever the object.
    for (auto& [name, data] : cloud.objects) {
        if (name != FolderFileName) {
            data.back() = static_cast<char>(data.back() ^ 1);
        }
    }
    TemporarySave third;
    VersionStore empty{third.StoreRoot(), info.id};
    REQUIRE(CloudTransfer{empty, again}.FetchHistory(SaveKey, &remote) == CloudStatus::Success);
    REQUIRE(remote.damaged);
    REQUIRE(remote.heads.empty());
}
