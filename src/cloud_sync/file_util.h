// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

#include "cloud_sync/status.h"

namespace CloudSync {

/// Lowercase hexadecimal SHA-256.
using Hash = std::string;

[[nodiscard]] bool IsHash(std::string_view text);
[[nodiscard]] std::optional<Hash> HashBytes(std::string_view data);

struct FileDigest {
    Hash hash;
    std::uint64_t size{};
};

[[nodiscard]] std::optional<FileDigest> HashFile(const std::filesystem::path& path);

[[nodiscard]] std::string PathToUtf8(const std::filesystem::path& path);
[[nodiscard]] std::filesystem::path Utf8ToPath(std::string_view text);

/// The same absolute path, in the form that lifts the limit of 260 characters on Windows. Beyond
/// it, an existing save would look missing. Whatever is appended must use native separators.
[[nodiscard]] std::filesystem::path LongPath(const std::filesystem::path& path);

/// Accepts only relative, '/'-separated paths that every supported platform can store and that
/// stay inside their directory. Paths may come from the cloud: they are not trusted.
[[nodiscard]] bool IsSafeRelativePath(std::string_view path);

/// Reads a whole file, refusing those larger than max_size.
[[nodiscard]] std::optional<std::string> ReadSmallFile(const std::filesystem::path& path,
                                                       std::uint64_t max_size);

/// Writes to a temporary file, flushes it to the disk, then renames it over the destination.
/// After a crash the destination holds either its old or its new contents, never a mix.
[[nodiscard]] Status WriteFileAtomic(const std::filesystem::path& path, std::string_view data);

/// Copies source to destination with the same guarantees, provided the bytes read match expected.
[[nodiscard]] Status CopyFileAtomic(const std::filesystem::path& source,
                                    const std::filesystem::path& destination,
                                    const FileDigest& expected);

/// Renames a file or a directory and waits for the rename to reach the disk.
[[nodiscard]] bool RenameDurable(const std::filesystem::path& from,
                                 const std::filesystem::path& to);

/// Makes writes fail once this many more bytes were written, like a full disk. Tests only.
void SetWriteBudgetForTesting(std::optional<std::uint64_t> bytes);

} // namespace CloudSync
