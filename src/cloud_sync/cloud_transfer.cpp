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

std::string VersionPrefix(std::string_view save_key) {
    return std::format("saves/{}/", save_key);
}

} // Anonymous namespace

CloudTransfer::CloudTransfer(VersionStore& store_, CloudProvider& provider_)
    : store{store_}, provider{provider_} {}

CloudTransfer::UploadResult CloudTransfer::UploadPending(std::string_view save_key) {
    UploadResult result;
    const auto pending = store.ListPending(save_key);
    if (pending.empty()) {
        return result;
    }
    std::unordered_set<Hash> remote_blobs;
    for (const auto& id : store.ListVersions(save_key)) {
        if (store.HasReceipt(save_key, id)) {
            if (const auto version = store.LoadVersion(save_key, id)) {
                for (const auto& file : version->contents.files) {
                    remote_blobs.insert(file.digest.hash);
                }
            }
        }
    }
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
        result.cloud = provider.Put(VersionPrefix(save_key) + id, Serialize(*version));
        if (result.cloud != CloudStatus::Success) {
            return result;
        }
        ++result.uploaded;
        // Without the receipt the version is merely uploaded again.
        if (const auto status = store.AddReceipt(save_key, id); status != Status::Success) {
            result.local = status;
        }
    }
    return result;
}

CloudStatus CloudTransfer::FetchHistory(std::string_view save_key, RemoteState* out_state) {
    const auto prefix = VersionPrefix(save_key);
    std::vector<std::string> names;
    if (const auto status = provider.List(prefix, &names); status != CloudStatus::Success) {
        return status;
    }
    RemoteState state;
    std::unordered_set<Hash> replaced;
    for (const auto& name : names) {
        if (!name.starts_with(prefix) || !IsHash(std::string_view{name}.substr(prefix.size()))) {
            state.damaged = true;
            continue;
        }
        const auto id = name.substr(prefix.size());
        auto version = store.LoadVersion(save_key, id);
        if (!version) {
            std::string text;
            const auto status = provider.Get(name, MaxVersionSize, &text);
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
        replaced.insert(version->parents.begin(), version->parents.end());
    }
    std::erase_if(state.heads, [&replaced](const Hash& id) { return replaced.contains(id); });
    std::ranges::sort(state.heads);
    *out_state = std::move(state);
    return CloudStatus::Success;
}

CloudTransfer::DownloadResult CloudTransfer::Download(std::string_view save_key, const Hash& id) {
    auto version = store.LoadVersion(save_key, id);
    if (!version) {
        std::string text;
        const auto status = provider.Get(VersionPrefix(save_key) + id, MaxVersionSize, &text);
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
    for (const auto& file : version->contents.files) {
        if (store.HasBlob(file.digest)) {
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
    }
    Hash stored;
    if (const auto added = store.AddVersion(*version, &stored); added != Status::Success) {
        return {.local = added};
    }
    return {.local = stored == id ? store.AddReceipt(save_key, id) : Status::Corrupted};
}

} // namespace CloudSync
