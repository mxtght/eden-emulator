// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <system_error>
#include <utility>

#include "cloud_sync/version_store.h"

namespace CloudSync {

namespace fs = std::filesystem;

namespace {

// Far above any real save: only there to bound what a damaged file can make us read.
constexpr std::uint64_t MaxVersionSize = 64 * 1024 * 1024;

bool Matches(const fs::path& path, const FileDigest& expected) {
    std::error_code ec;
    if (fs::file_size(path, ec) != expected.size || ec) {
        return false;
    }
    const auto digest = HashFile(path);
    return digest && digest->hash == expected.hash && digest->size == expected.size;
}

} // Anonymous namespace

VersionStore::VersionStore(fs::path root_) : root{std::move(root_)} {}

fs::path VersionStore::BlobPath(const Hash& hash) const {
    return root / "blobs" / hash.substr(0, 2) / hash;
}

fs::path VersionStore::SavePath(std::string_view save_key) const {
    return root / "saves" / save_key;
}

Status VersionStore::AddBlob(const fs::path& source, const FileDigest& expected) {
    if (!IsHash(expected.hash)) {
        return Status::Corrupted;
    }
    const auto path = BlobPath(expected.hash);
    // An existing blob is not trusted blindly: relying on a damaged one would lose the file.
    if (!verified.contains(expected.hash) && !Matches(path, expected)) {
        const auto status = CopyFileAtomic(source, path, expected);
        if (status != Status::Success) {
            return status == Status::Corrupted ? Status::ChangedDuringCopy : status;
        }
    }
    verified.insert(expected.hash);
    return Status::Success;
}

Status VersionStore::ExportBlob(const FileDigest& digest, const fs::path& destination) const {
    const auto path = BlobPath(digest.hash);
    std::error_code ec;
    if (!fs::exists(path, ec)) {
        return ec ? Status::IoError : Status::NotFound;
    }
    return CopyFileAtomic(path, destination, digest);
}

Status VersionStore::AddVersion(const Version& version, Hash* out_id) {
    const auto text = Serialize(version);
    if (!ParseVersion(text)) {
        return Status::UnsafePath;
    }
    for (const auto& file : version.contents.files) {
        if (!verified.contains(file.digest.hash)) {
            if (!Matches(BlobPath(file.digest.hash), file.digest)) {
                return Status::Corrupted;
            }
            verified.insert(file.digest.hash);
        }
    }
    const auto id = HashBytes(text);
    if (!id) {
        return Status::IoError;
    }
    const auto status = WriteFileAtomic(SavePath(version.save_key) / "versions" / *id, text);
    if (status == Status::Success) {
        *out_id = *id;
    }
    return status;
}

std::optional<Version> VersionStore::LoadVersion(std::string_view save_key, const Hash& id) const {
    if (!IsSaveKey(save_key) || !IsHash(id)) {
        return std::nullopt;
    }
    const auto text = ReadSmallFile(SavePath(save_key) / "versions" / id, MaxVersionSize);
    if (!text || HashBytes(*text) != id) {
        return std::nullopt;
    }
    auto version = ParseVersion(*text);
    return version && version->save_key == save_key ? version : std::nullopt;
}

Status VersionStore::VerifyVersion(std::string_view save_key, const Hash& id) const {
    const auto version = LoadVersion(save_key, id);
    if (!version) {
        return Status::Corrupted;
    }
    const bool intact = std::ranges::all_of(version->contents.files, [this](const auto& file) {
        return Matches(BlobPath(file.digest.hash), file.digest);
    });
    return intact ? Status::Success : Status::Corrupted;
}

std::vector<Hash> VersionStore::ListVersions(std::string_view save_key) const {
    std::vector<Hash> versions;
    if (!IsSaveKey(save_key)) {
        return versions;
    }
    std::error_code ec;
    for (fs::directory_iterator it{SavePath(save_key) / "versions", ec}, end; !ec && it != end;
         it.increment(ec)) {
        // Skips the temporary files a crash may leave behind.
        if (auto name = PathToUtf8(it->path().filename()); IsHash(name)) {
            versions.push_back(std::move(name));
        }
    }
    std::ranges::sort(versions);
    return versions;
}

std::vector<Hash> VersionStore::ListHeads(std::string_view save_key) const {
    std::vector<Hash> heads;
    std::unordered_set<Hash> replaced;
    for (const auto& id : ListVersions(save_key)) {
        if (const auto version = LoadVersion(save_key, id)) {
            heads.push_back(id);
            replaced.insert(version->parents.begin(), version->parents.end());
        }
    }
    std::erase_if(heads, [&replaced](const Hash& id) { return replaced.contains(id); });
    return heads;
}

Status VersionStore::GetHead(std::string_view save_key, std::optional<Hash>* out_head) const {
    out_head->reset();
    if (!IsSaveKey(save_key)) {
        return Status::UnsafePath;
    }
    const auto path = SavePath(save_key) / "head";
    std::error_code ec;
    if (!fs::exists(path, ec)) {
        return ec ? Status::IoError : Status::Success;
    }
    auto head = ReadSmallFile(path, 64);
    if (!head || !IsHash(*head)) {
        return Status::Corrupted;
    }
    *out_head = std::move(head);
    return Status::Success;
}

Status VersionStore::SetHead(std::string_view save_key, const Hash& id) {
    if (!LoadVersion(save_key, id)) {
        return Status::NotFound;
    }
    return WriteFileAtomic(SavePath(save_key) / "head", id);
}

} // namespace CloudSync
