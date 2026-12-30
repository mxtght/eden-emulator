// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "cloud_sync/backblaze.h"
#include "cloud_sync/cloud_folder.h"
#include "cloud_sync/http.h"
#include "cloud_sync/onedrive.h"
#include "cloud_sync/platform.h"
#include "cloud_sync/sync_manager.h"

namespace CloudSync {

enum class ServiceKind { Backblaze, OneDrive };

/// Everything needed to reach an Eden folder. Holds secrets.
struct Connection {
    ServiceKind kind{};
    /// Backblaze.
    BackblazeKey key{};
    /// OneDrive.
    std::string refresh_token{};
    /// Identifier of the Eden folder for the service, and how to show it to the user.
    std::string directory{};
    std::string directory_label{};
    FolderInfo folder{};
};

enum class ServiceStatus {
    /// Never enabled, or disabled by the user.
    Disabled,
    Running,
    /// This platform is not supported yet.
    Unsupported,
    /// Another emulator already synchronizes these saves.
    AlreadyRunning,
    /// The settings or the credentials cannot be read. The user has to connect again.
    ConnectAgain,
    IoError,
};

struct CloudProfile {
    /// 32 lowercase hexadecimal digits.
    std::string id;
    std::string name;
};

/// A save, independently from this computer.
struct SaveId {
    std::uint64_t title{};
    /// Identifier of the local profile, 32 lowercase hexadecimal digits. Empty for saves shared by
    /// every profile.
    std::string profile{};
};

using TransportFactory = std::function<std::unique_ptr<HttpTransport>()>;

/// Owns the settings of the user and what runs because of them. While disabled, it creates neither
/// files nor threads. Thread safe.
class Service {
public:
    /// See SyncOptions for the directories.
    Service(std::filesystem::path root, std::filesystem::path work_root,
            TransportFactory transports = &CreateHttpTransport);
    ~Service();

    /// Starts again with what Enable remembered.
    ServiceStatus Start();
    /// Remembers the connection and starts. Local versions are kept, and sent if they are missing.
    ServiceStatus Enable(Connection connection);
    /// Forgets the credentials. Versions are kept, both on this computer and in the cloud.
    /// No game may be running.
    ServiceStatus Disable();
    /// Records what is left. Does not wait for uploads.
    void Stop();

    [[nodiscard]] ServiceStatus GetStatus() const;
    /// Empty unless running. Keeps what it needs alive.
    [[nodiscard]] std::shared_ptr<SyncManager> GetManager() const;
    /// Without the secrets.
    [[nodiscard]] std::optional<Connection> GetConnection() const;

    /// OneDrive replaces its token at each use. False if the last one could not be stored: Eden
    /// may have to connect again once closed.
    [[nodiscard]] bool HasSavedCredentials() const;
    /// Tries to store it again. May wait for the disk.
    void RetryCredentials();

    /// How this computer signs its versions.
    [[nodiscard]] std::string GetDevice() const;

    /// Aborts what the user is waiting for, such as SyncManager::PrepareLaunch.
    void CancelQuestions();
    /// Must be called before asking anything after CancelQuestions.
    void ResumeQuestions();

    // Profiles are created at random on each computer: the user has to tell which ones match.

    /// Which ones exist on this computer. The links of the others are kept in case they come back,
    /// but no longer count. Until this is called, they all do.
    void SetLocalProfiles(std::vector<std::string> ids);
    [[nodiscard]] CloudStatus ListCloudProfiles(std::vector<CloudProfile>* out);
    [[nodiscard]] std::optional<std::string> GetCloudProfile(std::string_view local_profile) const;
    /// May wait for a save that is being recorded.
    [[nodiscard]] Status LinkProfile(std::string_view local_profile,
                                     std::string_view cloud_profile);
    /// Makes a local profile available to other computers, and links it.
    [[nodiscard]] CloudStatus PublishProfile(std::string_view local_profile, std::string_view name);

    /// A game used a profile that is not linked: the user has to know that nothing is sent.
    void ReportUnlinkedProfile(std::string_view local_profile);
    /// Returns them once.
    [[nodiscard]] std::vector<std::string> TakeUnlinkedProfiles();

    /// Empty when the profile is not linked yet.
    [[nodiscard]] std::optional<std::string> GetSaveKey(const SaveId& id) const;
    /// The opposite. Empty if no local profile matches.
    [[nodiscard]] std::optional<SaveId> ReadSaveKey(std::string_view save_key) const;

    /// Some games also use the saves of others. Remembered to check them before the next launch.
    void RememberSave(std::uint64_t launched_title, std::string_view save_key);
    [[nodiscard]] std::vector<std::string> GetRememberedSaves(std::uint64_t launched_title) const;

private:
    struct Running;

    /// Makes sure that this program is the only one to use the settings. Sets status on failure.
    [[nodiscard]] std::unique_ptr<FileLock> Prepare();
    [[nodiscard]] ServiceStatus Launch(Connection connection,
                                       std::unique_ptr<FileLock> file_lock = nullptr);
    [[nodiscard]] Status SaveSettings(const Connection& connection, bool enabled) const;
    [[nodiscard]] Status SaveCredentials(const Connection& connection) const;
    /// credentials_mutex must be held, but not the other ones.
    void StoreCredentials(Running& target) const;
    /// The mutex must be held.
    [[nodiscard]] bool IsUsedByAnother(std::string_view local_profile,
                                       std::string_view cloud_profile) const;
    /// The mutex must be held.
    [[nodiscard]] bool IsLocalProfile(std::string_view id) const;
    [[nodiscard]] std::filesystem::path RememberedPath(std::uint64_t title) const;

    const std::filesystem::path root;
    const std::filesystem::path work_root;
    const TransportFactory transports;

    /// Taken before mutex. Whoever holds it may wait for the disk, but not for the network.
    std::mutex credentials_mutex;
    mutable std::mutex mutex;
    ServiceStatus status{ServiceStatus::Disabled};
    std::shared_ptr<Running> running;
    std::string device;
    /// Local to cloud.
    std::map<std::string, std::string, std::less<>> profiles;
    std::optional<std::vector<std::string>> local_profiles;
    std::vector<std::string> unlinked;
};

/// The one used by the emulator. Empty until it is set, and once it is gone.
[[nodiscard]] std::shared_ptr<Service> GetGlobalService();
void SetGlobalService(std::shared_ptr<Service> service);

} // namespace CloudSync
