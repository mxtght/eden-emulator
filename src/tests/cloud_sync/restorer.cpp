// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cstdlib>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "tests/cloud_sync/temporary_save.h"

using namespace CloudSync;
using CloudSync::Test::SaveKey;
using CloudSync::Test::TemporarySave;

namespace fs = std::filesystem;

namespace {

RestoreRequest RequestFor(const TemporarySave& save, const Hash& version) {
    return {.save_key = std::string{SaveKey}, .version = version, .save_directory = save.Save()};
}

} // Anonymous namespace

TEST_CASE("CloudSync: a deleted save comes back identical", "[cloud_sync][cloud_restauration]") {
    TemporarySave save;
    save.Write("slot0/progress.bin", std::string("\0\xff\r\n\x1a", 5));
    save.Write("slot0/deep/é.sav", std::string(700000, 'z'));
    save.Write("zero.bin", "");
    fs::create_directories(save.Save() / "empty");
    VersionStore store{save.StoreRoot(), "cloud"};
    const auto id = save.Snapshot(store);
    const auto expected = save.Current();

    fs::remove_all(save.Save());
    Restorer restorer{store, save.Work()};
    REQUIRE(restorer.Restore(RequestFor(save, id)) == Status::Success);
    REQUIRE(save.Current() == expected);
    REQUIRE(save.Read("slot0/progress.bin") == std::string("\0\xff\r\n\x1a", 5));
    REQUIRE(save.Read("slot0/deep/é.sav") == std::string(700000, 'z'));
    REQUIRE_FALSE(fs::exists(save.Work() / SaveKey));
}

TEST_CASE("CloudSync: progress recorded nowhere is never replaced", "[cloud_sync][cloud_perte]") {
    TemporarySave save;
    save.Write("a.bin", "one");
    VersionStore store{save.StoreRoot(), "cloud"};
    const auto first = save.Snapshot(store);
    save.Write("a.bin", "two");
    Restorer restorer{store, save.Work()};
    SECTION("Before the restore") {
        REQUIRE(restorer.Restore(RequestFor(save, first)) == Status::ChangedDuringCopy);
    }
    SECTION("While it is being prepared") {
        static_cast<void>(save.Snapshot(store));
        restorer.before_step = [&save](int step) {
            if (step == 2) {
                save.Write("a.bin", "three");
            }
            return true;
        };
        REQUIRE(restorer.Restore(RequestFor(save, first)) == Status::ChangedDuringCopy);
        REQUIRE(save.Read("a.bin") == "three");
        REQUIRE_FALSE(fs::exists(save.Work() / SaveKey));
        restorer.before_step = {};
    }
    // Once recorded, it can be replaced, and stays available.
    const auto second = save.Snapshot(store);
    REQUIRE(restorer.Restore(RequestFor(save, first)) == Status::Success);
    REQUIRE(save.Read("a.bin") == "one");
    REQUIRE(store.VerifyVersion(SaveKey, second) == Status::Success);
}

TEST_CASE("CloudSync: a crash never leaves a mixed save", "[cloud_sync][cloud_perte]") {
    const bool deleted_first = GENERATE(false, true);
    const int crash_step = GENERATE(0, 1, 2, 3, 4);
    INFO("step " << crash_step << ", save deleted first: " << deleted_first);
    TemporarySave save;
    save.Write("a.bin", "wanted");
    save.Write("only-in-wanted.bin", "1");
    Hash wanted;
    Contents wanted_contents;
    Contents current_contents;
    Hash current;
    {
        VersionStore store{save.StoreRoot(), "cloud"};
        wanted = save.Snapshot(store);
        wanted_contents = save.Current();
        fs::remove_all(save.Save());
        if (!deleted_first) {
            save.Write("a.bin", "current");
            save.Write("only-in-current.bin", "2");
            current = save.Snapshot(store);
            current_contents = save.Current();
        }
        Restorer restorer{store, save.Work()};
        restorer.before_step = [crash_step](int step) { return step != crash_step; };
        REQUIRE(restorer.Restore(RequestFor(save, wanted)) == Status::Interrupted);
    }

    // The next start.
    VersionStore store{save.StoreRoot(), "cloud"};
    Restorer restorer{store, save.Work()};
    REQUIRE(restorer.Recover().empty());
    REQUIRE_FALSE(fs::exists(save.Work() / SaveKey));
    Contents after;
    const auto status = ReadContents(save.Save(), &after);
    std::optional<Hash> head;
    REQUIRE(store.GetHead(SaveKey, save.Save(), &head) == Status::Success);
    if (crash_step >= 3 || (deleted_first && crash_step == 2)) {
        REQUIRE(status == Status::Success);
        REQUIRE(after == wanted_contents);
        REQUIRE(head == wanted);
    } else if (deleted_first) {
        REQUIRE(status == Status::EmptySave);
    } else {
        REQUIRE(status == Status::Success);
        REQUIRE(after == current_contents);
        REQUIRE(head == current);
    }
    REQUIRE(store.VerifyVersion(SaveKey, wanted) == Status::Success);
    if (!deleted_first) {
        REQUIRE(store.VerifyVersion(SaveKey, current) == Status::Success);
    }

    // Recovering twice changes nothing, and restoring works again.
    REQUIRE(restorer.Recover().empty());
    REQUIRE(restorer.Restore(RequestFor(save, wanted)) == Status::Success);
    REQUIRE(save.Current() == wanted_contents);
}

TEST_CASE("CloudSync: a save created after an interrupted restore is not its continuation",
          "[cloud_sync][cloud_perte]") {
    // What the player did before the recovery: nothing but opening the game, or a new game.
    const bool played = GENERATE(false, true);
    INFO("played: " << played);
    TemporarySave save;
    VersionStore store{save.StoreRoot(), "cloud"};
    save.Write("a.bin", "wanted");
    const auto wanted = save.Snapshot(store);
    save.Write("a.bin", "sixty hours");
    const auto former = save.Snapshot(store);
    Restorer restorer{store, save.Work()};
    restorer.before_step = [](int step) { return step != 3; };
    REQUIRE(restorer.Restore(RequestFor(save, wanted)) == Status::Interrupted);
    REQUIRE_FALSE(fs::exists(save.Save()));

    save.Write(".yuzu_save_size", "size");
    if (played) {
        save.Write("a.bin", "new game");
    }
    REQUIRE(restorer.Recover().empty());
    REQUIRE_FALSE(fs::exists(save.Work() / SaveKey));
    REQUIRE(store.VerifyVersion(SaveKey, former) == Status::Success);
    std::optional<Hash> head;
    REQUIRE(store.GetHead(SaveKey, save.Save(), &head) == Status::Success);
    if (!played) {
        REQUIRE(head == wanted);
        REQUIRE(save.Read("a.bin") == "wanted");
        return;
    }
    REQUIRE(save.Read("a.bin") == "new game");
    REQUIRE_FALSE(head);
    // The user will be asked to choose.
    static_cast<void>(save.Snapshot(store));
    REQUIRE(store.ListHeads(SaveKey).size() == 2);
}

TEST_CASE("CloudSync: only a recorded save set aside can be dropped", "[cloud_sync][cloud_perte]") {
    TemporarySave save;
    VersionStore store{save.StoreRoot(), "cloud"};
    save.Write("a.bin", "wanted");
    const auto wanted = save.Snapshot(store);
    const auto work = save.Work() / SaveKey;
    TemporarySave::WriteTo(work / "old" / "a.bin", "recorded nowhere");
    TemporarySave::WriteTo(work / "new" / "a.bin", "wanted");
    const auto directory = PathToUtf8(LongPath(save.Save()));
    TemporarySave::WriteTo(work / "journal", wanted + "\n" + directory);
    Restorer restorer{store, save.Work()};
    REQUIRE(restorer.Recover().size() == 1);
    REQUIRE(TemporarySave::ReadFrom(work / "old" / "a.bin") == "recorded nowhere");
    REQUIRE(save.Read("a.bin") == "wanted");

    // A damaged journal protects what is set aside, and nothing else.
    TemporarySave::WriteTo(work / "journal", "damaged");
    REQUIRE(restorer.Recover().size() == 1);
    REQUIRE(TemporarySave::ReadFrom(work / "old" / "a.bin") == "recorded nowhere");
    REQUIRE(RemoveTree(work / "old"));
    REQUIRE(RemoveTree(work / "new"));
    REQUIRE(restorer.Recover().empty());

    // The same goes for a journal whose save and directories are all gone.
    TemporarySave::WriteTo(work / "journal", wanted + "\n" + directory);
    REQUIRE(RemoveTree(save.Save()));
    REQUIRE(restorer.Recover().empty());
    REQUIRE_FALSE(fs::exists(work));
    REQUIRE(store.VerifyVersion(SaveKey, wanted) == Status::Success);
}

TEST_CASE("CloudSync: a damaged version is not restored", "[cloud_sync][cloud_perte]") {
    TemporarySave save;
    save.Write("a.bin", "good");
    save.Write("b.bin", "fine");
    VersionStore store{save.StoreRoot(), "cloud"};
    const auto id = save.Snapshot(store);
    save.Write("a.bin", "current");
    TemporarySave::WriteTo(save.Blob("fine"), "evil");
    save.Write("b.bin", "other");
    static_cast<void>(save.Snapshot(store));

    Restorer restorer{store, save.Work()};
    REQUIRE(restorer.Restore(RequestFor(save, id)) == Status::Corrupted);
    REQUIRE(save.Read("a.bin") == "current");
    REQUIRE(save.Read("b.bin") == "other");
    REQUIRE(restorer.Recover().empty());
    REQUIRE(save.Read("a.bin") == "current");
}

TEST_CASE("CloudSync: a full disk cancels a restore", "[cloud_sync][cloud_perte]") {
    TemporarySave save;
    save.Write("a.bin", std::string(1000, 'x'));
    VersionStore store{save.StoreRoot(), "cloud"};
    const auto id = save.Snapshot(store);
    save.Write("a.bin", "current");
    static_cast<void>(save.Snapshot(store));

    Restorer restorer{store, save.Work()};
    for (const auto budget : {0, 500, 1010}) {
        SetWriteBudgetForTesting(budget);
        REQUIRE(restorer.Restore(RequestFor(save, id)) == Status::IoError);
        SetWriteBudgetForTesting(std::nullopt);
        REQUIRE(save.Read("a.bin") == "current");
    }
    REQUIRE(restorer.Restore(RequestFor(save, id)) == Status::Success);
    REQUIRE(save.Read("a.bin") == std::string(1000, 'x'));
}

TEST_CASE("CloudSync: two computers that diverged keep both saves", "[cloud_sync][cloud_perte]") {
    TemporarySave save;
    save.Write("a.bin", "common");
    VersionStore store{save.StoreRoot(), "cloud"};
    const auto common = save.Snapshot(store, 5000);
    save.Write("a.bin", "first");
    const auto first = save.Snapshot(store, 1);
    // The second computer started from the same version.
    REQUIRE(store.SetHead(SaveKey, save.Save(), common) == Status::Success);
    save.Write("a.bin", "second");
    const auto second = save.Snapshot(store, 99999);

    const auto load = [&store](const Hash& id) { return store.LoadVersion(SaveKey, id); };
    REQUIRE(store.ListHeads(SaveKey).size() == 2);
    REQUIRE(Compare(first, second, load) == Relation::Diverged);

    // The user picks the first one.
    auto request = save.Request();
    request.origin = Origin::Merge;
    Hash settled;
    REQUIRE(DeriveVersion(store, request, first, {second, first}, &settled) == Status::Success);
    REQUIRE(store.ListHeads(SaveKey) == std::vector{settled});
    Restorer restorer{store, save.Work()};
    REQUIRE(restorer.Restore(RequestFor(save, settled)) == Status::Success);
    REQUIRE(save.Read("a.bin") == "first");
    REQUIRE(store.VerifyVersion(SaveKey, second) == Status::Success);
}

TEST_CASE("CloudSync: going back is not a conflict", "[cloud_sync][cloud_perte]") {
    TemporarySave save;
    save.Write("a.bin", "old");
    VersionStore store{save.StoreRoot(), "cloud"};
    const auto old = save.Snapshot(store);
    save.Write("a.bin", "bad");
    const auto bad = save.Snapshot(store);

    auto request = save.Request();
    request.origin = Origin::Restore;
    Hash restored;
    REQUIRE(DeriveVersion(store, request, old, {bad}, &restored) == Status::Success);
    Restorer restorer{store, save.Work()};
    REQUIRE(restorer.Restore(RequestFor(save, restored)) == Status::Success);
    save.Write("a.bin", "old, then played");
    const auto next = save.Snapshot(store);
    REQUIRE(store.ListHeads(SaveKey) == std::vector{next});
    const auto load = [&store](const Hash& id) { return store.LoadVersion(SaveKey, id); };
    REQUIRE(Compare(bad, next, load) == Relation::RemoteNewer);
}

TEST_CASE("CloudSync: paths longer than Windows usually allows", "[cloud_sync][cloud_perte]") {
    TemporarySave save;
    // Enough to pass 260 characters everywhere: in the save, the store and the work directory.
    const std::string deep = std::string(90, 'd') + "/" + std::string(90, 'e');
    const auto root = LongPath(save.StoreRoot().parent_path() / "long");
    const auto directory = root / Utf8ToPath(deep) / "save";
    REQUIRE(WriteFileAtomic(directory / Utf8ToPath("slot/" + std::string(80, 'f')), "progress") ==
            Status::Success);

    // As the emulator gives them: without anything special, and with mixed separators.
    const auto plain = [](const fs::path& path) {
        auto text = PathToUtf8(path);
        return fs::path{text.starts_with("//?/") ? text.substr(4) : text};
    };
    VersionStore store{plain(root / Utf8ToPath(deep) / "store"), std::string(32, 'c')};
    Hash id;
    REQUIRE(TakeSnapshot(store, plain(directory), TemporarySave::Request(), &id) ==
            Status::Success);
    REQUIRE(store.AddReceipt(SaveKey, id, "") == Status::Success);
    REQUIRE(store.VerifyVersion(SaveKey, id) == Status::Success);

    Contents before;
    REQUIRE(ReadContents(plain(directory), &before) == Status::Success);
    REQUIRE(RemoveTree(directory));
    Restorer restorer{store, plain(root / Utf8ToPath(deep) / "work")};
    REQUIRE(restorer.Restore({.save_key = std::string{SaveKey},
                              .version = id,
                              .save_directory = plain(directory)}) == Status::Success);
    Contents after;
    REQUIRE(ReadContents(plain(directory), &after) == Status::Success);
    REQUIRE(after == before);
    REQUIRE(RemoveTree(root));
}

#ifdef _WIN32
TEST_CASE("CloudSync: a save that is a link stays one", "[cloud_sync][cloud_perte]") {
    TemporarySave save;
    save.Write("a.bin", "old");
    VersionStore store{save.StoreRoot(), "cloud"};
    const auto id = save.Snapshot(store);
    save.Write("a.bin", "new");
    static_cast<void>(save.Snapshot(store));
    // As when the save is shared with another emulator.
    const auto link = save.root / "link";
    auto command =
        L"cmd /c mklink /J \"" + link.native() + L"\" \"" + save.Save().native() + L"\" >nul";
    REQUIRE(_wsystem(command.c_str()) == 0);
    Restorer restorer{store, save.Work()};
    auto request = RequestFor(save, id);
    request.save_directory = link;
    REQUIRE(restorer.Restore(request) == Status::Success);
    REQUIRE(save.Read("a.bin") == "old");
    REQUIRE(fs::equivalent(link, save.Save()));
    REQUIRE(fs::remove(link));
    REQUIRE(save.Read("a.bin") == "old");
}
#endif
