// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <format>
#include <optional>
#include <system_error>
#include <utility>

#include "cloud_sync/directory_util.h"
#include "cloud_sync/restorer.h"
#include "cloud_sync/snapshot.h"

namespace CloudSync {

namespace fs = std::filesystem;

namespace {

constexpr std::uint64_t MaxJournalSize = 64 * 1024;

struct WorkPaths {
    explicit WorkPaths(const fs::path& work)
        : journal{work / "journal"}, prepared{work / "new"}, replaced{work / "old"} {}

    fs::path journal;
    /// Complete and checked once the journal exists.
    fs::path prepared;
    /// Former save directory, dropped once the new one is in place.
    fs::path replaced;
};

bool MayExist(const fs::path& path) {
    return Exists(path).value_or(true);
}

bool Remove(const fs::path& path) {
    return RemoveTree(path);
}

} // Anonymous namespace

Restorer::Restorer(VersionStore& store_, fs::path work_root_)
    : store{store_}, work_root{LongPath(work_root_)} {}

Status Restorer::Export(const Version& version, const fs::path& destination) {
    const auto directory = LongPath(destination);
    std::error_code ec;
    fs::create_directories(directory, ec);
    for (const auto& path : version.contents.directories) {
        fs::create_directories(directory / Utf8ToPath(path), ec);
        if (ec) {
            return Status::IoError;
        }
    }
    for (const auto& file : version.contents.files) {
        const auto status = store.ExportBlob(file.digest, directory / Utf8ToPath(file.path));
        if (status != Status::Success) {
            return status;
        }
    }
    // Also catches names this file system merges, such as two that only differ by their case.
    Contents written;
    if (const auto status = ReadContents(directory, &written); status != Status::Success) {
        return status;
    }
    return written == version.contents ? Status::Success : Status::Corrupted;
}

Status Restorer::CheckCurrent(const RestoreRequest& request) {
    Contents current;
    const auto status = ReadContents(request.save_directory, &current);
    if (status == Status::EmptySave) {
        return Status::Success;
    }
    if (status != Status::Success) {
        return status;
    }
    std::optional<Hash> head;
    if (const auto read = store.GetHead(request.save_key, request.save_directory, &head);
        read != Status::Success) {
        return read;
    }
    const auto known = head ? store.LoadVersion(request.save_key, *head) : std::nullopt;
    return known && known->contents == current ? Status::Success : Status::ChangedDuringCopy;
}

Status Restorer::Restore(const RestoreRequest& given) {
    auto request = given;
    // The save may be a link, for instance to the one of another emulator: replace what it leads
    // to.
    request.save_directory =
        RealPath(given.save_directory).value_or(LongPath(given.save_directory));
    // Nothing can be exchanged at once between two disks.
    std::error_code ec;
    fs::create_directories(work_root, ec);
    const auto here = DiskOf(work_root);
    const auto there = DiskOf(request.save_directory);
    if (!here.empty() && !there.empty() && here != there) {
        return Status::OtherDisk;
    }
    const auto interrupted = [this](int step) { return before_step && !before_step(step); };

    const auto version = store.LoadVersion(request.save_key, request.version);
    if (!version) {
        return Status::Corrupted;
    }
    const auto work = work_root / request.save_key;
    const WorkPaths paths{work};
    if (MayExist(paths.journal)) {
        return Status::Interrupted;
    }

    if (const auto status = CheckCurrent(request); status != Status::Success) {
        return status;
    }

    if (interrupted(0)) {
        return Status::Interrupted;
    }
    if (!Remove(paths.prepared) || !Remove(paths.replaced)) {
        return Status::IoError;
    }
    if (const auto status = Export(*version, paths.prepared); status != Status::Success) {
        static_cast<void>(Remove(work));
        return status;
    }

    if (interrupted(1)) {
        return Status::Interrupted;
    }
    const auto journal = std::format("{}\n{}", request.version, PathToUtf8(request.save_directory));
    if (const auto status = WriteFileAtomic(paths.journal, journal); status != Status::Success) {
        static_cast<void>(Remove(work));
        return status;
    }

    if (interrupted(2)) {
        return Status::Interrupted;
    }
    // Preparing took time. Look again, as late as possible.
    if (const auto status = CheckCurrent(request); status != Status::Success) {
        // In this order: a journal without the prepared directory means that the swap is done.
        static_cast<void>(Remove(paths.journal) && Remove(work));
        return status;
    }
    if (MayExist(request.save_directory)) {
        if (!RenameDurable(request.save_directory, paths.replaced)) {
            // Nothing moved yet. Usually a file is still open somewhere.
            static_cast<void>(Remove(paths.journal));
            return Status::IoError;
        }
    } else {
        fs::create_directories(request.save_directory.parent_path(), ec);
    }

    if (interrupted(3)) {
        return Status::Interrupted;
    }
    if (!RenameDurable(paths.prepared, request.save_directory)) {
        if (MayExist(paths.replaced) && !RenameDurable(paths.replaced, request.save_directory)) {
            return Status::Interrupted;
        }
        static_cast<void>(Remove(paths.journal));
        return Status::IoError;
    }

    if (interrupted(4)) {
        return Status::Interrupted;
    }
    return RecoverOne(request.save_key, work);
}

Status Restorer::RecoverOne(std::string_view save_key, const fs::path& work) {
    const WorkPaths paths{work};
    if (!MayExist(paths.journal)) {
        // Either the swap never started, or it is over.
        return Remove(work) ? Status::Success : Status::IoError;
    }
    const auto journal = ReadSmallFile(paths.journal, MaxJournalSize);
    const auto separator = journal ? journal->find('\n') : std::string::npos;
    if (separator == std::string::npos) {
        return Status::Corrupted;
    }
    const auto id = journal->substr(0, separator);
    const auto save_directory =
        LongPath(Utf8ToPath(std::string_view{*journal}.substr(separator + 1)));

    const auto prepared = Exists(paths.prepared);
    const auto present = Exists(save_directory);
    if (!prepared || !present) {
        // An unreachable save may be the one set aside in the work directory: touch nothing yet.
        return Status::IoError;
    }
    if (*prepared) {
        if (*present) {
            // The former save is still in place: cancel.
            return Remove(paths.journal) && Remove(work) ? Status::Success : Status::IoError;
        }
        if (!RenameDurable(paths.prepared, save_directory)) {
            return Status::IoError;
        }
    } else if (!*present) {
        // Someone deleted the prepared directory. Fall back to the former save.
        if (!MayExist(paths.replaced) || !RenameDurable(paths.replaced, save_directory)) {
            return Status::Corrupted;
        }
        return Remove(paths.journal) && Remove(work) ? Status::Success : Status::IoError;
    }
    if (const auto status = store.SetHead(save_key, save_directory, id);
        status != Status::Success) {
        return status;
    }
    // The journal goes first: without it, whatever remains is known to be useless.
    return Remove(paths.journal) && Remove(work) ? Status::Success : Status::IoError;
}

bool Restorer::IsInterrupted(std::string_view save_key) const {
    return MayExist(WorkPaths{work_root / save_key}.journal);
}

std::vector<std::string> Restorer::Recover() {
    std::vector<std::string> keys;
    if (const auto entries = ListDirectory(work_root)) {
        for (const auto& entry : *entries) {
            if (auto key = PathToUtf8(entry.filename()); IsSaveKey(key)) {
                keys.push_back(std::move(key));
            }
        }
    }
    std::erase_if(keys, [this](const std::string& key) {
        return RecoverOne(key, work_root / key) == Status::Success;
    });
    return keys;
}

} // namespace CloudSync
