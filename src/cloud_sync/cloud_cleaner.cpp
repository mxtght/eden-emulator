// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <format>
#include <map>
#include <set>
#include <unordered_map>
#include <utility>

#include "cloud_sync/cloud_cleaner.h"
#include "cloud_sync/retention.h"

namespace CloudSync {

namespace {

/// Packs under this size are brought together, so that they do not pile up.
constexpr std::size_t SmallPackSize = 256 * 1024;
constexpr std::size_t MaxSmallPacks = 8;

std::size_t SizeOf(const std::unordered_map<Hash, std::string>& versions) {
    std::size_t size = 0;
    for (const auto& [id, text] : versions) {
        size += text.size();
    }
    return size;
}

} // Anonymous namespace

CloudCleaner::CloudCleaner(VersionStore& store_, CloudProvider& provider_, CloudTransfer& transfer_,
                           SafetyClock clock_)
    : store{store_}, provider{provider_}, transfer{transfer_}, clock{std::move(clock_)} {}

CloudStatus CloudCleaner::Archive(Save& save, std::size_t keep, Result& result) {
    const auto load = [&](const Hash& id) { return store.LoadVersion(save.key, id); };
    const auto expired = Ancestry{save.remote.versions, load}.Expired(keep);
    std::unordered_map<Hash, std::string> merged;
    std::size_t small = 0;
    for (const auto& hash : save.remote.packs) {
        auto versions = store.ReadPack(save.key, hash);
        if (SizeOf(versions) < SmallPackSize) {
            ++small;
            merged.merge(versions);
        }
    }
    if (expired.empty() && small <= MaxSmallPacks) {
        return CloudStatus::Success;
    }
    for (const auto& id : expired) {
        const auto version = load(id);
        if (!version) {
            // It was read a moment ago.
            result.suspended = true;
            return CloudStatus::Success;
        }
        merged.emplace(id, Serialize(*version));
    }
    const auto mark = store.ReceiptMark(save.key);
    for (const auto& pack : SplitIntoPacks(std::move(merged))) {
        const auto text = Serialize(pack);
        const auto hash = HashBytes(text);
        if (!hash) {
            return CloudStatus::Unavailable;
        }
        if (std::ranges::contains(save.remote.packs, *hash)) {
            continue;
        }
        const auto name = std::format("saves/{}/{}", save.key, PackName(*hash));
        if (const auto status = provider.Renew(name, text); status != CloudStatus::Success) {
            return status;
        }
        // The only trace of these versions, soon.
        std::string stored;
        const auto status = provider.Get(name, MaxVersionSize, &stored);
        if (status != CloudStatus::Success || stored != text) {
            return status == CloudStatus::Success || status == CloudStatus::NotFound
                       ? CloudStatus::Unavailable
                       : status;
        }
        if (store.AddPack(save.key, *hash, text) != Status::Success) {
            // Read again from the cloud next time.
            result.suspended = true;
            return CloudStatus::Success;
        }
        if (mark) {
            // Without it, the pack is merely sent again.
            static_cast<void>(store.AddReceipt(save.key, *hash, *mark));
        }
        save.remote.packs.push_back(*hash);
    }
    std::erase_if(save.remote.versions,
                  [&](const Hash& id) { return std::ranges::contains(expired, id); });
    result.archived += expired.size();
    return CloudStatus::Success;
}

std::vector<CloudObject> CloudCleaner::FindUseless(const std::vector<Save>& saves,
                                                   const std::vector<CloudObject>& blobs) const {
    std::vector<CloudObject> useless;
    std::unordered_set<Hash> used;
    std::unordered_set<Hash> archived_blobs;
    for (const auto& save : saves) {
        for (const auto& id : save.remote.versions) {
            if (const auto version = store.LoadVersion(save.key, id)) {
                for (const auto& file : version->contents.files) {
                    used.insert(file.digest.hash);
                }
            }
        }
        struct PackContents {
            Hash hash;
            std::unordered_map<Hash, std::string> versions;
        };
        std::vector<PackContents> packs;
        std::unordered_set<Hash> archived;
        for (const auto& hash : save.remote.packs) {
            packs.push_back({hash, store.ReadPack(save.key, hash)});
            for (const auto& [id, text] : packs.back().versions) {
                archived.insert(id);
                const auto version = ParseVersion(text);
                if (!version) {
                    continue;
                }
                for (const auto& file : version->contents.files) {
                    // With its latest version damaged, the older ones are all that is left.
                    (save.complete ? archived_blobs : used).insert(file.digest.hash);
                }
            }
        }
        // Also what only this computer knows to be needed: a version that is still to be sent, or
        // that the cloud does not show any more. It may be unable to send these files again.
        for (const auto& id : store.ListVersions(save.key)) {
            if (archived.contains(id) || store.IsArchived(save.key, id)) {
                continue;
            }
            if (const auto version = store.LoadVersion(save.key, id)) {
                for (const auto& file : version->contents.files) {
                    used.insert(file.digest.hash);
                }
            }
        }
        // Every computer must drop the same ones, or two that hold the same versions could both go.
        // An included pack is always smaller.
        std::ranges::sort(packs, {}, [](const PackContents& pack) {
            return std::pair{pack.versions.size(), pack.hash};
        });
        std::unordered_set<Hash> included;
        for (auto pack = packs.begin(); pack != packs.end(); ++pack) {
            const bool is_included =
                std::any_of(std::next(pack), packs.end(), [&](const PackContents& other) {
                    return std::ranges::all_of(pack->versions, [&](const auto& version) {
                        return other.versions.contains(version.first);
                    });
                });
            if (is_included) {
                included.insert(pack->hash);
            }
        }
        std::map<std::string_view, std::uint64_t> seen;
        for (const auto& object : save.remote.objects) {
            const auto [latest, newest] = seen.emplace(object.name, object.size);
            const auto pack = ReadPackName(object.name);
            const bool replaced =
                pack ? included.contains(*pack)
                     : IsHash(object.name) && archived.contains(object.name) && save.complete;
            // Copies of the same thing have the same size. Otherwise the latest one is damaged.
            const bool copy = !newest && latest->second == object.size;
            if (replaced || (copy && (pack || IsHash(object.name)))) {
                useless.push_back(object);
            }
        }
    }
    std::map<std::string_view, std::uint64_t> seen;
    for (const auto& blob : blobs) {
        const auto [latest, newest] = seen.emplace(blob.name, blob.size);
        const bool needed = used.contains(blob.name) || !archived_blobs.contains(blob.name);
        const bool copy = !newest && latest->second == blob.size;
        if (!needed || (copy && used.contains(blob.name))) {
            useless.push_back(blob);
        }
    }
    return useless;
}

CloudCleaner::Result CloudCleaner::Run(std::size_t keep, const std::function<bool()>& should_stop) {
    Result result;
    const auto start = clock();
    std::vector<std::string> keys;
    bool unknown = false;
    result.cloud = transfer.ListSaves(&keys, &unknown);
    if (result.cloud != CloudStatus::Success) {
        return result;
    }
    const auto announced_count = keys.size();
    for (auto& key : store.ListSaves()) {
        if (!std::ranges::contains(keys, key)) {
            keys.push_back(std::move(key));
        }
    }
    result.saves = keys.size();
    bool hidden = false;
    std::vector<std::vector<CloudObject>> listed;
    std::size_t others = 0;
    result.cloud = provider.ListInside("saves", keys, &listed, &others);
    if (result.cloud != CloudStatus::Success) {
        return result;
    }
    if (others != 0) {
        // Another computer may have just started a save: its key always comes first.
        std::vector<std::string> now;
        result.cloud = transfer.ListSaves(&now, &unknown);
        if (result.cloud != CloudStatus::Success) {
            return result;
        }
        if (std::ranges::any_of(
                now, [&](const std::string& key) { return !std::ranges::contains(keys, key); })) {
            result.stopped = true;
            return result;
        }
        unknown = true;
    }
    if (unknown) {
        // The versions of a save whose key is lost may need any file.
        useless_since.clear();
        result.suspended = true;
        return result;
    }
    std::vector<Save> saves;
    std::map<std::string, std::chrono::milliseconds> empty;
    for (std::size_t i = 0; i < keys.size(); ++i) {
        const bool announced = i < announced_count;
        auto& key = keys[i];
        if (should_stop()) {
            result.stopped = true;
            return result;
        }
        Save save{.key = std::move(key), .remote = {}};
        result.cloud = transfer.FetchHistory(save.key, &save.remote, &listed[i]);
        if (result.cloud != CloudStatus::Success) {
            return result;
        }
        // The files of a version that cannot be read are unknown.
        result.suspended = result.suspended || save.remote.damaged;
        // Neither are those of versions that the cloud does not show for now, or any more. A save
        // always keeps at least one version.
        if (save.remote.missing) {
            hidden = true;
            result.suspended = true;
            result.missing.push_back(save.key);
        } else if (announced && save.remote.versions.empty()) {
            hidden = true;
            const auto it = empty_since.find(save.key);
            const auto since = it == empty_since.end() ? start : it->second;
            empty.emplace(save.key, since);
            result.suspended = result.suspended || start - since >= Safety::RemovalDelay;
        }
        // The same goes for a version of this computer whose description is damaged.
        if (std::ranges::any_of(store.ListVersions(save.key),
                                [&](const Hash& id) { return !store.LoadVersion(save.key, id); })) {
            hidden = true;
            result.suspended = true;
        }
        saves.push_back(std::move(save));
    }
    empty_since = std::move(empty);
    if (hidden) {
        useless_since.clear();
        result.waiting = true;
        return result;
    }
    // After the versions: whatever they need was sent before them.
    std::vector<CloudObject> blobs;
    result.cloud = provider.ListObjects("blobs", &blobs);
    if (result.cloud != CloudStatus::Success) {
        return result;
    }
    std::unordered_set<std::string_view> present;
    for (const auto& blob : blobs) {
        present.insert(blob.name);
    }
    for (auto& save : saves) {
        for (const auto& id : save.remote.heads) {
            const auto version = store.LoadVersion(save.key, id);
            save.complete = save.complete && version &&
                            std::ranges::all_of(version->contents.files, [&](const auto& file) {
                                return present.contains(file.digest.hash);
                            });
        }
        if (save.remote.damaged) {
            continue;
        }
        if (clock() - start >= Safety::SurveyLimit) {
            // This computer may have slept: another one may have chosen to keep more since.
            result.slow = true;
            return result;
        }
        if (should_stop()) {
            result.stopped = true;
            return result;
        }
        if (!save.complete) {
            result.suspended = true;
            continue;
        }
        result.cloud = Archive(save, keep, result);
        if (result.cloud != CloudStatus::Success) {
            return result;
        }
    }
    if (std::ranges::any_of(saves, [](const Save& save) { return save.remote.damaged; })) {
        useless_since.clear();
        return result;
    }

    const auto useless = FindUseless(saves, blobs);
    // Once the packs are there: until then, another computer could still choose to rely on these
    // files.
    const auto decided = clock();
    std::map<std::string, std::chrono::milliseconds> since;
    for (const auto& object : useless) {
        const auto it = useless_since.find(object.copy);
        since.emplace(object.copy, it == useless_since.end() ? decided : it->second);
    }
    useless_since = std::move(since);
    for (const auto& object : useless) {
        if (start - useless_since.at(object.copy) < Safety::RemovalDelay) {
            continue;
        }
        if (clock() - start >= Safety::SurveyLimit) {
            result.slow = true;
            break;
        }
        if (should_stop()) {
            result.stopped = true;
            break;
        }
        const auto status = provider.Remove(object);
        if (status == CloudStatus::Rejected) {
            result.refused = true;
            break;
        }
        if (status != CloudStatus::Success) {
            result.cloud = status;
            break;
        }
        useless_since.erase(object.copy);
        ++result.removed;
    }
    result.waiting = !useless_since.empty();
    return result;
}

} // namespace CloudSync
