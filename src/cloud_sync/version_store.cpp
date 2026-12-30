// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <charconv>
#include <chrono>
#include <format>
#include <limits>
#include <system_error>
#include <utility>

#include "cloud_sync/version_store.h"

namespace CloudSync {

namespace fs = std::filesystem;

namespace {

constexpr std::uint64_t MaxMarkSize = 64;

bool Matches(const fs::path& path, const FileDigest& expected) {
    std::error_code ec;
    if (fs::file_size(path, ec) != expected.size || ec) {
        return false;
    }
    const auto digest = HashFile(path);
    return digest && digest->hash == expected.hash && digest->size == expected.size;
}

} // Anonymous namespace

VersionStore::VersionStore(fs::path root_, std::string cloud_folder_,
                           std::shared_ptr<ReceiptGuard> guard_)
    : root{LongPath(root_)}, cloud_folder{std::move(cloud_folder_)}, guard{std::move(guard_)} {}

fs::path VersionStore::SentPath(std::string_view save_key) const {
    return SavePath(save_key) / "sent" / cloud_folder;
}

fs::path VersionStore::MarkPath(std::string_view save_key) const {
    return SavePath(save_key) / "marks" / cloud_folder;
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
    const bool trusted = verified.contains(expected.hash);
    if (!CheckBlob(expected)) {
        const auto status = CopyFileAtomic(source, path, expected);
        // Another program may hold a good one: it can neither be read nor replaced for now.
        std::error_code ec;
        const bool held = trusted && status == Status::IoError && !HashFile(path) &&
                          fs::file_size(path, ec) == expected.size && !ec;
        if (status != Status::Success && !held) {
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
    return verified.contains(digest.hash) || CheckBlob(digest);
}

bool VersionStore::CheckBlob(const FileDigest& digest) {
    verified.erase(digest.hash);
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
    if (text.size() > MaxVersionSize || !ParseVersion(text)) {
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

std::optional<std::string> VersionStore::ReceiptMark(std::string_view save_key) const {
    if (!IsSaveKey(save_key)) {
        return std::nullopt;
    }
    std::scoped_lock lock{guard->mutex};
    return ReadMark(save_key);
}

std::optional<std::string> VersionStore::ReadMark(std::string_view save_key) const {
    if (const auto it = guard->marks.find(save_key); it != guard->marks.end()) {
        return it->second;
    }
    const auto path = MarkPath(save_key);
    auto mark = ReadSmallFile(path, MaxMarkSize);
    if (!mark || mark->empty()) {
        // Taking an unreadable mark for a missing one would bring forgotten receipts back.
        std::error_code ec;
        if (fs::exists(path, ec) || ec) {
            return std::nullopt;
        }
        mark.emplace();
    }
    guard->marks.insert_or_assign(std::string{save_key}, *mark);
    return mark;
}

Status VersionStore::AddReceipt(std::string_view save_key, const Hash& id, std::string_view mark) {
    if (!IsSaveKey(save_key) || !IsHash(id)) {
        return Status::UnsafePath;
    }
    std::scoped_lock lock{guard->mutex};
    if (ReadMark(save_key) != mark) {
        return Status::Interrupted;
    }
    return WriteFileAtomic(SentPath(save_key) / id, std::format("{}{}", id, mark));
}

Status VersionStore::ForgetReceipts(std::string_view save_key) {
    if (!IsSaveKey(save_key)) {
        return Status::UnsafePath;
    }
    std::scoped_lock lock{guard->mutex};
    // Never the same twice, even if the clock goes back.
    std::int64_t number = std::chrono::duration_cast<std::chrono::microseconds>(
                              std::chrono::system_clock::now().time_since_epoch())
                              .count();
    if (const auto mark = ReadMark(save_key)) {
        std::int64_t previous{};
        const auto parsed = std::from_chars(mark->data(), mark->data() + mark->size(), previous);
        if (parsed.ec == std::errc{} && previous < std::numeric_limits<std::int64_t>::max()) {
            number = std::max(number, previous + 1);
        }
    }
    const auto mark = std::to_string(number);
    if (const auto status = WriteFileAtomic(MarkPath(save_key), mark); status != Status::Success) {
        return status;
    }
    guard->marks.insert_or_assign(std::string{save_key}, mark);
    // They no longer count: one that is being read may stay.
    std::error_code ec;
    fs::remove_all(SentPath(save_key), ec);
    return Status::Success;
}

bool VersionStore::HasReceipt(std::string_view save_key, const Hash& id) const {
    if (!IsHash(id)) {
        return false;
    }
    // Uploading once more is harmless, forgetting to is not: only an intact receipt counts.
    const auto mark = ReceiptMark(save_key);
    return mark && ReadSmallFile(SentPath(save_key) / id, id.size() + MaxMarkSize) ==
                       std::format("{}{}", id, *mark);
}

std::size_t VersionStore::CountPending(std::string_view save_key) const {
    const auto versions = ListVersions(save_key);
    return static_cast<std::size_t>(
        std::ranges::count_if(versions, [&](const Hash& id) { return !HasReceipt(save_key, id); }));
}

std::vector<Hash> VersionStore::ListPending(std::string_view save_key) const {
    ParentsOf waiting;
    for (const auto& id : ListVersions(save_key)) {
        if (!HasReceipt(save_key, id)) {
            const auto version = LoadVersion(save_key, id);
            waiting.emplace(id, version ? version->parents : std::vector<Hash>{});
        }
    }
    return SortByAncestry(waiting);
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

fs::path VersionStore::HeadPath(const fs::path& directory) const {
    // The same directory may be reached through a link.
    std::error_code ec;
    auto real = fs::weakly_canonical(LongPath(directory), ec);
    if (ec) {
        return {};
    }
    real = LongPath(real);
    if (!real.has_filename()) {
        real = real.parent_path();
    }
    const auto& text = real.native();
    const auto name = HashBytes(
        {reinterpret_cast<const char*>(text.data()), text.size() * sizeof(fs::path::value_type)});
    return name ? root / "directories" / *name : fs::path{};
}

Status VersionStore::GetHead(std::string_view save_key, const fs::path& directory,
                             std::optional<Hash>* out_head) const {
    out_head->reset();
    if (!IsSaveKey(save_key)) {
        return Status::UnsafePath;
    }
    const auto path = HeadPath(directory);
    if (path.empty()) {
        return Status::IoError;
    }
    std::error_code ec;
    if (!fs::exists(path, ec)) {
        return ec ? Status::IoError : Status::Success;
    }
    const auto text = ReadSmallFile(path, 1024);
    const auto separator = text ? text->find('\n') : std::string::npos;
    if (separator == std::string::npos || !IsHash(text->substr(0, separator))) {
        return Status::Corrupted;
    }
    if (text->substr(separator + 1) == save_key) {
        *out_head = text->substr(0, separator);
    }
    return Status::Success;
}

Status VersionStore::SetHead(std::string_view save_key, const fs::path& directory, const Hash& id) {
    if (!LoadVersion(save_key, id)) {
        return Status::NotFound;
    }
    const auto path = HeadPath(directory);
    return path.empty() ? Status::IoError
                        : WriteFileAtomic(path, std::format("{}\n{}", id, save_key));
}

Status VersionStore::ForgetHead(const fs::path& directory) {
    const auto path = HeadPath(directory);
    if (path.empty()) {
        return Status::IoError;
    }
    std::error_code ec;
    fs::remove(path, ec);
    return ec ? Status::IoError : Status::Success;
}

} // namespace CloudSync
