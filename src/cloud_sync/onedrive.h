// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <chrono>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "cloud_sync/cloud_browser.h"
#include "cloud_sync/cloud_provider.h"
#include "cloud_sync/http.h"

namespace CloudSync {

/// A sign-in under way in the browser of the user, who never types a password in the emulator.
struct OneDriveLogin {
    /// Page to open in the browser.
    std::string url;
    std::string redirect_uri;
    std::string state;
    std::string verifier;
};

/// port is the one listening on this computer for the answer.
[[nodiscard]] std::optional<OneDriveLogin> BeginOneDriveLogin(std::uint16_t port);

/// Extracts the code from the address the browser came back to. Empty if the user refused, or if
/// the answer does not belong to this sign-in.
[[nodiscard]] std::optional<std::string> ReadOneDriveAnswer(const OneDriveLogin& login,
                                                            std::string_view target);

[[nodiscard]] CloudStatus FinishOneDriveLogin(HttpTransport& transport, const OneDriveLogin& login,
                                              std::string_view code,
                                              std::string* out_refresh_token);

/// Keeps the access token fresh. Thread safe.
class OneDriveAccount {
public:
    /// Microsoft replaces the refresh token at each use: on_new_token has to store it.
    OneDriveAccount(std::string refresh_token,
                    std::function<void(const std::string&)> on_new_token);

    /// Threads share one renewal. Each of them can give up by cancelling its own transport.
    [[nodiscard]] CloudStatus GetToken(HttpTransport& transport, std::string* out_token);
    /// The service refused this token.
    void Forget(std::string_view token);

private:
    std::mutex mutex;
    std::condition_variable renewed;
    /// A thread is asking for a new token, without holding the mutex.
    bool renewing{};
    std::string refresh_token;
    std::function<void(const std::string&)> on_new_token;
    std::string access_token;
    std::chrono::steady_clock::time_point expires{};
};

/// Client of Microsoft Graph.
class OneDriveClient {
public:
    OneDriveClient(HttpTransport& transport, std::shared_ptr<OneDriveAccount> account);

    /// path is relative to the directory root, whose identifier is given. Without replace, a file
    /// that is already there is left alone.
    [[nodiscard]] CloudStatus Upload(std::string_view root, std::string_view path,
                                     std::string_view data, bool replace = false);
    [[nodiscard]] CloudStatus Download(std::string_view root, std::string_view path,
                                       std::uint64_t max_size, std::string* out_data);

    struct Entry {
        std::string id;
        std::string name;
        bool is_directory{};
        /// An empty directory.
        bool is_empty{};
        std::uint64_t size{};
        /// Changes when the file is stored again.
        std::string tag;
    };
    [[nodiscard]] CloudStatus List(std::string_view root, std::string_view path,
                                   std::vector<Entry>* out_entries);
    /// Leaves the file alone when its tag is another one.
    [[nodiscard]] CloudStatus Remove(std::string_view id, std::string_view tag);
    /// Size of everything inside a directory.
    [[nodiscard]] CloudStatus Measure(std::string_view root, std::uint64_t* out_size);
    [[nodiscard]] CloudStatus CreateDirectory(std::string_view root, std::string_view path,
                                              std::string_view name);

private:
    [[nodiscard]] CloudStatus Call(HttpRequest request, HttpResponse* out);
    [[nodiscard]] std::optional<HttpResponse> Send(const HttpRequest& request);
    [[nodiscard]] CloudStatus UploadInParts(std::string_view root, std::string_view path,
                                            std::string_view data, bool replace);
    [[nodiscard]] CloudStatus EnsureDirectories(std::string_view root, std::string_view path);
    /// Tells a missing object from an Eden folder the user deleted.
    [[nodiscard]] CloudStatus ExplainMissing(std::string_view root);

    HttpTransport& transport;
    std::shared_ptr<OneDriveAccount> account;
    Throttle throttle;
    /// Known to exist, to create each of them only once.
    std::set<std::string, std::less<>> directories;
};

class OneDriveProvider final : public CloudProvider {
public:
    OneDriveProvider(HttpTransport& transport, std::shared_ptr<OneDriveAccount> account,
                     std::string directory);

    [[nodiscard]] CloudStatus Put(std::string_view name, std::string_view data) override;
    [[nodiscard]] CloudStatus Get(std::string_view name, std::uint64_t max_size,
                                  std::string* out_data) override;
    [[nodiscard]] CloudStatus List(std::string_view directory,
                                   std::vector<std::string>* out_names) override;
    [[nodiscard]] CloudStatus Renew(std::string_view name, std::string_view data) override;
    [[nodiscard]] CloudStatus ListObjects(std::string_view directory,
                                          std::vector<CloudObject>* out_objects) override;
    [[nodiscard]] CloudStatus Remove(const CloudObject& object) override;
    [[nodiscard]] CloudStatus MeasureUsage(std::uint64_t* out_size) override;
    /// Up to five minutes were seen.
    [[nodiscard]] std::chrono::milliseconds MeasureDelay() const override {
        return std::chrono::minutes{10};
    }
    [[nodiscard]] CloudStatus ListInside(std::string_view directory,
                                         const std::vector<std::string>& names,
                                         std::vector<std::vector<CloudObject>>* out_objects,
                                         std::size_t* out_others) override;

private:
    std::mutex mutex;
    OneDriveClient client;
    const std::string root;
};

class OneDriveBrowser final : public CloudBrowser {
public:
    OneDriveBrowser(HttpTransport& transport, std::shared_ptr<OneDriveAccount> account);

    [[nodiscard]] CloudStatus ListDirectories(std::string_view parent,
                                              std::vector<CloudDirectory>* out) override;
    [[nodiscard]] CloudStatus CreateDirectory(std::string_view parent, std::string_view name,
                                              CloudDirectory* out) override;

private:
    OneDriveClient client;
};

} // namespace CloudSync
