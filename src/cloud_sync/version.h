// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "cloud_sync/file_util.h"

namespace CloudSync {

struct FileEntry {
    /// Relative to the save directory, UTF-8, '/'-separated.
    std::string path;
    FileDigest digest;

    bool operator==(const FileEntry& other) const {
        return path == other.path && digest.hash == other.digest.hash &&
               digest.size == other.digest.size;
    }
};

/// Exact contents of a save directory. Both lists are sorted.
struct Contents {
    std::vector<FileEntry> files;
    std::vector<std::string> directories;

    bool operator==(const Contents&) const = default;
};

/// What caused a version to be recorded.
enum class Origin {
    Commit,    ///< The game committed its save.
    Idle,      ///< The game stopped writing without committing.
    Shutdown,  ///< Emulation stopped.
    Untracked, ///< Found modified outside of a tracked session, e.g. after a crash.
    Restore,   ///< The user went back to an older version.
    Merge,     ///< The user settled a conflict.
};

/// Immutable state of a save. Its identifier is the hash of its serialized form, so it covers the
/// contents and the whole history.
struct Version {
    std::string save_key;
    /// Versions this one replaces. Two or more settle a conflict.
    std::vector<Hash> parents{};
    /// Random identifier of the computer, only used for display.
    std::string device;
    /// Seconds since the Unix epoch, only used for display: clocks are never trusted.
    std::int64_t created{};
    Origin origin{};
    Contents contents{};
};

/// A save key names a directory and a cloud object: lowercase letters, digits and '-'.
[[nodiscard]] bool IsSaveKey(std::string_view key);

[[nodiscard]] std::string Serialize(const Version& version);

/// Strict: anything Serialize would not produce is refused.
[[nodiscard]] std::optional<Version> ParseVersion(std::string_view text);

enum class Relation {
    Same,
    LocalNewer,
    RemoteNewer,
    Diverged,
    /// Part of the history is missing: must be handled as a conflict.
    Unknown,
};

/// A version with more parents is refused.
constexpr std::size_t MaxParents = 64;

/// The versions a list holds, each after its parents.
using ParentsOf = std::unordered_map<Hash, std::vector<Hash>>;
[[nodiscard]] std::vector<Hash> SortByAncestry(const ParentsOf& parents);

using VersionLoader = std::function<std::optional<Version>(const Hash&)>;

/// Compares two versions through their ancestry only.
[[nodiscard]] Relation Compare(const Hash& local, const Hash& remote, const VersionLoader& load);

/// The user chose this save, rather than playing it.
[[nodiscard]] bool IsDeliberate(Origin origin);

/// Identifies what a version holds, whoever recorded it and when.
[[nodiscard]] std::optional<Hash> HashContents(const Version& version);
using ContentsLoader = std::function<std::optional<Hash>(const Hash&)>;

/// Same as Compare, but also recognizes a save recorded separately by several computers: one that
/// holds what the other already went through is older. Going back on purpose is progress too: it
/// is only older than the same choice, made knowing as much.
[[nodiscard]] Relation CompareProgress(const Hash& local, const Hash& remote,
                                       const VersionLoader& load, const ContentsLoader& contents);

} // namespace CloudSync
