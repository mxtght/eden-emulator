// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <filesystem>
#include <optional>
#include <string_view>
#include <unordered_set>
#include <vector>

#include "cloud_sync/file_util.h"
#include "cloud_sync/version.h"

namespace CloudSync {

/// Append-only storage of save versions. It has no way to delete one, on purpose.
///
///   blobs/<2 first characters>/<hash>   file contents, shared between versions
///   saves/<save key>/versions/<hash>    serialized versions
///   saves/<save key>/head               version the save directory was last known to hold
///
/// A version is written after everything it refers to: a visible version is always complete.
/// Not thread safe, meant to be owned by a single thread.
class VersionStore {
public:
    explicit VersionStore(std::filesystem::path root);

    /// Stores a file whose contents must match expected, else returns ChangedDuringCopy.
    [[nodiscard]] Status AddBlob(const std::filesystem::path& source, const FileDigest& expected);

    /// Writes a verified copy of a blob to destination.
    [[nodiscard]] Status ExportBlob(const FileDigest& digest,
                                    const std::filesystem::path& destination) const;

    /// Refuses a version with a missing or damaged blob. Adding the same one twice is harmless.
    [[nodiscard]] Status AddVersion(const Version& version, Hash* out_id);

    /// Reads a version back, checking its hash.
    [[nodiscard]] std::optional<Version> LoadVersion(std::string_view save_key,
                                                     const Hash& id) const;

    /// Checks a version and every blob it needs.
    [[nodiscard]] Status VerifyVersion(std::string_view save_key, const Hash& id) const;

    [[nodiscard]] std::vector<Hash> ListVersions(std::string_view save_key) const;

    /// Versions no other version descends from. More than one means that there is a conflict.
    [[nodiscard]] std::vector<Hash> ListHeads(std::string_view save_key) const;

    /// Empty when the save was never tracked. An unreadable head is reported as Corrupted.
    [[nodiscard]] Status GetHead(std::string_view save_key, std::optional<Hash>* out_head) const;
    [[nodiscard]] Status SetHead(std::string_view save_key, const Hash& id);

private:
    std::filesystem::path BlobPath(const Hash& hash) const;
    std::filesystem::path SavePath(std::string_view save_key) const;

    std::filesystem::path root;
    /// Blobs whose contents were already checked, to read each of them only once per session.
    std::unordered_set<Hash> verified;
};

} // namespace CloudSync
