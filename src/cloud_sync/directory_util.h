// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <filesystem>
#include <optional>
#include <vector>

namespace CloudSync {

// The standard library of MinGW neither understands long Windows paths nor sees links: removing a
// directory with it would also empty what its links lead to. Use these instead of
// lexically_relative, canonical, symlink_status, exists, remove_all and the directory iterators.

/// The full paths of what a directory holds, in no particular order. Nothing when listing failed.
[[nodiscard]] std::optional<std::vector<std::filesystem::path>> ListDirectory(
    const std::filesystem::path& directory);

/// The path of an entry found by listing directory, relative to it.
[[nodiscard]] std::filesystem::path RelativeTo(const std::filesystem::path& entry,
                                               const std::filesystem::path& directory);

/// The long path once every link is followed. The end of the path may not exist.
[[nodiscard]] std::optional<std::filesystem::path> RealPath(const std::filesystem::path& path);

/// Identifies the disk of a path. Empty when unknown.
[[nodiscard]] std::filesystem::path DiskOf(const std::filesystem::path& path);

enum class EntryType {
    Missing,
    File,
    Directory,
    /// Links, and whatever is not a file.
    Other,
    /// The system refused to answer.
    Unknown,
};

/// Links are not followed.
[[nodiscard]] EntryType GetEntryType(const std::filesystem::path& path);

/// Follows links. Nothing when the system refused to answer: never take it for a missing file.
[[nodiscard]] std::optional<bool> Exists(const std::filesystem::path& path);

/// Removes a file or a whole directory, without following links. True once nothing remains.
[[nodiscard]] bool RemoveTree(const std::filesystem::path& path);

} // namespace CloudSync
