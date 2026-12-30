// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <atomic>
#include <charconv>
#include <format>
#include <system_error>
#include <utility>

#include "cloud_sync/crypto.h"
#include "cloud_sync/json.h"
#include "cloud_sync/service.h"

namespace CloudSync {

namespace fs = std::filesystem;

namespace {

constexpr std::string_view SettingsFile = "settings.json";
constexpr std::string_view CredentialsFile = "credentials.bin";
constexpr std::string_view SharedProfile = "device";
constexpr std::uint64_t MaxFileSize = 1024 * 1024;
constexpr std::uint64_t MaxNameSize = 1024;

bool IsProfileId(std::string_view text) {
    return text.size() == 32 && FromHex(text);
}

std::string_view KindName(ServiceKind kind) {
    return kind == ServiceKind::OneDrive ? "onedrive" : "backblaze";
}

std::string FormatTitle(std::uint64_t title) {
    return std::format("{:016x}", title);
}

} // Anonymous namespace

/// Members are destroyed from last to first: the manager goes away before its connections.
struct Service::Running {
    struct Link {
        std::unique_ptr<HttpTransport> transport;
        std::unique_ptr<CloudProvider> raw;
        std::unique_ptr<CloudProvider> encrypted;

        [[nodiscard]] CloudProvider& Get() const {
            return encrypted ? *encrypted : *raw;
        }
    };

    std::unique_ptr<FileLock> lock;
    /// Changes when OneDrive renews the token, on any thread.
    std::mutex connection_mutex;
    Connection connection;
    std::atomic<bool> credentials_saved{true};
    std::shared_ptr<OneDriveAccount> account;
    Link uploads;
    Link questions;
    std::unique_ptr<SyncManager> manager;
};

Service::Service(fs::path root_, fs::path work_root_, TransportFactory transports_)
    : root{LongPath(root_)}, work_root{LongPath(work_root_)}, transports{std::move(transports_)} {}

Service::~Service() {
    Stop();
}

Status Service::SaveSettings(const Connection& connection, bool enabled) const {
    std::string links;
    for (const auto& [local, cloud] : profiles) {
        links +=
            std::format("{}{}:{}", links.empty() ? "" : ",", JsonString(local), JsonString(cloud));
    }
    return WriteFileAtomic(
        root / SettingsFile,
        std::format("{{\"version\":1,\"enabled\":{},\"service\":{},\"directory\":{},"
                    "\"label\":{},\"folder\":{},\"device\":{},\"profiles\":{{{}}}}}\n",
                    enabled, JsonString(KindName(connection.kind)),
                    JsonString(connection.directory), JsonString(connection.directory_label),
                    JsonString(connection.folder.id), JsonString(device), links));
}

Status Service::SaveCredentials(const Connection& connection) const {
    const auto hidden = ProtectForUser(std::format(
        "{{\"key_id\":{},\"key\":{},\"refresh_token\":{},\"master_key\":{}}}",
        JsonString(connection.key.id), JsonString(connection.key.secret),
        JsonString(connection.refresh_token),
        connection.folder.master_key ? JsonString(ToHex(*connection.folder.master_key)) : "null"));
    return hidden ? WriteFileAtomic(root / CredentialsFile, *hidden) : Status::IoError;
}

ServiceStatus Service::Start() {
    std::scoped_lock lock{mutex};
    if (running) {
        return status;
    }
    std::error_code ec;
    const bool exists = fs::exists(root / SettingsFile, ec);
    if (!exists && !ec) {
        return status = ServiceStatus::Disabled;
    }
    const auto text = ReadSmallFile(root / SettingsFile, MaxFileSize);
    const JsonDocument json{text.value_or("")};
    const auto settings = json.Root();
    const auto enabled = settings["enabled"].Bool();
    const auto service = settings["service"].String();
    const auto directory = settings["directory"].String();
    const auto folder = settings["folder"].String();
    const auto saved_device = settings["device"].String();
    if (!enabled || !service || !directory || !folder || !saved_device ||
        !IsSaveKey(*saved_device) || (*enabled && !IsSaveKey(*folder)) ||
        (*service != KindName(ServiceKind::OneDrive) &&
         *service != KindName(ServiceKind::Backblaze))) {
        return status = ServiceStatus::ConnectAgain;
    }
    device = *saved_device;
    profiles.clear();
    for (const auto& [local, cloud] : settings["profiles"].Members()) {
        if (const auto id = cloud.String(); id && IsProfileId(local) && IsProfileId(*id)) {
            profiles.emplace(local, *id);
        }
    }
    if (!*enabled) {
        return status = ServiceStatus::Disabled;
    }

    const auto hidden = ReadSmallFile(root / CredentialsFile, MaxFileSize);
    const auto shown = hidden ? UnprotectForUser(*hidden) : std::nullopt;
    const JsonDocument secrets{shown.value_or("")};
    const auto credentials = secrets.Root();
    const auto key_id = credentials["key_id"].String();
    const auto key = credentials["key"].String();
    const auto refresh_token = credentials["refresh_token"].String();
    if (!key_id || !key || !refresh_token) {
        return status =
                   IsPlatformSupported() ? ServiceStatus::ConnectAgain : ServiceStatus::Unsupported;
    }
    Connection connection{
        .kind = *service == KindName(ServiceKind::OneDrive) ? ServiceKind::OneDrive
                                                            : ServiceKind::Backblaze,
        .key = {*key_id, *key},
        .refresh_token = *refresh_token,
        .directory = *directory,
        .directory_label = settings["label"].String().value_or(""),
        .folder = {.id = *folder, .master_key = std::nullopt},
    };
    if (const auto master = credentials["master_key"].String()) {
        connection.folder.master_key = FromHex(*master);
        if (!connection.folder.master_key) {
            return status = ServiceStatus::ConnectAgain;
        }
    }
    return status = Launch(std::move(connection));
}

ServiceStatus Service::Enable(Connection connection) {
    if (!IsPlatformSupported()) {
        return ServiceStatus::Unsupported;
    }
    Stop();
    std::scoped_lock lock{mutex};
    // Held while writing: the settings may be those of another emulator that runs.
    auto file_lock = Prepare();
    if (!file_lock) {
        return status;
    }
    const auto previous = JsonDocument{ReadSmallFile(root / SettingsFile, MaxFileSize).value_or("")}
                              .Root()["folder"]
                              .String();
    if (previous != connection.folder.id) {
        // Profiles of another folder mean nothing here.
        profiles.clear();
    }
    // Credentials first: enabled settings always come with them.
    if (SaveCredentials(connection) != Status::Success ||
        SaveSettings(connection, true) != Status::Success) {
        return status = ServiceStatus::IoError;
    }
    return status = Launch(std::move(connection), std::move(file_lock));
}

std::unique_ptr<FileLock> Service::Prepare() {
    std::error_code ec;
    fs::create_directories(root, ec);
    if (device.empty()) {
        device = ToHex(RandomBytes(8));
    }
    if (ec || device.empty()) {
        status = ServiceStatus::IoError;
        return nullptr;
    }
    auto file_lock = AcquireFileLock(root / "lock");
    if (!file_lock) {
        status = ServiceStatus::AlreadyRunning;
    }
    return file_lock;
}

ServiceStatus Service::Launch(Connection connection, std::unique_ptr<FileLock> file_lock) {
    auto next = std::make_shared<Running>();
    next->lock = file_lock ? std::move(file_lock) : AcquireFileLock(root / "lock");
    if (!next->lock) {
        return ServiceStatus::AlreadyRunning;
    }
    std::optional<FolderKeys> keys;
    if (connection.folder.master_key) {
        keys = FolderKeys::Derive(*connection.folder.master_key);
        if (!keys) {
            return ServiceStatus::ConnectAgain;
        }
    }
    next->connection = std::move(connection);
    if (next->connection.kind == ServiceKind::OneDrive) {
        // Owned by what it refers to.
        next->account = std::make_shared<OneDriveAccount>(
            next->connection.refresh_token, [this, target = next.get()](const std::string& token) {
                std::scoped_lock credentials_lock{credentials_mutex};
                {
                    std::scoped_lock connection_lock{target->connection_mutex};
                    target->connection.refresh_token = token;
                }
                StoreCredentials(*target);
            });
    }
    for (auto* link : {&next->uploads, &next->questions}) {
        link->transport = transports();
        if (!link->transport) {
            return ServiceStatus::Unsupported;
        }
        if (next->account) {
            link->raw = std::make_unique<OneDriveProvider>(*link->transport, next->account,
                                                           next->connection.directory);
        } else {
            link->raw = std::make_unique<BackblazeProvider>(*link->transport, next->connection.key,
                                                            next->connection.directory);
        }
        if (keys) {
            link->encrypted = std::make_unique<EncryptedProvider>(*link->raw, *keys);
        }
    }
    next->manager = std::make_unique<SyncManager>(
        SyncOptions{.root = root,
                    .work_root = work_root,
                    .device = device,
                    .cloud_folder = next->connection.folder.id,
                    .check_folder =
                        [target = next.get(), id = next->connection.folder.id](bool user_waits) {
                            auto& link = user_waits ? target->questions : target->uploads;
                            return CheckFolder(*link.raw, id);
                        }},
        next->uploads.Get(), next->questions.Get());
    running = std::move(next);
    return ServiceStatus::Running;
}

ServiceStatus Service::Disable() {
    Stop();
    std::scoped_lock lock{mutex};
    const auto file_lock = Prepare();
    if (!file_lock) {
        return status;
    }
    std::error_code ec;
    fs::remove(root / CredentialsFile, ec);
    if (ec || SaveSettings({}, false) != Status::Success) {
        return status = ServiceStatus::IoError;
    }
    profiles.clear();
    return status = ServiceStatus::Disabled;
}

void Service::Stop() {
    std::shared_ptr<Running> stopped;
    {
        std::scoped_lock lock{mutex};
        stopped = std::exchange(running, nullptr);
        if (stopped) {
            status = ServiceStatus::Disabled;
        }
    }
    if (stopped) {
        // Otherwise a slow network would hold the user back.
        stopped->uploads.transport->Cancel();
        stopped->questions.transport->Cancel();
        // RetryCredentials may still use it, and must not write after Disable.
        std::scoped_lock credentials_lock{credentials_mutex};
    }
}

ServiceStatus Service::GetStatus() const {
    std::scoped_lock lock{mutex};
    return status;
}

std::shared_ptr<SyncManager> Service::GetManager() const {
    std::scoped_lock lock{mutex};
    return running ? std::shared_ptr<SyncManager>{running, running->manager.get()} : nullptr;
}

std::optional<Connection> Service::GetConnection() const {
    std::scoped_lock lock{mutex};
    if (!running) {
        return std::nullopt;
    }
    std::scoped_lock connection_lock{running->connection_mutex};
    Connection shown{.kind = running->connection.kind,
                     .directory = running->connection.directory,
                     .directory_label = running->connection.directory_label,
                     .folder = {.id = running->connection.folder.id, .master_key = std::nullopt}};
    if (running->connection.folder.master_key) {
        shown.folder.master_key.emplace();
    }
    return shown;
}

bool Service::HasSavedCredentials() const {
    std::scoped_lock lock{mutex};
    return !running || running->credentials_saved;
}

void Service::StoreCredentials(Running& target) const {
    Connection connection;
    {
        std::scoped_lock connection_lock{target.connection_mutex};
        connection = target.connection;
    }
    target.credentials_saved = SaveCredentials(connection) == Status::Success;
}

void Service::RetryCredentials() {
    std::scoped_lock credentials_lock{credentials_mutex};
    // Released first: Stop keeps it alive until then.
    std::shared_ptr<Running> current;
    {
        std::scoped_lock lock{mutex};
        current = running;
    }
    if (current && !current->credentials_saved) {
        StoreCredentials(*current);
    }
}

std::string Service::GetDevice() const {
    std::scoped_lock lock{mutex};
    return device;
}

void Service::CancelQuestions() {
    std::scoped_lock lock{mutex};
    if (running) {
        running->questions.transport->Cancel();
    }
}

void Service::ResumeQuestions() {
    std::scoped_lock lock{mutex};
    if (running) {
        running->questions.transport->Resume();
    }
}

void Service::SetLocalProfiles(std::vector<std::string> ids) {
    std::scoped_lock lock{mutex};
    local_profiles = std::move(ids);
}

bool Service::IsLocalProfile(std::string_view id) const {
    return !local_profiles || std::ranges::contains(*local_profiles, id);
}

CloudStatus Service::ListCloudProfiles(std::vector<CloudProfile>* out) {
    std::shared_ptr<Running> current;
    {
        std::scoped_lock lock{mutex};
        current = running;
    }
    if (!current) {
        return CloudStatus::Rejected;
    }
    auto& cloud = current->questions.Get();
    std::vector<std::string> ids;
    if (const auto result = cloud.List("profiles", &ids); result != CloudStatus::Success) {
        return result;
    }
    out->clear();
    for (auto& id : ids) {
        if (!IsProfileId(id)) {
            continue;
        }
        std::string name;
        const auto result = cloud.Get("profiles/" + id, MaxNameSize, &name);
        if (result == CloudStatus::Unavailable || result == CloudStatus::Rejected) {
            return result;
        }
        // Without its name, a profile can still be recognized by its identifier.
        out->push_back({std::move(id), std::move(name)});
    }
    return CloudStatus::Success;
}

std::optional<std::string> Service::GetCloudProfile(std::string_view local_profile) const {
    std::scoped_lock lock{mutex};
    const auto it = profiles.find(local_profile);
    return it == profiles.end() ? std::nullopt : std::optional{it->second};
}

bool Service::IsUsedByAnother(std::string_view local_profile,
                              std::string_view cloud_profile) const {
    return std::ranges::any_of(profiles, [&](const auto& link) {
        return link.second == cloud_profile && link.first != local_profile &&
               IsLocalProfile(link.first);
    });
}

Status Service::LinkProfile(std::string_view local_profile, std::string_view cloud_profile) {
    if (!IsProfileId(local_profile) || !IsProfileId(cloud_profile)) {
        return Status::NotFound;
    }
    std::shared_ptr<Running> current;
    {
        std::scoped_lock lock{mutex};
        if (!running) {
            return Status::NotFound;
        }
        if (IsUsedByAnother(local_profile, cloud_profile)) {
            // Two local saves would fight for the same history.
            return Status::Unchanged;
        }
        current = running;
    }
    // Before the link exists: no save may be recorded as the continuation of another profile.
    if (const auto owned = current->manager->SetProfileOwner(cloud_profile, local_profile);
        owned != Status::Success) {
        return owned;
    }
    std::scoped_lock lock{mutex};
    if (running != current || IsUsedByAnother(local_profile, cloud_profile)) {
        return Status::Interrupted;
    }
    auto previous = profiles;
    // Deleted since then, or lost: the user says who takes its place.
    std::erase_if(profiles, [&](const auto& link) {
        return link.second == cloud_profile && link.first != local_profile;
    });
    profiles.insert_or_assign(std::string{local_profile}, std::string{cloud_profile});
    std::scoped_lock connection_lock{running->connection_mutex};
    const auto saved = SaveSettings(running->connection, true);
    if (saved != Status::Success) {
        profiles = std::move(previous);
    }
    return saved;
}

CloudStatus Service::PublishProfile(std::string_view local_profile, std::string_view name) {
    std::shared_ptr<Running> current;
    {
        std::scoped_lock lock{mutex};
        current = running;
    }
    if (!current || !IsProfileId(local_profile) || name.size() > MaxNameSize) {
        return CloudStatus::Rejected;
    }
    std::string id{local_profile};
    {
        std::scoped_lock lock{mutex};
        if (std::ranges::any_of(profiles, [&](const auto& link) { return link.second == id; })) {
            // Another profile took its place while it was gone.
            id = ToHex(RandomBytes(16));
        }
    }
    if (!IsProfileId(id)) {
        return CloudStatus::Rejected;
    }
    if (const auto result = current->questions.Get().Put(std::format("profiles/{}", id), name);
        result != CloudStatus::Success) {
        return result;
    }
    return LinkProfile(local_profile, id) == Status::Success ? CloudStatus::Success
                                                             : CloudStatus::Rejected;
}

void Service::ReportUnlinkedProfile(std::string_view local_profile) {
    std::scoped_lock lock{mutex};
    if (!std::ranges::contains(unlinked, local_profile)) {
        unlinked.emplace_back(local_profile);
    }
}

std::vector<std::string> Service::TakeUnlinkedProfiles() {
    std::scoped_lock lock{mutex};
    return std::exchange(unlinked, {});
}

std::optional<std::string> Service::GetSaveKey(const SaveId& id) const {
    if (id.profile.empty()) {
        return std::format("{}-{}", SharedProfile, FormatTitle(id.title));
    }
    const auto cloud = GetCloudProfile(id.profile);
    return cloud ? std::optional{std::format("{}-{}", *cloud, FormatTitle(id.title))}
                 : std::nullopt;
}

std::optional<SaveId> Service::ReadSaveKey(std::string_view save_key) const {
    const auto separator = save_key.find('-');
    if (separator == std::string_view::npos || save_key.size() != separator + 17) {
        return std::nullopt;
    }
    const auto owner = save_key.substr(0, separator);
    const auto text = save_key.substr(separator + 1);
    SaveId id;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), id.title, 16);
    if (error != std::errc{} || end != text.data() + text.size()) {
        return std::nullopt;
    }
    if (owner == SharedProfile) {
        return id;
    }
    std::scoped_lock lock{mutex};
    const auto it = std::ranges::find_if(profiles, [this, owner](const auto& link) {
        return link.second == owner && IsLocalProfile(link.first);
    });
    if (it == profiles.end()) {
        return std::nullopt;
    }
    id.profile = it->first;
    return id;
}

fs::path Service::RememberedPath(std::uint64_t title) const {
    return root / "titles" / FormatTitle(title);
}

void Service::RememberSave(std::uint64_t launched_title, std::string_view save_key) {
    auto known = GetRememberedSaves(launched_title);
    if (!IsSaveKey(save_key) || std::ranges::contains(known, save_key)) {
        return;
    }
    std::string text;
    for (const auto& key : known) {
        text += key + '\n';
    }
    text += std::string{save_key} + '\n';
    // Only a hint: failing to write it loses nothing.
    static_cast<void>(WriteFileAtomic(RememberedPath(launched_title), text));
}

std::vector<std::string> Service::GetRememberedSaves(std::uint64_t launched_title) const {
    const auto text = ReadSmallFile(RememberedPath(launched_title), MaxFileSize);
    std::vector<std::string> keys;
    std::string_view rest = text ? std::string_view{*text} : std::string_view{};
    while (!rest.empty()) {
        const auto line = rest.substr(0, rest.find('\n'));
        rest.remove_prefix(std::min(line.size() + 1, rest.size()));
        if (IsSaveKey(line)) {
            keys.emplace_back(line);
        }
    }
    return keys;
}

namespace {

std::mutex global_mutex;
std::shared_ptr<Service> global_service;

} // Anonymous namespace

std::shared_ptr<Service> GetGlobalService() {
    std::scoped_lock lock{global_mutex};
    return global_service;
}

void SetGlobalService(std::shared_ptr<Service> service) {
    std::scoped_lock lock{global_mutex};
    // The former one is destroyed after the lock is released.
    global_service.swap(service);
}

} // namespace CloudSync
