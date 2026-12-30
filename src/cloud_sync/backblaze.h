// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <mutex>
#include <string>
#include <string_view>
#include <vector>

#include "cloud_sync/cloud_browser.h"
#include "cloud_sync/cloud_provider.h"
#include "cloud_sync/http.h"

namespace CloudSync {

struct BackblazeKey {
    std::string id;
    std::string secret;
};

/// Client of the Backblaze B2 native API. It never asks to delete, hide or replace anything.
///
/// Directory identifiers are "<bucket id>/<bucket name>/<path>/".
class BackblazeClient {
public:
    BackblazeClient(HttpTransport& transport, BackblazeKey key);

    /// Checks the key, and that it allows what synchronizing needs.
    [[nodiscard]] CloudStatus Authorize();

    [[nodiscard]] CloudStatus Upload(std::string_view directory, std::string_view name,
                                     std::string_view data);
    [[nodiscard]] CloudStatus Download(std::string_view directory, std::string_view name,
                                       std::uint64_t max_size, std::string* out_data);

    struct Entry {
        std::string name;
        bool is_directory{};
    };
    [[nodiscard]] CloudStatus List(std::string_view directory, std::vector<Entry>* out_entries);
    /// Leaves out the public ones: anyone could read the saves.
    [[nodiscard]] CloudStatus ListBuckets(std::vector<CloudDirectory>* out);

private:
    [[nodiscard]] CloudStatus ListPrivateBuckets(const std::string& only,
                                                 std::vector<CloudDirectory>* out);
    /// Sends a request with the account token, authorizing first when needed.
    [[nodiscard]] CloudStatus Call(HttpRequest request, bool download, HttpResponse* out);
    [[nodiscard]] CloudStatus RequestUploadUrl(std::string_view bucket_id);
    [[nodiscard]] std::optional<HttpResponse> Send(const HttpRequest& request);

    HttpTransport& transport;
    const BackblazeKey key;
    Throttle throttle;

    std::string token;
    std::string account_id;
    std::string api_url;
    std::string download_url;
    /// Buckets the key is restricted to, if any.
    std::vector<std::string> allowed_buckets;

    std::string upload_bucket;
    std::string upload_url;
    std::string upload_token;
};

class BackblazeProvider final : public CloudProvider {
public:
    BackblazeProvider(HttpTransport& transport, BackblazeKey key, std::string directory);

    [[nodiscard]] CloudStatus Put(std::string_view name, std::string_view data) override;
    [[nodiscard]] CloudStatus Get(std::string_view name, std::uint64_t max_size,
                                  std::string* out_data) override;
    [[nodiscard]] CloudStatus List(std::string_view directory,
                                   std::vector<std::string>* out_names) override;

private:
    std::mutex mutex;
    BackblazeClient client;
    const std::string root;
};

class BackblazeBrowser final : public CloudBrowser {
public:
    BackblazeBrowser(HttpTransport& transport, BackblazeKey key);

    [[nodiscard]] CloudStatus ListDirectories(std::string_view parent,
                                              std::vector<CloudDirectory>* out) override;
    [[nodiscard]] CloudStatus CreateDirectory(std::string_view parent, std::string_view name,
                                              CloudDirectory* out) override;

private:
    BackblazeClient client;
};

} // namespace CloudSync
