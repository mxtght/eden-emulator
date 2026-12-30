// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "cloud_sync/version_store.h"

namespace CloudSync {

struct RestoreRequest {
    std::string save_key;
    /// Version to put in place. It must already be in the store.
    Hash version;
    std::filesystem::path save_directory;
};

/// Replaces save directories. The game using the save must not be running.
///
/// The new directory is prepared and checked aside, then swapped in with two renames recorded in a
/// journal. Whenever the process dies, the save directory is either complete, or missing until
/// Recover puts it back.
class Restorer {
public:
    /// work_root must be on the same volume as the saves, and outside of them.
    Restorer(VersionStore& store, std::filesystem::path work_root);

    /// Makes no copy of the current contents. Refuses with ChangedDuringCopy when they hold
    /// progress that is not the head of the store: replacing them would lose something nobody was
    /// told about.
    [[nodiscard]] Status Restore(const RestoreRequest& request);

    /// Finishes or cancels the restores a crash interrupted. Must run before any save is used.
    /// Returns the save keys that could not be recovered; their files are left untouched.
    [[nodiscard]] std::vector<std::string> Recover();

    /// A replacement of this save was interrupted, and is still to be finished or cancelled.
    [[nodiscard]] bool IsInterrupted(std::string_view save_key) const;

    /// Called before each step that changes the disk. Tests return false to simulate a crash.
    std::function<bool(int step)> before_step;

    /// Writes a version to a directory that must be missing or empty, and checks the result.
    [[nodiscard]] Status Export(const Version& version, const std::filesystem::path& directory);

private:
    /// Success when replacing the directory loses nothing the store does not know.
    [[nodiscard]] Status CheckCurrent(const RestoreRequest& request);
    /// The store holds an intact version with the contents of this directory.
    [[nodiscard]] bool IsRecorded(std::string_view save_key,
                                  const std::filesystem::path& directory) const;
    [[nodiscard]] Status RecoverOne(std::string_view save_key, const std::filesystem::path& work);

    VersionStore& store;
    std::filesystem::path work_root;
};

} // namespace CloudSync
