// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "cloud_sync/file_util.h"
#include "cloud_sync/retention.h"
#include "cloud_sync/version.h"

namespace CloudSync {

/// Far above any real save: only there to bound what damaged data can make us read.
inline constexpr std::uint64_t MaxVersionSize = 16 * 1024 * 1024;

/// Shared by the instances that use the same root: what one of them learns about the cloud changes
/// what the others may write.
struct ReceiptGuard {
    std::mutex mutex;
    /// What was read of the marks of each save, see ReceiptMark.
    std::map<std::string, std::string, std::less<>> marks;
    /// Shared by who adds files that no version refers to yet, exclusive for who removes those.
    std::shared_mutex files;
};

/// Storage of save versions. Only Prune removes some, and it keeps their descriptions.
///
///   blobs/<2 first characters>/<hash>   file contents, shared between versions
///   saves/<save key>/versions/<hash>    serialized versions
///   saves/<save key>/history/<hash>     remote versions whose files were not downloaded
///   saves/<save key>/pruned/<hash>      versions whose files were removed
///   saves/<save key>/packs/<hash>       many of the previous ones together, as in the cloud
///   saves/<save key>/sent/<cloud folder>/<hash>  receipts: this version is in that folder
///   saves/<save key>/marks/<cloud folder>  receipts only count with this mark
///   saves/<save key>/head               version the save directory was last known to hold
///
/// A version is written after everything it refers to: those in versions/ are always complete.
/// Not thread safe, meant to be owned by a single thread.
/// Several instances may share a root within a process: files only ever appear complete.
class VersionStore {
public:
    /// Receipts only count for the cloud folder they were written for: after moving to another one,
    /// everything is sent again. cloud_folder follows the rules of save keys.
    explicit VersionStore(std::filesystem::path root, std::string cloud_folder,
                          std::shared_ptr<ReceiptGuard> guard = std::make_shared<ReceiptGuard>());

    /// Stores a file whose contents must match expected, else returns ChangedDuringCopy.
    [[nodiscard]] Status AddBlob(const std::filesystem::path& source, const FileDigest& expected);

    /// Stores data that must match expected, else returns Corrupted.
    [[nodiscard]] Status AddBlobData(std::string_view data, const FileDigest& expected);

    /// Checks that a blob is there and intact.
    [[nodiscard]] bool HasBlob(const FileDigest& digest);
    /// Same, but always reads the disk: a blob may be damaged after it was checked.
    [[nodiscard]] bool CheckBlob(const FileDigest& digest);

    /// Reads a whole blob, checking its hash.
    [[nodiscard]] Status ReadBlob(const FileDigest& digest, std::string* out_data) const;

    /// Writes a verified copy of a blob to destination.
    [[nodiscard]] Status ExportBlob(const FileDigest& digest,
                                    const std::filesystem::path& destination) const;

    /// Refuses a version with a missing or damaged blob. Adding the same one twice is harmless.
    [[nodiscard]] Status AddVersion(const Version& version, Hash* out_id);

    /// Remembers a version without its files, so that ancestry can be followed.
    [[nodiscard]] Status AddHistory(std::string_view save_key, const Hash& id,
                                    std::string_view text);

    /// Keeps a pack, which then stands for the separate descriptions of the same versions.
    [[nodiscard]] Status AddPack(std::string_view save_key, const Hash& hash,
                                 std::string_view text);
    [[nodiscard]] std::vector<Hash> ListPacks(std::string_view save_key) const;
    /// Serialized versions by identifier. Empty when the pack is not here, or damaged.
    [[nodiscard]] std::unordered_map<Hash, std::string> ReadPack(std::string_view save_key,
                                                                 const Hash& hash) const;
    /// For a pack that brings nothing another one does not have.
    void RemovePack(std::string_view save_key, const Hash& hash);

    /// Removes versions, but not what is known of them. Nothing may be using them. Their files stay
    /// until RemoveUnusedBlobs.
    [[nodiscard]] Status Prune(std::string_view save_key, const std::vector<Hash>& versions);
    /// Serialized versions whose files were removed here, and that no pack of this cloud folder
    /// holds.
    [[nodiscard]] std::unordered_map<Hash, std::string> ReadPruned(std::string_view save_key) const;
    /// Whether a pack holds this version, and a known one replaces it: it is no longer offered, nor
    /// sent. A pack that names the current save, or a side of a conflict, is wrong or forged.
    [[nodiscard]] bool IsArchived(std::string_view save_key, const Hash& id) const;
    /// guard->files must be held exclusively.
    [[nodiscard]] Status RemoveUnusedBlobs();

    /// Reads a version back, checking its hash. It may come from the history.
    [[nodiscard]] std::optional<Version> LoadVersion(std::string_view save_key,
                                                     const Hash& id) const;

    /// Checks a version and every blob it needs.
    [[nodiscard]] Status VerifyVersion(std::string_view save_key, const Hash& id) const;

    [[nodiscard]] std::vector<std::string> ListSaves() const;

    /// Complete versions only.
    [[nodiscard]] std::vector<Hash> ListVersions(std::string_view save_key) const;
    /// Also those whose files are not here, but only in the cloud. Not the archived ones.
    [[nodiscard]] std::vector<Hash> ListKnown(std::string_view save_key) const;

    /// Changes each time receipts are forgotten. To be read before relying on any of them. Empty
    /// when it cannot be read: no receipt counts then.
    [[nodiscard]] std::optional<std::string> ReceiptMark(std::string_view save_key) const;
    /// Refused as Interrupted if receipts were forgotten since mark was read: this one may rely on
    /// them, and would hide what the cloud lost.
    [[nodiscard]] Status AddReceipt(std::string_view save_key, const Hash& id,
                                    std::string_view mark);
    /// The cloud lost what it had received: everything will be sent again. A new mark cancels all
    /// receipts at once: deleting them could stop halfway.
    [[nodiscard]] Status ForgetReceipts(std::string_view save_key);
    [[nodiscard]] bool HasReceipt(std::string_view save_key, const Hash& id) const;

    [[nodiscard]] std::size_t CountPending(std::string_view save_key) const;
    /// Complete versions without a receipt. Parents always come before their children.
    [[nodiscard]] std::vector<Hash> ListPending(std::string_view save_key) const;

    /// Complete versions no other complete one descends from. More than one means that there is a
    /// conflict.
    [[nodiscard]] std::vector<Hash> ListHeads(std::string_view save_key) const;

    // The head is the version a directory was last seen to hold: what is there now descends from
    // it. It belongs to the directory and not to the save, whose directory may change: another
    // profile, another place in the settings. Each directory only remembers one save.

    /// Empty when the directory was not last seen to hold this save. An unreadable head is reported
    /// as Corrupted.
    [[nodiscard]] Status GetHead(std::string_view save_key, const std::filesystem::path& directory,
                                 std::optional<Hash>* out_head) const;
    [[nodiscard]] Status SetHead(std::string_view save_key, const std::filesystem::path& directory,
                                 const Hash& id);
    /// Those of every directory. Nothing when one of them cannot be read.
    [[nodiscard]] std::optional<std::unordered_set<Hash>> ListDirectoryHeads() const;
    /// What comes next in this directory does not descend from what it held.
    [[nodiscard]] Status ForgetHead(const std::filesystem::path& directory);

private:
    std::filesystem::path BlobPath(const Hash& hash) const;
    std::filesystem::path SavePath(std::string_view save_key) const;
    std::filesystem::path SentPath(std::string_view save_key) const;
    /// Packs belong to a cloud folder: another one may still offer the same versions.
    std::filesystem::path PacksPath(std::string_view save_key) const;
    std::filesystem::path MarkPath(std::string_view save_key) const;
    /// guard->mutex must be held.
    std::optional<std::string> ReadMark(std::string_view save_key) const;
    /// Empty when the directory cannot be identified.
    std::filesystem::path HeadPath(const std::filesystem::path& directory) const;

    std::filesystem::path root;
    std::string cloud_folder;
    std::shared_ptr<ReceiptGuard> guard;
    /// Blobs whose contents were already checked, to read each of them only once per session.
    std::unordered_set<Hash> verified;

    using Packs = std::map<Hash, std::unordered_map<Hash, std::string>>;
    /// Reads the packs that another instance added.
    Packs& LoadPacks(std::string_view save_key) const;
    /// Whether a known version directly descends from this one.
    [[nodiscard]] bool IsReplaced(std::string_view save_key, const Hash& id) const;
    [[nodiscard]] const std::string* FindInPacks(std::string_view save_key, const Hash& id) const;
    /// Also in the packs of the other cloud folders.
    [[nodiscard]] const std::string* FindDescription(std::string_view save_key,
                                                     const Hash& id) const;
    /// What a directory of a save holds, sorted.
    [[nodiscard]] std::vector<Hash> ListHashes(std::string_view save_key,
                                               const std::filesystem::path& directory) const;

    /// Packs are read once: finding a version among thousands must not read the disk each time.
    mutable std::map<std::string, Packs, std::less<>> packs;

    /// What the packs of the other cloud folders describe. They no longer change.
    mutable std::map<std::string, std::unordered_map<Hash, std::string>, std::less<>> foreign;

    struct Descent {
        /// Descriptions already read, and the versions they come from. Neither ever changes.
        std::unordered_set<Hash> read;
        std::unordered_set<Hash> replaced;
    };
    mutable std::map<std::string, Descent, std::less<>> descents;
};

} // namespace CloudSync
