// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <format>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "cloud_sync/crypto.h"
#include "cloud_sync/http.h"
#include "cloud_sync/json.h"

namespace CloudSync::Test {

/// Answers requests without any network. The credentials below only exist here.
class FakeService : public HttpTransport {
public:
    std::optional<HttpResponse> Send(const HttpRequest& request) override {
        std::scoped_lock lock{mutex};
        requests.push_back(request);
        if (cancelled) {
            return std::nullopt;
        }
        if (!next_answers.empty()) {
            const auto answer = next_answers.front();
            next_answers.erase(next_answers.begin());
            if (answer) {
                return *answer;
            }
        }
        auto response = Answer(request);
        if (lose_answers) {
            return std::nullopt;
        }
        if (response.body.size() > request.max_response) {
            response.body.resize(request.max_response);
            response.too_large = true;
        }
        return response;
    }

    void Cancel() override {
        std::scoped_lock lock{mutex};
        cancelled = true;
    }

    void Resume() override {
        std::scoped_lock lock{mutex};
        cancelled = false;
    }

    bool IsCancelled() const override {
        std::scoped_lock lock{mutex};
        return cancelled;
    }

    mutable std::mutex mutex;
    std::vector<HttpRequest> requests;
    /// Given instead of the real answers. An empty one lets the request through.
    std::vector<std::optional<HttpResponse>> next_answers;
    bool lose_answers{};
    bool cancelled{};
    /// Tokens are renewed when this changes.
    int token{1};
    std::map<std::string, std::string, std::less<>> files;

protected:
    virtual HttpResponse Answer(const HttpRequest& request) = 0;

    static std::string_view HeaderOf(const HttpRequest& request, std::string_view name) {
        for (const auto& header : request.headers) {
            if (header.first == name) {
                return header.second;
            }
        }
        return {};
    }

    static std::string Field(std::string_view query, std::string_view name) {
        while (!query.empty()) {
            const auto field = query.substr(0, query.find('&'));
            query.remove_prefix(std::min(field.size() + 1, query.size()));
            if (field.starts_with(name) && field.substr(name.size()).starts_with('=')) {
                return PercentDecode(field.substr(name.size() + 1));
            }
        }
        return {};
    }
};

class FakeBackblaze final : public FakeService {
public:
    std::size_t page_size{1000};
    std::string capabilities{R"("listFiles","readFiles","writeFiles","listBuckets")"};
    std::string restricted_to;

protected:
    HttpResponse Answer(const HttpRequest& request) override {
        const std::string_view url{request.url};
        const auto authorization = HeaderOf(request, "Authorization");
        if (url == "https://api.backblazeb2.com/b2api/v4/b2_authorize_account") {
            if (authorization != "Basic " + ToBase64("key:secret")) {
                return {.status = 401, .body = R"({"code":"unauthorized"})"};
            }
            return {
                .status = 200,
                .body = std::format(
                    R"({{"accountId":"acc","authorizationToken":"t{}","apiInfo":{{"storageApi":{{)"
                    R"("apiUrl":"https://api1.backblazeb2.com",)"
                    R"("downloadUrl":"https://f1.backblazeb2.com",)"
                    R"("allowed":{{"capabilities":[{}],"buckets":{}}}}}}}}})",
                    token, capabilities, restricted_to.empty() ? "null" : restricted_to)};
        }
        const auto expected = std::format("t{}", token);
        if (url.starts_with("https://pod-1.backblaze.com/upload")) {
            if (authorization != "u" + expected) {
                return {.status = 401, .body = R"({"code":"expired_auth_token"})"};
            }
            const auto sha1 = HeaderOf(request, "X-Bz-Content-Sha1");
            if (sha1 != *Sha1Hex(request.body)) {
                return {.status = 400};
            }
            const auto name = PercentDecode(HeaderOf(request, "X-Bz-File-Name"));
            files[name] = request.body;
            copies[name].emplace_back(++last_copy, request.body.size());
            return {.status = 200, .body = std::format(R"({{"contentSha1":"{}"}})", sha1)};
        }
        if (authorization != expected) {
            return {.status = 401, .body = R"({"code":"expired_auth_token"})"};
        }
        if (url == "https://api1.backblazeb2.com/b2api/v4/b2_list_buckets") {
            const JsonDocument asked{request.body};
            const auto only = asked.Root()["bucketId"].String().value_or("");
            if (!restricted_to.empty()) {
                // A key limited to a bucket must name it.
                if (only.empty()) {
                    return {.status = 401, .body = R"({"code":"unauthorized"})"};
                }
                return {.status = 200,
                        .body = std::format(R"({{"buckets":[{{"bucketId":"{}","bucketName":"mine",)"
                                            R"("bucketType":"{}"}}]}})",
                                            only, only == "b1" ? "allPrivate" : "allPublic")};
            }
            return {.status = 200,
                    .body = R"({"buckets":[)"
                            R"({"bucketId":"b1","bucketName":"mine","bucketType":"allPrivate"},)"
                            R"({"bucketId":"b2","bucketName":"open","bucketType":"allPublic"}]})"};
        }
        if (url == "https://api1.backblazeb2.com/b2api/v4/b2_get_upload_url?bucketId=b1") {
            return {.status = 200,
                    .body = std::format(R"({{"uploadUrl":"https://pod-1.backblaze.com/upload",)"
                                        R"("authorizationToken":"u{}"}})",
                                        expected)};
        }
        constexpr std::string_view Files = "https://f1.backblazeb2.com/file/mine/";
        if (url.starts_with(Files)) {
            const auto it = files.find(PercentDecode(url.substr(Files.size())));
            return it == files.end() ? HttpResponse{.status = 404}
                                     : HttpResponse{.status = 200, .body = it->second};
        }
        constexpr std::string_view Copies =
            "https://api1.backblazeb2.com/b2api/v4/b2_list_file_versions?";
        if (url.starts_with(Copies)) {
            return ListCopies(url.substr(Copies.size()));
        }
        if (url == "https://api1.backblazeb2.com/b2api/v4/b2_delete_file_version") {
            return RemoveCopy(request.body);
        }
        constexpr std::string_view List =
            "https://api1.backblazeb2.com/b2api/v4/b2_list_file_names?";
        if (url.starts_with(List)) {
            const auto query = url.substr(List.size());
            if (query.ends_with('=') || query.contains("=&")) {
                // The real service refuses empty values.
                return {.status = 400};
            }
            const auto prefix = Field(query, "prefix");
            std::map<std::string, bool> entries;
            for (const auto& [name, data] : files) {
                if (name.starts_with(prefix)) {
                    const auto separator = name.find('/', prefix.size());
                    const bool folder = separator != std::string::npos;
                    entries.emplace(folder ? name.substr(0, separator + 1) : name, folder);
                }
            }
            std::string list;
            std::string next = "null";
            std::size_t count = 0;
            for (auto it = entries.lower_bound(Field(query, "startFileName")); it != entries.end();
                 ++it) {
                if (count++ == page_size) {
                    next = JsonString(it->first);
                    break;
                }
                list += std::format(R"({}{{"fileName":{},"action":"{}"}})", list.empty() ? "" : ",",
                                    JsonString(it->first), it->second ? "folder" : "upload");
            }
            return {.status = 200,
                    .body = std::format(R"({{"files":[{}],"nextFileName":{}}})", list, next)};
        }
        return {.status = 400};
    }

private:
    HttpResponse RemoveCopy(std::string_view body) {
        if (!capabilities.contains("deleteFiles")) {
            return {.status = 401, .body = R"({"code":"unauthorized"})"};
        }
        const JsonDocument asked{body};
        const auto name = asked.Root()["fileName"].String().value_or("");
        const auto id = asked.Root()["fileId"].String().value_or("");
        auto& stored = copies[name];
        if (std::erase_if(stored, [&id](const auto& copy) { return CopyId(copy.first) == id; }) ==
            0) {
            return {.status = 400, .body = R"({"code":"file_not_present"})"};
        }
        if (stored.empty()) {
            files.erase(name);
        }
        return {.status = 200, .body = "{}"};
    }

    HttpResponse ListCopies(std::string_view query) {
        if (query.ends_with('=') || query.contains("=&")) {
            return {.status = 400};
        }
        const auto prefix = Field(query, "prefix");
        const auto start_name = Field(query, "startFileName");
        const auto start_id = Field(query, "startFileId");
        const bool nested = Field(query, "delimiter").empty();
        std::string list;
        std::size_t count = 0;
        bool started = start_name.empty();
        for (const auto& [name, stored] : copies) {
            if (!name.starts_with(prefix) ||
                (!nested && name.find('/', prefix.size()) != std::string::npos)) {
                continue;
            }
            // The most recent one comes first.
            for (auto it = stored.rbegin(); it != stored.rend(); ++it) {
                const auto id = CopyId(it->first);
                started = started || (name == start_name && id == start_id);
                if (!started) {
                    continue;
                }
                if (count++ == page_size) {
                    return {.status = 200,
                            .body = std::format(
                                R"({{"files":[{}],"nextFileName":{},"nextFileId":"{}"}})", list,
                                JsonString(name), id)};
                }
                list += std::format(
                    R"({}{{"fileName":{},"fileId":"{}","action":"upload","contentLength":{}}})",
                    list.empty() ? "" : ",", JsonString(name), id, it->second);
            }
        }
        return {.status = 200,
                .body =
                    std::format(R"({{"files":[{}],"nextFileName":null,"nextFileId":null}})", list)};
    }

    static std::string CopyId(int number) {
        return std::format("f{:04}", number);
    }

    /// Number and size of every copy, oldest first.
    std::map<std::string, std::vector<std::pair<int, std::size_t>>, std::less<>> copies;
    int last_copy{};
};

/// Identifiers are "root" and "id-<path>".
class FakeOneDrive final : public FakeService {
public:
    std::size_t page_size{200};
    int refresh{1};
    /// Directories, by path. The root is empty.
    std::vector<std::string> folders{"", "Eden"};

protected:
    HttpResponse Answer(const HttpRequest& request) override {
        std::string_view url{request.url};
        const auto authorization = HeaderOf(request, "Authorization");
        if (url == "https://login.microsoftonline.com/consumers/oauth2/v2.0/token") {
            const bool login = Field(request.body, "grant_type") == "authorization_code" &&
                               Field(request.body, "code") == "good-code";
            if (!login && Field(request.body, "refresh_token") != std::format("r{}", refresh)) {
                return {.status = 400, .body = R"({"error":"invalid_grant"})"};
            }
            ++refresh;
            return {.status = 200,
                    .body = std::format(R"({{"access_token":"t{}","refresh_token":"r{}",)"
                                        R"("expires_in":3600}})",
                                        token, refresh)};
        }
        if (url.starts_with("https://storage.example/")) {
            if (!authorization.empty()) {
                return {.status = 401};
            }
            url.remove_prefix(std::string_view{"https://storage.example/"}.size());
            if (request.method == "GET") {
                return {.status = 200, .body = files.find(PercentDecode(url))->second};
            }
            return Part(PercentDecode(url), request);
        }
        constexpr std::string_view Items = "https://graph.microsoft.com/v1.0/me/drive/items/";
        if (!url.starts_with(Items) || authorization != std::format("Bearer t{}", token)) {
            return {.status = 401};
        }
        url.remove_prefix(Items.size());
        const auto query = url.find('?');
        const auto parameters =
            query == std::string_view::npos ? std::string_view{} : url.substr(query + 1);
        const auto address = PercentDecode(url.substr(0, query));

        // <id>[/<action>] or <id>:/<path>:/<action>
        const auto colon = address.find(":/");
        std::string path;
        std::string action;
        std::string id;
        if (colon == std::string::npos) {
            const auto slash = address.starts_with("id-") ? address.rfind('/') : address.find('/');
            const bool has_action =
                slash != std::string::npos && address.substr(slash + 1) == "children";
            id = has_action ? address.substr(0, slash) : address;
            action = has_action ? "children" : "";
        } else {
            id = address.substr(0, colon);
            const auto end = address.find(":/", colon + 2);
            path = address.substr(colon + 2, end - colon - 2);
            action = end == std::string::npos ? "" : address.substr(end + 2);
        }
        const auto base = id == "root" ? std::string{} : id.substr(3);
        if (request.method == "DELETE") {
            if (!files.contains(base)) {
                return {.status = 404};
            }
            if (HeaderOf(request, "If-Match") != Tag(base)) {
                return {.status = 412};
            }
            files.erase(base);
            return {.status = 204};
        }
        if (!IsFolder(base)) {
            return {.status = 404};
        }
        if (parameters == "$select=size") {
            std::size_t size = 0;
            for (const auto& [name, data] : files) {
                size += name.starts_with(base) ? data.size() : 0;
            }
            return Stored(200, size);
        }
        const auto full = path.empty() ? base : base.empty() ? path : base + '/' + path;

        if (action == "children" && request.method == "POST") {
            const JsonDocument json{request.body};
            const auto name = *json.Root()["name"].String();
            const auto created = full.empty() ? name : full + '/' + name;
            if (!IsFolder(full)) {
                return {.status = 404};
            }
            if (IsFolder(created)) {
                return Exists();
            }
            folders.push_back(created);
            return {.status = 201, .body = "{}"};
        }
        if (action == "children") {
            return IsFolder(full) ? Children(full, Field(parameters, "$skiptoken"))
                                  : HttpResponse{.status = 404};
        }
        if (action == "content" && request.method == "GET") {
            return files.contains(full)
                       ? HttpResponse{.status = 302,
                                      .headers = {{"location", "https://storage.example/" +
                                                                   PercentEncode(full, true)}}}
                       : HttpResponse{.status = 404};
        }
        if (action == "content" || action == "createUploadSession") {
            const auto parent = full.substr(0, full.rfind('/'));
            if (!IsFolder(parent)) {
                return {.status = 409, .body = R"({"error":{"code":"conflict"}})"};
            }
            const bool replace = parameters.contains("=replace") ||
                                 (action != "content" && request.body.contains("replace"));
            if (files.contains(full) && !replace) {
                return Exists();
            }
            if (action == "content") {
                files[full] = request.body;
                ++tags[full];
                return Stored(201, request.body.size());
            }
            parts.clear();
            return {.status = 200,
                    .body = std::format(R"({{"uploadUrl":"https://storage.example/{}"}})",
                                        PercentEncode(full, true))};
        }
        return {.status = 200, .body = "{}"};
    }

private:
    bool IsFolder(std::string_view path) const {
        return std::ranges::find(folders, path) != folders.end();
    }

    static HttpResponse Exists() {
        return {.status = 409, .body = R"({"error":{"code":"nameAlreadyExists"}})"};
    }

    static HttpResponse Stored(int status, std::size_t size) {
        return {.status = status, .body = std::format(R"({{"size":{}}})", size)};
    }

    HttpResponse Part(const std::string& path, const HttpRequest& request) {
        const auto range = std::string{HeaderOf(request, "Content-Range")};
        const auto total = std::stoull(range.substr(range.find('/') + 1));
        if (range != std::format("bytes {}-{}/{}", parts.size(),
                                 parts.size() + request.body.size() - 1, total)) {
            return {.status = 416};
        }
        parts += request.body;
        if (parts.size() < total) {
            return request.body.size() % (320 * 1024) == 0 ? HttpResponse{.status = 202}
                                                           : HttpResponse{.status = 400};
        }
        files[path] = parts;
        ++tags[path];
        return Stored(201, parts.size());
    }

    HttpResponse Children(const std::string& directory, const std::string& start) {
        std::map<std::string, bool> entries;
        const auto add = [&](std::string_view path, bool folder) {
            const auto separator = path.rfind('/');
            const auto parent = separator == std::string_view::npos ? std::string_view{}
                                                                    : path.substr(0, separator);
            if (!path.empty() && parent == directory) {
                entries.emplace(
                    path.substr(separator == std::string_view::npos ? 0 : separator + 1), folder);
            }
        };
        for (const auto& [path, data] : files) {
            add(path, false);
        }
        for (const auto& path : folders) {
            add(path, true);
        }
        std::string list;
        std::string next;
        std::size_t count = 0;
        for (auto it = entries.lower_bound(start); it != entries.end(); ++it) {
            if (count++ == page_size) {
                next = std::format(R"(,"@odata.nextLink":"{}")",
                                   requests.back().url.substr(0, requests.back().url.find('?')) +
                                       "?$skiptoken=" + it->first);
                break;
            }
            const auto path = (directory.empty() ? "" : directory + '/') + it->first;
            const auto file = files.find(path);
            list +=
                std::format(R"({}{{"id":{},"name":{},"size":{},"eTag":"{}"{}}})",
                            list.empty() ? "" : ",", JsonString("id-" + path),
                            JsonString(it->first), file == files.end() ? 0 : file->second.size(),
                            Tag(path), it->second ? R"(,"folder":{})" : "");
        }
        return {.status = 200, .body = std::format(R"({{"value":[{}]{}}})", list, next)};
    }

    std::string Tag(const std::string& path) {
        return std::format("tag-{}", tags[path]);
    }

    /// How many times each file was stored.
    std::map<std::string, int, std::less<>> tags;
    std::string parts;
};

} // namespace CloudSync::Test
