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

CloudTransfer::CloudTransfer(VersionStore& store_, CloudProvider& provider_)
    : store{store_}, provider{provider_} {}

std::unordered_set<Hash> CloudTransfer::SentBlobs(std::string_view save_key) const {
    std::unordered_set<Hash> blobs;
    for (const auto& id : store.ListVersions(save_key)) {
        if (store.HasReceipt(save_key, id)) {
            if (const auto version = store.LoadVersion(save_key, id)) {
                for (const auto& file : version->contents.files) {
                    blobs.insert(file.digest.hash);
                }
            }
        }
    }
    return blobs;
}

CloudTransfer::UploadResult CloudTransfer::UploadPending(std::string_view save_key) {
    UploadResult result;
    auto mark = store.ReceiptMark(save_key);
    if (!mark && store.ForgetReceipts(save_key) == Status::Success) {
        // An unreadable mark would block uploads forever: with a new one, everything is sent again.
        mark = store.ReceiptMark(save_key);
    }
    const auto pending = store.ListPending(save_key);
    if (pending.empty()) {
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
    auto remote_blobs = SentBlobs(save_key);
    for (const auto& id : pending) {
        const auto version = store.LoadVersion(save_key, id);
        if (!version) {
            result.local = Status::Corrupted;
            continue;
        }
        Status local = Status::Success;
        for (const auto& file : version->contents.files) {
            if (remote_blobs.contains(file.digest.hash)) {
                continue;
            }
            std::string data;
            local = store.ReadBlob(file.digest, &data);
            if (local != Status::Success) {
                break;
            }
            result.cloud = provider.Put(BlobName(file.digest.hash), data);
            if (result.cloud != CloudStatus::Success) {
                return result;
            }
            remote_blobs.insert(file.digest.hash);
        }
        if (local != Status::Success) {
            result.local = local;
            continue;
        }
        // Last on purpose: a version visible in the cloud is always complete.
        result.cloud = provider.Put(VersionName(save_key, id), Serialize(*version));
        if (result.cloud != CloudStatus::Success) {
            return result;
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
    std::vector<std::string> names;
    if (const auto status = provider.List(std::format("saves/{}", save_key), &names);
        status != CloudStatus::Success) {
        return status;
    }
    RemoteState state;
    state.missing = std::ranges::any_of(
        received, [&names](const Hash& id) { return !std::ranges::contains(names, id); });
    std::unordered_set<Hash> replaced;
    for (const auto& id : names) {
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
        state.heads.push_back(id);
        state.versions.push_back(id);
        replaced.insert(version->parents.begin(), version->parents.end());
    }
    std::erase_if(state.heads, [&replaced](const Hash& id) { return replaced.contains(id); });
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
