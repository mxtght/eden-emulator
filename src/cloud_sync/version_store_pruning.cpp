// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <utility>

#include "cloud_sync/directory_util.h"
#include "cloud_sync/version_store.h"

namespace CloudSync {

namespace fs = std::filesystem;

VersionStore::Packs& VersionStore::LoadPacks(std::string_view save_key) const {
    auto it = packs.find(save_key);
    if (it == packs.end()) {
        it = packs.emplace(std::string{save_key}, Packs{}).first;
        auto& others = foreign[std::string{save_key}];
        const auto own = PacksPath(save_key);
        const auto folders = ListDirectory(own.parent_path());
        for (const auto& folder : folders.value_or(std::vector<fs::path>{})) {
            if (folder.filename() == own.filename()) {
                continue;
            }
            for (const auto& path : ListDirectory(folder).value_or(std::vector<fs::path>{})) {
                const auto text = ReadSmallFile(path, MaxVersionSize);
                if (text && HashBytes(*text) == PathToUtf8(path.filename())) {
                    if (auto pack = ParsePack(save_key, *text)) {
                        others.merge(pack->versions);
                    }
                }
            }
        }
    }
    const auto present = ListHashes(save_key, fs::path{"packs"} / cloud_folder);
    std::erase_if(it->second,
                  [&](const auto& pack) { return !std::ranges::contains(present, pack.first); });
    for (const auto& hash : present) {
        if (it->second.contains(hash)) {
            continue;
        }
        const auto text = ReadSmallFile(PacksPath(save_key) / hash, MaxVersionSize);
        auto pack = text && HashBytes(*text) == hash ? ParsePack(save_key, *text) : std::nullopt;
        // A damaged one is read again next time: another program may only be holding it.
        if (pack) {
            it->second.emplace(hash, std::move(pack->versions));
        }
    }
    return it->second;
}

const std::string* VersionStore::FindInPacks(std::string_view save_key, const Hash& id) const {
    if (const auto it = packs.find(save_key); it != packs.end()) {
        for (const auto& [hash, versions] : it->second) {
            if (const auto found = versions.find(id); found != versions.end()) {
                return &found->second;
            }
        }
    }
    return nullptr;
}

const std::string* VersionStore::FindDescription(std::string_view save_key, const Hash& id) const {
    if (const auto* text = FindInPacks(save_key, id)) {
        return text;
    }
    if (const auto it = foreign.find(save_key); it != foreign.end()) {
        if (const auto found = it->second.find(id); found != it->second.end()) {
            return &found->second;
        }
    }
    return nullptr;
}

Status VersionStore::AddPack(std::string_view save_key, const Hash& hash, std::string_view text) {
    if (!IsSaveKey(save_key) || text.size() > MaxVersionSize || HashBytes(text) != hash) {
        return Status::Corrupted;
    }
    auto pack = ParsePack(save_key, text);
    if (!pack) {
        return Status::Corrupted;
    }
    if (const auto status = WriteFileAtomic(PacksPath(save_key) / hash, text);
        status != Status::Success) {
        return status;
    }
    for (const auto* directory : {"pruned", "history"}) {
        for (const auto& id : ListHashes(save_key, directory)) {
            if (pack->versions.contains(id)) {
                // Leaving one behind is harmless.
                static_cast<void>(RemoveTree(SavePath(save_key) / directory / id));
            }
        }
    }
    LoadPacks(save_key).insert_or_assign(hash, std::move(pack->versions));
    return Status::Success;
}

std::vector<Hash> VersionStore::ListPacks(std::string_view save_key) const {
    return ListHashes(save_key, fs::path{"packs"} / cloud_folder);
}

std::unordered_map<Hash, std::string> VersionStore::ReadPack(std::string_view save_key,
                                                             const Hash& hash) const {
    if (!IsSaveKey(save_key)) {
        return {};
    }
    const auto& known = LoadPacks(save_key);
    const auto it = known.find(hash);
    return it == known.end() ? std::unordered_map<Hash, std::string>{} : it->second;
}

void VersionStore::RemovePack(std::string_view save_key, const Hash& hash) {
    if (IsSaveKey(save_key) && IsHash(hash)) {
        static_cast<void>(RemoveTree(PacksPath(save_key) / hash));
        static_cast<void>(RemoveTree(SentPath(save_key) / hash));
    }
}

Status VersionStore::Prune(std::string_view save_key, const std::vector<Hash>& versions) {
    for (const auto& id : versions) {
        const auto version = LoadVersion(save_key, id);
        if (!version) {
            return Status::Corrupted;
        }
        // First: losing it would make its descendants look unrelated to older saves.
        if (!FindDescription(save_key, id)) {
            if (const auto status =
                    WriteFileAtomic(SavePath(save_key) / "pruned" / id, Serialize(*version));
                status != Status::Success) {
                return status;
            }
        }
        if (!RemoveTree(SavePath(save_key) / "versions" / id)) {
            return Status::IoError;
        }
    }
    return Status::Success;
}

std::unordered_map<Hash, std::string> VersionStore::ReadPruned(std::string_view save_key) const {
    std::unordered_map<Hash, std::string> found;
    if (!IsSaveKey(save_key)) {
        return found;
    }
    auto ids = ListHashes(save_key, "pruned");
    LoadPacks(save_key);
    if (const auto it = foreign.find(save_key); it != foreign.end()) {
        for (const auto& [id, text] : it->second) {
            ids.push_back(id);
        }
    }
    const auto present = ListVersions(save_key);
    for (const auto& id : ids) {
        // One that was downloaded again is in use: describing it as removed would be final.
        if (FindInPacks(save_key, id) || std::ranges::binary_search(present, id)) {
            continue;
        }
        if (const auto version = LoadVersion(save_key, id)) {
            found.emplace(id, Serialize(*version));
        }
    }
    return found;
}

bool VersionStore::IsArchived(std::string_view save_key, const Hash& id) const {
    if (!IsSaveKey(save_key)) {
        return false;
    }
    LoadPacks(save_key);
    return FindInPacks(save_key, id) != nullptr && IsReplaced(save_key, id);
}

std::vector<Hash> VersionStore::ListKnown(std::string_view save_key) const {
    std::vector<Hash> known;
    for (const auto* const directory : {"versions", "history", "pruned"}) {
        for (auto& id : ListHashes(save_key, directory)) {
            if (!IsArchived(save_key, id)) {
                known.push_back(std::move(id));
            }
        }
    }
    return known;
}

bool VersionStore::IsReplaced(std::string_view save_key, const Hash& id) const {
    auto it = descents.find(save_key);
    if (it == descents.end()) {
        it = descents.emplace(std::string{save_key}, Descent{}).first;
    }
    auto& [read, replaced] = it->second;
    if (replaced.contains(id)) {
        return true;
    }
    const auto add = [&](const Hash& child, const std::optional<Version>& version) {
        if (version) {
            read.insert(child);
            replaced.insert(version->parents.begin(), version->parents.end());
        }
    };
    if (const auto others = foreign.find(save_key); others != foreign.end()) {
        for (const auto& [child, text] : others->second) {
            if (!read.contains(child)) {
                add(child, ParseVersion(text));
            }
        }
    }
    if (const auto known = packs.find(save_key); known != packs.end()) {
        for (const auto& [hash, versions] : known->second) {
            for (const auto& [child, text] : versions) {
                if (!read.contains(child)) {
                    add(child, ParseVersion(text));
                }
            }
        }
    }
    for (const auto* const directory : {"versions", "history", "pruned"}) {
        for (const auto& child : ListHashes(save_key, directory)) {
            if (!read.contains(child)) {
                add(child, LoadVersion(save_key, child));
            }
        }
    }
    return replaced.contains(id);
}

Status VersionStore::RemoveUnusedBlobs() {
    std::unordered_set<Hash> used;
    const auto saves = ListDirectory(root / "saves");
    if (!saves) {
        return Exists(root / "saves").value_or(true) ? Status::IoError : Status::Success;
    }
    for (const auto& save : *saves) {
        const auto directory = save / "versions";
        const auto versions = ListDirectory(directory);
        if (!versions) {
            if (Exists(directory).value_or(true)) {
                return Status::IoError;
            }
            continue;
        }
        for (const auto& path : *versions) {
            const auto id = PathToUtf8(path.filename());
            if (!IsHash(id)) {
                continue;
            }
            const auto text = ReadSmallFile(path, MaxVersionSize);
            const auto version =
                text && HashBytes(*text) == id ? ParseVersion(*text) : std::nullopt;
            if (!version) {
                // Its files are unknown, and it may only be unreadable for now.
                return Status::Corrupted;
            }
            for (const auto& file : version->contents.files) {
                used.insert(file.digest.hash);
            }
        }
    }
    auto status = Status::Success;
    for (const auto& group : ListDirectory(root / "blobs").value_or(std::vector<fs::path>{})) {
        for (const auto& path : ListDirectory(group).value_or(std::vector<fs::path>{})) {
            const auto hash = PathToUtf8(path.filename());
            if (IsHash(hash) && !used.contains(hash)) {
                verified.erase(hash);
                if (!RemoveTree(path)) {
                    status = Status::IoError;
                }
            }
        }
    }
    return status;
}

std::vector<Hash> VersionStore::ListHashes(std::string_view save_key,
                                           const fs::path& directory) const {
    std::vector<Hash> names;
    if (!IsSaveKey(save_key)) {
        return names;
    }
    if (const auto entries = ListDirectory(SavePath(save_key) / directory)) {
        for (const auto& entry : *entries) {
            // Skips the temporary files a crash may leave behind.
            if (auto name = PathToUtf8(entry.filename()); IsHash(name)) {
                names.push_back(std::move(name));
            }
        }
    }
    std::ranges::sort(names);
    return names;
}

std::optional<std::unordered_set<Hash>> VersionStore::ListDirectoryHeads() const {
    std::unordered_set<Hash> heads;
    const auto entries = ListDirectory(root / "directories");
    if (!entries) {
        return Exists(root / "directories").value_or(true) ? std::nullopt : std::optional{heads};
    }
    for (const auto& entry : *entries) {
        if (!IsHash(PathToUtf8(entry.filename()))) {
            continue;
        }
        const auto text = ReadSmallFile(entry, 1024);
        const auto separator = text ? text->find('\n') : std::string::npos;
        if (separator == std::string::npos || !IsHash(text->substr(0, separator))) {
            return std::nullopt;
        }
        heads.insert(text->substr(0, separator));
    }
    return heads;
}

} // namespace CloudSync
