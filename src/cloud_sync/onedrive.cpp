// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <format>
#include <utility>

#include "cloud_sync/crypto.h"
#include "cloud_sync/json.h"
#include "cloud_sync/onedrive.h"

namespace CloudSync {

namespace {

/// Public by nature: it is part of every copy of the program. There is no secret to go with it.
constexpr std::string_view ClientId = "061f87db-4d57-4ba3-bf82-513a9a8c3b8c";
constexpr std::string_view LoginHost = "https://login.microsoftonline.com/consumers/oauth2/v2.0/";
constexpr std::string_view Scope = "Files.ReadWrite offline_access";
constexpr std::string_view GraphHost = "https://graph.microsoft.com/";
constexpr std::string_view ItemsUrl = "https://graph.microsoft.com/v1.0/me/drive/items/";
constexpr std::string_view Json = "application/json";

/// Must be a multiple of 320 KiB.
constexpr std::size_t PartSize = 10 * 1024 * 1024;

std::string ItemUrl(std::string_view root, std::string_view path, std::string_view action) {
    auto url = std::string{ItemsUrl} + PercentEncode(root);
    if (!path.empty()) {
        url += ":/" + PercentEncode(path, true);
        if (!action.empty()) {
            url += ':';
        }
    }
    if (!action.empty()) {
        url += '/';
        url += action;
    }
    return url;
}

bool AlreadyExists(const HttpResponse& response) {
    const JsonDocument json{response.body};
    return response.status == 409 && json.Root()["error"]["code"].String() == "nameAlreadyExists";
}

/// The answer describes what was stored.
CloudStatus CheckStored(const HttpResponse& response, std::size_t size) {
    const JsonDocument json{response.body};
    return json.Root()["size"].Unsigned() == size ? CloudStatus::Success : CloudStatus::Unavailable;
}

struct Tokens {
    std::string access;
    std::string refresh;
    std::chrono::seconds lifetime{};
};

CloudStatus RequestTokens(HttpTransport& transport, std::string body, Tokens* out_tokens) {
    const auto response =
        transport.Send({.method = "POST",
                        .url = std::string{LoginHost} + "token",
                        .headers = {{"Content-Type", "application/x-www-form-urlencoded"}},
                        .body = std::move(body)});
    if (!response) {
        return CloudStatus::Unavailable;
    }
    const JsonDocument json{response->body};
    if (response->status != 200) {
        // Only an explicit refusal means that the user has to sign in again.
        const bool refused = response->status >= 400 && response->status < 500 &&
                             json.Root()["error"].String() &&
                             StatusFromHttp(response->status) == CloudStatus::Rejected;
        return refused ? CloudStatus::Rejected : CloudStatus::Unavailable;
    }
    const auto access = json.Root()["access_token"].String();
    const auto refresh = json.Root()["refresh_token"].String();
    const auto lifetime = json.Root()["expires_in"].Unsigned();
    if (!access || !refresh || !lifetime) {
        return CloudStatus::Unavailable;
    }
    *out_tokens = {*access, *refresh,
                   std::chrono::seconds{std::min<std::uint64_t>(*lifetime, 24 * 3600)}};
    return CloudStatus::Success;
}

} // Anonymous namespace

std::optional<OneDriveLogin> BeginOneDriveLogin(std::uint16_t port) {
    OneDriveLogin login;
    login.state = ToBase64Url(RandomBytes(32));
    login.verifier = ToBase64Url(RandomBytes(32));
    const auto challenge = Sha256(login.verifier);
    if (login.state.empty() || login.verifier.empty() || !challenge) {
        return std::nullopt;
    }
    login.redirect_uri = std::format("http://localhost:{}", port);
    login.url = std::string{LoginHost} + "authorize?" +
                FormEncode({{"client_id", ClientId},
                            {"response_type", "code"},
                            {"redirect_uri", login.redirect_uri},
                            {"response_mode", "query"},
                            {"scope", Scope},
                            {"state", login.state},
                            {"code_challenge", ToBase64Url(*challenge)},
                            {"code_challenge_method", "S256"},
                            {"prompt", "select_account"}});
    return login;
}

std::optional<std::string> ReadOneDriveAnswer(const OneDriveLogin& login, std::string_view target) {
    const auto query = target.find('?');
    if (query == std::string_view::npos) {
        return std::nullopt;
    }
    target.remove_prefix(query + 1);
    std::string code;
    std::string state;
    while (!target.empty()) {
        const auto field = target.substr(0, target.find('&'));
        target.remove_prefix(std::min(field.size() + 1, target.size()));
        const auto separator = field.find('=');
        const auto name = field.substr(0, separator);
        const auto value = separator == std::string_view::npos
                               ? std::string{}
                               : PercentDecode(field.substr(separator + 1));
        if (name == "code") {
            code = value;
        } else if (name == "state") {
            state = value;
        }
    }
    if (code.empty() || state != login.state) {
        return std::nullopt;
    }
    return code;
}

CloudStatus FinishOneDriveLogin(HttpTransport& transport, const OneDriveLogin& login,
                                std::string_view code, std::string* out_refresh_token) {
    Tokens tokens;
    const auto status = RequestTokens(transport,
                                      FormEncode({{"client_id", ClientId},
                                                  {"scope", Scope},
                                                  {"code", code},
                                                  {"redirect_uri", login.redirect_uri},
                                                  {"grant_type", "authorization_code"},
                                                  {"code_verifier", login.verifier}}),
                                      &tokens);
    if (status == CloudStatus::Success) {
        *out_refresh_token = std::move(tokens.refresh);
    }
    return status;
}

OneDriveAccount::OneDriveAccount(std::string refresh_token_,
                                 std::function<void(const std::string&)> on_new_token_)
    : refresh_token{std::move(refresh_token_)}, on_new_token{std::move(on_new_token_)} {}

CloudStatus OneDriveAccount::GetToken(HttpTransport& transport, std::string* out_token) {
    std::unique_lock lock{mutex};
    while (renewing) {
        if (transport.IsCancelled()) {
            return CloudStatus::Unavailable;
        }
        renewed.wait_for(lock, std::chrono::milliseconds{50});
    }
    const auto now = std::chrono::steady_clock::now();
    if (access_token.empty() || now >= expires) {
        Tokens tokens;
        auto body = FormEncode({{"client_id", ClientId},
                                {"scope", Scope},
                                {"refresh_token", refresh_token},
                                {"grant_type", "refresh_token"}});
        renewing = true;
        lock.unlock();
        const auto status = RequestTokens(transport, std::move(body), &tokens);
        lock.lock();
        renewing = false;
        renewed.notify_all();
        if (status != CloudStatus::Success) {
            return status;
        }
        access_token = std::move(tokens.access);
        // Renewed a little early, so that it does not expire on the way.
        expires = now + tokens.lifetime * 9 / 10;
        if (refresh_token != tokens.refresh) {
            refresh_token = std::move(tokens.refresh);
            if (on_new_token) {
                on_new_token(refresh_token);
            }
        }
    }
    *out_token = access_token;
    return CloudStatus::Success;
}

void OneDriveAccount::Forget(std::string_view token) {
    std::scoped_lock lock{mutex};
    if (access_token == token) {
        access_token.clear();
    }
}

OneDriveClient::OneDriveClient(HttpTransport& transport_, std::shared_ptr<OneDriveAccount> account_)
    : transport{transport_}, account{std::move(account_)} {}

std::optional<HttpResponse> OneDriveClient::Send(const HttpRequest& request) {
    if (throttle.IsActive()) {
        return std::nullopt;
    }
    auto response = transport.Send(request);
    if (response) {
        throttle.Observe(*response);
    }
    return response;
}

CloudStatus OneDriveClient::Call(HttpRequest request, HttpResponse* out) {
    if (!request.url.starts_with(GraphHost)) {
        // The token must not go anywhere else.
        return CloudStatus::Rejected;
    }
    const auto headers = request.headers;
    for (const bool last_try : {false, true}) {
        std::string token;
        if (const auto status = account->GetToken(transport, &token);
            status != CloudStatus::Success) {
            return status;
        }
        request.headers = headers;
        request.headers.emplace_back("Authorization", "Bearer " + token);
        auto response = Send(request);
        if (!response) {
            return CloudStatus::Unavailable;
        }
        if (response->status == 401 && !last_try) {
            account->Forget(token);
            continue;
        }
        const auto status = StatusFromHttp(response->status);
        *out = std::move(*response);
        return status;
    }
    return CloudStatus::Rejected;
}

CloudStatus OneDriveClient::ExplainMissing(std::string_view root) {
    HttpResponse response;
    const auto status =
        Call({.method = "GET", .url = ItemUrl(root, {}, {}) + "?$select=id"}, &response);
    return status == CloudStatus::Success    ? CloudStatus::NotFound
           : status == CloudStatus::NotFound ? CloudStatus::Rejected
                                             : status;
}

CloudStatus OneDriveClient::CreateDirectory(std::string_view root, std::string_view path,
                                            std::string_view name) {
    HttpResponse response;
    const auto status =
        Call({.method = "POST",
              .url = ItemUrl(root, path, "children"),
              .headers = {{"Content-Type", std::string{Json}}},
              .body = std::format("{{\"name\":{},\"folder\":{{}},"
                                  "\"@microsoft.graph.conflictBehavior\":\"fail\"}}",
                                  JsonString(name))},
             &response);
    return AlreadyExists(response) ? CloudStatus::Success : status;
}

CloudStatus OneDriveClient::EnsureDirectories(std::string_view root, std::string_view path) {
    for (auto end = path.find('/'); end != std::string_view::npos; end = path.find('/', end + 1)) {
        const auto directory = path.substr(0, end);
        const auto key = std::format("{}/{}", root, directory);
        if (directories.contains(key)) {
            continue;
        }
        const auto separator = directory.rfind('/');
        const bool nested = separator != std::string_view::npos;
        const auto status =
            CreateDirectory(root, nested ? directory.substr(0, separator) : std::string_view{},
                            nested ? directory.substr(separator + 1) : directory);
        if (status != CloudStatus::Success) {
            return status;
        }
        directories.insert(key);
    }
    return CloudStatus::Success;
}

CloudStatus OneDriveClient::Upload(std::string_view root, std::string_view path,
                                   std::string_view data, bool replace) {
    auto status = EnsureDirectories(root, path);
    if (status == CloudStatus::Success) {
        if (data.size() > PartSize) {
            status = UploadInParts(root, path, data, replace);
        } else {
            HttpResponse response;
            status =
                Call({.method = "PUT",
                      .url = ItemUrl(root, path, "content") +
                             "?@microsoft.graph.conflictBehavior=" + (replace ? "replace" : "fail"),
                      .headers = {{"Content-Type", "application/octet-stream"}},
                      .body = std::string{data}},
                     &response);
            if (!replace && AlreadyExists(response)) {
                return CloudStatus::Success;
            }
            if (status == CloudStatus::Success) {
                return CheckStored(response, data.size());
            }
            if (response.status == 409) {
                // Usually a directory that vanished.
                status = CloudStatus::NotFound;
            }
        }
    }
    if (status == CloudStatus::NotFound) {
        directories.clear();
        status = ExplainMissing(root);
        return status == CloudStatus::NotFound ? CloudStatus::Unavailable : status;
    }
    return status;
}

CloudStatus OneDriveClient::UploadInParts(std::string_view root, std::string_view path,
                                          std::string_view data, bool replace) {
    HttpResponse response;
    const auto status =
        Call({.method = "POST",
              .url = ItemUrl(root, path, "createUploadSession"),
              .headers = {{"Content-Type", std::string{Json}}},
              .body = std::format("{{\"item\":{{\"@microsoft.graph.conflictBehavior\":\"{}\"}}}}",
                                  replace ? "replace" : "fail")},
             &response);
    if (!replace && AlreadyExists(response)) {
        return CloudStatus::Success;
    }
    if (status != CloudStatus::Success) {
        return status;
    }
    const JsonDocument json{response.body};
    const auto url = json.Root()["uploadUrl"].String();
    if (!url || !url->starts_with("https://")) {
        return CloudStatus::Unavailable;
    }
    for (std::size_t start = 0; start < data.size(); start += PartSize) {
        const auto part = data.substr(start, PartSize);
        // This address is the authorization: the token must not be sent along.
        const auto answer =
            Send({.method = "PUT",
                  .url = *url,
                  .headers = {{"Content-Range", std::format("bytes {}-{}/{}", start,
                                                            start + part.size() - 1, data.size())}},
                  .body = std::string{part}});
        if (!answer) {
            return CloudStatus::Unavailable;
        }
        if (!replace && AlreadyExists(*answer)) {
            return CloudStatus::Success;
        }
        const bool last = start + part.size() == data.size();
        if (last && (answer->status == 200 || answer->status == 201)) {
            return CheckStored(*answer, data.size());
        }
        if (last || answer->status != 202) {
            const auto failure = StatusFromHttp(answer->status);
            return failure == CloudStatus::Rejected ? failure : CloudStatus::Unavailable;
        }
    }
    return CloudStatus::Unavailable;
}

CloudStatus OneDriveClient::Download(std::string_view root, std::string_view path,
                                     std::uint64_t max_size, std::string* out_data) {
    HttpResponse response;
    const auto status = Call({.method = "GET",
                              .url = ItemUrl(root, path, "content"),
                              .headers = {},
                              .body = {},
                              .max_response = max_size},
                             &response);
    if (response.status == 302) {
        const auto location = response.Header("location");
        if (!location.starts_with("https://")) {
            return CloudStatus::Unavailable;
        }
        // Without the token: the address is enough, and leads to another service.
        auto file = Send({.method = "GET",
                          .url = std::string{location},
                          .headers = {},
                          .body = {},
                          .max_response = max_size});
        if (!file || file->status != 200) {
            return CloudStatus::Unavailable;
        }
        response = std::move(*file);
    } else if (status == CloudStatus::NotFound) {
        return ExplainMissing(root);
    } else if (status != CloudStatus::Success) {
        return status;
    }
    if (response.too_large) {
        return CloudStatus::NotFound;
    }
    *out_data = std::move(response.body);
    return CloudStatus::Success;
}

CloudStatus OneDriveClient::List(std::string_view root, std::string_view path,
                                 std::vector<Entry>* out_entries) {
    out_entries->clear();
    std::set<std::string> visited;
    auto url = ItemUrl(root, path, "children") + "?$select=id,name,folder,size,eTag&$top=200";
    while (visited.insert(url).second) {
        HttpResponse response;
        const auto status = Call({.method = "GET", .url = url}, &response);
        if (status == CloudStatus::NotFound) {
            const auto reason = ExplainMissing(root);
            return reason == CloudStatus::NotFound ? CloudStatus::Success : reason;
        }
        if (status != CloudStatus::Success) {
            return status;
        }
        const JsonDocument json{response.body};
        const auto items = json.Root()["value"];
        if (response.too_large || !items.IsArray()) {
            return CloudStatus::Unavailable;
        }
        for (const auto& item : items.Items()) {
            auto id = item["id"].String();
            auto name = item["name"].String();
            if (!id || !name) {
                return CloudStatus::Unavailable;
            }
            out_entries->push_back({.id = std::move(*id),
                                    .name = std::move(*name),
                                    .is_directory = item["folder"].IsObject(),
                                    .is_empty = item["folder"]["childCount"].Unsigned() == 0,
                                    .size = item["size"].Unsigned().value_or(0),
                                    .tag = item["eTag"].String().value_or("")});
        }
        const auto next = json.Root()["@odata.nextLink"].String();
        if (!next) {
            return CloudStatus::Success;
        }
        url = *next;
    }
    return CloudStatus::Unavailable;
}

CloudStatus OneDriveClient::Remove(std::string_view id, std::string_view tag) {
    if (id.empty() || tag.empty()) {
        // Nothing would protect a newer copy.
        return CloudStatus::Rejected;
    }
    HttpResponse response;
    const auto status = Call({.method = "DELETE",
                              .url = ItemUrl(id, {}, {}),
                              .headers = {{"If-Match", std::string{tag}}}},
                             &response);
    // Stored again meanwhile, or already removed.
    return response.status == 412 || response.status == 404 ? CloudStatus::Success : status;
}

CloudStatus OneDriveClient::Measure(std::string_view root, std::uint64_t* out_size) {
    HttpResponse response;
    const auto status =
        Call({.method = "GET", .url = ItemUrl(root, {}, {}) + "?$select=size"}, &response);
    if (status != CloudStatus::Success) {
        return status == CloudStatus::NotFound ? CloudStatus::Rejected : status;
    }
    const JsonDocument json{response.body};
    const auto size = json.Root()["size"].Unsigned();
    if (!size) {
        return CloudStatus::Unavailable;
    }
    *out_size = *size;
    return CloudStatus::Success;
}

OneDriveProvider::OneDriveProvider(HttpTransport& transport,
                                   std::shared_ptr<OneDriveAccount> account, std::string directory)
    : client{transport, std::move(account)}, root{std::move(directory)} {}

CloudStatus OneDriveProvider::Put(std::string_view name, std::string_view data) {
    std::scoped_lock lock{mutex};
    return client.Upload(root, name, data);
}

CloudStatus OneDriveProvider::Get(std::string_view name, std::uint64_t max_size,
                                  std::string* out_data) {
    std::scoped_lock lock{mutex};
    return client.Download(root, name, max_size, out_data);
}

CloudStatus OneDriveProvider::List(std::string_view directory,
                                   std::vector<std::string>* out_names) {
    std::scoped_lock lock{mutex};
    std::vector<OneDriveClient::Entry> entries;
    if (const auto status = client.List(root, directory, &entries);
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

CloudStatus OneDriveProvider::Renew(std::string_view name, std::string_view data) {
    std::scoped_lock lock{mutex};
    return client.Upload(root, name, data, true);
}

CloudStatus OneDriveProvider::ListObjects(std::string_view directory,
                                          std::vector<CloudObject>* out_objects) {
    std::scoped_lock lock{mutex};
    std::vector<OneDriveClient::Entry> entries;
    if (const auto status = client.List(root, directory, &entries);
        status != CloudStatus::Success) {
        return status;
    }
    out_objects->clear();
    for (auto& entry : entries) {
        if (!entry.is_directory) {
            out_objects->push_back({.name = std::move(entry.name),
                                    .copy = std::format("{}\n{}", entry.id, entry.tag),
                                    .size = entry.size});
        }
    }
    return CloudStatus::Success;
}

CloudStatus OneDriveProvider::Remove(const CloudObject& object) {
    std::scoped_lock lock{mutex};
    const std::string_view copy{object.copy};
    const auto separator = copy.find('\n');
    return separator == std::string_view::npos
               ? CloudStatus::Rejected
               : client.Remove(copy.substr(0, separator), copy.substr(separator + 1));
}

CloudStatus OneDriveProvider::ListInside(std::string_view directory,
                                         const std::vector<std::string>& names,
                                         std::vector<std::vector<CloudObject>>* out_objects,
                                         std::size_t* out_others) {
    std::vector<OneDriveClient::Entry> entries;
    {
        std::scoped_lock lock{mutex};
        if (const auto status = client.List(root, directory, &entries);
            status != CloudStatus::Success) {
            return status;
        }
    }
    out_objects->assign(names.size(), {});
    *out_others = 0;
    for (const auto& entry : entries) {
        if (!entry.is_directory || entry.is_empty) {
            continue;
        }
        const auto name = std::ranges::find(names, entry.name);
        if (name == names.end()) {
            ++*out_others;
            continue;
        }
        // One at a time: an upload may be waiting for its turn.
        const auto status = ListObjects(std::format("{}/{}", directory, entry.name),
                                        &(*out_objects)[name - names.begin()]);
        if (status != CloudStatus::Success) {
            return status;
        }
    }
    return CloudStatus::Success;
}

CloudStatus OneDriveProvider::MeasureUsage(std::uint64_t* out_size) {
    std::scoped_lock lock{mutex};
    return client.Measure(root, out_size);
}

OneDriveBrowser::OneDriveBrowser(HttpTransport& transport, std::shared_ptr<OneDriveAccount> account)
    : client{transport, std::move(account)} {}

CloudStatus OneDriveBrowser::ListDirectories(std::string_view parent,
                                             std::vector<CloudDirectory>* out) {
    std::vector<OneDriveClient::Entry> entries;
    if (const auto status = client.List(parent.empty() ? "root" : parent, {}, &entries);
        status != CloudStatus::Success) {
        return status;
    }
    out->clear();
    for (auto& entry : entries) {
        if (entry.is_directory) {
            out->push_back({std::move(entry.id), std::move(entry.name)});
        }
    }
    return CloudStatus::Success;
}

CloudStatus OneDriveBrowser::CreateDirectory(std::string_view parent, std::string_view name,
                                             CloudDirectory* out) {
    if (name.empty() || name.starts_with('~') || name.ends_with('.') || name.ends_with(' ') ||
        name.find_first_of("/\\*<>?:|\"") != std::string_view::npos) {
        return CloudStatus::Rejected;
    }
    if (const auto status = client.CreateDirectory(parent.empty() ? "root" : parent, {}, name);
        status != CloudStatus::Success) {
        return status;
    }
    std::vector<CloudDirectory> children;
    if (const auto status = ListDirectories(parent, &children); status != CloudStatus::Success) {
        return status;
    }
    // The service ignores case.
    const auto lower = [](std::string_view text) {
        std::string result{text};
        std::ranges::transform(result, result.begin(), [](char c) {
            return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
        });
        return result;
    };
    const auto it = std::ranges::find_if(
        children, [&](const CloudDirectory& child) { return lower(child.name) == lower(name); });
    if (it == children.end()) {
        return CloudStatus::Unavailable;
    }
    *out = std::move(*it);
    return CloudStatus::Success;
}

} // namespace CloudSync
