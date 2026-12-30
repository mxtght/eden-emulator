// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "cloud_sync/cloud_transfer.h"
#include "cloud_sync/file_util.h"
#include "tests/cloud_sync/fake_cloud.h"
#include "tests/cloud_sync/temporary_save.h"

using namespace CloudSync;
using CloudSync::Test::FakeCloud;
using CloudSync::Test::SaveKey;
using CloudSync::Test::TemporarySave;

namespace fs = std::filesystem;

TEST_CASE("CloudSync: a snapshot records the whole directory", "[cloud_sync]") {
    TemporarySave save;
    save.Write("slot0/progress.bin", std::string("a\0b\r\n", 5));
    save.Write("é.sav", "");
    fs::create_directories(save.Save() / "empty");
    VersionStore store{save.StoreRoot(), "cloud"};

    const auto first = save.Snapshot(store);
    const auto version = store.LoadVersion(SaveKey, first);
    REQUIRE(version);
    REQUIRE(version->parents.empty());
    REQUIRE(version->contents == save.Current());
    REQUIRE(version->contents.files.size() == 2);
    REQUIRE(version->contents.directories == std::vector<std::string>{"empty", "slot0"});
    REQUIRE(store.VerifyVersion(SaveKey, first) == Status::Success);

    Hash again;
    REQUIRE(TakeSnapshot(store, save.Save(), save.Request(2000), &again) == Status::Unchanged);
    REQUIRE(again == first);

    save.Write("slot0/progress.bin", "next");
    const auto second = save.Snapshot(store);
    REQUIRE(store.LoadVersion(SaveKey, second)->parents == std::vector{first});
    REQUIRE(store.ListHeads(SaveKey) == std::vector{second});
}

TEST_CASE("CloudSync: a deleted or emptied save is never a version", "[cloud_sync][cloud_perte]") {
    TemporarySave save;
    save.Write("progress.bin", "data");
    VersionStore store{save.StoreRoot(), "cloud"};
    const auto id = save.Snapshot(store);
    Hash other;

    SECTION("Directory deleted") {
        fs::remove_all(save.Save());
    }
    SECTION("Directory emptied") {
        fs::remove(save.Save() / "progress.bin");
    }
    SECTION("Only the file written by the emulator is left") {
        fs::remove(save.Save() / "progress.bin");
        save.Write(".yuzu_save_size", "0123456789abcdef");
    }
    REQUIRE(TakeSnapshot(store, save.Save(), save.Request(), &other) == Status::EmptySave);
    REQUIRE(store.ListHeads(SaveKey) == std::vector{id});
    REQUIRE(store.VerifyVersion(SaveKey, id) == Status::Success);
}

TEST_CASE("CloudSync: a snapshot disturbed by a write is discarded", "[cloud_sync][cloud_perte]") {
    TemporarySave save;
    save.Write("a.bin", "old");
    VersionStore store{save.StoreRoot(), "cloud"};
    const auto first = save.Snapshot(store);

    save.Write("a.bin", "new");
    auto request = save.Request();
    request.still_unchanged = [] { return false; };
    Hash id;
    REQUIRE(TakeSnapshot(store, save.Save(), request, &id) == Status::ChangedDuringCopy);
    REQUIRE(store.ListVersions(SaveKey) == std::vector{first});

    request.still_unchanged = [] { return true; };
    REQUIRE(TakeSnapshot(store, save.Save(), request, &id) == Status::Success);
}

TEST_CASE("CloudSync: a full disk leaves everything intact", "[cloud_sync][cloud_perte]") {
    TemporarySave save;
    save.Write("a.bin", "old");
    VersionStore store{save.StoreRoot(), "cloud"};
    const auto first = save.Snapshot(store);
    save.Write("a.bin", std::string(1000, 'x'));
    save.Write("b.bin", std::string(1000, 'y'));

    // Whatever the write that fails, up to the last one.
    Hash id;
    std::uint64_t budget = 0;
    auto status = Status::IoError;
    for (; status != Status::Success; budget += 50) {
        REQUIRE(budget < 10000);
        VersionStore fresh{save.StoreRoot(), "cloud"};
        SetWriteBudgetForTesting(budget);
        status = TakeSnapshot(fresh, save.Save(), save.Request(), &id);
        SetWriteBudgetForTesting(std::nullopt);
        if (status != Status::Success) {
            REQUIRE(status == Status::IoError);
            REQUIRE(fresh.VerifyVersion(SaveKey, first) == Status::Success);
            for (const auto& version : fresh.ListVersions(SaveKey)) {
                REQUIRE(fresh.VerifyVersion(SaveKey, version) == Status::Success);
            }
        }
        REQUIRE(save.Read("a.bin") == std::string(1000, 'x'));
    }
    REQUIRE(budget > 1000);
    REQUIRE(VersionStore{save.StoreRoot(), "cloud"}.VerifyVersion(SaveKey, id) == Status::Success);
}

TEST_CASE("CloudSync: damaged data is detected and repaired", "[cloud_sync][cloud_perte]") {
    TemporarySave save;
    save.Write("a.bin", "same");
    save.Write("b.bin", "old");
    Hash first;
    {
        VersionStore store{save.StoreRoot(), "cloud"};
        first = save.Snapshot(store);
    }
    VersionStore store{save.StoreRoot(), "cloud"};

    SECTION("Blob with the same size") {
        TemporarySave::WriteTo(save.Blob("same"), "evil");
        REQUIRE(store.VerifyVersion(SaveKey, first) == Status::Corrupted);
        // The next version needs this blob too: it must not rely on the damaged one.
        save.Write("b.bin", "new");
        const auto second = save.Snapshot(store);
        REQUIRE(store.VerifyVersion(SaveKey, second) == Status::Success);
        REQUIRE(store.VerifyVersion(SaveKey, first) == Status::Success);
    }
    SECTION("Unchanged save with a missing blob") {
        fs::remove(save.Blob("same"));
        const auto second = save.Snapshot(store);
        REQUIRE(store.VerifyVersion(SaveKey, second) == Status::Success);
    }
    SECTION("Version") {
        const auto path = save.StoreRoot() / "saves" / SaveKey / "versions" / first;
        auto text = TemporarySave::ReadFrom(path);
        text[text.find("created 1000") + 8] = '2';
        TemporarySave::WriteTo(path, text);
        REQUIRE_FALSE(store.LoadVersion(SaveKey, first));
        REQUIRE(store.ListHeads(SaveKey).empty());
    }
    SECTION("Head: progress is still recorded") {
        for (const auto& entry : fs::directory_iterator{save.StoreRoot() / "directories"}) {
            TemporarySave::WriteTo(entry.path(), "garbage");
        }
        save.Write("b.bin", "new");
        const auto second = save.Snapshot(store);
        // Nothing links them any more: both are kept, as a conflict.
        REQUIRE(store.ListHeads(SaveKey).size() == 2);
        REQUIRE(store.VerifyVersion(SaveKey, second) == Status::Success);
    }
}

TEST_CASE("CloudSync: a version is never added before its files", "[cloud_sync][cloud_perte]") {
    TemporarySave save;
    save.Write("a.bin", "data");
    VersionStore store{save.StoreRoot(), "cloud"};
    Version version{.save_key = std::string{SaveKey}, .device = "pc1", .contents = save.Current()};
    Hash id;
    REQUIRE(store.AddVersion(version, &id) == Status::Corrupted);
    REQUIRE(store.ListVersions(SaveKey).empty());

    // A crash can also leave temporary files behind.
    TemporarySave::WriteTo(save.StoreRoot() / "saves" / SaveKey / "versions" / "abc.0.tmp", "x");
    REQUIRE(store.ListVersions(SaveKey).empty());
}

TEST_CASE("CloudSync: a link in a save is refused", "[cloud_sync][cloud_perte]") {
    TemporarySave save;
    save.Write("a.bin", "data");
    TemporarySave::WriteTo(save.root / "private" / "secret.txt", "secret");
    const auto target = save.root / "private";
    const auto link = save.Save() / "link";
#ifdef _WIN32
    // Unlike symbolic links, junctions need no privilege.
    const auto command =
        L"mklink /J \"" + link.wstring() + L"\" \"" + target.wstring() + L"\" >nul";
    REQUIRE(_wsystem(command.c_str()) == 0);
#else
    fs::create_directory_symlink(target, link);
#endif
    VersionStore store{save.StoreRoot(), "cloud"};
    Hash id;
    REQUIRE(TakeSnapshot(store, save.Save(), save.Request(), &id) == Status::UnsafePath);
}

TEST_CASE("CloudSync: forgotten receipts never count again", "[cloud_sync][cloud_perte]") {
    TemporarySave save;
    save.Write("a.bin", "one");
    const auto sent = save.StoreRoot() / "saves" / SaveKey / "sent" / "cloud";
    const auto mark = save.StoreRoot() / "saves" / SaveKey / "marks" / "cloud";
    Hash id;
    {
        VersionStore store{save.StoreRoot(), "cloud"};
        id = save.Snapshot(store);
        const auto before = store.ReceiptMark(SaveKey);
        REQUIRE(before == "");
        REQUIRE(store.AddReceipt(SaveKey, id, *before) == Status::Success);
        const auto old = ReadSmallFile(sent / id, 1000).value();
        REQUIRE(store.ForgetReceipts(SaveKey) == Status::Success);
        const auto after = store.ReceiptMark(SaveKey);
        REQUIRE(after != before);
        REQUIRE(store.AddReceipt(SaveKey, id, *before) == Status::Interrupted);
        // As if it had been in use, or Eden had stopped before the end.
        TemporarySave::WriteTo(sent / id, old);
        REQUIRE_FALSE(store.HasReceipt(SaveKey, id));
        REQUIRE(store.ForgetReceipts(SaveKey) == Status::Success);
        REQUIRE(store.ReceiptMark(SaveKey) != after);
        TemporarySave::WriteTo(sent / id, old);
    }
    VersionStore store{save.StoreRoot(), "cloud"};
    REQUIRE_FALSE(store.HasReceipt(SaveKey, id));
    REQUIRE(store.AddReceipt(SaveKey, id, store.ReceiptMark(SaveKey).value()) == Status::Success);
    REQUIRE(store.HasReceipt(SaveKey, id));
    REQUIRE(VersionStore{save.StoreRoot(), "cloud"}.HasReceipt(SaveKey, id));
    SECTION("A damaged mark is not a missing one") {
        TemporarySave::WriteTo(mark, "damaged");
        VersionStore other{save.StoreRoot(), "cloud"};
        REQUIRE_FALSE(other.HasReceipt(SaveKey, id));
        REQUIRE(other.AddReceipt(SaveKey, id, other.ReceiptMark(SaveKey).value()) ==
                Status::Success);
        REQUIRE(other.HasReceipt(SaveKey, id));
        REQUIRE(other.ForgetReceipts(SaveKey) == Status::Success);
        REQUIRE_FALSE(other.HasReceipt(SaveKey, id));
    }
    SECTION("Nor is an unreadable one") {
        TemporarySave::WriteTo(mark, GENERATE(std::string(1000, '1'), std::string{}));
        VersionStore other{save.StoreRoot(), "cloud"};
        REQUIRE_FALSE(other.ReceiptMark(SaveKey).has_value());
        REQUIRE_FALSE(other.HasReceipt(SaveKey, id));
        FakeCloud cloud;
        const auto result = CloudTransfer{other, cloud}.UploadPending(SaveKey);
        REQUIRE(result.local == Status::Success);
        REQUIRE(result.uploaded == 1);
        REQUIRE(VersionStore{save.StoreRoot(), "cloud"}.HasReceipt(SaveKey, id));
    }
    SECTION("One that cannot be replaced is an error") {
        fs::rename(mark, save.root / "old");
        fs::create_directories(mark / "in the way");
        VersionStore other{save.StoreRoot(), "cloud"};
        FakeCloud cloud;
        const auto result = CloudTransfer{other, cloud}.UploadPending(SaveKey);
        REQUIRE(result.local == Status::IoError);
        REQUIRE(result.uploaded == 0);
        REQUIRE_FALSE(other.HasReceipt(SaveKey, id));
    }
}

TEST_CASE("CloudSync: another cloud folder needs everything again", "[cloud_sync][cloud_perte]") {
    TemporarySave save;
    save.Write("a.bin", "one");
    VersionStore store{save.StoreRoot(), "cloud"};
    const auto id = save.Snapshot(store);
    REQUIRE(store.AddReceipt(SaveKey, id, "") == Status::Success);
    REQUIRE(store.ListPending(SaveKey).empty());
    VersionStore other{save.StoreRoot(), "another"};
    REQUIRE(other.ListPending(SaveKey) == std::vector{id});
}
