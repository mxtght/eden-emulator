// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <chrono>
#include <format>
#include <map>
#include <optional>
#include <string>

#include <catch2/catch_test_macros.hpp>

#include "cloud_sync/version.h"

using namespace CloudSync;

namespace {

Hash FakeHash(char digit) {
    return Hash(64, digit);
}

Version Sample() {
    return {
        .save_key = "account-0-0100000000001000",
        .parents = {FakeHash('a')},
        .device = "pc1",
        .created = -5,
        .origin = Origin::Idle,
        .contents = {.files = {{"a b/c.bin", {FakeHash('1'), 3}}, {"é.sav", {FakeHash('2'), 0}}},
                     .directories = {"a b", "empty"}},
    };
}

} // Anonymous namespace

TEST_CASE("CloudSync: a version survives serialization", "[cloud_sync]") {
    const auto version = Sample();
    const auto parsed = ParseVersion(Serialize(version));
    REQUIRE(parsed);
    REQUIRE(parsed->save_key == version.save_key);
    REQUIRE(parsed->parents == version.parents);
    REQUIRE(parsed->device == version.device);
    REQUIRE(parsed->created == version.created);
    REQUIRE(parsed->origin == version.origin);
    REQUIRE(parsed->contents == version.contents);
}

TEST_CASE("CloudSync: malformed versions are refused", "[cloud_sync][cloud_perte]") {
    const auto text = Serialize(Sample());
    REQUIRE_FALSE(ParseVersion(""));
    for (std::size_t size = 0; size < text.size(); ++size) {
        REQUIRE_FALSE(ParseVersion(std::string_view{text}.substr(0, size)));
    }
    REQUIRE_FALSE(ParseVersion(text + "\n"));
    REQUIRE_FALSE(ParseVersion("x" + text));

    auto empty = Sample();
    empty.contents.files.clear();
    REQUIRE_FALSE(ParseVersion(Serialize(empty)));

    auto unsorted = Sample();
    std::swap(unsorted.contents.files[0], unsorted.contents.files[1]);
    REQUIRE_FALSE(ParseVersion(Serialize(unsorted)));

    auto duplicate = Sample();
    duplicate.contents.files[1].path = duplicate.contents.files[0].path;
    REQUIRE_FALSE(ParseVersion(Serialize(duplicate)));
}

TEST_CASE("CloudSync: hostile paths are refused", "[cloud_sync][cloud_perte]") {
    for (const auto* path :
         {"",         ".",        "..",      "../a", "a/../b",    "a/..",
          "/a",       "a/",       "a//b",    "C:/a", "C:a",       "a\\b",
          "..\\a",    "a:stream", "a\nfile", "NUL",  "a/con.txt", "Com1",
          "lpt9.sav", "a.",       "a ",      "a*",   "a?",        "//server/share"}) {
        INFO(path);
        REQUIRE_FALSE(IsSafeRelativePath(path));
        auto version = Sample();
        version.contents = {.files = {{path, {FakeHash('1'), 1}}}, .directories = {}};
        REQUIRE_FALSE(ParseVersion(Serialize(version)));
    }
    REQUIRE_FALSE(IsSafeRelativePath(std::string(5000, 'a')));
    for (const auto* path :
         {"a", "a/b.sav", ".yuzu_save_size", "a b/c", "é/日本", "console", "com"}) {
        INFO(path);
        REQUIRE(IsSafeRelativePath(path));
    }
}

TEST_CASE("CloudSync: ancestry decides, not clocks", "[cloud_sync][cloud_perte]") {
    // a <- b <- c, and a <- d. The newest version has the oldest clock.
    std::map<Hash, Version> history;
    const auto add = [&history](char id, std::vector<Hash> parents, std::int64_t created) {
        auto version = Sample();
        version.parents = std::move(parents);
        version.created = created;
        history[FakeHash(id)] = version;
    };
    add('a', {}, 9000);
    add('b', {FakeHash('a')}, 5000);
    add('c', {FakeHash('b')}, 1);
    add('d', {FakeHash('a')}, 99999);
    add('e', {FakeHash('c'), FakeHash('d')}, 0);
    const auto load = [&history](const Hash& id) -> std::optional<Version> {
        const auto it = history.find(id);
        return it == history.end() ? std::nullopt : std::optional{it->second};
    };

    REQUIRE(Compare(FakeHash('a'), FakeHash('a'), load) == Relation::Same);
    REQUIRE(Compare(FakeHash('a'), FakeHash('c'), load) == Relation::RemoteNewer);
    REQUIRE(Compare(FakeHash('c'), FakeHash('a'), load) == Relation::LocalNewer);
    REQUIRE(Compare(FakeHash('c'), FakeHash('d'), load) == Relation::Diverged);
    // Settling the conflict makes both sides older.
    REQUIRE(Compare(FakeHash('c'), FakeHash('e'), load) == Relation::RemoteNewer);
    REQUIRE(Compare(FakeHash('d'), FakeHash('e'), load) == Relation::RemoteNewer);

    // With a hole in the history nothing can be asserted.
    history.erase(FakeHash('b'));
    REQUIRE(Compare(FakeHash('a'), FakeHash('c'), load) == Relation::Unknown);
}

TEST_CASE("CloudSync: hostile versions are refused", "[cloud_sync][cloud_perte]") {
    const auto text = [](std::string_view key, std::string_view name, std::string_view size) {
        return std::format("eden-save-version 1\nsave {}\ndevice pc\ncreated 1\norigin commit\n"
                           "file {} {} {}\nend\n",
                           key, std::string(64, 'a'), size, name);
    };
    REQUIRE(ParseVersion(text("device-1", "é.bin", "5")));
    for (const auto* name : {"\xFF", "a\xC3", "\xC0\xAF", "\xED\xA0\x80", "\xF5\x80\x80\x80"}) {
        REQUIRE_FALSE(ParseVersion(text("device-1", name, "5")));
    }
    REQUIRE_FALSE(ParseVersion(text("device-1", "a", "99999999999999")));
    for (const auto* key : {"con", "nul", "com1"}) {
        REQUIRE_FALSE(IsSaveKey(key));
        REQUIRE_FALSE(ParseVersion(text(key, "a", "5")));
    }
}

TEST_CASE("CloudSync: a long history is sorted at once", "[cloud_sync]") {
    ParentsOf parents;
    const auto name = [](int i) { return std::format("{:064x}", (i * 7919) % 20011); };
    for (int i = 0; i < 20000; ++i) {
        parents[name(i)] = i == 0 ? std::vector{std::string{"unknown"}}
                                  : std::vector{name(i - 1), name(i / 2), name(i - 1)};
    }
    const auto start = std::chrono::steady_clock::now();
    const auto sorted = SortByAncestry(parents);
    REQUIRE(std::chrono::steady_clock::now() - start < std::chrono::seconds{5});
    REQUIRE(sorted.size() == parents.size());
    for (int i = 0; i < 20000; ++i) {
        REQUIRE(sorted[static_cast<std::size_t>(i)] == name(i));
    }
}
