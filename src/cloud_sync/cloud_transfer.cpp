// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <format>
#include <string>
#include <unordered_set>
#include <utility>

#include "cloud_sync/cloud_transfer.h"

namespace CloudSync {

namespace {

std::string BlobName(const Hash& hash) {
    return std::format("blobs/{}", hash);
}

std::string VersionName(std::string_view save_key, const Hash& id) {
    return std::format("saves/{}/{}", save_key, id);
}

} // Anonymous namespace

CloudTransfer::CloudTransfer(VersionStore& store_, CloudProvider& provider_, SafetyClock clock_)
    : store{store_}, provider{provider_}, clock{std::move(clock_)} {}

std::unordered_set<Hash> CloudTransfer::SentBlobs(std::string_view save_key) const {
    std::unordered_set<Hash> blobs;
    for (const auto& id : store.ListVersions(save_key)) {
        // The files of those that were archived may be gone.
        if (store.HasReceipt(save_key, id) && !store.IsArchived(save_key, id)) {
            if (const auto version = store.LoadVersion(save_key, id)) {
                for (const auto& file : version->contents.files) {
                    blobs.insert(file.digest.hash);
                }
            }
        }
    }
    return blobs;
}

std::optional<std::chrono::milliseconds> CloudTransfer::FindInCloud(std::string_view save_key,
                                                                    const Hash& blob,
                                                                    CloudStatus* out_status) {
    const auto find = [&]() -> std::optional<std::chrono::milliseconds> {
        const auto it = seen_blobs.find(blob);
        return it != seen_blobs.end() && clock() - it->second < Safety::ReuseLimit
                   ? std::optional{it->second}
                   : std::nullopt;
    };
    if (const auto seen = find()) {
        return seen;
    }
    if (const auto it = looked.find(save_key);
        it != looked.end() && clock() - it->second < Safety::ReuseLimit) {
        return std::nullopt;
    }
    const auto start = clock();
    RemoteState remote;
    *out_status = FetchHistory(save_key, &remote);
    if (*out_status != CloudStatus::Success) {
        return std::nullopt;
    }
    looked.insert_or_assign(std::string{save_key}, start);
    for (const auto& id : remote.versions) {
        if (const auto version = store.LoadVersion(save_key, id)) {
            for (const auto& file : version->contents.files) {
                seen_blobs.insert_or_assign(file.digest.hash, start);
            }
        }
    }
    return find();
}

void CloudTransfer::SendPacks(std::string_view save_key, std::string_view mark,
                              UploadResult& result) {
    auto pruned = store.ReadPruned(save_key);
    // The cloud knows the others: they are archived there when it is time.
    std::erase_if(pruned,
                  [&](const auto& version) { return store.HasReceipt(save_key, version.first); });
    for (const auto& pack : SplitIntoPacks(std::move(pruned))) {
        const auto text = Serialize(pack);
        const auto hash = HashBytes(text);
        const auto status = hash ? store.AddPack(save_key, *hash, text) : Status::IoError;
        if (status != Status::Success) {
            result.local = status;
            return;
        }
    }
    for (const auto& hash : store.ListPacks(save_key)) {
        if (store.HasReceipt(save_key, hash)) {
            continue;
        }
        const Pack pack{.versions = store.ReadPack(save_key, hash)};
        if (pack.versions.empty()) {
            // Damaged. What it held may still be in another one.
            continue;
        }
        const auto text = Serialize(pack);
        result.cloud = provider.Renew(std::format("saves/{}/{}", save_key, PackName(hash)), text);
        if (result.cloud != CloudStatus::Success) {
            return;
        }
        result.bytes += text.size();
        const auto status = store.AddReceipt(save_key, hash, mark);
        if (status != Status::Success && status != Status::Interrupted) {
            result.local = status;
        }
    }
}

void CloudTransfer::CheckFiles(const Version& version, UploadResult& result) {
    std::vector<std::string> names;
    result.cloud = provider.List("blobs", &names);
    if (result.cloud != CloudStatus::Success) {
        return;
    }
    const std::unordered_set<std::string_view> present{names.begin(), names.end()};
    for (const auto& file : version.contents.files) {
        if (present.contains(file.digest.hash)) {
            continue;
        }
        std::string data;
        if (const auto status = store.ReadBlob(file.digest, &data); status != Status::Success) {
            result.local = status;
            return;
        }
        result.cloud = provider.Renew(BlobName(file.digest.hash), data);
        if (result.cloud != CloudStatus::Success) {
            return;
        }
        result.bytes += data.size();
    }
}

CloudTransfer::UploadResult CloudTransfer::UploadPending(std::string_view save_key) {
    UploadResult result;
    auto mark = store.ReceiptMark(save_key);
    if (!mark && store.ForgetReceipts(save_key) == Status::Success) {
        // An unreadable mark would block uploads forever: with a new one, everything is sent again.
        mark = store.ReceiptMark(save_key);
    }
    const auto pending = store.ListPending(save_key);
    const auto waits = [&](const Hash& id) { return !store.HasReceipt(save_key, id); };
    if (pending.empty() && std::ranges::none_of(store.ListPacks(save_key), waits) &&
        std::ranges::none_of(store.ReadPruned(save_key), waits,
                             [](const auto& version) { return version.first; })) {
        return result;
    }
    if (!mark) {
        // Nothing could be recorded as sent.
        result.local = Status::IoError;
        return result;
    }
    const auto versions = store.ListVersions(save_key);
    const bool first = std::ranges::none_of(
        versions, [&](const Hash& id) { return store.HasReceipt(save_key, id); });
    if (first || !announced.contains(save_key)) {
        // Before the first version: one that nobody can find would be lost with this computer.
        result.cloud = provider.Put(std::format("keys/{}", save_key), save_key);
        if (result.cloud != CloudStatus::Success) {
            return result;
        }
        announced.emplace(save_key);
    }
    // Before the versions that descend from them: without these, other computers could not tell
    // what those replace.
    SendPacks(save_key, *mark, result);
    if (result.cloud != CloudStatus::Success) {
        return result;
    }
    auto sent_before = SentBlobs(save_key);
    for (const auto& id : pending) {
        const auto version = store.LoadVersion(save_key, id);
        if (!version) {
            result.local = Status::Corrupted;
            continue;
        }
        if (const auto it = late.find(id); it != late.end()) {
            if (clock() - it->second < Safety::SettleDelay) {
                continue;
            }
            auto checked = result;
            checked.local = Status::Success;
            CheckFiles(*version, checked);
            result.cloud = checked.cloud;
            result.bytes = checked.bytes;
            if (result.cloud != CloudStatus::Success) {
                return result;
            }
            if (checked.local != Status::Success) {
                result.local = checked.local;
                continue;
            }
            late.erase(it);
        } else {
            Status local = Status::Success;
            auto oldest = clock();
            for (const auto& file : version->contents.files) {
                if (sent_before.contains(file.digest.hash)) {
                    const auto seen = FindInCloud(save_key, file.digest.hash, &result.cloud);
                    if (result.cloud != CloudStatus::Success) {
                        return result;
                    }
                    if (seen) {
                        oldest = std::min(oldest, *seen);
                        continue;
                    }
                }
                std::string data;
                local = store.ReadBlob(file.digest, &data);
                if (local != Status::Success) {
                    break;
                }
                const auto start = clock();
                // A copy that is already there may be about to be removed.
                result.cloud = provider.Renew(BlobName(file.digest.hash), data);
                if (result.cloud != CloudStatus::Success) {
                    return result;
                }
                result.bytes += data.size();
                seen_blobs.insert_or_assign(file.digest.hash, start);
                sent_before.insert(file.digest.hash);
            }
            if (local != Status::Success) {
                result.local = local;
                continue;
            }
            const auto text = Serialize(*version);
            // Last on purpose: a version visible in the cloud is always complete.
            result.cloud = provider.Put(VersionName(save_key, id), text);
            if (result.cloud != CloudStatus::Success) {
                return result;
            }
            result.bytes += text.size();
            if (const auto now = clock(); now - oldest >= Safety::PublishLimit) {
                // Another computer may have removed some of these files without seeing the version.
                late.insert_or_assign(id, now);
                continue;
            }
        }
        // Without the receipt the version is merely uploaded again: that is no progress.
        const auto status = store.AddReceipt(save_key, id, *mark);
        if (status == Status::Interrupted) {
            // The cloud lost some files meanwhile, maybe those that were skipped above: everything
            // is still pending, and will be sent again.
            return result;
        }
        if (status != Status::Success) {
            result.local = status;
        } else {
            ++result.uploaded;
        }
    }
    return result;
}

CloudStatus CloudTransfer::ListSaves(std::vector<std::string>* out_keys) {
    std::vector<std::string> names;
    if (const auto status = provider.List("keys", &names); status != CloudStatus::Success) {
        return status;
    }
    std::erase_if(names, [](const std::string& name) { return !IsSaveKey(name); });
    *out_keys = std::move(names);
    return CloudStatus::Success;
}

CloudStatus CloudTransfer::FetchHistory(std::string_view save_key, RemoteState* out_state) {
    // Read first: a version sent during the listing must not look lost.
    auto received = store.ListVersions(save_key);
    std::erase_if(received, [&](const Hash& id) { return !store.HasReceipt(save_key, id); });
    auto received_packs = store.ListPacks(save_key);
    std::erase_if(received_packs,
                  [&](const Hash& hash) { return !store.HasReceipt(save_key, hash); });
    const auto mark = store.ReceiptMark(save_key);
    RemoteState state;
    if (const auto status = provider.ListObjects(std::format("saves/{}", save_key), &state.objects);
        status != CloudStatus::Success) {
        return status;
    }
    std::set<std::string> names;
    for (const auto& object : state.objects) {
        names.insert(object.name);
    }
    // First, to know which versions no longer count.
    bool packs_damaged = false;
    std::unordered_set<Hash> archived;
    for (const auto& name : names) {
        const auto hash = ReadPackName(name);
        if (!hash) {
            continue;
        }
        auto versions = store.ReadPack(save_key, *hash);
        if (versions.empty()) {
            std::string text;
            const auto status =
                provider.Get(std::format("saves/{}/{}", save_key, name), MaxVersionSize, &text);
            if (status == CloudStatus::Unavailable || status == CloudStatus::Rejected) {
                return status;
            }
            if (status == CloudStatus::Success &&
                store.AddPack(save_key, *hash, text) == Status::Success) {
                versions = store.ReadPack(save_key, *hash);
            }
            if (versions.empty()) {
                packs_damaged = true;
                continue;
            }
        }
        if (mark && !store.HasReceipt(save_key, *hash)) {
            // Without it, the pack is merely sent again.
            static_cast<void>(store.AddReceipt(save_key, *hash, *mark));
        }
        state.packs.push_back(*hash);
        for (const auto& [id, text] : versions) {
            archived.insert(id);
        }
    }
    state.damaged = packs_damaged;
    if (!packs_damaged) {
        state.missing = std::ranges::any_of(received, [&](const Hash& id) {
            return !names.contains(id) && !archived.contains(id);
        });
        for (const auto& hash : received_packs) {
            if (names.contains(PackName(hash))) {
                continue;
            }
            // Usually another one replaced it. Otherwise it has to be sent again.
            const auto versions = store.ReadPack(save_key, hash);
            if (std::ranges::all_of(versions, [&](const auto& version) {
                    return archived.contains(version.first);
                })) {
                store.RemovePack(save_key, hash);
            } else {
                state.missing = true;
            }
        }
    }
    for (const auto& id : names) {
        if (ReadPackName(id) || archived.contains(id)) {
            continue;
        }
        if (!IsHash(id)) {
            state.damaged = true;
            continue;
        }
        auto version = store.LoadVersion(save_key, id);
        if (!version) {
            std::string text;
            const auto status = provider.Get(VersionName(save_key, id), MaxVersionSize, &text);
            if (status == CloudStatus::Unavailable || status == CloudStatus::Rejected) {
                return status;
            }
            if (status == CloudStatus::NotFound ||
                store.AddHistory(save_key, id, text) != Status::Success) {
                state.damaged = true;
                continue;
            }
            version = store.LoadVersion(save_key, id);
        }
        if (!version) {
            state.damaged = true;
            continue;
        }
        state.versions.push_back(id);
    }
    // Also through the versions that were removed.
    state.heads = Ancestry{
        state.versions, [&](const Hash& id) {
            return store.LoadVersion(save_key, id);
        }}.Heads();
    std::ranges::sort(state.heads);
    *out_state = std::move(state);
    return CloudStatus::Success;
}

CloudTransfer::DownloadResult CloudTransfer::Download(std::string_view save_key, const Hash& id) {
    const auto mark = store.ReceiptMark(save_key);
    // Repairing a version that was never sent does not send it.
    const bool never_sent = std::ranges::contains(store.ListPending(save_key), id);
    auto version = store.LoadVersion(save_key, id);
    if (!version) {
        std::string text;
        const auto status = provider.Get(VersionName(save_key, id), MaxVersionSize, &text);
        if (status != CloudStatus::Success) {
            return {.cloud = status};
        }
        if (const auto added = store.AddHistory(save_key, id, text); added != Status::Success) {
            return {.local = added};
        }
        version = store.LoadVersion(save_key, id);
        if (!version) {
            return {.local = Status::Corrupted};
        }
    }
    auto sent = SentBlobs(save_key);
    bool proven = true;
    for (const auto& file : version->contents.files) {
        if (store.CheckBlob(file.digest)) {
            proven = proven && sent.contains(file.digest.hash);
            continue;
        }
        std::string data;
        const auto status = provider.Get(BlobName(file.digest.hash), file.digest.size, &data);
        if (status != CloudStatus::Success) {
            return {.cloud = status};
        }
        if (const auto added = store.AddBlobData(data, file.digest); added != Status::Success) {
            return {.local = added};
        }
        // Another file of this version may have the same contents.
        sent.insert(file.digest.hash);
    }
    Hash stored;
    if (const auto added = store.AddVersion(*version, &stored); added != Status::Success) {
        return {.local = added};
    }
    if (stored != id) {
        return {.local = Status::Corrupted};
    }
    if (never_sent) {
        return {};
    }
    // A receipt stops the files from being sent: a wrong one would leave them on this computer
    // only.
    if (!mark || (!proven && !store.HasReceipt(save_key, id))) {
        return {.to_send = true};
    }
    const auto status = store.AddReceipt(save_key, id, *mark);
    if (status == Status::Interrupted) {
        return {.to_send = true};
    }
    return {.local = status};
}

} // namespace CloudSync
