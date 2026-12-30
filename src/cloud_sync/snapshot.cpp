// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <utility>
#include <vector>

#include "cloud_sync/directory_util.h"
#include "cloud_sync/snapshot.h"

namespace CloudSync {

namespace fs = std::filesystem;

namespace {

/// Written by the emulator itself, see FileSys::GetSaveDataSizeFileName. Not progress.
constexpr std::string_view SaveSizeFileName = ".yuzu_save_size";

} // Anonymous namespace

Status ReadContents(const fs::path& given, Contents* out_contents) {
    const auto directory = LongPath(given);
    if (const auto exists = Exists(directory); !exists.value_or(false)) {
        return exists ? Status::EmptySave : Status::IoError;
    }
    Contents contents;
    std::vector<fs::path> remaining{directory};
    while (!remaining.empty()) {
        const auto entries = ListDirectory(remaining.back());
        remaining.pop_back();
        if (!entries) {
            return Status::IoError;
        }
        for (const auto& entry : *entries) {
            auto path = PathToUtf8(RelativeTo(entry, directory));
            if (!IsSafeRelativePath(path)) {
                return Status::UnsafePath;
            }
            const auto type = GetEntryType(entry);
            if (type == EntryType::Missing || type == EntryType::Unknown) {
                // The entry was removed while listing.
                return Status::ChangedDuringCopy;
            }
            if (type == EntryType::Directory) {
                contents.directories.push_back(std::move(path));
                remaining.push_back(entry);
            } else if (type == EntryType::File) {
                auto digest = HashFile(entry);
                if (!digest) {
                    return Status::IoError;
                }
                contents.files.push_back({std::move(path), std::move(*digest)});
            } else {
                // A link could lead outside of the save.
                return Status::UnsafePath;
            }
        }
    }
    if (std::ranges::all_of(contents.files,
                            [](const FileEntry& file) { return file.path == SaveSizeFileName; })) {
        return Status::EmptySave;
    }
    std::ranges::sort(contents.files, {}, &FileEntry::path);
    std::ranges::sort(contents.directories);
    *out_contents = std::move(contents);
    return Status::Success;
}

bool HasNoProgress(const fs::path& given) {
    const auto directory = LongPath(given);
    if (const auto exists = Exists(directory); !exists.value_or(false)) {
        return exists.has_value();
    }
    std::vector<fs::path> remaining{directory};
    while (!remaining.empty()) {
        const auto entries = ListDirectory(remaining.back());
        remaining.pop_back();
        if (!entries) {
            return false;
        }
        for (const auto& entry : *entries) {
            const auto type = GetEntryType(entry);
            if (type == EntryType::Directory) {
                remaining.push_back(entry);
            } else if (type != EntryType::File ||
                       PathToUtf8(RelativeTo(entry, directory)) != SaveSizeFileName) {
                return false;
            }
        }
    }
    return true;
}

Status TakeSnapshot(VersionStore& store, const fs::path& given, const SnapshotRequest& request,
                    Hash* out_id) {
    const auto directory = LongPath(given);
    Version version{
        .save_key = request.save_key,
        .device = request.device,
        .created = request.created,
        .origin = request.origin,
    };
    std::optional<Hash> head;
    if (const auto status = store.GetHead(request.save_key, directory, &head);
        status != Status::Success && status != Status::Corrupted) {
        return status;
    }
    const auto unchanged = [&request] {
        return !request.still_unchanged || request.still_unchanged();
    };
    // A file that disappears while it is read looks like an error, but is only bad timing.
    const auto failure = [&unchanged](Status status) {
        return unchanged() ? status : Status::ChangedDuringCopy;
    };
    if (const auto status = ReadContents(directory, &version.contents); status != Status::Success) {
        return failure(status);
    }
    if (head) {
        const auto previous = store.LoadVersion(request.save_key, *head);
        if (previous && previous->contents == version.contents &&
            store.VerifyVersion(request.save_key, *head) == Status::Success) {
            *out_id = *head;
            return unchanged() ? Status::Unchanged : Status::ChangedDuringCopy;
        }
        // Kept as parent even when damaged: its descendants must still be seen as newer.
        version.parents.push_back(*head);
    }
    if (!head || request.origin == Origin::Untracked) {
        // Recording a known save again as something new would ask the user to choose between twins.
        // Not while a game runs: this reads the whole history.
        for (const auto& id : store.ListHeads(request.save_key)) {
            const auto known = store.LoadVersion(request.save_key, id);
            if (known && known->contents == version.contents &&
                store.VerifyVersion(request.save_key, id) == Status::Success) {
                if (!unchanged()) {
                    return Status::ChangedDuringCopy;
                }
                *out_id = id;
                const auto status = store.SetHead(request.save_key, directory, id);
                return status == Status::Success ? Status::Unchanged : status;
            }
        }
    }
    for (const auto& file : version.contents.files) {
        const auto status = store.AddBlob(directory / Utf8ToPath(file.path), file.digest);
        if (status != Status::Success) {
            return failure(status);
        }
    }
    if (!unchanged()) {
        return Status::ChangedDuringCopy;
    }
    Hash id;
    if (const auto status = store.AddVersion(version, &id); status != Status::Success) {
        return status;
    }
    if (const auto status = store.SetHead(request.save_key, directory, id);
        status != Status::Success) {
        return status;
    }
    *out_id = std::move(id);
    return Status::Success;
}

Status DeriveVersion(VersionStore& store, const SnapshotRequest& request, const Hash& source,
                     std::vector<Hash> parents, Hash* out_id) {
    auto chosen = store.LoadVersion(request.save_key, source);
    if (!chosen) {
        return Status::NotFound;
    }
    return store.AddVersion({.save_key = request.save_key,
                             .parents = std::move(parents),
                             .device = request.device,
                             .created = request.created,
                             .origin = request.origin,
                             .contents = std::move(chosen->contents)},
                            out_id);
}

} // namespace CloudSync
