// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "cloud_sync/cloud_provider.h"

namespace CloudSync {

struct HttpRequest {
    std::string method;
    std::string url;
    std::vector<std::pair<std::string, std::string>> headers{};
    std::string body{};
    /// A larger answer is cut, see HttpResponse::too_large.
    std::uint64_t max_response{4 * 1024 * 1024};
};

struct HttpResponse {
    int status{};
    /// Names are in lowercase.
    std::vector<std::pair<std::string, std::string>> headers{};
    std::string body{};
    bool too_large{};

    /// Empty when missing.
    [[nodiscard]] std::string_view Header(std::string_view name) const;
};

/// Sends requests one at a time. Redirections are never followed: they could leak credentials.
class HttpTransport {
public:
    virtual ~HttpTransport() = default;

    /// Returns nothing when no complete answer was received.
    [[nodiscard]] virtual std::optional<HttpResponse> Send(const HttpRequest& request) = 0;

    /// Thread safe. Aborts the current request and makes the next ones fail at once,
    /// until Resume.
    virtual void Cancel() = 0;
    /// Thread safe. Accepts requests again.
    virtual void Resume() = 0;
    /// Thread safe. For who waits for something else than an answer.
    [[nodiscard]] virtual bool IsCancelled() const = 0;
};

/// Returns nothing on platforms that are not supported yet.
[[nodiscard]] std::unique_ptr<HttpTransport> CreateHttpTransport();

/// Encodes everything but unreserved characters, and '/' if asked to keep it.
[[nodiscard]] std::string PercentEncode(std::string_view text, bool keep_slashes = false);
[[nodiscard]] std::string PercentDecode(std::string_view text);

/// "a=b&c=d", encoded.
[[nodiscard]] std::string FormEncode(
    const std::vector<std::pair<std::string_view, std::string_view>>& fields);

/// Remembers how long a service asked to be left alone.
class Throttle {
public:
    [[nodiscard]] bool IsActive() const;
    /// Reads Retry-After, if the answer says that the service is overloaded.
    void Observe(const HttpResponse& response);

private:
    std::int64_t until{};
};

/// Meaning of the codes every service agrees on. 401 is up to the caller.
[[nodiscard]] CloudStatus StatusFromHttp(int status);

} // namespace CloudSync
