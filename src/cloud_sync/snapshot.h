// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "cloud_sync/version_store.h"

namespace CloudSync {

/// Lists and hashes a save directory. A missing directory or one without progress is EmptySave.
[[nodiscard]] Status ReadContents(const std::filesystem::path& directory, Contents* out_contents);

/// Whether ReadContents would find an EmptySave, without reading the files. False when unsure.
[[nodiscard]] bool HasNoProgress(const std::filesystem::path& directory);

struct SnapshotRequest {
    std::string save_key;
    std::string device;
    std::int64_t created{};
    Origin origin{};
    /// Called once everything was read. Returning false discards the snapshot: the game wrote to
    /// the save in the meantime. May be empty when nothing can be writing.
    std::function<bool()> still_unchanged{};
};

/// Records the save directory as a new version descending from the head, then moves the head to it.
/// Returns Unchanged, along with the head, when the save still matches it. A save that changed
/// outside of a game and became the latest version of another directory takes that version as head.
/// An unreadable head does not prevent recording: the version then has no parent, which shows up as
/// a conflict instead of losing progress.
[[nodiscard]] Status TakeSnapshot(VersionStore& store, const std::filesystem::path& directory,
                                  const SnapshotRequest& request, Hash* out_id);

/// Records a version with the contents of another one, replacing all of its parents. This is how to
/// go back to an older version or to settle a conflict: every computer then sees it as newer.
/// Does not touch the save directory nor the head, see Restorer.
[[nodiscard]] Status DeriveVersion(VersionStore& store, const SnapshotRequest& request,
                                   const Hash& source, std::vector<Hash> parents, Hash* out_id);

} // namespace CloudSync
