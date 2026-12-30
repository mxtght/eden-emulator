// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "cloud_sync/cloud_provider.h"
#include "cloud_sync/cloud_transfer.h"
#include "cloud_sync/restorer.h"
#include "cloud_sync/snapshot.h"
#include "cloud_sync/version_store.h"

namespace CloudSync {

/// Follows the writes of a running game to one save. Cheap enough to be called for each of them.
class SaveSession {
public:
    SaveSession(std::string save_key_, std::filesystem::path directory_)
        : save_key{std::move(save_key_)}, directory{std::move(directory_)} {}

    /// Must surround every change to the save directory.
    class Modification {
    public:
        explicit Modification(SaveSession* session_) : session{session_} {
            if (session) {
                ++session->active;
                ++session->generation;
            }
        }
        ~Modification() {
            if (session) {
                session->last_change = std::chrono::steady_clock::now();
                ++session->generation;
                --session->active;
            }
        }
        Modification(const Modification&) = delete;
        Modification& operator=(const Modification&) = delete;

    private:
        SaveSession* session;
    };

private:
    friend class SyncManager;

    [[nodiscard]] bool IsStill(std::uint64_t expected) const {
        return active == 0 && generation == expected;
    }

    const std::string save_key;
    const std::filesystem::path directory;
    /// Changes under way.
    std::atomic<std::uint32_t> active{};
    /// Increases before and after each change.
    std::atomic<std::uint64_t> generation{};
    std::atomic<std::chrono::steady_clock::time_point> last_change{};

    // Below, protected by SyncManager::sessions_mutex.
    std::uint64_t recorded{};
    std::optional<std::uint64_t> committed;
    std::chrono::steady_clock::time_point committed_at{};
    int missed_commits{};
};

struct SyncState {
    /// Versions that only exist on this computer, as far as is known.
    std::size_t pending{};
    /// What has to be sent is still being looked for: pending may be too low.
    bool checking{true};
    std::optional<std::chrono::system_clock::time_point> last_upload;
    CloudStatus cloud{CloudStatus::Success};
    /// Last trouble while recording or reading a version, and the save it happened to.
    Status local{Status::Success};
    std::string local_save_key;
    /// The version was recorded, but could not be read to be sent.
    bool local_while_sending{};
    /// Longest time a game had to wait for a snapshot.
    std::chrono::microseconds longest_wait{};
    /// Time between the last commit and the moment the cloud had everything.
    std::optional<std::chrono::milliseconds> last_delay;
};

enum class LaunchAction {
    /// The save can be used as is.
    Play,
    /// The cloud has a newer version, which can replace the local one.
    Update,
    /// There is no local progress but the cloud has some: the user is offered to get it back.
    OfferRestore,
    /// Several versions compete: the user has to choose.
    Conflict,
    /// The cloud could not be reached. Playing is possible, and may lead to a conflict later.
    CloudUnavailable,
    /// The save could not be recorded, see LaunchPlan::error.
    LocalError,
};

struct LaunchPlan {
    LaunchAction action{};
    /// Update, OfferRestore: the only entry is the version to use. Conflict: the choices.
    std::vector<Hash> versions;
    /// Update, Conflict: the version found on this computer, if any. A conflict also lists it in
    /// versions, unless one of them already contains it.
    std::optional<Hash> local;
    /// Some versions of the cloud cannot be read, and were left out.
    bool damaged{};
    Status error{Status::Success};
};

/// What the user is shown about a version.
struct VersionInfo {
    Hash id;
    std::int64_t created{};
    std::string device;
    Origin origin{};
    std::uint64_t size{};
    bool in_cloud{};
    /// Usable without the cloud.
    bool on_this_computer{};
    /// The one the save directory was last known to hold.
    bool current{};
    /// No other version replaces it.
    bool latest{};
};

struct SyncOptions {
    /// Where versions are kept.
    std::filesystem::path root;
    /// Where replacements are prepared. On the same volume as the saves, outside of them.
    std::filesystem::path work_root;
    std::string device;
    /// Identifies the folder used in the cloud, see VersionStore.
    std::string cloud_folder;
    /// A game that stops writing for this long without committing is recorded anyway.
    std::chrono::milliseconds idle_delay{5000};
    std::chrono::milliseconds first_retry{5000};
    std::chrono::milliseconds last_retry{300000};
    /// Commits in a row the background may miss before the game waits for its snapshot.
    int max_missed_commits{3};
    /// Tells whether the cloud folder is still the right one. May be empty. The argument is true
    /// when the user is waiting for the answer.
    std::function<CloudStatus(bool)> check_folder{};
    /// See Restorer::before_step.
    std::function<bool(int)> before_restore_step{};
};

/// Records and uploads saves in the background. Only one may exist per root directory.
class SyncManager {
public:
    /// uploads is used in the background, questions while the user waits. They may be the same one
    /// if it is thread safe, and must outlive the manager.
    SyncManager(SyncOptions options, CloudProvider& uploads, CloudProvider& questions);
    /// Records what is left. Does not wait for uploads: they resume next time.
    ~SyncManager();

    SyncManager(const SyncManager&) = delete;
    SyncManager& operator=(const SyncManager&) = delete;

    /// Saves whose interrupted replacement could not be finished. They are left alone until the
    /// next start.
    [[nodiscard]] std::vector<std::string> UnrecoveredSaves() const;

    // While a game runs

    /// Returns nothing when the save cannot be followed.
    [[nodiscard]] std::shared_ptr<SaveSession> OpenSave(std::string_view save_key,
                                                        const std::filesystem::path& directory);

    /// The game says that its save is consistent. Its open files must have been flushed before.
    void Commit(SaveSession& session);

    /// The game is gone: records every save it changed. Returns the first failure.
    [[nodiscard]] Status CloseSaves();

    // Before a game starts. These may take as long as the network does.

    [[nodiscard]] LaunchPlan PrepareLaunch(std::string_view save_key,
                                           const std::filesystem::path& directory);

    /// Records what a save holds now, without asking the cloud anything. Does nothing and returns
    /// ChangedDuringCopy when a game uses the save: its session does that better.
    [[nodiscard]] Status RecordSave(std::string_view save_key,
                                    const std::filesystem::path& directory);

    /// Says which local profile uses the saves of a cloud profile from now on. When it is another
    /// one than before, its saves do not descend from the previous ones: the user has to choose.
    [[nodiscard]] Status SetProfileOwner(std::string_view cloud_profile,
                                         std::string_view local_profile);

    struct ApplyResult {
        CloudStatus cloud{CloudStatus::Success};
        Status local{Status::Success};
    };

    /// Puts a newer version in place, downloading it if needed. The current save is replaced
    /// without any copy: the user must have been told. Refused with ChangedDuringCopy when it holds
    /// progress recorded nowhere: call PrepareLaunch again.
    [[nodiscard]] ApplyResult Update(std::string_view save_key,
                                     const std::filesystem::path& directory, const Hash& version);

    /// Settles a conflict, goes back to an older version, or makes the local version win over a
    /// newer one. The versions in replaced and the current save stay available, but are seen as
    /// older from now on.
    [[nodiscard]] ApplyResult Choose(std::string_view save_key,
                                     const std::filesystem::path& directory, const Hash& chosen,
                                     std::vector<Hash> replaced);

    /// Every save known here or in the cloud. The local ones are listed whatever the result is.
    [[nodiscard]] CloudStatus ListSaves(std::vector<std::string>* out_keys);

    /// Every version of a save, most recent first. The local ones are listed whatever the result
    /// is. out_damaged tells whether some versions of the cloud cannot be read.
    [[nodiscard]] CloudStatus GetHistory(std::string_view save_key,
                                         std::vector<VersionInfo>* out_versions,
                                         bool* out_damaged = nullptr);

    /// Writes a copy of a version for the user, in a directory that must be missing or empty.
    [[nodiscard]] ApplyResult Export(std::string_view save_key, const Hash& version,
                                     const std::filesystem::path& directory);

    [[nodiscard]] SyncState GetState() const;

    /// Tries again now, for instance after new credentials were entered.
    void RetryUploads();

    /// Waits until everything is in the cloud. Returns false after the timeout.
    [[nodiscard]] bool WaitForUploads(std::chrono::milliseconds timeout);

private:
    void SnapshotLoop(std::stop_token stop);
    void UploadLoop(std::stop_token stop);
    /// Records a session if nothing changes meanwhile. sessions_mutex must not be held.
    Status Record(SaveSession& session, std::uint64_t generation, Origin origin);
    /// Asks the cloud about a save. Sends again what it lost.
    [[nodiscard]] CloudStatus FetchHistory(VersionStore& view, std::string_view save_key,
                                           CloudTransfer::RemoteState* out_state);
    [[nodiscard]] bool IsUnrecovered(std::string_view save_key) const;
    void ReportLocal(Status status, std::string_view save_key);
    /// state_mutex must be held.
    void ShowLocalError();
    void WakeUploads(std::size_t new_versions, std::chrono::steady_clock::time_point since =
                                                   std::chrono::steady_clock::now());
    [[nodiscard]] SnapshotRequest MakeRequest(std::string_view save_key, Origin origin) const;

    const SyncOptions options;
    CloudProvider& uploads;
    CloudProvider& questions;

    /// Protects store and restorer.
    std::mutex store_mutex;
    VersionStore store;
    Restorer restorer;

    mutable std::mutex sessions_mutex;
    std::vector<std::string> unrecovered;
    std::condition_variable_any sessions_changed;
    /// Increases to wake the snapshot thread up.
    std::uint64_t commits{};
    std::map<std::string, std::shared_ptr<SaveSession>, std::less<>> sessions;

    mutable std::mutex state_mutex;
    std::condition_variable_any uploads_changed;
    SyncState state;
    /// Saves that could not be recorded, and those that could not be read to be sent.
    std::map<std::string, Status, std::less<>> record_errors;
    std::map<std::string, Status, std::less<>> upload_errors;
    /// Increases whenever there may be something to upload.
    std::uint64_t upload_requests{1};
    std::uint64_t uploads_done{};
    /// When the oldest progress that is not in the cloud was committed.
    std::optional<std::chrono::steady_clock::time_point> pending_since;

    // Last, so that they stop before everything they use goes away.
    std::jthread snapshot_thread;
    std::jthread upload_thread;
};

} // namespace CloudSync
