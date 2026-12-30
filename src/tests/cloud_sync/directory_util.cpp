// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <filesystem>
#include <string>

#ifdef _WIN32
#include <windows.h>
#endif

#include <catch2/catch_test_macros.hpp>

#include "cloud_sync/directory_util.h"
#include "cloud_sync/file_util.h"
#include "tests/cloud_sync/temporary_save.h"

using namespace CloudSync;
using CloudSync::Test::TemporarySave;
namespace fs = std::filesystem;

namespace {

void MakeLink(const fs::path& link, const fs::path& target) {
#ifdef _WIN32
    // Unlike symbolic links, junctions need no privilege.
    const auto command = L"mklink /J \"" + link.native() + L"\" \"" + target.native() + L"\" >nul";
    REQUIRE(_wsystem(command.c_str()) == 0);
#else
    fs::create_directory_symlink(target, link);
#endif
}

} // Anonymous namespace

TEST_CASE("CloudSync: removing a directory never follows its links", "[cloud_sync][cloud_perte]") {
    TemporarySave save;
    save.Write("a.bin", "precious");
    const auto directory = save.root / "removed";
    TemporarySave::WriteTo(directory / "sub" / "file.txt", "x");
#ifdef _WIN32
    REQUIRE(SetFileAttributesW((directory / "sub" / "file.txt").c_str(), FILE_ATTRIBUTE_READONLY));
#endif
    const auto link = directory / "link";
    MakeLink(link, save.Save());
    REQUIRE(GetEntryType(link) == EntryType::Other);
    REQUIRE(GetEntryType(directory / "sub") == EntryType::Directory);
    REQUIRE(GetEntryType(directory / "sub" / "file.txt") == EntryType::File);
    // The same place, whatever the way to it. The end does not need to exist.
    REQUIRE(RealPath(link).value().native() == RealPath(save.Save()).value().native());
    REQUIRE(RealPath(link / "none" / "x").value().native() ==
            RealPath(save.Save() / "none" / "x").value().native());
    REQUIRE(DiskOf(LongPath(link)) == DiskOf(LongPath(save.Save())));
    REQUIRE(ListDirectory(directory).value().size() == 2);
    REQUIRE_FALSE(ListDirectory(directory / "none"));

    REQUIRE(RemoveTree(LongPath(directory)));
    REQUIRE(GetEntryType(directory) == EntryType::Missing);
    REQUIRE(save.Read("a.bin") == "precious");
    // Nothing left to remove is not a failure.
    REQUIRE(RemoveTree(LongPath(directory)));
}

#ifdef _WIN32
TEST_CASE("CloudSync: an unreachable save is not a missing one", "[cloud_sync][cloud_perte]") {
    TemporarySave save;
    save.Write("a.bin", "one");
    REQUIRE(Exists(save.Save()) == true);
    REQUIRE(Exists(save.root / "none") == false);
    // Windows refuses to look at such a name, as it does for a disk that stopped answering.
    const auto unreachable = LongPath(save.root) / "a|b";
    REQUIRE_FALSE(Exists(unreachable));
    Contents contents;
    REQUIRE(ReadContents(unreachable, &contents) == Status::IoError);
    REQUIRE_FALSE(HasNoProgress(unreachable));

    // Eden stopped between the two renames of a restore: the former save is set aside.
    VersionStore store{save.StoreRoot(), "cloud"};
    const auto id = save.Snapshot(store);
    const auto work = save.Work() / Test::SaveKey;
    TemporarySave::WriteTo(work / "old" / "a.bin", "former");
    TemporarySave::WriteTo(work / "new" / "a.bin", "one");
    TemporarySave::WriteTo(work / "journal", id + "\n" + PathToUtf8(unreachable));
    Restorer restorer{store, save.Work()};
    REQUIRE(restorer.Recover().size() == 1);
    REQUIRE(TemporarySave::ReadFrom(work / "old" / "a.bin") == "former");
    REQUIRE(TemporarySave::ReadFrom(work / "new" / "a.bin") == "one");

    // Once it answers again.
    fs::remove_all(save.Save());
    TemporarySave::WriteTo(work / "journal", id + "\n" + PathToUtf8(LongPath(save.Save())));
    REQUIRE(restorer.Recover().empty());
    REQUIRE(save.Read("a.bin") == "one");
}

TEST_CASE("CloudSync: a link that leads nowhere is missing", "[cloud_sync]") {
    TemporarySave save;
    fs::create_directories(save.root / "target");
    MakeLink(save.root / "link", save.root / "target");
    REQUIRE(Exists(save.root / "link") == true);
    fs::remove(save.root / "target");
    REQUIRE(Exists(save.root / "link") == false);
}

TEST_CASE("CloudSync: long Windows paths stay valid", "[cloud_sync][cloud_perte]") {
    const std::wstring expected = LR"(\\?\C:\some where\save)";
    const auto path = LongPath(LR"(C:\some where\save)");
    REQUIRE(path.native() == expected);
    REQUIRE(LongPath(path).native() == expected);
    REQUIRE(LongPath(L"C:/some where/x/../save").native() == expected);
    REQUIRE(LongPath(LR"(\\server\share\save)").native() == LR"(\\?\UNC\server\share\save)");
    // The journal of a restore keeps them this way.
    REQUIRE(PathToUtf8(path) == "//?/C:/some where/save");
    REQUIRE(LongPath(Utf8ToPath(PathToUtf8(path))).native() == expected);
    REQUIRE(PathToUtf8(RelativeTo(path / L"a" / L"\u00e9.bin", path)) == "a/\xC3\xA9.bin");
}
#endif
