// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <system_error>
#include <utility>

#include "cloud_sync/version_store.h"

namespace CloudSync {

namespace fs = std::filesystem;

namespace {

bool Matches(const fs::path& path, const FileDigest& expected) {
    std::error_code ec;
    if (fs::file_size(path, ec) != expected.size || ec) {
        return false;
    }
    const auto digest = HashFile(path);
    return digest && digest->hash == expected.hash && digest->size == expected.size;
}

} // Anonymous namespace

VersionStore::VersionStore(fs::path root_, std::string cloud_folder_)
    : root{std::move(root_)}, cloud_folder{std::move(cloud_folder_)} {}

fs::path VersionStore::SentPath(std::string_view save_key) const {
    return SavePath(save_key) / "sent" / cloud_folder;
}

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
    if (!HasBlob(expected)) {
        const auto status = CopyFileAtomic(source, path, expected);
        if (status != Status::Success) {
            return status == Status::Corrupted ? Status::ChangedDuringCopy : status;
        }
    }
    verified.insert(expected.hash);
    return Status::Success;
}

Status VersionStore::AddBlobData(std::string_view data, const FileDigest& expected) {
    if (!IsHash(expected.hash) || data.size() != expected.size ||
        HashBytes(data) != expected.hash) {
        return Status::Corrupted;
    }
    const auto status = WriteFileAtomic(BlobPath(expected.hash), data);
    if (status == Status::Success) {
        verified.insert(expected.hash);
    }
    return status;
}

bool VersionStore::HasBlob(const FileDigest& digest) {
    if (verified.contains(digest.hash)) {
        return true;
    }
    if (!IsHash(digest.hash) || !Matches(BlobPath(digest.hash), digest)) {
        return false;
    }
    verified.insert(digest.hash);
    return true;
}

Status VersionStore::ReadBlob(const FileDigest& digest, std::string* out_data) const {
    auto data = ReadSmallFile(BlobPath(digest.hash), digest.size);
    if (!data || data->size() != digest.size || HashBytes(*data) != digest.hash) {
        return Status::Corrupted;
    }
    *out_data = std::move(*data);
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
        if (!HasBlob(file.digest)) {
            return Status::Corrupted;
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

Status VersionStore::AddHistory(std::string_view save_key, const Hash& id, std::string_view text) {
    if (!IsSaveKey(save_key) || HashBytes(text) != id) {
        return Status::Corrupted;
    }
    const auto version = ParseVersion(text);
    if (!version || version->save_key != save_key) {
        return Status::Corrupted;
    }
    return WriteFileAtomic(SavePath(save_key) / "history" / id, text);
}

std::optional<Version> VersionStore::LoadVersion(std::string_view save_key, const Hash& id) const {
    if (!IsSaveKey(save_key) || !IsHash(id)) {
        return std::nullopt;
    }
    for (const auto* directory : {"versions", "history"}) {
        const auto text = ReadSmallFile(SavePath(save_key) / directory / id, MaxVersionSize);
        if (text && HashBytes(*text) == id) {
            auto version = ParseVersion(*text);
            return version && version->save_key == save_key ? version : std::nullopt;
        }
    }
    return std::nullopt;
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

std::vector<std::string> VersionStore::ListSaves() const {
    std::vector<std::string> saves;
    std::error_code ec;
    for (fs::directory_iterator it{root / "saves", ec}, end; !ec && it != end; it.increment(ec)) {
        if (auto name = PathToUtf8(it->path().filename()); IsSaveKey(name)) {
            saves.push_back(std::move(name));
        }
    }
    std::ranges::sort(saves);
    return saves;
}

Status VersionStore::AddReceipt(std::string_view save_key, const Hash& id) {
    if (!IsSaveKey(save_key) || !IsHash(id)) {
        return Status::UnsafePath;
    }
    return WriteFileAtomic(SentPath(save_key) / id, id);
}

Status VersionStore::ForgetReceipts(std::string_view save_key) {
    if (!IsSaveKey(save_key)) {
        return Status::UnsafePath;
    }
    std::error_code ec;
    fs::remove_all(SentPath(save_key), ec);
    return ec ? Status::IoError : Status::Success;
}

bool VersionStore::HasReceipt(std::string_view save_key, const Hash& id) const {
    // Uploading once more is harmless, forgetting to is not: only an intact receipt counts.
    return IsSaveKey(save_key) && IsHash(id) &&
           ReadSmallFile(SentPath(save_key) / id, id.size()) == id;
}

std::vector<Hash> VersionStore::ListPending(std::string_view save_key) const {
    std::vector<Hash> waiting;
    for (const auto& id : ListVersions(save_key)) {
        if (!HasReceipt(save_key, id)) {
            waiting.push_back(id);
        }
    }
    std::vector<Hash> sorted;
    std::unordered_set<Hash> unsorted{waiting.begin(), waiting.end()};
    while (!waiting.empty()) {
        // Each pass takes the versions whose parents are all sent or already sorted. A hash cannot
        // contain itself, so there is no cycle and every pass takes at least one.
        std::vector<Hash> ready;
        for (const auto& id : waiting) {
            const auto version = LoadVersion(save_key, id);
            if (!version || std::ranges::none_of(version->parents, [&unsorted](const Hash& parent) {
                    return unsorted.contains(parent);
                })) {
                ready.push_back(id);
            }
        }
        for (const auto& id : ready) {
            unsorted.erase(id);
            sorted.push_back(id);
        }
        std::erase_if(waiting, [&unsorted](const Hash& id) { return !unsorted.contains(id); });
    }
    return sorted;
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
