// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <array>
#include <format>
#include <map>
#include <set>
#include <utility>

#include "cloud_sync/backblaze.h"
#include "cloud_sync/crypto.h"
#include "cloud_sync/json.h"

namespace CloudSync {

namespace {

constexpr std::string_view AuthorizeUrl =
    "https://api.backblazeb2.com/b2api/v4/b2_authorize_account";
constexpr std::array<std::string_view, 3> NeededCapabilities{"listFiles", "readFiles",
                                                             "writeFiles"};

struct Location {
    std::string_view bucket_id;
    std::string_view bucket_name;
    /// Empty, or ends with '/'.
    std::string_view path;
};

std::optional<Location> ParseDirectory(std::string_view id) {
    const auto first = id.find('/');
    const auto second = first == std::string_view::npos ? first : id.find('/', first + 1);
    if (first == 0 || second == std::string_view::npos || second == first + 1 || id.back() != '/') {
        return std::nullopt;
    }
    return Location{id.substr(0, first), id.substr(first + 1, second - first - 1),
                    id.substr(second + 1)};
}

/// Addresses come from the service: make sure that they cannot send the token elsewhere.
bool IsBackblazeUrl(std::string_view url) {
    constexpr std::string_view Scheme = "https://";
    if (!url.starts_with(Scheme)) {
        return false;
    }
    url.remove_prefix(Scheme.size());
    const auto host = url.substr(0, url.find('/'));
    return host.find_first_of("@:?#\\") == std::string_view::npos &&
           (host.ends_with(".backblazeb2.com") || host.ends_with(".backblaze.com"));
}

CloudDirectory BucketDirectory(const std::string& id, const std::string& name) {
    return {std::format("{}/{}/", id, name), name};
}

} // Anonymous namespace

BackblazeClient::BackblazeClient(HttpTransport& transport_, BackblazeKey key_)
    : transport{transport_}, key{std::move(key_)} {}

std::optional<HttpResponse> BackblazeClient::Send(const HttpRequest& request) {
    if (throttle.IsActive()) {
        return std::nullopt;
    }
    auto response = transport.Send(request);
    if (response) {
        throttle.Observe(*response);
    }
    return response;
}

CloudStatus BackblazeClient::Authorize() {
    token.clear();
    upload_url.clear();
    const auto response =
        Send({.method = "GET",
              .url = std::string{AuthorizeUrl},
              .headers = {{"Authorization", "Basic " + ToBase64(key.id + ':' + key.secret)}}});
    if (!response) {
        return CloudStatus::Unavailable;
    }
    if (const auto status = StatusFromHttp(response->status); status != CloudStatus::Success) {
        return status == CloudStatus::NotFound ? CloudStatus::Unavailable : status;
    }
    const JsonDocument json{response->body};
    const auto storage = json.Root()["apiInfo"]["storageApi"];
    const auto new_token = json.Root()["authorizationToken"].String();
    const auto account = json.Root()["accountId"].String();
    const auto api = storage["apiUrl"].String();
    const auto download = storage["downloadUrl"].String();
    if (!new_token || !account || !api || !download || !IsBackblazeUrl(*api) ||
        !IsBackblazeUrl(*download)) {
        return CloudStatus::Unavailable;
    }
    const auto capabilities = storage["allowed"]["capabilities"].Items();
    for (const auto needed : NeededCapabilities) {
        if (std::ranges::none_of(capabilities, [needed](const JsonValue& value) {
                return value.String() == needed;
            })) {
            return CloudStatus::Rejected;
        }
    }
    allowed_buckets.clear();
    for (const auto& bucket : storage["allowed"]["buckets"].Items()) {
        const auto id = bucket["id"].String();
        if (id) {
            allowed_buckets.push_back(*id);
        }
    }
    token = *new_token;
    account_id = *account;
    api_url = *api;
    download_url = *download;
    return CloudStatus::Success;
}

CloudStatus BackblazeClient::Call(HttpRequest request, bool download, HttpResponse* out) {
    const auto path = std::move(request.url);
    for (const bool last_try : {false, true}) {
        const bool fresh = token.empty();
        if (fresh) {
            if (const auto status = Authorize(); status != CloudStatus::Success) {
                return status;
            }
        }
        request.url = (download ? download_url : api_url) + path;
        request.headers = {{"Authorization", token}};
        auto response = Send(request);
        if (!response) {
            return CloudStatus::Unavailable;
        }
        if (response->status == 401 && !fresh && !last_try) {
            // Tokens last a day.
            token.clear();
            continue;
        }
        const auto status = StatusFromHttp(response->status);
        *out = std::move(*response);
        return status;
    }
    return CloudStatus::Rejected;
}

CloudStatus BackblazeClient::RequestUploadUrl(std::string_view bucket_id) {
    HttpResponse response;
    const auto status =
        Call({.method = "GET",
              .url = "/b2api/v4/b2_get_upload_url?" + FormEncode({{"bucketId", bucket_id}})},
             false, &response);
    if (status != CloudStatus::Success) {
        return status == CloudStatus::NotFound ? CloudStatus::Rejected : status;
    }
    const JsonDocument json{response.body};
    const auto url = json.Root()["uploadUrl"].String();
    const auto new_token = json.Root()["authorizationToken"].String();
    if (!url || !new_token || !IsBackblazeUrl(*url)) {
        return CloudStatus::Unavailable;
    }
    upload_bucket = bucket_id;
    upload_url = *url;
    upload_token = *new_token;
    return CloudStatus::Success;
}

CloudStatus BackblazeClient::Upload(std::string_view directory, std::string_view name,
                                    std::string_view data) {
    const auto location = ParseDirectory(directory);
    const auto sha1 = Sha1Hex(data);
    if (!location || !sha1) {
        return CloudStatus::Rejected;
    }
    HttpRequest request{.method = "POST", .url = {}, .headers = {}, .body = std::string{data}};
    for (const bool last_try : {false, true}) {
        const bool reused = !upload_url.empty() && upload_bucket == location->bucket_id;
        if (!reused) {
            if (const auto status = RequestUploadUrl(location->bucket_id);
                status != CloudStatus::Success) {
                return status;
            }
        }
        request.url = upload_url;
        request.headers = {{"Authorization", upload_token},
                           {"X-Bz-File-Name",
                            PercentEncode(std::string{location->path} + std::string{name}, true)},
                           {"Content-Type", "application/octet-stream"},
                           {"X-Bz-Content-Sha1", *sha1}};
        const auto response = Send(request);
        if (response && response->status == 200) {
            // The service checked the data itself. Make sure that it is what was meant.
            const JsonDocument json{response->body};
            const auto stored = json.Root()["contentSha1"].String();
            return stored && (*stored == *sha1 || *stored == "unverified:" + *sha1)
                       ? CloudStatus::Success
                       : CloudStatus::Unavailable;
        }
        // The documentation asks for another address after nearly any failure.
        upload_url.clear();
        const bool worth_another = !response || response->status == 401 ||
                                   response->status == 408 || response->status >= 500;
        if (last_try || !worth_another) {
            if (!response || response->status == 401) {
                return CloudStatus::Unavailable;
            }
            const auto status = StatusFromHttp(response->status);
            return status == CloudStatus::NotFound ? CloudStatus::Unavailable : status;
        }
    }
    return CloudStatus::Unavailable;
}

CloudStatus BackblazeClient::Download(std::string_view directory, std::string_view name,
                                      std::uint64_t max_size, std::string* out_data) {
    const auto location = ParseDirectory(directory);
    if (!location) {
        return CloudStatus::Rejected;
    }
    HttpResponse response;
    const auto status =
        Call({.method = "GET",
              .url = std::format("/file/{}/{}{}", PercentEncode(location->bucket_name),
                                 PercentEncode(location->path, true), PercentEncode(name, true)),
              .headers = {},
              .body = {},
              .max_response = max_size},
             true, &response);
    if (status != CloudStatus::Success) {
        return status;
    }
    if (response.too_large) {
        return CloudStatus::NotFound;
    }
    *out_data = std::move(response.body);
    return CloudStatus::Success;
}

CloudStatus BackblazeClient::List(std::string_view directory, std::vector<Entry>* out_entries) {
    const auto location = ParseDirectory(directory);
    if (!location) {
        return CloudStatus::Rejected;
    }
    out_entries->clear();
    std::string start;
    while (true) {
        std::vector<std::pair<std::string_view, std::string_view>> fields{
            {"bucketId", location->bucket_id}, {"delimiter", "/"}, {"maxFileCount", "1000"}};
        if (!location->path.empty()) {
            // The service refuses an empty value.
            fields.emplace_back("prefix", location->path);
        }
        if (!start.empty()) {
            fields.emplace_back("startFileName", start);
        }
        HttpResponse response;
        const auto status =
            Call({.method = "GET", .url = "/b2api/v4/b2_list_file_names?" + FormEncode(fields)},
                 false, &response);
        if (status != CloudStatus::Success) {
            return status == CloudStatus::NotFound ? CloudStatus::Rejected : status;
        }
        const JsonDocument json{response.body};
        const auto files = json.Root()["files"];
        if (response.too_large || !files.IsArray()) {
            return CloudStatus::Unavailable;
        }
        for (const auto& file : files.Items()) {
            auto name = file["fileName"].String();
            const auto action = file["action"].String();
            if (!name || !action || !name->starts_with(location->path)) {
                return CloudStatus::Unavailable;
            }
            const bool is_directory = *action == "folder";
            name->erase(0, location->path.size());
            if (is_directory && name->ends_with('/')) {
                name->pop_back();
            }
            if (!name->empty()) {
                out_entries->push_back({std::move(*name), is_directory});
            }
        }
        const auto next = json.Root()["nextFileName"].String();
        if (!next) {
            return CloudStatus::Success;
        }
        if (*next <= start) {
            // Would never end.
            return CloudStatus::Unavailable;
        }
        start = *next;
    }
}

CloudStatus BackblazeClient::ListCopies(std::string_view directory, bool nested, bool with_hidden,
                                        std::vector<CloudObject>* out_objects) {
    const auto location = ParseDirectory(directory);
    if (!location) {
        return CloudStatus::Rejected;
    }
    out_objects->clear();
    std::string start_name;
    std::string start_id;
    // The copies of a name come most recent first. Those behind a mark that hides it cannot be
    // read, but still take space.
    std::string hidden;
    while (true) {
        std::vector<std::pair<std::string_view, std::string_view>> fields{
            {"bucketId", location->bucket_id}, {"maxFileCount", "1000"}};
        if (!nested) {
            fields.emplace_back("delimiter", "/");
        }
        // The service refuses empty values.
        if (!location->path.empty()) {
            fields.emplace_back("prefix", location->path);
        }
        if (!start_name.empty()) {
            fields.emplace_back("startFileName", start_name);
        }
        if (!start_id.empty()) {
            fields.emplace_back("startFileId", start_id);
        }
        HttpResponse response;
        const auto status =
            Call({.method = "GET", .url = "/b2api/v4/b2_list_file_versions?" + FormEncode(fields)},
                 false, &response);
        if (status != CloudStatus::Success) {
            return status == CloudStatus::NotFound ? CloudStatus::Rejected : status;
        }
        const JsonDocument json{response.body};
        const auto files = json.Root()["files"];
        if (response.too_large || !files.IsArray()) {
            return CloudStatus::Unavailable;
        }
        for (const auto& file : files.Items()) {
            const auto name = file["fileName"].String();
            const auto action = file["action"].String();
            if (!name || !action || !name->starts_with(location->path)) {
                return CloudStatus::Unavailable;
            }
            if (*action == "hide") {
                hidden = *name;
            }
            if (*action != "upload" || (!with_hidden && *name == hidden)) {
                continue;
            }
            const auto id = file["fileId"].String();
            const auto size = file["contentLength"].Unsigned();
            if (!id || !size) {
                return CloudStatus::Unavailable;
            }
            out_objects->push_back({.name = name->substr(location->path.size()),
                                    .copy = std::format("{}\n{}", *id, *name),
                                    .size = *size});
        }
        const auto next_name = json.Root()["nextFileName"].String();
        if (!next_name) {
            return CloudStatus::Success;
        }
        auto next_id = json.Root()["nextFileId"].String().value_or("");
        if (*next_name < start_name || (*next_name == start_name && next_id == start_id)) {
            // Would never end.
            return CloudStatus::Unavailable;
        }
        start_name = *next_name;
        start_id = std::move(next_id);
    }
}

CloudStatus BackblazeClient::Remove(std::string_view copy) {
    const auto separator = copy.find('\n');
    if (separator == 0 || separator == std::string_view::npos) {
        return CloudStatus::Rejected;
    }
    HttpResponse response;
    const auto status = Call({.method = "POST",
                              .url = "/b2api/v4/b2_delete_file_version",
                              .headers = {},
                              .body = std::format("{{\"fileId\":{},\"fileName\":{}}}",
                                                  JsonString(copy.substr(0, separator)),
                                                  JsonString(copy.substr(separator + 1)))},
                             false, &response);
    const JsonDocument json{response.body};
    return json.Root()["code"].String() == "file_not_present" ? CloudStatus::Success : status;
}

CloudStatus BackblazeClient::ListBuckets(std::vector<CloudDirectory>* out) {
    if (token.empty()) {
        if (const auto status = Authorize(); status != CloudStatus::Success) {
            return status;
        }
    }
    out->clear();
    if (allowed_buckets.empty()) {
        return ListPrivateBuckets({}, out);
    }
    // A key limited to some buckets may only ask about those.
    for (const auto& id : std::vector{allowed_buckets}) {
        if (const auto status = ListPrivateBuckets(id, out); status != CloudStatus::Success) {
            return status;
        }
    }
    return CloudStatus::Success;
}

CloudStatus BackblazeClient::ListPrivateBuckets(const std::string& only,
                                                std::vector<CloudDirectory>* out) {
    HttpRequest request{.method = "POST", .url = "/b2api/v4/b2_list_buckets"};
    request.body = std::format("{{\"accountId\":{}{}}}", JsonString(account_id),
                               only.empty() ? "" : ",\"bucketId\":" + JsonString(only));
    HttpResponse response;
    if (const auto status = Call(std::move(request), false, &response);
        status != CloudStatus::Success) {
        return status == CloudStatus::NotFound ? CloudStatus::Rejected : status;
    }
    const JsonDocument json{response.body};
    const auto buckets = json.Root()["buckets"];
    if (!buckets.IsArray()) {
        return CloudStatus::Unavailable;
    }
    for (const auto& bucket : buckets.Items()) {
        const auto id = bucket["bucketId"].String();
        const auto name = bucket["bucketName"].String();
        // Saves must never end up in a public bucket.
        if (id && name && bucket["bucketType"].String() == "allPrivate") {
            out->push_back(BucketDirectory(*id, *name));
        }
    }
    return CloudStatus::Success;
}

BackblazeProvider::BackblazeProvider(HttpTransport& transport, BackblazeKey key,
                                     std::string directory)
    : client{transport, std::move(key)}, root{std::move(directory)} {}

CloudStatus BackblazeProvider::Put(std::string_view name, std::string_view data) {
    std::scoped_lock lock{mutex};
    return client.Upload(root, name, data);
}

CloudStatus BackblazeProvider::Get(std::string_view name, std::uint64_t max_size,
                                   std::string* out_data) {
    std::scoped_lock lock{mutex};
    return client.Download(root, name, max_size, out_data);
}

CloudStatus BackblazeProvider::List(std::string_view directory,
                                    std::vector<std::string>* out_names) {
    std::scoped_lock lock{mutex};
    std::vector<BackblazeClient::Entry> entries;
    if (const auto status = client.List(std::format("{}{}/", root, directory), &entries);
        status != CloudStatus::Success) {
        return status;
    }
    out_names->clear();
    for (auto& entry : entries) {
        if (!entry.is_directory) {
            out_names->push_back(std::move(entry.name));
        }
    }
    return CloudStatus::Success;
}

CloudStatus BackblazeProvider::Renew(std::string_view name, std::string_view data) {
    // Every upload makes another copy.
    return Put(name, data);
}

CloudStatus BackblazeProvider::ListObjects(std::string_view directory,
                                           std::vector<CloudObject>* out_objects) {
    std::scoped_lock lock{mutex};
    return client.ListCopies(std::format("{}{}/", root, directory), false, false, out_objects);
}

CloudStatus BackblazeProvider::ListInside(std::string_view directory,
                                          const std::vector<std::string>& names,
                                          std::vector<std::vector<CloudObject>>* out_objects,
                                          std::size_t* out_others) {
    std::vector<CloudObject> all;
    {
        std::scoped_lock lock{mutex};
        if (const auto status =
                client.ListCopies(std::format("{}{}/", root, directory), true, false, &all);
            status != CloudStatus::Success) {
            return status;
        }
    }
    std::map<std::string_view, std::size_t> positions;
    for (std::size_t i = 0; i < names.size(); ++i) {
        positions.emplace(names[i], i);
    }
    out_objects->assign(names.size(), {});
    std::set<std::string> others;
    for (auto& object : all) {
        const auto separator = object.name.find('/');
        if (separator == std::string::npos) {
            continue;
        }
        const auto it = positions.find(std::string_view{object.name}.substr(0, separator));
        if (it == positions.end()) {
            others.insert(object.name.substr(0, separator));
        } else if (object.name.find('/', separator + 1) == std::string::npos) {
            auto& objects = (*out_objects)[it->second];
            object.name.erase(0, separator + 1);
            objects.push_back(std::move(object));
        }
    }
    *out_others = others.size();
    return CloudStatus::Success;
}

CloudStatus BackblazeProvider::Remove(const CloudObject& object) {
    std::scoped_lock lock{mutex};
    return client.Remove(object.copy);
}

CloudStatus BackblazeProvider::MeasureUsage(std::uint64_t* out_size) {
    std::scoped_lock lock{mutex};
    std::vector<CloudObject> objects;
    const auto status = client.ListCopies(root, true, true, &objects);
    if (status == CloudStatus::Success) {
        *out_size = 0;
        for (const auto& object : objects) {
            *out_size += object.size;
        }
    }
    return status;
}

BackblazeBrowser::BackblazeBrowser(HttpTransport& transport, BackblazeKey key)
    : client{transport, std::move(key)} {}

CloudStatus BackblazeBrowser::ListDirectories(std::string_view parent,
                                              std::vector<CloudDirectory>* out) {
    if (parent.empty()) {
        return client.ListBuckets(out);
    }
    std::vector<BackblazeClient::Entry> entries;
    if (const auto status = client.List(parent, &entries); status != CloudStatus::Success) {
        return status;
    }
    // parent may come from *out.
    std::vector<CloudDirectory> directories;
    for (auto& entry : entries) {
        if (entry.is_directory) {
            directories.push_back(
                {std::format("{}{}/", parent, entry.name), std::move(entry.name)});
        }
    }
    *out = std::move(directories);
    return CloudStatus::Success;
}

CloudStatus BackblazeBrowser::CreateDirectory(std::string_view parent, std::string_view name,
                                              CloudDirectory* out) {
    // Directories only exist through the files they contain. Buckets are up to the user.
    if (!ParseDirectory(parent) || name.empty() || name.find('/') != std::string_view::npos) {
        return CloudStatus::Rejected;
    }
    *out = {std::format("{}{}/", parent, name), std::string{name}};
    return CloudStatus::Success;
}

} // namespace CloudSync
